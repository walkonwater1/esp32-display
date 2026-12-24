#pragma once
#include <stdint.h>

// Eazy Emotion —— 极简发光眼睛风格的表情动画渲染器
// 黑色屏幕 + 青白发光线条眼睛 + 橙色腮红，支持跨平台桌面渲染预览与 Arduino。
class EasyFace {
public:
    static const int W = 240;
    static const int H = 240;
    // 内部按 120x120 逻辑分辨率渲染发光，再 2x 放大到 240x240
    static const int LW = 120;
    static const int LH = 120;

    EasyFace();

    int count() const;
    const char* expressionName(int idx) const;
    unsigned expressionHoldMs(int idx) const;

    void setAutoCycle(bool on);
    bool autoCycle() const { return autoCycle_; }
    void setExpression(int idx, bool immediate, uint32_t nowMs);
    void nextExpression(uint32_t nowMs);
    int currentIndex() const { return idx_; }
    const char* currentName() const;

    void update(uint32_t nowMs);
    // 输出 240x240 RGB565 帧缓冲
    void render(uint16_t* fb, uint32_t nowMs);

    struct EyeParams {
        float cx, cy;
        float len;      // 路径半长
        float bulge;    // 拱起高度；正=向上拱 ∩，负=向下弯 ∪
        float angle;    // 旋转角度（度，90=竖直）
        float halfW;    // 线条半宽
        float bright;
    };
    struct Params {
        EyeParams eye[2];
        float blush;
        float hearts;
        float sparkles;
        float tears;
        float zzz;
        float question;
        float dots;
        float anger;
        float exclaim;
        float bounceAmp;
        float bounceSpeed;
        float shakeAmp;
        float drift;
        float accentR, accentG, accentB;   // 眼睛发光色
        float warmR, warmG, warmB;        // 橙/暖色特效与腮红
        int allowBlink;
    };

private:
    void loadExpression(int idx, Params& p) const;
    void setTarget(int idx, bool immediate, uint32_t nowMs);
    static void smoothParams(Params& cur, const Params& tgt, float k);

    Params cur_{}, target_{};
    int idx_ = 0;
    bool autoCycle_ = true;
    uint32_t exprStartMs_ = 0;
    uint32_t lastUpdateMs_ = 0;
    uint32_t blinkStartMs_ = 0;
    uint32_t nextBlinkMs_ = 1600;
    bool blinking_ = false;
    uint32_t rng_ = 0x51A7C3u;

    // 渲染临时缓冲（逻辑分辨率）
    uint16_t small_[LW * LH];
    uint8_t mask_[LW * LH];
    uint8_t tmp_[LW * LH];
    uint8_t core_[LW * LH];
    uint16_t eyeLut_[256];
    uint16_t warmLut_[256];
    uint16_t coolLut_[256];
};
