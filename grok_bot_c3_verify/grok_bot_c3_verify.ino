/*
 * Grok Bot 表情驱动 · ESP32-C3 移植功能验证
 *
 * 参考：grok-bot-study/firmware/BotAnimationReference
 * 适配：C3 无 PSRAM，缩减粒子/光栅缓冲，96×96 Gray8 渲染后 2× 放大到 192×192。
 * 验证：每 1 秒切换一次表情，并在串口和屏幕底部显示当前表情名。
 *
 * 屏幕接线与 clawd_mochi 相同（ST7789 240×240）：
 *   SDA/GPIO10  SCL/GPIO8  RST/GPIO2  DC/GPIO1  CS/GPIO4  BL/GPIO3
 */

#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
#include "src/BotAnimation.h"

#define TFT_CS  4
#define TFT_DC  1
#define TFT_RST 2
#define TFT_BLK 3

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);

constexpr int BOT_W = 64;
constexpr int BOT_H = 64;
constexpr int SCALE = 3;
constexpr int OUT_W = BOT_W * SCALE;   // 192
constexpr int OUT_H = BOT_H * SCALE;   // 192
constexpr int OUT_X = (240 - OUT_W) / 2;
constexpr int OUT_Y = 8;

constexpr uint32_t DRAW_INTERVAL_US = 50000; // 目标 20 fps，动作仍按 60Hz 推进
constexpr uint32_t STATE_INTERVAL_MS = 1000; // 每秒切换一次表情

const int states[] = {
    bot::Idle, bot::Listening, bot::Thinking, bot::Searching,
    bot::Working, bot::Happy, bot::Confused, bot::Celebrate,
};
constexpr int STATE_COUNT = sizeof(states) / sizeof(states[0]);

bot::Motion* motion = nullptr;
bot::Renderer* renderer = nullptr;
uint8_t* work = nullptr;
uint8_t* pixels = nullptr;
bot::ViewConfig view;

uint16_t grayLut[256];
uint16_t lineBuf[OUT_W];

uint32_t lastTime = 0;
uint32_t lastDraw = 0;
uint32_t lastStateAt = 0;
uint32_t renderUsTotal = 0, showUsTotal = 0, tickUsTotal = 0, tickCountTotal = 0, frameCount = 0;
uint32_t lastPerfAt = 0;
uint64_t motionDebt = 0;
int stateIndex = 0;

void drawLabel(const char* name, int index) {
  char buf[32];
  snprintf(buf, sizeof(buf), "%d/%d %s", index + 1, STATE_COUNT, name);
  tft.fillRect(0, 214, 240, 24, ST77XX_BLACK);
  tft.setTextColor(ST77XX_ORANGE);
  tft.setTextSize(2);
  int16_t x = (240 - (int16_t)strlen(buf) * 12) / 2;
  tft.setCursor(x < 0 ? 0 : x, 218);
  tft.print(buf);
}

void showFrame(const uint8_t* gray) {
  tft.startWrite();
  tft.setAddrWindow(OUT_X, OUT_Y, OUT_W, OUT_H);
  for (int y = 0; y < BOT_H; ++y) {
    const uint8_t* src = gray + y * BOT_W;
    for (int x = 0; x < BOT_W; ++x) {
      uint16_t c = grayLut[src[x]];
      for (int k = 0; k < SCALE; ++k) lineBuf[x * SCALE + k] = c;
    }
    for (int k = 0; k < SCALE; ++k) tft.writePixels(lineBuf, OUT_W); // 纵向放大 SCALE×
  }
  tft.endWrite();
}

void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(TFT_BLK, OUTPUT);
  digitalWrite(TFT_BLK, HIGH);
  SPI.begin(8, -1, 10, TFT_CS); // SCK=8, MOSI=10
  tft.init(240, 240);
  tft.setSPISpeed(40000000);
  tft.setRotation(1);
  tft.fillScreen(ST77XX_BLACK);

  for (int i = 0; i < 256; ++i) {
    grayLut[i] = uint16_t(((i >> 3) << 11) | ((i >> 2) << 5) | (i >> 3));
  }

  motion = new bot::Motion();
  renderer = new bot::Renderer();
  work = new uint8_t[bot::Renderer::WORK_BYTES];
  pixels = new uint8_t[BOT_W * BOT_H];
  if (!motion || !renderer || !work || !pixels) {
    Serial.println("Allocation failed");
    return;
  }
  if (!renderer->begin(work) || !renderer->setSize(BOT_W, BOT_H)) {
    Serial.println("Renderer init failed");
    return;
  }

  view.width = BOT_W;
  view.height = BOT_H;
  view.botSize = 48;
  view.solid = true;
  view.particles = false;

  motion->reset(1234);
  motion->setDisplaySize(view.botSize);
  motion->setState(states[0]);

  Serial.printf("Bot C3: Motion=%u Renderer=%u work=%u frame=%u freeHeap=%u\n",
                unsigned(sizeof(bot::Motion)), unsigned(sizeof(bot::Renderer)),
                unsigned(bot::Renderer::WORK_BYTES), unsigned(BOT_W * BOT_H),
                unsigned(ESP.getFreeHeap()));
  Serial.printf("State[0] %s\n", bot::stateSpecs[states[0]].name);
  drawLabel(bot::stateSpecs[states[0]].name, 0);

  lastTime = lastDraw = micros();
  lastStateAt = millis();
}

void loop() {
  if (!motion) {
    delay(10);
    return;
  }

  if (uint32_t(millis() - lastStateAt) >= STATE_INTERVAL_MS) {
    lastStateAt = millis();
    stateIndex = (stateIndex + 1) % STATE_COUNT;
    int st = states[stateIndex];
    motion->setState(st);
    const char* name = bot::stateSpecs[st].name;
    Serial.printf("State[%d] %s overflow=%u\n", stateIndex, name, unsigned(renderer->overflowCount() +
                  motion->overflowCount()));
    drawLabel(name, stateIndex);
  }

  uint32_t now = micros();
  motionDebt += uint64_t(uint32_t(now - lastTime)) * 60;
  lastTime = now;
  int steps = 0;
  while (motionDebt >= 1000000 && steps < 8) {
    uint32_t t0 = micros();
    motion->tick();
    tickUsTotal += micros() - t0;
    tickCountTotal++;
    motionDebt -= 1000000;
    ++steps;
  }
  if (motionDebt >= 1000000) {
    delay(1);
    return;
  }

  if (uint32_t(now - lastDraw) >= DRAW_INTERVAL_US) {
    lastDraw = now;
    uint32_t r0 = micros();
    bool ok = renderer->render(*motion, view, pixels);
    uint32_t r1 = micros();
    if (ok) {
      showFrame(pixels);
    } else {
      Serial.println("Render failed");
    }
    uint32_t r2 = micros();
    renderUsTotal += r1 - r0;
    showUsTotal += r2 - r1;
    frameCount++;
    if (uint32_t(millis() - lastPerfAt) >= 2000) {
      lastPerfAt = millis();
      Serial.printf("perf frames=%u render=%luus show=%luus tick=%luus/%lu overflow=%u\n",
                    frameCount, renderUsTotal / frameCount, showUsTotal / frameCount,
                    tickCountTotal ? tickUsTotal / tickCountTotal : 0, tickCountTotal,
                    unsigned(renderer->overflowCount() + motion->overflowCount()));
      renderUsTotal = showUsTotal = tickUsTotal = tickCountTotal = frameCount = 0;
    }
  }
  delay(1);
}
