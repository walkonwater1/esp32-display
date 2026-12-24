#include "EasyFace.h"
#include <math.h>
#include <string.h>

namespace {

constexpr int LW = EasyFace::LW;
constexpr int LH = EasyFace::LH;
constexpr int NP = 16; // 每条眼睛路径的采样点数

inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }

inline uint16_t rgb565i(int r, int g, int b) {
    r = clampi(r, 0, 255); g = clampi(g, 0, 255); b = clampi(b, 0, 255);
    return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

inline uint16_t add565(uint16_t a, uint16_t b) {
    int r = ((a >> 11) & 31) + ((b >> 11) & 31);
    int g = ((a >> 5) & 63) + ((b >> 5) & 63);
    int bl = (a & 31) + (b & 31);
    if (r > 31) r = 31;
    if (g > 63) g = 63;
    if (bl > 31) bl = 31;
    return uint16_t((r << 11) | (g << 5) | bl);
}

struct LuminanceCurve {
    float q[256];
    LuminanceCurve() {
        for (int i = 0; i < 256; ++i) q[i] = powf(i / 255.0f, 0.86f);
    }
};
const LuminanceCurve g_curve;

void buildLut(uint16_t* lut, float ar, float ag, float ab,
              float cr, float cg, float cb, float gain) {
    for (int i = 0; i < 256; ++i) {
        float f = i / 255.0f;
        float t = g_curve.q[i] * gain;
        t = clampf(t, 0.0f, 1.0f);
        float core = clampf((f - 0.38f) / 0.52f, 0.0f, 1.0f);
        core = core * core * (3.0f - 2.0f * core);
        float r = (ar + (cr - ar) * core) * t;
        float g = (ag + (cg - ag) * core) * t;
        float b = (ab + (cb - ab) * core) * t;
        lut[i] = rgb565i((int)(r + 0.5f), (int)(g + 0.5f), (int)(b + 0.5f));
    }
}

// ---------------------------------------------------------------------------
//  Mask rasterization helpers
// ---------------------------------------------------------------------------

inline void maskPut(uint8_t* m, int x, int y, uint8_t v) {
    if (x >= 0 && x < LW && y >= 0 && y < LH) {
        int idx = y * LW + x;
        if (v > m[idx]) m[idx] = v;
    }
}

void stampCircle(uint8_t* m, float cx, float cy, float r, uint8_t v) {
    if (r <= 0.05f || v == 0) return;
    const int cx16 = (int)lroundf(cx * 16.0f);
    const int cy16 = (int)lroundf(cy * 16.0f);
    const int r16 = (int)lroundf(r * 16.0f);
    if (r16 <= 0) return;
    const int r2 = r16 * r16;
    int x0 = clampi((cx16 - r16) >> 4, 0, LW - 1);
    int x1 = clampi((cx16 + r16) >> 4, 0, LW - 1);
    int y0 = clampi((cy16 - r16) >> 4, 0, LH - 1);
    int y1 = clampi((cy16 + r16) >> 4, 0, LH - 1);
    for (int y = y0; y <= y1; ++y) {
        int dy = (y << 4) + 8 - cy16;
        int dy2 = dy * dy;
        uint8_t* row = m + y * LW;
        for (int x = x0; x <= x1; ++x) {
            int dx = (x << 4) + 8 - cx16;
            if (dx * dx + dy2 <= r2) {
                if (v > row[x]) row[x] = v;
            }
        }
    }
}

void stampLine(uint8_t* m, float x0, float y0, float x1, float y1, float r, uint8_t v) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    float step = r > 2.0f ? r * 0.35f : 0.55f;
    if (step < 0.45f) step = 0.45f;
    int n = (int)ceilf(len / step);
    if (n < 1) n = 1;
    for (int i = 0; i <= n; ++i) {
        float t = (float)i / n;
        stampCircle(m, x0 + dx * t, y0 + dy * t, r, v);
    }
}

void stampPolyline(uint8_t* m, const float* pts, int n, float r, uint8_t v) {
    for (int i = 0; i + 1 < n; ++i)
        stampLine(m, pts[i * 2], pts[i * 2 + 1], pts[(i + 1) * 2], pts[(i + 1) * 2 + 1], r, v);
}

// 凸/凹多边形扫描线填充（支持星形、三角形、问号心形等）
void fillPoly(uint8_t* m, const float* pts, int n, uint8_t v) {
    if (n < 3) return;
    float minY = pts[1], maxY = pts[1];
    for (int i = 1; i < n; ++i) {
        float y = pts[i * 2 + 1];
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
    }
    int y0 = clampi((int)floorf(minY), 0, LH - 1);
    int y1 = clampi((int)ceilf(maxY), 0, LH - 1);
    float xs[32];
    for (int y = y0; y <= y1; ++y) {
        float sy = y + 0.5f;
        if (sy < minY || sy > maxY) continue;
        int cnt = 0;
        for (int i = 0; i < n; ++i) {
            float ax = pts[i * 2], ay = pts[i * 2 + 1];
            int j = (i + 1) % n;
            float bx = pts[j * 2], by = pts[j * 2 + 1];
            if ((ay <= sy && by > sy) || (by <= sy && ay > sy)) {
                float t = (sy - ay) / (by - ay);
                if (cnt < 32) xs[cnt++] = ax + t * (bx - ax);
            }
        }
        for (int i = 1; i < cnt; ++i) {
            float val = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > val) { xs[j + 1] = xs[j]; --j; }
            xs[j + 1] = val;
        }
        for (int i = 0; i + 1 < cnt; i += 2) {
            int xa = clampi((int)ceilf(xs[i]), 0, LW - 1);
            int xb = clampi((int)floorf(xs[i + 1]), 0, LW - 1);
            for (int x = xa; x <= xb; ++x) {
                uint8_t& dst = m[y * LW + x];
                if (v > dst) dst = v;
            }
        }
    }
}

void drawStar4(uint8_t* m, float cx, float cy, float r, uint8_t v) {
    static const float star[16] = {
        0.0f, -1.0f, 0.24f, -0.24f, 1.0f, 0.0f, 0.24f, 0.24f,
        0.0f, 1.0f, -0.24f, 0.24f, -1.0f, 0.0f, -0.24f, -0.24f
    };
    float pts[16];
    for (int i = 0; i < 8; ++i) {
        pts[i * 2] = cx + star[i * 2] * r;
        pts[i * 2 + 1] = cy + star[i * 2 + 1] * r;
    }
    fillPoly(m, pts, 8, v);
}

void drawHeart(uint8_t* m, float cx, float cy, float s, uint8_t v) {
    float tri[6] = {
        cx - 0.88f * s, cy + 0.10f * s,
        cx + 0.88f * s, cy + 0.10f * s,
        cx,             cy + 1.00f * s
    };
    fillPoly(m, tri, 3, v);
    stampCircle(m, cx - 0.42f * s, cy - 0.14f * s, 0.52f * s, v);
    stampCircle(m, cx + 0.42f * s, cy - 0.14f * s, 0.52f * s, v);
}

void drawTeardrop(uint8_t* m, float cx, float cy, float s, uint8_t v) {
    float tri[6] = {cx, cy - s * 2.2f, cx - s * 0.85f, cy - s * 0.3f, cx + s * 0.85f, cy - s * 0.3f};
    fillPoly(m, tri, 3, v);
    stampCircle(m, cx, cy, s, v);
}

// ---------------------------------------------------------------------------
//  Box blur（滑动窗口，O(N)）
// ---------------------------------------------------------------------------

void boxBlurH(const uint8_t* src, uint8_t* dst, int r) {
    int win = 2 * r + 1;
    int inv = 65536 / win;
    for (int y = 0; y < LH; ++y) {
        const uint8_t* s = src + y * LW;
        uint8_t* d = dst + y * LW;
        int sum = 0;
        for (int i = -r; i <= r; ++i)
            if (i >= 0 && i < LW) sum += s[i];
        for (int x = 0; x < LW; ++x) {
            d[x] = (uint8_t)((sum * inv) >> 16);
            int out = x - r;
            int in = x + r + 1;
            if (out >= 0) sum -= s[out];
            if (in < LW) sum += s[in];
        }
    }
}

void boxBlurV(const uint8_t* src, uint8_t* dst, int r) {
    int win = 2 * r + 1;
    int inv = 65536 / win;
    for (int x = 0; x < LW; ++x) {
        int sum = 0;
        for (int i = -r; i <= r; ++i)
            if (i >= 0 && i < LH) sum += src[i * LW + x];
        for (int y = 0; y < LH; ++y) {
            dst[y * LW + x] = (uint8_t)((sum * inv) >> 16);
            int out = y - r;
            int in = y + r + 1;
            if (out >= 0) sum -= src[out * LW + x];
            if (in < LH) sum += src[in * LW + x];
        }
    }
}

void blurMask(uint8_t* m, uint8_t* tmp, int r) {
    if (r <= 0) return;
    boxBlurH(m, tmp, r);
    boxBlurV(tmp, m, r);
}

// ---------------------------------------------------------------------------
//  眼睛路径生成与绘制
// ---------------------------------------------------------------------------

using EyeShape = EasyFace::EyeParams;

EyeShape lerpShape(const EyeShape& a, const EyeShape& b, float t) {
    EyeShape e;
    e.cx = a.cx + (b.cx - a.cx) * t;
    e.cy = a.cy + (b.cy - a.cy) * t;
    e.len = a.len + (b.len - a.len) * t;
    e.bulge = a.bulge + (b.bulge - a.bulge) * t;
    e.angle = a.angle + (b.angle - a.angle) * t;
    e.halfW = a.halfW + (b.halfW - a.halfW) * t;
    e.bright = a.bright + (b.bright - a.bright) * t;
    return e;
}

void drawEyeShape(uint8_t* m, const EyeShape& e) {
    float rad = e.angle * 0.0174532925f;
    float ca = cosf(rad), sa = sinf(rad);
    float pts[NP * 2];
    for (int i = 0; i < NP; ++i) {
        float t = (float)i / (NP - 1);
        float u = 2.0f * t - 1.0f;
        float lx = u * e.len;
        float q = 1.0f - u * u;
        if (q < 0) q = 0;
        float ly = -e.bulge * sqrtf(q);
        pts[i * 2] = e.cx + lx * ca - ly * sa;
        pts[i * 2 + 1] = e.cy + lx * sa + ly * ca;
    }
    stampPolyline(m, pts, NP, e.halfW, 255);
}

} // namespace

// ---------------------------------------------------------------------------
//  表情定义
// ---------------------------------------------------------------------------

namespace {

struct ExprInfo {
    const char* name;
    unsigned holdMs;
};

const ExprInfo kExprs[] = {
    {"CALM",     2600},
    {"HAPPY",    2600},
    {"LAUGH",    2400},
    {"LOVE",     2800},
    {"ANGRY",    2400},
    {"SAD",      2800},
    {"CRY",      2800},
    {"SURPRISED",2100},
    {"CONFUSED", 2600},
    {"SLEEPY",   3200},
    {"WINK",     2400},
    {"SMUG",     2400},
    {"THINKING", 2800},
};
constexpr int kExprCount = sizeof(kExprs) / sizeof(kExprs[0]);

constexpr float EYE_L = 33.0f;
constexpr float EYE_R = 87.0f;
constexpr float EYE_Y = 56.0f;

void resetParams(EasyFace::Params& p) {
    memset(&p, 0, sizeof(p));
    p.eye[0] = {EYE_L, EYE_Y - 2, 4.2f, 0.0f, 90.0f, 4.1f, 1.0f};
    p.eye[1] = {EYE_R, EYE_Y - 2, 4.2f, 0.0f, 90.0f, 4.1f, 1.0f};
    p.bounceSpeed = 3.0f;
    p.drift = 0.35f;
    p.accentR = 72; p.accentG = 176; p.accentB = 255;
    p.warmR = 238; p.warmG = 132; p.warmB = 58;
    p.allowBlink = 1;
}

void setArch(EasyFace::Params& p, float len, float bulge, float halfW) {
    p.eye[0] = {EYE_L, EYE_Y, len, bulge, 0.0f, halfW, 1.0f};
    p.eye[1] = {EYE_R, EYE_Y, len, bulge, 0.0f, halfW, 1.0f};
}

void setSlant(EasyFace::Params& p, float len, float bulge, float halfW, float deg) {
    // 左眼 +deg、右眼 -deg：正值时眼睛内端更低（生气）；负值时内端更高（悲伤）
    p.eye[0] = {EYE_L, EYE_Y, len, bulge, deg, halfW, 1.0f};
    p.eye[1] = {EYE_R, EYE_Y, len, bulge, -deg, halfW, 1.0f};
}

} // namespace

void EasyFace::loadExpression(int idx, Params& p) const {
    resetParams(p);
    switch (idx) {
    case 0: // CALM 平静
        p.eye[0] = {EYE_L, 53, 4.8f, 0.0f, 90.0f, 4.4f, 1.0f};
        p.eye[1] = {EYE_R, 53, 4.8f, 0.0f, 90.0f, 4.4f, 1.0f};
        p.blush = 0.18f;
        p.bounceAmp = 1.2f; p.bounceSpeed = 2.2f;
        p.drift = 0.7f;
        break;
    case 1: // HAPPY 开心（参考图同款）
        setArch(p, 11.0f, 15.0f, 3.7f);
        p.blush = 1.0f;
        p.sparkles = 0.28f;
        p.bounceAmp = 3.2f; p.bounceSpeed = 5.2f;
        p.allowBlink = 0;
        break;
    case 2: // LAUGH 大笑
        setArch(p, 12.0f, 16.5f, 4.0f);
        p.blush = 1.0f;
        p.sparkles = 0.85f;
        p.bounceAmp = 5.4f; p.bounceSpeed = 7.8f;
        p.allowBlink = 0;
        break;
    case 3: // LOVE 喜欢
        setArch(p, 10.5f, 14.2f, 3.6f);
        p.blush = 1.0f;
        p.hearts = 1.0f;
        p.sparkles = 0.25f;
        p.bounceAmp = 2.6f; p.bounceSpeed = 4.2f;
        p.warmR = 255; p.warmG = 105; p.warmB = 135;
        p.allowBlink = 0;
        break;
    case 4: // ANGRY 生气
        setSlant(p, 9.2f, 1.4f, 3.8f, 30.0f);
        p.eye[0].cy = 54; p.eye[1].cy = 54;
        p.anger = 1.0f;
        p.shakeAmp = 0.9f;
        p.accentR = 255; p.accentG = 110; p.accentB = 70;
        p.warmR = 255; p.warmG = 85; p.warmB = 45;
        p.drift = 0.0f;
        p.allowBlink = 0;
        break;
    case 5: // SAD 悲伤
        setSlant(p, 8.4f, 0.0f, 3.5f, -22.0f);
        p.eye[0].cy = 58; p.eye[1].cy = 58;
        p.tears = 0.55f;
        p.blush = 0.12f;
        p.bounceAmp = 0.5f; p.bounceSpeed = 1.4f;
        p.accentR = 90; p.accentG = 170; p.accentB = 255;
        p.drift = 0.15f;
        break;
    case 6: // CRY 哭泣
        setArch(p, 8.0f, -5.8f, 3.5f);
        p.eye[0].cy = 54; p.eye[1].cy = 54;
        p.tears = 1.0f;
        p.shakeAmp = 0.45f;
        p.bounceAmp = 0.0f;
        p.accentR = 85; p.accentG = 175; p.accentB = 255;
        p.drift = 0.0f;
        p.allowBlink = 0;
        break;
    case 7: // SURPRISED 惊讶
        p.eye[0] = {EYE_L, 52, 1.2f, 0.0f, 90.0f, 5.6f, 1.0f};
        p.eye[1] = {EYE_R, 52, 1.2f, 0.0f, 90.0f, 5.6f, 1.0f};
        p.exclaim = 1.0f;
        p.shakeAmp = 0.35f;
        p.bounceAmp = 1.2f; p.bounceSpeed = 9.0f;
        p.drift = 0.0f;
        p.allowBlink = 0;
        break;
    case 8: // CONFUSED 疑惑
        p.eye[0] = {EYE_L, EYE_Y, 10.0f, 13.5f, 0.0f, 3.5f, 1.0f};
        p.eye[1] = {EYE_R, EYE_Y + 2.0f, 3.0f, 0.0f, 90.0f, 3.7f, 1.0f};
        p.question = 1.0f;
        p.blush = 0.25f;
        p.bounceAmp = 0.8f; p.bounceSpeed = 2.5f;
        p.drift = 0.0f;
        p.allowBlink = 0;
        break;
    case 9: // SLEEPY 困倦
        setArch(p, 8.8f, -2.6f, 3.2f);
        p.eye[0].cy = 55; p.eye[1].cy = 55;
        p.zzz = 1.0f;
        p.blush = 0.10f;
        p.bounceAmp = 1.4f; p.bounceSpeed = 1.5f;
        p.accentR = 100; p.accentG = 180; p.accentB = 255;
        p.drift = 0.0f;
        p.allowBlink = 0;
        break;
    case 10: // WINK 眨眼
        p.eye[0] = {EYE_L, EYE_Y, 10.2f, 14.0f, 0.0f, 3.6f, 1.0f};
        p.eye[1] = {EYE_R, EYE_Y, 4.6f, -1.2f, 0.0f, 3.2f, 1.0f};
        p.blush = 1.0f;
        p.sparkles = 0.4f;
        p.bounceAmp = 2.0f; p.bounceSpeed = 4.5f;
        p.allowBlink = 0;
        break;
    case 11: // SMUG 得意
        setArch(p, 9.6f, 7.2f, 3.4f);
        p.eye[0].cy = 55; p.eye[1].cy = 55;
        p.blush = 0.85f;
        p.sparkles = 0.2f;
        p.bounceAmp = 1.0f; p.bounceSpeed = 2.6f;
        p.drift = 0.25f;
        p.allowBlink = 0;
        break;
    default: // THINKING 思考
        p.eye[0] = {EYE_L - 1.5f, 52, 3.4f, 0.0f, 90.0f, 3.9f, 1.0f};
        p.eye[1] = {EYE_R - 1.5f, 52, 3.4f, 0.0f, 90.0f, 3.9f, 1.0f};
        p.dots = 1.0f;
        p.blush = 0.15f;
        p.bounceAmp = 0.7f; p.bounceSpeed = 1.8f;
        p.drift = 0.15f;
        break;
    }
}

EasyFace::EasyFace() {
    setExpression(0, true, 0);
    nextBlinkMs_ = 1600;
}

int EasyFace::count() const { return kExprCount; }
const char* EasyFace::expressionName(int idx) const { return kExprs[idx].name; }
unsigned EasyFace::expressionHoldMs(int idx) const { return kExprs[idx].holdMs; }

void EasyFace::setAutoCycle(bool on) { autoCycle_ = on; }

void EasyFace::setTarget(int idx, bool immediate, uint32_t nowMs) {
    idx_ = ((idx % kExprCount) + kExprCount) % kExprCount;
    loadExpression(idx_, target_);
    exprStartMs_ = nowMs;
    if (immediate) cur_ = target_;
}

void EasyFace::setExpression(int idx, bool immediate, uint32_t nowMs) {
    setTarget(idx, immediate, nowMs);
}

void EasyFace::nextExpression(uint32_t nowMs) { setTarget(idx_ + 1, false, nowMs); }

void EasyFace::smoothParams(Params& cur, const Params& tgt, float k) {
    for (int i = 0; i < 2; ++i) {
        cur.eye[i].cx += (tgt.eye[i].cx - cur.eye[i].cx) * k;
        cur.eye[i].cy += (tgt.eye[i].cy - cur.eye[i].cy) * k;
        cur.eye[i].len += (tgt.eye[i].len - cur.eye[i].len) * k;
        cur.eye[i].bulge += (tgt.eye[i].bulge - cur.eye[i].bulge) * k;
        cur.eye[i].angle += (tgt.eye[i].angle - cur.eye[i].angle) * k;
        cur.eye[i].halfW += (tgt.eye[i].halfW - cur.eye[i].halfW) * k;
        cur.eye[i].bright += (tgt.eye[i].bright - cur.eye[i].bright) * k;
    }
#define SM(f) cur.f += (tgt.f - cur.f) * k
    SM(blush); SM(hearts); SM(sparkles); SM(tears); SM(zzz);
    SM(question); SM(dots); SM(anger); SM(exclaim);
    SM(bounceAmp); SM(bounceSpeed); SM(shakeAmp); SM(drift);
    SM(accentR); SM(accentG); SM(accentB);
    SM(warmR); SM(warmG); SM(warmB);
#undef SM
    cur.allowBlink = tgt.allowBlink;
}

void EasyFace::update(uint32_t nowMs) {
    if (lastUpdateMs_ == 0) lastUpdateMs_ = nowMs;
    uint32_t dtMs = nowMs - lastUpdateMs_;
    if (dtMs > 120) dtMs = 120;
    lastUpdateMs_ = nowMs;
    float dt = dtMs / 1000.0f;
    float k = 1.0f - expf(-dt * 9.0f);
    smoothParams(cur_, target_, k);

    if (blinking_) {
        if (nowMs - blinkStartMs_ >= 180) {
            blinking_ = false;
            rng_ = rng_ * 1664525u + 1013904223u;
            nextBlinkMs_ = nowMs + 2200 + (rng_ % 2800);
        }
    } else if (cur_.allowBlink && nowMs >= nextBlinkMs_ && nowMs > 700) {
        blinking_ = true;
        blinkStartMs_ = nowMs;
    }

    if (autoCycle_ && nowMs - exprStartMs_ >= kExprs[idx_].holdMs) {
        nextExpression(nowMs);
    }
}

void EasyFace::render(uint16_t* fb, uint32_t nowMs) {
    float t = nowMs / 1000.0f;
    float rel = (nowMs - exprStartMs_) / 1000.0f;
    float pulse = 0.94f + 0.06f * sinf(t * 2.6f);

    // 眼睛柔光 LUT
    buildLut(eyeLut_, cur_.accentR, cur_.accentG, cur_.accentB, 202, 231, 252, pulse);
    buildLut(warmLut_, cur_.warmR, cur_.warmG, cur_.warmB, 242, 156, 88, 1.05f);
    buildLut(coolLut_, cur_.accentR, cur_.accentG, cur_.accentB, 196, 228, 252, 1.05f);

    memset(small_, 0, sizeof(small_));

    // 整体位移：弹跳 / 抖动 / 轻微漂移
    float ox = sinf(t * 52.0f) * cur_.shakeAmp + 0.45f * sinf(t * 1.15f);
    float oy = -fabsf(sinf(t * cur_.bounceSpeed)) * cur_.bounceAmp;
    if (cur_.bounceAmp < 0.05f) oy = 0.0f;

    // 眨眼混合
    float blinkMix = 0.0f;
    if (blinking_) {
        float p = (nowMs - blinkStartMs_) / 180.0f;
        if (p < 0) p = 0;
        if (p > 1) p = 1;
        blinkMix = 1.0f - fabsf(2.0f * p - 1.0f);
        blinkMix = blinkMix * blinkMix * (3.0f - 2.0f * blinkMix);
    }

    // ── Layer 1: 眼睛 ─────────────────────────────────────────
    memset(core_, 0, sizeof(core_));
    for (int side = 0; side < 2; ++side) {
        EyeShape e = cur_.eye[side];
        float driftX = cur_.drift * 0.9f * sinf(t * 0.70f + side * 0.4f);
        float driftY = cur_.drift * 0.5f * sinf(t * 0.47f + 1.1f + side * 0.3f);
        e.cx += ox + driftX;
        e.cy += oy + driftY;
        if (blinkMix > 0.01f) {
            EyeShape closed = e;
            if (fabsf(e.angle) > 45.0f) {
                // 竖条眼睛：眨眼时缩成小光点，避免旋转成斜眼
                closed.len = 0.5f;
                closed.bulge = 0.0f;
                closed.halfW = 2.75f;
            } else {
                // 拱形/斜线眼睛：压平成横向弧线
                closed.cy = e.cy - e.bulge * 0.38f;
                closed.len = e.len > 7.6f ? e.len : 7.6f;
                closed.bulge = 0.8f;
                closed.angle = 0.0f;
                closed.halfW = 3.1f;
            }
            e = lerpShape(e, closed, blinkMix);
        }
        drawEyeShape(core_, e);
    }
    // 大半径模糊做外发光，小半径模糊保留清晰柔和的发光核心
    memcpy(mask_, core_, sizeof(mask_));
    blurMask(mask_, tmp_, 4);
    boxBlurH(core_, tmp_, 1);
    boxBlurV(tmp_, core_, 1);
    for (int i = 0; i < LW * LH; ++i) {
        uint8_t v = mask_[i] > core_[i] ? mask_[i] : core_[i];
        if (v) small_[i] = eyeLut_[v];
    }

    // ── Layer 2: 暖色层（腮红、爱心、星光、问号、怒气、省略点、感叹号、Zzz）──
    bool hasWarm = cur_.blush > 0.02f || cur_.hearts > 0.03f || cur_.sparkles > 0.03f ||
                   cur_.question > 0.03f || cur_.dots > 0.03f || cur_.anger > 0.03f ||
                   cur_.exclaim > 0.03f || cur_.zzz > 0.03f;
    if (hasWarm) {
        memset(mask_, 0, sizeof(mask_));
        // 腮红：左右各两条斜杠 //
        if (cur_.blush > 0.02f) {
            uint8_t bv = (uint8_t)clampi((int)(cur_.blush * 255.0f), 0, 255);
            const float bx[4] = {14.6f, 20.6f, 99.4f, 105.4f};
            float by = 68.5f + oy * 0.7f;
            float dx = 3.0f, dy = -3.8f;
            float r = 1.42f + 0.22f * cur_.blush;
            for (int i = 0; i < 4; ++i) {
                float x = bx[i] + ox * 0.6f;
                stampLine(mask_, x - dx, by - dy, x + dx, by + dy, r, bv);
            }
        }
        // 爱心
        if (cur_.hearts > 0.03f) {
            const float baseX[3] = {24.0f, 96.0f, 60.0f};
            for (int i = 0; i < 3; ++i) {
                float ph = fmodf(t * 0.42f + i * 0.34f, 1.0f);
                if (ph > 0.90f) continue;
                float x = baseX[i] + sinf(ph * 6.2831853f * 1.4f + i * 1.3f) * 4.0f;
                float y = 76.0f - ph * 62.0f + oy * 0.4f;
                float s = (4.5f + ph * 1.8f) * clampf(0.7f + 0.3f * cur_.hearts, 0, 1.2f);
                float fade = ph < 0.15f ? ph / 0.15f : (ph > 0.75f ? (0.90f - ph) / 0.15f : 1.0f);
                uint8_t v = (uint8_t)clampi((int)(255.0f * fade * clampf(cur_.hearts, 0, 1)), 0, 255);
                if (v > 4) drawHeart(mask_, x, y, s, v);
            }
        }
        // 星光闪烁
        if (cur_.sparkles > 0.03f) {
            static const float sp[8][2] = {
                {12, 30}, {108, 28}, {9, 56}, {111, 58},
                {22, 84}, {98, 84}, {48, 16}, {76, 14}
            };
            for (int i = 0; i < 8; ++i) {
                float tw = 0.5f + 0.5f * sinf(t * 3.4f + i * 1.73f);
                float k = tw * cur_.sparkles;
                if (k < 0.15f) continue;
                float r = 1.6f + 4.4f * k;
                uint8_t v = (uint8_t)clampi((int)(255.0f * clampf(0.55f + 0.45f * k, 0, 1)), 0, 255);
                drawStar4(mask_, sp[i][0] + ox * 0.4f, sp[i][1] + oy * 0.4f + sinf(t * 1.6f + i) * 1.2f, r, v);
            }
        }
        // 问号
        if (cur_.question > 0.03f) {
            float qx = 96.0f, qy = 24.0f + sinf(t * 2.5f) * 1.8f;
            uint8_t v = (uint8_t)clampi((int)(255.0f * clampf(cur_.question, 0, 1)), 0, 255);
            float pts[14] = {
                qx - 4.6f, qy - 1.0f,
                qx - 4.2f, qy - 5.0f,
                qx - 0.5f, qy - 7.4f,
                qx + 4.2f, qy - 5.0f,
                qx + 4.2f, qy - 1.2f,
                qx + 0.4f, qy + 1.8f,
                qx + 0.4f, qy + 4.0f
            };
            stampPolyline(mask_, pts, 7, 1.5f, v);
            stampCircle(mask_, qx + 0.4f, qy + 7.0f, 1.7f, v);
        }
        // 思考省略点
        if (cur_.dots > 0.03f) {
            const float px[3] = {50.0f, 63.0f, 76.0f};
            const float py[3] = {22.0f, 17.0f, 22.0f};
            for (int i = 0; i < 3; ++i) {
                float s = 0.5f + 0.5f * sinf(t * 4.2f - i * 0.9f);
                float r = 2.2f + 1.4f * s;
                uint8_t v = (uint8_t)clampi((int)(255.0f * (0.72f + 0.28f * s) * clampf(cur_.dots, 0, 1)), 0, 255);
                stampCircle(mask_, px[i], py[i] + sinf(t * 1.8f - i * 0.7f) * 0.8f, r, v);
            }
        }
        // 怒气符号
        if (cur_.anger > 0.03f) {
            float scale = 1.0f + 0.09f * sinf(t * 11.0f);
            float ax = 98.0f, ay = 24.0f;
            float k = 1.0f * scale;
            uint8_t v = (uint8_t)clampi((int)(255.0f * clampf(cur_.anger, 0, 1)), 0, 255);
            for (int q = 0; q < 4; ++q) {
                float sx = (q == 0 || q == 3) ? -1.0f : 1.0f;
                float sy = (q < 2) ? -1.0f : 1.0f;
                float pts[6] = {
                    ax + sx * 2.4f * k, ay + sy * 7.2f * k,
                    ax + sx * 6.4f * k, ay + sy * 6.4f * k,
                    ax + sx * 7.2f * k, ay + sy * 2.4f * k
                };
                stampPolyline(mask_, pts, 3, 1.6f, v);
            }
        }
        // 惊讶感叹号
        if (cur_.exclaim > 0.03f) {
            float ex = 101.0f + ox * 0.3f, ey = 22.0f - oy * 0.5f + sinf(t * 14.0f) * 0.5f;
            uint8_t v = (uint8_t)clampi((int)(255.0f * clampf(cur_.exclaim, 0, 1)), 0, 255);
            stampLine(mask_, ex, ey - 10.0f, ex, ey + 1.0f, 1.8f, v);
            stampCircle(mask_, ex, ey + 6.4f, 1.8f, v);
        }
        // Zzz
        if (cur_.zzz > 0.03f) {
            for (int i = 0; i < 3; ++i) {
                float ph = fmodf(t * 0.30f + i / 3.0f, 1.0f);
                if (ph < 0.08f || ph > 0.94f) continue;
                float x = 89.0f + ph * 12.0f + sinf(ph * 6.2831853f) * 2.2f;
                float y = 46.0f - ph * 32.0f;
                float s = 4.6f + ph * 5.0f;
                float fade = ph < 0.18f ? ph / 0.18f : (ph > 0.78f ? (0.94f - ph) / 0.16f : 1.0f);
                uint8_t v = (uint8_t)clampi((int)(255.0f * fade * clampf(cur_.zzz, 0, 1)), 0, 255);
                if (v < 4) continue;
                float h = s * 0.5f;
                stampLine(mask_, x - h, y - h, x + h, y - h, 1.35f, v);
                stampLine(mask_, x + h, y - h, x - h, y + h, 1.35f, v);
                stampLine(mask_, x - h, y + h, x + h, y + h, 1.35f, v);
            }
        }
        blurMask(mask_, tmp_, 1);
        for (int i = 0; i < LW * LH; ++i) {
            uint8_t v = mask_[i];
            if (v) small_[i] = add565(small_[i], warmLut_[v]);
        }
    }

    // ── Layer 3: 冷色层（眼泪）─────────────────────────────────
    if (cur_.tears > 0.03f) {
        memset(mask_, 0, sizeof(mask_));
        int drops = cur_.tears > 0.75f ? 3 : 2;
        for (int side = 0; side < 2; ++side) {
            float bx = (side == 0 ? EYE_L - 5.0f : EYE_R + 5.0f) + ox;
            float by = 61.0f + oy;
            for (int i = 0; i < drops; ++i) {
                float ph = fmodf(t * 0.68f + i * (1.0f / drops) + side * 0.37f, 1.0f);
                if (ph > 0.86f) continue;
                float x = bx + sinf(ph * 6.28f + i * 1.7f) * 1.2f + (side == 0 ? -1.0f : 1.0f) * (i * 1.6f);
                float y = by + ph * 36.0f;
                float fade = ph < 0.12f ? ph / 0.12f : (ph > 0.68f ? (0.86f - ph) / 0.18f : 1.0f);
                float s = 2.3f + (i == 0 ? 0.6f : 0.0f);
                uint8_t v = (uint8_t)clampi((int)(255.0f * fade * clampf(cur_.tears, 0, 1)), 0, 255);
                if (v > 4) drawTeardrop(mask_, x, y, s, v);
            }
        }
        blurMask(mask_, tmp_, 2);
        for (int i = 0; i < LW * LH; ++i) {
            uint8_t v = mask_[i];
            if (v) small_[i] = add565(small_[i], coolLut_[v]);
        }
    }

    (void)rel;

    // ── 2x 放大到 240x240 RGB565 ──────────────────────────────
    for (int y = 0; y < LH; ++y) {
        uint32_t* row0 = (uint32_t*)(fb + (y * 2) * W);
        uint32_t* row1 = (uint32_t*)(fb + (y * 2 + 1) * W);
        const uint16_t* src = small_ + y * LW;
        for (int x = 0; x < LW; ++x) {
            uint16_t c = src[x];
            uint32_t pair = (uint32_t)c | ((uint32_t)c << 16);
            row0[x] = pair;
            row1[x] = pair;
        }
    }
}
