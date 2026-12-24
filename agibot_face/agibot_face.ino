/*
 * 智元 AgiBot X2 风格表情屏 · ESP32-S3 + ST7789 240×240
 *
 * 参考智元灵犀 X2 表情 ID 体系（平静/卖萌/快乐/狂喜/悲伤/同情/疑惑/震惊/
 * 撒娇/严肃/思考/愤怒/加倍愤怒/崇拜/无聊/睡着/充电/异常等），
 * 2D 屏幕上的卡通眼睛 + 眉毛 + 嘴巴 + 粒子/符号特效实现，
 * 带平滑过渡、自动眨眼、视线漂移、呼吸/弹跳、抖动与表情切换动画。
 *
 * ESP32-S3 接线：
 *   屏幕 VCC->3V3  GND->GND  SCL->GPIO6  SDA->GPIO7  RES->GPIO8  DC->GPIO5  BLK->GPIO13  CS->GND
 *   按键 K1->GPIO10(上一个)  K2->GPIO11(下一个)  K3->GPIO12(自动轮播)  K4->GPIO15(暂停)
 *
 * 串口 115200 可输入表情 ID（如 90）或名称（如 happy）切换并暂停轮播，
 * 输入 a 恢复自动轮播，n 下一个表情，p 暂停。
 */

#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
#include <string.h>
#include <ctype.h>
#include "FaceAnimator.h"

#define TFT_CS  -1    // CS 接地，不使用
#define TFT_DC  5
#define TFT_RST 8
#define TFT_BLK 13
#define TFT_SCK 6
#define TFT_MOSI 7

#define BTN_K1 10     // 上一个表情
#define BTN_K2 11     // 下一个表情
#define BTN_K3 12     // 自动轮播
#define BTN_K4 15     // 暂停

const uint8_t BTN_PINS[4] = { BTN_K1, BTN_K2, BTN_K3, BTN_K4 };
bool btnLastState[4] = { true, true, true, true };
uint32_t btnLastChange[4] = { 0, 0, 0, 0 };
const uint32_t BTN_DEBOUNCE_MS = 40;

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);
FaceAnimator face;
uint16_t* frameBuf = nullptr;

int shownIndex = -1;
uint32_t lastPerfAt = 0;
uint32_t frameCount = 0;
uint32_t renderUsTotal = 0;
uint32_t showUsTotal = 0;

char cmdBuf[24];
uint8_t cmdLen = 0;

void drawLabel() {
  int idx = face.currentIndex();
  if (idx == shownIndex) return;
  shownIndex = idx;
  char buf[32];
  snprintf(buf, sizeof(buf), "%d %s", face.expressionId(idx), face.expressionName(idx));
  tft.fillRect(0, 216, 240, 24, ST77XX_BLACK);
  tft.setTextColor(ST77XX_ORANGE);
  tft.setTextSize(2);
  int16_t x = (240 - (int16_t)strlen(buf) * 12) / 2;
  tft.setCursor(x < 0 ? 0 : x, 220);
  tft.print(buf);
}

int findExpression(const char* token) {
  // 纯数字 → 表情 ID
  bool allDigits = strlen(token) > 0;
  for (const char* p = token; *p; ++p) if (!isdigit((unsigned char)*p)) { allDigits = false; break; }
  if (allDigits) {
    int id = atoi(token);
    for (int i = 0; i < face.count(); ++i)
      if (face.expressionId(i) == id) return i;
    return -1;
  }
  // 名称（比较时不区分大小写）
  for (int i = 0; i < face.count(); ++i) {
    const char* a = face.expressionName(i);
    const char* b = token;
    bool same = true;
    while (*a && *b) {
      if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) { same = false; break; }
      ++a; ++b;
    }
    if (same && !*a && !*b) return i;
  }
  return -1;
}

void handleSerial(uint32_t now) {
  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (cmdLen < sizeof(cmdBuf) - 1) cmdBuf[cmdLen++] = c;
      continue;
    }
    cmdBuf[cmdLen] = 0;
    cmdLen = 0;
    // trim
    char* s = cmdBuf;
    while (*s == ' ' || *s == '\t') ++s;
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
    if (!*s) continue;
    if (strcasecmp(s, "a") == 0 || strcasecmp(s, "auto") == 0) {
      face.setAutoCycle(true);
      Serial.println("auto cycle ON");
    } else if (strcasecmp(s, "n") == 0 || strcasecmp(s, "next") == 0) {
      face.nextExpression(now);
      Serial.println("next");
    } else if (strcasecmp(s, "p") == 0 || strcasecmp(s, "pause") == 0) {
      face.setAutoCycle(false);
      Serial.println("auto cycle OFF");
    } else {
      int idx = findExpression(s);
      if (idx >= 0) {
        face.setAutoCycle(false);
        face.setExpression(idx, false, now);
        Serial.printf("select %d %s\n", face.expressionId(idx), face.expressionName(idx));
      } else {
        Serial.printf("unknown: %s\n", s);
      }
    }
  }
}

void prevExpression(uint32_t now) {
  int idx = face.currentIndex() - 1;
  if (idx < 0) idx = face.count() - 1;
  face.setExpression(idx, false, now);
}

void handleButtons(uint32_t now) {
  for (uint8_t i = 0; i < 4; i++) {
    bool cur = digitalRead(BTN_PINS[i]);
    if (cur != btnLastState[i] && now - btnLastChange[i] >= BTN_DEBOUNCE_MS) {
      btnLastState[i] = cur;
      btnLastChange[i] = now;
      if (!cur) {   // 按下（低电平）
        switch (i) {
          case 0: face.setAutoCycle(false); prevExpression(now); Serial.println("K1 prev"); break;
          case 1: face.setAutoCycle(false); face.nextExpression(now); Serial.println("K2 next"); break;
          case 2: face.setAutoCycle(true);  Serial.println("K3 auto ON"); break;
          case 3: face.setAutoCycle(false); Serial.println("K4 pause"); break;
        }
      }
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(300);

  for (uint8_t i = 0; i < 4; i++) {
    pinMode(BTN_PINS[i], INPUT_PULLUP);
    btnLastState[i] = digitalRead(BTN_PINS[i]);
  }

  pinMode(TFT_BLK, OUTPUT);
  digitalWrite(TFT_BLK, HIGH);
  SPI.begin(TFT_SCK, -1, TFT_MOSI, TFT_CS); // SCK=6, MOSI=7
  tft.init(240, 240);
  tft.setSPISpeed(40000000);
  tft.setRotation(1);
  tft.fillScreen(ST77XX_BLACK);

  frameBuf = new uint16_t[FaceAnimator::W * FaceAnimator::H];
  if (!frameBuf) {
    Serial.println("frame buffer allocation failed");
    return;
  }

  face.setAutoCycle(true);
  face.setExpression(0, true, millis());
  drawLabel();

  Serial.println("AgiBot-style face ready. Commands: <id|name>, n, p, a");
  for (int i = 0; i < face.count(); ++i)
    Serial.printf("  %3d %s\n", face.expressionId(i), face.expressionName(i));
}

void loop() {
  if (!frameBuf) {
    delay(10);
    return;
  }
  uint32_t now = millis();
  handleSerial(now);
  handleButtons(now);
  face.update(now);
  drawLabel();

  uint32_t t0 = micros();
  face.render(frameBuf, now);
  uint32_t t1 = micros();
  tft.drawRGBBitmap(0, 0, frameBuf, FaceAnimator::W, FaceAnimator::ACTIVE_H);
  uint32_t t2 = micros();
  renderUsTotal += t1 - t0;
  showUsTotal += t2 - t1;
  frameCount++;

  if (now - lastPerfAt >= 2000) {
    lastPerfAt = now;
    Serial.printf("perf fps=%.1f render=%luus show=%luus heap=%u\n",
                  frameCount * 1000.0f / 2000.0f,
                  (unsigned long)(renderUsTotal / frameCount),
                  (unsigned long)(showUsTotal / frameCount),
                  (unsigned)ESP.getFreeHeap());
    frameCount = renderUsTotal = showUsTotal = 0;
  }
  delay(1);
}
