#pragma once
#include <stdint.h>

// 智元 AgiBot X2 风格表情屏 —— 可在桌面端 / Arduino 共用的软件渲染核心。
// 输出 RGB565 帧缓冲，宽 W，高 ACTIVE_H（底部 24px 预留给状态标签）。
class FaceAnimator {
public:
    static const int W = 240;
    static const int H = 240;
    static const int ACTIVE_H = 216;

    FaceAnimator();

    int count() const;
    int expressionId(int idx) const;
    const char* expressionName(int idx) const;
    unsigned expressionHoldMs(int idx) const;

    void setAutoCycle(bool on);
    bool autoCycle() const { return autoCycle_; }

    // 切换表情；immediate=true 时跳过过渡动画。
    void setExpression(int idx, bool immediate, uint32_t nowMs);
    void nextExpression(uint32_t nowMs);
    int currentIndex() const { return idx_; }
    int currentId() const;
    const char* currentName() const;

    // 按真实时间推进（自动轮播、闪烁、弹簧插值）。
    void update(uint32_t nowMs);

    // 渲染当前帧到 RGB565 缓冲，行跨度 W，至少写入 ACTIVE_H 行。
    void render(uint16_t* fb, uint32_t nowMs);

    struct Params {
        float eyeOpen[2];      // 0 闭眼 ~ 1 正常
        float eyeSize[2];      // 眼睛整体缩放
        float eyeArc[2];       // 1 = 弯弯笑眼 ^
        float eyeSleep;        // 1 = 闭眼弧线（睡觉/充电）
        float eyeStar;         // 1 = 星星眼
        float eyeX;            // 1 = X 眼
        float lidSlope;        // 正=怒目（内低外高），负=下垂
        float irisScale;
        float pupilScale;
        float gazeX[2], gazeY[2];
        float browY[2];
        float browAngle[2];    // 正=内低外高（生气），负=八字眉
        float mouthSmile;      // -1 撇嘴 ~ 1 大笑
        float mouthOpen;       // 0 闭嘴 ~ 1 张嘴
        float mouthWidth;
        float mouthWavy;
        float mouthTeeth;
        float blush;
        float tear;
        float sparkle;
        float hearts;
        float zzz;
        float question;
        float angerMark;
        float dots;
        float battery;
        float glitch;
        float bounceAmp;
        float bounceSpeed;
        float shakeAmp;
        float gazeDrift;
        float accentR, accentG, accentB;
        float bgStrength;
        int allowBlink;
    };

private:
    void loadExpression(int idx, Params& p) const;
    void setTarget(int idx, bool immediate, uint32_t nowMs);
    static void smoothParams(Params& cur, const Params& tgt, float k);
    void updateBlink(uint32_t nowMs);

    Params cur_{}, target_{};
    int idx_ = 0;
    bool autoCycle_ = true;
    uint32_t exprStartMs_ = 0;
    uint32_t lastUpdateMs_ = 0;
    uint32_t blinkStartMs_ = 0;
    uint32_t nextBlinkMs_ = 1500;
    bool blinking_ = false;
    uint32_t rng_ = 0x1234567u;
};
