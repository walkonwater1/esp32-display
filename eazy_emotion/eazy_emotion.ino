/*
 * Eazy Emotion · ESP32-C3 + ST7789 240×240
 *
 * 极简可爱发光眼睛风格：纯黑屏幕、青白色发光眼睛 + 橙色 // 腮红，
 * 内置 13 种常见表情动态动画（平静/开心/大笑/喜欢/生气/悲伤/哭泣/
 * 惊讶/疑惑/困倦/眨眼/得意/思考），带平滑变形、眨眼、呼吸、弹跳与粒子特效。
 *
 * 屏幕接线与 clawd_mochi 相同：
 *   SDA/GPIO10  SCL/GPIO8  RST/GPIO2  DC/GPIO1  CS/GPIO4  BL/GPIO3
 *
 * 串口 115200：输入 name 或序号（如 happy / 1）切换并暂停轮播，
 * n=下一个，p=暂停轮播，a=恢复自动轮播。
 */

#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
#include <new>
#include <string.h>
#include <ctype.h>
#include "EasyFace.h"

#define TFT_CS  4
#define TFT_DC  1
#define TFT_RST 2
#define TFT_BLK 3

Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);
EasyFace face;
static uint16_t frameBuf[EasyFace::W * EasyFace::H];

int lastIdx = -1;
char cmdBuf[24];
uint8_t cmdLen = 0;
uint32_t perfAt = 0;
uint32_t frames = 0;
uint32_t renderUs = 0;
uint32_t showUs = 0;

int findExpression(const char* token) {
    // 序号（0 开始或 1 开始均可）
    bool digits = strlen(token) > 0;
    for (const char* p = token; *p; ++p)
        if (!isdigit((unsigned char)*p)) { digits = false; break; }
    if (digits) {
        int v = atoi(token);
        if (v >= 0 && v < face.count()) return v;
        if (v >= 1 && v <= face.count()) return v - 1;
        return -1;
    }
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
        } else if (strcasecmp(s, "p") == 0 || strcasecmp(s, "pause") == 0) {
            face.setAutoCycle(false);
            Serial.println("auto cycle OFF");
        } else {
            int idx = findExpression(s);
            if (idx >= 0) {
                face.setAutoCycle(false);
                face.setExpression(idx, false, now);
                Serial.printf("select %d %s\n", idx, face.expressionName(idx));
            } else {
                Serial.printf("unknown: %s\n", s);
            }
        }
    }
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

    face.setAutoCycle(true);
    face.setExpression(0, true, millis());
    Serial.printf("Eazy Emotion ready. Expressions=%d freeHeap=%u\n",
                  face.count(), (unsigned)ESP.getFreeHeap());
    for (int i = 0; i < face.count(); ++i)
        Serial.printf("  %2d %s\n", i, face.expressionName(i));
}

void loop() {
    uint32_t now = millis();
    handleSerial(now);
    face.update(now);

    int idx = face.currentIndex();
    if (idx != lastIdx) {
        lastIdx = idx;
        Serial.printf("expr %d %s\n", idx, face.expressionName(idx));
    }

    uint32_t t0 = micros();
    face.render(frameBuf, now);
    uint32_t t1 = micros();
    tft.drawRGBBitmap(0, 0, frameBuf, EasyFace::W, EasyFace::H);
    uint32_t t2 = micros();
    renderUs += t1 - t0;
    showUs += t2 - t1;
    frames++;

    if (now - perfAt >= 2000) {
        perfAt = now;
        Serial.printf("perf fps=%.1f render=%luus show=%luus heap=%u\n",
                      frames * 1000.0f / 2000.0f,
                      (unsigned long)(renderUs / frames),
                      (unsigned long)(showUs / frames),
                      (unsigned)ESP.getFreeHeap());
        frames = renderUs = showUs = 0;
    }
    delay(1);
}
