#include "FaceAnimator.h"
#include <math.h>
#include <string.h>

namespace {

constexpr int W = FaceAnimator::W;
constexpr int AH = FaceAnimator::ACTIVE_H;

constexpr float EYE_LX = 78.0f;
constexpr float EYE_RX = 162.0f;
constexpr float EYE_Y = 101.0f;
constexpr float EYE_BASE_RX = 25.0f;
constexpr float EYE_BASE_RY = 31.0f;
constexpr float BROW_BASE_Y = 49.0f;
constexpr float BROW_HALF_W = 30.0f;
constexpr float MOUTH_BASE_Y = 180.0f;
constexpr float BLUSH_Y = 141.0f;

inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline int clampi(int v, int a, int b) { return v < a ? a : (v > b ? b : v); }

inline uint16_t rgb565(int r, int g, int b) {
    r = clampi(r, 0, 255); g = clampi(g, 0, 255); b = clampi(b, 0, 255);
    return uint16_t(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

inline uint16_t mix565(uint16_t a, uint16_t b, int t) {
    t = clampi(t, 0, 256);
    int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31;
    int br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
    int r = ar + (((br - ar) * t) >> 8);
    int g = ag + (((bg - ag) * t) >> 8);
    int bl = ab + (((bb - ab) * t) >> 8);
    return uint16_t((r << 11) | (g << 5) | bl);
}

inline bool inScene(int x, int y) { return x >= 0 && x < W && y >= 0 && y < AH; }

inline void putPixel(uint16_t* fb, int x, int y, uint16_t c) {
    if (inScene(x, y)) fb[y * W + x] = c;
}

inline void blendPixel(uint16_t* fb, int x, int y, uint16_t c, int alpha) {
    if (!inScene(x, y) || alpha <= 0) return;
    if (alpha >= 255) { fb[y * W + x] = c; return; }
    fb[y * W + x] = mix565(fb[y * W + x], c, alpha);
}

void fillRectFb(uint16_t* fb, int x, int y, int w, int h, uint16_t c) {
    int x0 = clampi(x, 0, W), x1 = clampi(x + w, 0, W);
    int y0 = clampi(y, 0, AH), y1 = clampi(y + h, 0, AH);
    for (int yy = y0; yy < y1; ++yy)
        for (int xx = x0; xx < x1; ++xx) fb[yy * W + xx] = c;
}

void blendRectFb(uint16_t* fb, int x, int y, int w, int h, uint16_t c, int alpha) {
    int x0 = clampi(x, 0, W), x1 = clampi(x + w, 0, W);
    int y0 = clampi(y, 0, AH), y1 = clampi(y + h, 0, AH);
    for (int yy = y0; yy < y1; ++yy)
        for (int xx = x0; xx < x1; ++xx) fb[yy * W + xx] = mix565(fb[yy * W + xx], c, alpha);
}

void fillEllipseFb(uint16_t* fb, float cx, float cy, float rx, float ry, uint16_t c) {
    if (rx <= 0 || ry <= 0) return;
    int y0 = (int)ceilf(cy - ry), y1 = (int)floorf(cy + ry);
    y0 = clampi(y0, 0, AH - 1); y1 = clampi(y1, 0, AH - 1);
    for (int y = y0; y <= y1; ++y) {
        float dy = (y + 0.5f - cy) / ry;
        if (dy <= -1.0f || dy >= 1.0f) continue;
        float hw = rx * sqrtf(1.0f - dy * dy);
        int xa = (int)ceilf(cx - hw), xb = (int)floorf(cx + hw);
        xa = clampi(xa, 0, W - 1); xb = clampi(xb, 0, W - 1);
        for (int x = xa; x <= xb; ++x) fb[y * W + x] = c;
    }
}

void blendEllipseFb(uint16_t* fb, float cx, float cy, float rx, float ry, uint16_t c, int alpha) {
    if (rx <= 0 || ry <= 0 || alpha <= 0) return;
    int y0 = (int)ceilf(cy - ry), y1 = (int)floorf(cy + ry);
    y0 = clampi(y0, 0, AH - 1); y1 = clampi(y1, 0, AH - 1);
    for (int y = y0; y <= y1; ++y) {
        float dy = (y + 0.5f - cy) / ry;
        if (dy <= -1.0f || dy >= 1.0f) continue;
        float hw = rx * sqrtf(1.0f - dy * dy);
        int xa = (int)ceilf(cx - hw), xb = (int)floorf(cx + hw);
        xa = clampi(xa, 0, W - 1); xb = clampi(xb, 0, W - 1);
        for (int x = xa; x <= xb; ++x)
            fb[y * W + x] = mix565(fb[y * W + x], c, alpha);
    }
}

void fillCircleFb(uint16_t* fb, float cx, float cy, float r, uint16_t c) {
    fillEllipseFb(fb, cx, cy, r, r, c);
}

void blendCircleFb(uint16_t* fb, float cx, float cy, float r, uint16_t c, int alpha) {
    blendEllipseFb(fb, cx, cy, r, r, c, alpha);
}

void fillPolygonFb(uint16_t* fb, const float* pts, int n, uint16_t c) {
    if (n < 3) return;
    float minY = pts[1], maxY = pts[1];
    for (int i = 1; i < n; ++i) {
        float y = pts[i * 2 + 1];
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
    }
    int y0 = clampi((int)floorf(minY), 0, AH - 1);
    int y1 = clampi((int)ceilf(maxY), 0, AH - 1);
    float xs[24];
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
                if (cnt < 24) xs[cnt++] = ax + t * (bx - ax);
            }
        }
        for (int i = 1; i < cnt; ++i) {
            float v = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > v) { xs[j + 1] = xs[j]; --j; }
            xs[j + 1] = v;
        }
        for (int i = 0; i + 1 < cnt; i += 2) {
            int xa = clampi((int)ceilf(xs[i]), 0, W - 1);
            int xb = clampi((int)floorf(xs[i + 1]), 0, W - 1);
            for (int x = xa; x <= xb; ++x) fb[y * W + x] = c;
        }
    }
}

void drawThickLine(uint16_t* fb, float x0, float y0, float x1, float y1, float r, uint16_t c) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = sqrtf(dx * dx + dy * dy);
    int steps = (int)ceilf(len * 1.2f);
    if (steps < 1) steps = 1;
    if (steps > 140) steps = 140;
    for (int i = 0; i <= steps; ++i) {
        float t = (float)i / steps;
        fillCircleFb(fb, x0 + dx * t, y0 + dy * t, r, c);
    }
}

void drawThickQuad(uint16_t* fb, float x0, float y0, float cx, float cy,
                   float x1, float y1, float r, uint16_t c) {
    const int steps = 16;
    for (int i = 0; i <= steps; ++i) {
        float t = (float)i / steps, u = 1.0f - t;
        float x = u * u * x0 + 2 * u * t * cx + t * t * x1;
        float y = u * u * y0 + 2 * u * t * cy + t * t * y1;
        fillCircleFb(fb, x, y, r, c);
    }
}

// ---------------------------------------------------------------------------
//  Background
// ---------------------------------------------------------------------------

void drawBackground(uint16_t* fb, float ar, float ag, float ab, float strength) {
    int tr = 5 + (int)(ar * 0.045f * strength);
    int tg = 7 + (int)(ag * 0.045f * strength);
    int tb = 13 + (int)(ab * 0.055f * strength);
    int mr = 11 + (int)(ar * 0.16f * strength);
    int mg = 14 + (int)(ag * 0.16f * strength);
    int mb = 25 + (int)(ab * 0.19f * strength);
    int br = 5 + (int)(ar * 0.04f * strength);
    int bg = 6 + (int)(ag * 0.04f * strength);
    int bb = 12 + (int)(ab * 0.05f * strength);
    const int midY = 120;
    for (int y = 0; y < AH; ++y) {
        int r, g, b;
        if (y < midY) {
            float t = (float)y / midY;
            r = tr + (int)((mr - tr) * t);
            g = tg + (int)((mg - tg) * t);
            b = tb + (int)((mb - tb) * t);
        } else {
            float t = (float)(y - midY) / (AH - midY);
            r = mr + (int)((br - mr) * t);
            g = mg + (int)((bg - mg) * t);
            b = mb + (int)((bb - mb) * t);
        }
        uint16_t c = rgb565(r, g, b);
        uint32_t pair = (uint32_t)c | ((uint32_t)c << 16);
        uint32_t* row = (uint32_t*)(fb + y * W);
        for (int x = 0; x < W / 2; ++x) row[x] = pair;
    }
}

// ---------------------------------------------------------------------------
//  Eyes
// ---------------------------------------------------------------------------

void drawOpenEye(uint16_t* fb, float cx, float cy, float open, float size,
                 float lidSlope, int side, float gazeX, float gazeY,
                 float irisScale, float pupilScale, uint16_t accent) {
    float rx = EYE_BASE_RX * size;
    if (open <= 0.08f) {
        // 闭眼：一条柔和的弧线
        uint16_t lid = mix565(0xFFFF, accent, 110);
        drawThickLine(fb, cx - rx * 0.78f, cy, cx + rx * 0.78f, cy, 3.4f * size, lid);
        return;
    }
    float ry = EYE_BASE_RY * size * open;
    if (ry < 1.5f) ry = 1.5f;

    uint16_t scleraTop = 0xFFFF;
    uint16_t scleraBot = mix565(0xFFFF, accent, 42);
    uint16_t iris = accent;
    uint16_t irisRing = mix565(accent, 0x0000, 185);
    uint16_t irisGlow = mix565(accent, 0xFFFF, 70);
    uint16_t pupil = mix565(accent, 0x0000, 235);
    uint16_t hi = 0xFFFF;

    float irisR = 14.5f * irisScale * (0.92f + 0.08f * size);
    float pupilR = 6.3f * pupilScale * (0.92f + 0.08f * size);
    float gx = clampf(gazeX, -1.0f, 1.0f);
    float gy = clampf(gazeY, -1.0f, 1.0f);
    float maxX = rx - irisR - 2.0f; if (maxX < 0) maxX = 0;
    float maxY = ry - irisR * 0.8f; if (maxY < 0) maxY = 0;
    float ix = cx + gx * maxX * 0.92f;
    float iy = cy + gy * maxY * 0.85f;

    int xa = (int)floorf(cx - rx), xb = (int)ceilf(cx + rx);
    xa = clampi(xa, 0, W - 1); xb = clampi(xb, 0, W - 1);
    for (int x = xa; x <= xb; ++x) {
        float dx = (x + 0.5f - cx) / rx;
        if (dx <= -1.0f || dx >= 1.0f) continue;
        float h = ry * sqrtf(1.0f - dx * dx);
        float top = cy - h;
        float bottom = cy + h;
        // 上眼睑倾斜：怒气时内侧压低、外侧抬高
        if (lidSlope != 0.0f)
            top += lidSlope * side * (x + 0.5f - cx) * 0.55f;
        int ya = (int)ceilf(top), yb = (int)floorf(bottom);
        ya = clampi(ya, 0, AH - 1);
        yb = clampi(yb, 0, AH - 1);
        if (ya > yb) continue;
        int split = (int)(cy - h * 0.15f);
        for (int y = ya; y <= yb; ++y)
            fb[y * W + x] = (y < split) ? scleraTop : scleraBot;

        // 在眼白范围内画一个圆（按列求上下跨度）
        auto spanCircle = [&](float ccx, float ccy, float r, uint16_t col) {
            if (r <= 0.2f) return;
            float ddx = (x + 0.5f) - ccx;
            if (ddx <= -r || ddx >= r) return;
            float hh = r * r - ddx * ddx;
            if (hh <= 0) return;
            hh = sqrtf(hh);
            int a = (int)ceilf(ccy - hh), b = (int)floorf(ccy + hh);
            if (a < ya) a = ya;
            if (b > yb) b = yb;
            for (int y = a; y <= b; ++y) fb[y * W + x] = col;
        };
        spanCircle(ix, iy, irisR + 1.8f, irisRing);
        spanCircle(ix, iy, irisR, iris);
        spanCircle(ix, iy, irisR * 0.64f, irisGlow);
        spanCircle(ix, iy, pupilR, pupil);
        spanCircle(ix - irisR * 0.32f, iy - irisR * 0.36f, irisR * 0.27f + 0.8f, hi);
        spanCircle(ix + irisR * 0.34f, iy + irisR * 0.38f, irisR * 0.13f + 0.5f, hi);
    }
}

void drawArchEye(uint16_t* fb, float cx, float cy, float size, float down,
                 uint16_t accent) {
    // down=false: 开心笑眼 ^；down=true: 睡觉/满足的弯月眼
    float R = 25.0f * size;
    uint16_t outer = accent;
    uint16_t inner = mix565(0xFFFF, accent, 50);
    for (int pass = 0; pass < 2; ++pass) {
        float thick = (pass == 0) ? 9.5f * size : 4.8f * size;
        uint16_t col = (pass == 0) ? outer : inner;
        int xa = clampi((int)floorf(cx - R * 0.92f), 0, W - 1);
        int xb = clampi((int)ceilf(cx + R * 0.92f), 0, W - 1);
        for (int x = xa; x <= xb; ++x) {
            float dx = (x + 0.5f - cx) / R;
            if (dx <= -0.95f || dx >= 0.95f) continue;
            float h = sqrtf(1.0f - dx * dx) * R;
            float yc;
            if (!down) yc = cy + 9.0f * size - h * 0.72f;  // 拱形向上
            else       yc = cy - 2.0f * size + h * 0.42f;  // 向下弯
            int ya = (int)ceilf(yc - thick * 0.5f);
            int yb = (int)floorf(yc + thick * 0.5f);
            ya = clampi(ya, 0, AH - 1); yb = clampi(yb, 0, AH - 1);
            for (int y = ya; y <= yb; ++y) fb[y * W + x] = col;
        }
    }
}

void drawStarEye(uint16_t* fb, float cx, float cy, float size, float rot, uint16_t accent) {
    static const float starPts[20] = {
        0.00f, -1.00f,  0.247f, -0.340f,  0.951f, -0.309f,  0.399f, 0.130f,  0.588f, 0.809f,
        0.00f,  0.420f, -0.588f, 0.809f, -0.399f, 0.130f, -0.951f, -0.309f, -0.247f, -0.340f
    };
    float pts[20];
    float c = cosf(rot), s = sinf(rot);
    for (int i = 0; i < 10; ++i) {
        float x = starPts[i * 2] * size, y = starPts[i * 2 + 1] * size;
        pts[i * 2] = cx + x * c - y * s;
        pts[i * 2 + 1] = cy + x * s + y * c;
    }
    uint16_t outer = accent;
    uint16_t inner = mix565(0xFFFF, accent, 55);
    fillPolygonFb(fb, pts, 10, outer);
    for (int i = 0; i < 10; ++i) {
        float x = starPts[i * 2] * size * 0.58f, y = starPts[i * 2 + 1] * size * 0.58f;
        pts[i * 2] = cx + x * c - y * s;
        pts[i * 2 + 1] = cy + x * s + y * c;
    }
    fillPolygonFb(fb, pts, 10, inner);
}

void drawCrossEye(uint16_t* fb, float cx, float cy, float size, uint16_t color) {
    float d = 19.0f * size;
    drawThickLine(fb, cx - d, cy - d, cx + d, cy + d, 4.2f * size, color);
    drawThickLine(fb, cx - d, cy + d, cx + d, cy - d, 4.2f * size, color);
}

// ---------------------------------------------------------------------------
//  Mouth / brows / blush
// ---------------------------------------------------------------------------

void drawBrows(uint16_t* fb, const FaceAnimator*, float ox, float oy,
               const float browY[2], const float browAngle[2],
               uint16_t accent, float blinkMul) {
    (void)blinkMul;
    uint16_t ink = mix565(0xFFFF, accent, 80);
    for (int side = 0; side < 2; ++side) {
        float cx = (side == 0 ? EYE_LX : EYE_RX) + ox;
        float bxOuter = cx + (side == 0 ? -BROW_HALF_W : BROW_HALF_W);
        float bxInner = cx + (side == 0 ? BROW_HALF_W : -BROW_HALF_W);
        float baseY = BROW_BASE_Y + oy + browY[side];
        float yInner = baseY + browAngle[side] * 9.5f;
        float yOuter = baseY - browAngle[side] * 5.0f;
        float mx = (bxOuter + bxInner) * 0.5f;
        float my = (yInner + yOuter) * 0.5f - 3.0f;
        drawThickQuad(fb, bxOuter, yOuter, mx, my, bxInner, yInner, 3.1f, ink);
    }
}

void drawMouth(uint16_t* fb, float ox, float oy, float smile, float open,
               float width, float wavy, float teeth, uint16_t accent, float t) {
    uint16_t ink = mix565(0xFFFF, accent, 70);
    uint16_t lip = mix565(ink, accent, 110);
    uint16_t cavity = rgb565(38, 12, 24);
    uint16_t tongue = rgb565(255, 110, 140);
    uint16_t tongueHi = rgb565(255, 170, 190);
    float mx = 120.0f + ox;
    float my = MOUTH_BASE_Y + oy + smile * 2.0f;

    if (open > 0.07f) {
        float rx = 23.5f * width * (0.78f + 0.22f * open);
        float ry = 15.5f * open;
        if (ry < 1.2f) ry = 1.2f;
        if (rx < 2.0f) rx = 2.0f;
        fillEllipseFb(fb, mx, my, rx + 2.5f, ry + 2.5f, lip);
        fillEllipseFb(fb, mx, my, rx, ry, cavity);
        if (teeth > 0.05f) {
            int th = (int)(ry * 0.52f * clampf(teeth, 0.0f, 1.2f));
            int top = (int)ceilf(my - ry + 1.0f);
            for (int yy = top; yy < top + th; ++yy) {
                float dy = (yy - my) / ry;
                if (dy <= -1.0f || dy >= 1.0f) continue;
                float hw = rx * sqrtf(1.0f - dy * dy) * 0.80f;
                fillRectFb(fb, (int)mx - (int)hw, yy, (int)hw * 2, 1, 0xFFFF);
            }
        }
        if (smile > 0.15f && open > 0.25f) {
            fillEllipseFb(fb, mx, my + ry * 0.42f, rx * 0.60f, ry * 0.46f, tongue);
            fillEllipseFb(fb, mx - rx * 0.16f, my + ry * 0.24f, rx * 0.18f, ry * 0.13f, tongueHi);
        }
    } else {
        float halfW = 26.0f * width;
        if (wavy > 0.05f) {
            const int steps = 22;
            for (int i = 0; i <= steps; ++i) {
                float u = (float)i / steps;
                float x = mx - halfW + 2.0f * halfW * u;
                float y = my + sinf(u * 6.2831853f * 1.5f + t * 3.0f) * 4.2f * wavy;
                fillCircleFb(fb, x, y, 3.0f, ink);
            }
        } else {
            float ctrlY = my + smile * 17.0f;
            drawThickQuad(fb, mx - halfW, my, mx, ctrlY, mx + halfW, my, 3.0f, ink);
        }
    }
}

void drawBlush(uint16_t* fb, float ox, float oy, float amount) {
    if (amount <= 0.02f) return;
    uint16_t pink = rgb565(255, 105, 150);
    int a = clampi((int)(amount * 105.0f), 0, 150);
    blendEllipseFb(fb, 54.0f + ox, BLUSH_Y + oy, 17.0f, 8.0f, pink, a);
    blendEllipseFb(fb, 186.0f + ox, BLUSH_Y + oy, 17.0f, 8.0f, pink, a);
    if (amount > 0.55f) {
        uint16_t line = rgb565(255, 175, 195);
        for (int i = -1; i <= 1; ++i) {
            drawThickLine(fb, 50.0f + ox + i * 6.0f, BLUSH_Y + oy - 3.0f,
                         47.0f + ox + i * 6.0f, BLUSH_Y + oy + 3.0f, 1.1f, line);
            drawThickLine(fb, 182.0f + ox + i * 6.0f, BLUSH_Y + oy - 3.0f,
                          179.0f + ox + i * 6.0f, BLUSH_Y + oy + 3.0f, 1.1f, line);
        }
    }
}

// ---------------------------------------------------------------------------
//  Effects
// ---------------------------------------------------------------------------

void drawSparkle(uint16_t* fb, float cx, float cy, float r, uint16_t outer, uint16_t inner) {
    static const float sp[16] = {
        0.0f, -1.0f, 0.22f, -0.22f, 1.0f, 0.0f, 0.22f, 0.22f,
        0.0f, 1.0f, -0.22f, 0.22f, -1.0f, 0.0f, -0.22f, -0.22f
    };
    float pts[16];
    for (int i = 0; i < 8; ++i) {
        pts[i * 2] = cx + sp[i * 2] * r;
        pts[i * 2 + 1] = cy + sp[i * 2 + 1] * r;
    }
    fillPolygonFb(fb, pts, 8, outer);
    for (int i = 0; i < 8; ++i) {
        pts[i * 2] = cx + sp[i * 2] * r * 0.52f;
        pts[i * 2 + 1] = cy + sp[i * 2 + 1] * r * 0.52f;
    }
    fillPolygonFb(fb, pts, 8, inner);
}

void drawSparkles(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.04f) return;
    static const float pos[8][2] = {
        {26, 30}, {214, 40}, {34, 172}, {208, 158}, {18, 102}, {222, 104}, {56, 18}, {188, 190}
    };
    uint16_t outer = mix565(accent, 0xFFFF, 170);
    uint16_t inner = 0xFFFF;
    for (int i = 0; i < 8; ++i) {
        float tw = 0.5f + 0.5f * sinf(t * 3.4f + i * 1.7f);
        float k = tw * clampf(intensity, 0.0f, 1.2f);
        if (k < 0.16f) continue;
        float r = 3.0f + 6.5f * k;
        drawSparkle(fb, pos[i][0], pos[i][1] + sinf(t * 1.3f + i) * 2.0f, r, outer, inner);
        if (k > 0.55f) blendCircleFb(fb, pos[i][0], pos[i][1], r * 1.5f, accent, 30);
    }
}

void drawHeart(uint16_t* fb, float cx, float cy, float s, uint16_t c, uint16_t hi) {
    float tri[6] = {cx - 0.86f * s, cy + 0.08f * s,
                    cx + 0.86f * s, cy + 0.08f * s,
                    cx,              cy + 0.98f * s};
    fillPolygonFb(fb, tri, 3, c);
    fillCircleFb(fb, cx - 0.42f * s, cy - 0.16f * s, 0.50f * s, c);
    fillCircleFb(fb, cx + 0.42f * s, cy - 0.16f * s, 0.50f * s, c);
    fillCircleFb(fb, cx - 0.50f * s, cy - 0.30f * s, 0.16f * s, hi);
}

void drawHearts(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.04f) return;
    uint16_t c = mix565(accent, rgb565(255, 70, 120), 150);
    uint16_t hi = mix565(0xFFFF, accent, 100);
    const float baseX[3] = {44.0f, 204.0f, 190.0f};
    for (int i = 0; i < 3; ++i) {
        float ph = fmodf(t * 0.55f + i * 0.34f, 1.0f);
        if (ph > 0.90f) continue;
        float x = baseX[i] + sinf(ph * 6.2831853f * 1.5f + i) * 6.0f;
        float y = 196.0f - ph * 165.0f;
        float s = (7.0f + ph * 5.0f) * clampf(0.55f + 0.45f * intensity, 0.0f, 1.3f);
        drawHeart(fb, x, y, s, c, hi);
    }
}

void drawTears(uint16_t* fb, float intensity, float ox, float oy, float t) {
    if (intensity <= 0.05f) return;
    uint16_t c = rgb565(110, 205, 255);
    uint16_t hi = rgb565(225, 248, 255);
    for (int i = 0; i < 2; ++i) {
        float ph = fmodf(t * 0.72f + i * 0.50f, 1.0f);
        if (ph > 0.86f) continue;
        float x = EYE_LX - 7.0f + i * 9.0f + ox + sinf(t * 2.0f + i) * 1.5f;
        float y = EYE_Y + 29.0f + oy + ph * 52.0f;
        float s = 4.2f + 0.7f * intensity;
        float tri[6] = {x, y - s * 2.1f, x - s * 0.85f, y - s * 0.3f, x + s * 0.85f, y - s * 0.3f};
        fillPolygonFb(fb, tri, 3, c);
        fillCircleFb(fb, x, y, s, c);
        fillCircleFb(fb, x - s * 0.3f, y - s * 0.25f, s * 0.30f, hi);
    }
}

void drawZ(uint16_t* fb, float x, float y, float s, uint16_t c) {
    float h = s * 0.52f;
    drawThickLine(fb, x - s * 0.5f, y - h, x + s * 0.5f, y - h, s * 0.15f + 0.8f, c);
    drawThickLine(fb, x + s * 0.5f, y - h, x - s * 0.5f, y + h, s * 0.15f + 0.8f, c);
    drawThickLine(fb, x - s * 0.5f, y + h, x + s * 0.5f, y + h, s * 0.15f + 0.8f, c);
}

void drawZzz(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.05f) return;
    for (int i = 0; i < 3; ++i) {
        float ph = fmodf(t * 0.30f + i / 3.0f, 1.0f);
        if (ph < 0.08f || ph > 0.94f) continue;
        float x = 194.0f + ph * 18.0f + sinf(ph * 6.2831853f) * 3.0f;
        float y = 84.0f - ph * 56.0f;
        float s = 10.0f + ph * 12.0f;
        uint16_t c = mix565(0xFFFF, accent, 90);
        drawZ(fb, x, y, s, c);
    }
}

void drawQuestion(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.05f) return;
    float x = 198.0f, y = 42.0f + sinf(t * 2.4f) * 3.0f;
    uint16_t c = mix565(0xFFFF, accent, 120);
    float r = 3.4f;
    drawThickLine(fb, x - 8, y - 8, x - 6, y - 16, r, c);
    drawThickLine(fb, x - 6, y - 16, x + 2, y - 19, r, c);
    drawThickLine(fb, x + 2, y - 19, x + 9, y - 14, r, c);
    drawThickLine(fb, x + 9, y - 14, x + 7, y - 4, r, c);
    drawThickLine(fb, x + 7, y - 4, x, y + 2, r, c);
    drawThickLine(fb, x, y + 2, x, y + 7, r, c);
    fillCircleFb(fb, x, y + 15, r + 0.4f, c);
}

void drawAngerMark(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.05f) return;
    float scale = 1.0f + 0.07f * sinf(t * 11.0f);
    float k = (0.85f + 0.25f * clampf(intensity, 0.0f, 1.6f)) * scale;
    float cx = 201.0f, cy = 38.0f;
    uint16_t c = mix565(rgb565(255, 50, 40), accent, 70);
    uint16_t hi = mix565(0xFFFF, accent, 130);
    for (int q = 0; q < 4; ++q) {
        float sx = (q == 0 || q == 3) ? -1.0f : 1.0f;
        float sy = (q < 2) ? -1.0f : 1.0f;
        float x0 = cx + sx * 4.0f * k, y0 = cy + sy * 13.0f * k;
        float xm = cx + sx * 11.0f * k, ym = cy + sy * 11.0f * k;
        float x2 = cx + sx * 13.0f * k, y2 = cy + sy * 4.0f * k;
        drawThickQuad(fb, x0, y0, xm, ym, x2, y2, 3.1f, c);
    }
    if (intensity > 1.25f) {
        for (int q = 0; q < 4; ++q) {
            float sx = (q == 0 || q == 3) ? -1.0f : 1.0f;
            float sy = (q < 2) ? -1.0f : 1.0f;
            drawThickLine(fb, cx + sx * 14 * k, cy + sy * 20 * k,
                          cx + sx * 19 * k, cy + sy * 25 * k, 2.0f, hi);
        }
    }
}

void drawDots(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.05f) return;
    const float px[3] = {150.0f, 172.0f, 194.0f};
    const float py[3] = {30.0f, 19.0f, 30.0f};
    for (int i = 0; i < 3; ++i) {
        float pulse = 0.5f + 0.5f * sinf(t * 4.2f - i * 0.85f);
        float r = (4.0f + 3.2f * pulse) * (0.75f + 0.25f * intensity);
        blendCircleFb(fb, px[i], py[i], r * 1.8f, accent, 28);
        fillCircleFb(fb, px[i], py[i], r, mix565(0xFFFF, accent, 90));
    }
}

void drawBattery(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.05f) return;
    int x = 178, y = 16, w = 42, h = 20;
    uint16_t c = rgb565(90, 255, 160);
    uint16_t dim = mix565(c, 0x0000, 120);
    // 外框
    fillRectFb(fb, x, y, w, 2, dim);
    fillRectFb(fb, x, y + h - 2, w, 2, dim);
    fillRectFb(fb, x, y, 2, h, dim);
    fillRectFb(fb, x + w - 2, y, 2, h, dim);
    fillRectFb(fb, x + w, y + 5, 4, h - 10, dim);
    float lvl = fmodf(t * 0.28f, 1.0f);
    if (lvl < 0.06f) lvl = 0.06f;
    int innerW = w - 8;
    int fillW = (int)(innerW * lvl);
    if (fillW > 0) {
        fillRectFb(fb, x + 4, y + 4, fillW, h - 8, c);
        // 高亮条
        for (int i = 0; i < 4; ++i) {
            int bx = x + 4 + (i * innerW) / 4;
            if (bx + 2 < x + 4 + fillW) fillRectFb(fb, bx, y + 4, 2, h - 8, 0xFFFF);
        }
    }
    // 充电闪电
    float lx = x + w * 0.42f; float ly = y + h * 0.5f + sinf(t * 5.0f) * 1.0f;
    uint16_t bolt = 0xFFFF;
    float b[12] = {lx + 2, ly - 9, lx - 5, ly + 1, lx, ly + 1, lx - 2, ly + 9,
                   lx + 5, ly - 1, lx, ly - 1};
    fillPolygonFb(fb, b, 6, bolt);
}

void drawGlitch(uint16_t* fb, float intensity, float t, uint16_t accent) {
    if (intensity <= 0.05f) return;
    uint32_t seed = (uint32_t)(t * 22.0f) * 2654435761u + 0x9E3779B9u;
    for (int i = 0; i < 6; ++i) {
        seed = seed * 1664525u + 1013904223u;
        int y = 18 + (int)((seed >> 16) % 168);
        int h = 1 + (int)((seed >> 8) % 5);
        int x = (int)((seed >> 24) % 70);
        int w = 80 + (int)((seed >> 12) % 150);
        uint16_t c = (i & 1) ? accent : (i % 3 == 0 ? 0xFFFF : rgb565(255, 45, 95));
        blendRectFb(fb, x, y, w, h, c, 70 + (int)((seed >> 4) % 110));
    }
    // 扫描线感
    for (int y = 0; y < AH; y += 8) {
        if (((seed >> y) & 7) == 0) blendRectFb(fb, 0, y, W, 1, 0x0000, 70);
    }
}

} // namespace

// ---------------------------------------------------------------------------
//  Expression table
// ---------------------------------------------------------------------------

namespace {

struct ExprInfo {
    int id;
    const char* name;
    unsigned holdMs;
};

const ExprInfo kExprs[] = {
    {10,  "CALM",       2600},
    {20,  "GAME",       2400},
    {30,  "CUTE",       2600},
    {60,  "BORED",      2600},
    {70,  "ERROR",      2200},
    {80,  "SLEEP",      3200},
    {90,  "HAPPY",      2600},
    {100, "ECSTATIC",   2800},
    {110, "SAD",        2800},
    {120, "SYMPATHY",   2400},
    {130, "CONFUSED",   2600},
    {140, "SHOCKED",    1900},
    {150, "COQUETTISH", 2600},
    {160, "SERIOUS",    2400},
    {170, "THINKING",   2800},
    {180, "ANGRY",      2400},
    {190, "FURIOUS",    2400},
    {200, "WORSHIP",    2600},
    {220, "CHARGING",   3200},
};
constexpr int kExprCount = sizeof(kExprs) / sizeof(kExprs[0]);

void resetParams(FaceAnimator::Params& p) {
    memset(&p, 0, sizeof(p));
    p.eyeOpen[0] = p.eyeOpen[1] = 1.0f;
    p.eyeSize[0] = p.eyeSize[1] = 1.0f;
    p.irisScale = 1.0f;
    p.pupilScale = 1.0f;
    p.mouthSmile = 0.15f;
    p.mouthWidth = 1.0f;
    p.bounceSpeed = 6.0f;
    p.gazeDrift = 0.30f;
    p.accentR = 100.0f; p.accentG = 195.0f; p.accentB = 255.0f;
    p.bgStrength = 1.0f;
    p.allowBlink = 1;
}

void setAccent(FaceAnimator::Params& p, float r, float g, float b) {
    p.accentR = r; p.accentG = g; p.accentB = b;
}

} // namespace

// FaceAnimator::Params is private; expose construction through helper inside class methods.
void FaceAnimator::loadExpression(int idx, Params& p) const {
    resetParams(p);
    switch (idx) {
    case 0: // 10 CALM 平静
        p.mouthSmile = 0.16f;
        p.gazeDrift = 0.55f;
        setAccent(p, 95, 195, 255);
        break;
    case 1: // 20 GAME 平静-游戏
        p.eyeOpen[0] = p.eyeOpen[1] = 0.86f;
        p.lidSlope = 0.18f;
        p.gazeX[0] = p.gazeX[1] = 0.45f;
        p.gazeY[0] = p.gazeY[1] = 0.35f;
        p.browY[0] = -4.0f; p.browY[1] = 1.0f;
        p.browAngle[0] = 0.25f; p.browAngle[1] = 0.10f;
        p.mouthSmile = 0.65f; p.mouthWidth = 0.86f;
        p.sparkle = 0.25f;
        p.gazeDrift = 0.10f;
        setAccent(p, 110, 235, 210);
        break;
    case 2: // 30 CUTE 卖萌
        p.eyeSize[0] = p.eyeSize[1] = 1.10f;
        p.irisScale = 1.12f; p.pupilScale = 1.12f;
        p.gazeY[0] = p.gazeY[1] = 0.12f;
        p.browY[0] = p.browY[1] = -2.0f;
        p.mouthSmile = 0.75f; p.mouthWidth = 0.60f; p.mouthOpen = 0.22f;
        p.blush = 1.0f; p.hearts = 0.45f; p.sparkle = 0.35f;
        p.bounceAmp = 2.0f; p.bounceSpeed = 4.0f;
        setAccent(p, 255, 125, 175);
        break;
    case 3: // 60 BORED 无聊
        p.eyeOpen[0] = p.eyeOpen[1] = 0.56f;
        p.lidSlope = 0.22f;
        p.gazeX[0] = p.gazeX[1] = 0.72f;
        p.gazeY[0] = p.gazeY[1] = 0.08f;
        p.browY[0] = p.browY[1] = 4.0f;
        p.mouthSmile = -0.05f; p.mouthWidth = 0.80f;
        p.gazeDrift = 0.12f;
        p.dots = 0.22f;
        setAccent(p, 135, 155, 180);
        break;
    case 4: // 70 ERROR 异常
        p.eyeX = 1.0f;
        p.eyeOpen[0] = p.eyeOpen[1] = 0.0f;
        p.browAngle[0] = 0.5f; p.browAngle[1] = -0.5f;
        p.mouthWavy = 0.9f; p.mouthWidth = 0.90f;
        p.glitch = 1.0f;
        p.shakeAmp = 1.6f;
        p.allowBlink = 0;
        p.gazeDrift = 0.0f;
        setAccent(p, 255, 65, 100);
        break;
    case 5: // 80 SLEEP 睡着
        p.eyeSleep = 1.0f;
        p.eyeOpen[0] = p.eyeOpen[1] = 0.0f;
        p.browY[0] = p.browY[1] = 2.0f;
        p.browAngle[0] = p.browAngle[1] = -0.15f;
        p.mouthSmile = 0.18f; p.mouthWidth = 0.55f;
        p.zzz = 1.0f;
        p.blush = 0.18f;
        p.bounceAmp = 1.5f; p.bounceSpeed = 1.7f;
        p.gazeDrift = 0.0f;
        p.allowBlink = 0;
        setAccent(p, 130, 135, 255);
        break;
    case 6: // 90 HAPPY 快乐
        p.eyeArc[0] = p.eyeArc[1] = 1.0f;
        p.eyeOpen[0] = p.eyeOpen[1] = 0.0f;
        p.browY[0] = p.browY[1] = -4.0f;
        p.browAngle[0] = p.browAngle[1] = -0.2f;
        p.mouthSmile = 1.0f; p.mouthOpen = 0.62f; p.mouthWidth = 1.12f;
        p.sparkle = 0.75f;
        p.blush = 0.35f;
        p.bounceAmp = 5.0f; p.bounceSpeed = 7.0f;
        p.gazeDrift = 0.0f;
        p.allowBlink = 0;
        setAccent(p, 255, 200, 80);
        break;
    case 7: // 100 ECSTATIC 狂喜
        p.eyeStar = 1.0f;
        p.eyeOpen[0] = p.eyeOpen[1] = 0.0f;
        p.browY[0] = p.browY[1] = -6.0f;
        p.browAngle[0] = p.browAngle[1] = -0.15f;
        p.mouthSmile = 1.0f; p.mouthOpen = 0.98f; p.mouthWidth = 1.22f; p.mouthTeeth = 0.45f;
        p.sparkle = 1.0f; p.hearts = 0.25f;
        p.bounceAmp = 8.0f; p.bounceSpeed = 10.5f;
        p.gazeDrift = 0.0f;
        p.allowBlink = 0;
        setAccent(p, 255, 220, 60);
        break;
    case 8: // 110 SAD 悲伤
        p.eyeOpen[0] = p.eyeOpen[1] = 0.70f;
        p.lidSlope = -0.30f;
        p.gazeX[0] = p.gazeX[1] = -0.15f;
        p.gazeY[0] = p.gazeY[1] = 0.62f;
        p.pupilScale = 0.88f;
        p.browY[0] = p.browY[1] = -2.0f;
        p.browAngle[0] = p.browAngle[1] = -0.80f;
        p.mouthSmile = -0.92f; p.mouthWidth = 0.86f;
        p.tear = 1.0f;
        p.blush = 0.20f;
        p.gazeDrift = 0.10f;
        setAccent(p, 90, 140, 255);
        break;
    case 9: // 120 SYMPATHY 同情
        p.eyeOpen[0] = p.eyeOpen[1] = 0.86f;
        p.browY[0] = p.browY[1] = -3.0f;
        p.browAngle[0] = p.browAngle[1] = -0.38f;
        p.mouthSmile = 0.34f; p.mouthWidth = 0.80f;
        p.blush = 0.25f;
        p.sparkle = 0.30f;
        p.gazeDrift = 0.20f;
        setAccent(p, 95, 225, 200);
        break;
    case 10: // 130 CONFUSED 疑惑
        p.eyeOpen[0] = 1.02f; p.eyeOpen[1] = 0.86f;
        p.eyeSize[0] = 1.10f; p.eyeSize[1] = 0.90f;
        p.gazeX[0] = 0.55f; p.gazeY[0] = -0.10f;
        p.gazeX[1] = -0.55f; p.gazeY[1] = 0.10f;
        p.browY[0] = -7.0f; p.browY[1] = 2.0f;
        p.browAngle[0] = 0.20f; p.browAngle[1] = -0.10f;
        p.mouthSmile = -0.08f; p.mouthWidth = 0.72f; p.mouthWavy = 1.0f;
        p.question = 1.0f;
        p.gazeDrift = 0.0f;
        setAccent(p, 185, 130, 255);
        break;
    case 11: // 140 SHOCKED 震惊
        p.eyeOpen[0] = p.eyeOpen[1] = 1.28f;
        p.eyeSize[0] = p.eyeSize[1] = 1.05f;
        p.irisScale = 0.82f; p.pupilScale = 0.55f;
        p.browY[0] = p.browY[1] = -9.0f;
        p.browAngle[0] = p.browAngle[1] = -0.12f;
        p.mouthOpen = 1.0f; p.mouthWidth = 0.56f; p.mouthSmile = 0.0f;
        p.shakeAmp = 1.4f;
        p.gazeDrift = 0.0f;
        setAccent(p, 195, 230, 255);
        break;
    case 12: // 150 COQUETTISH 撒娇
        p.eyeOpen[0] = 1.04f; p.eyeOpen[1] = 0.0f;
        p.eyeSize[0] = 1.06f; p.eyeSize[1] = 1.0f;
        p.eyeArc[1] = 1.0f;
        p.gazeX[0] = 0.25f; p.gazeY[0] = 0.10f;
        p.browY[0] = -3.0f; p.browY[1] = -1.0f;
        p.browAngle[0] = -0.18f; p.browAngle[1] = 0.15f;
        p.mouthSmile = 0.55f; p.mouthOpen = 0.24f; p.mouthWidth = 0.58f;
        p.blush = 1.0f; p.hearts = 0.8f; p.sparkle = 0.35f;
        p.bounceAmp = 2.0f; p.bounceSpeed = 4.5f;
        p.gazeDrift = 0.10f;
        p.allowBlink = 0;
        setAccent(p, 255, 120, 185);
        break;
    case 13: // 160 SERIOUS 严肃
        p.eyeOpen[0] = p.eyeOpen[1] = 0.72f;
        p.lidSlope = 0.48f;
        p.browY[0] = p.browY[1] = 2.0f;
        p.browAngle[0] = p.browAngle[1] = 0.38f;
        p.mouthSmile = -0.28f; p.mouthWidth = 0.80f;
        p.gazeDrift = 0.04f;
        setAccent(p, 140, 185, 225);
        break;
    case 14: // 170 THINKING 思考
        p.eyeOpen[0] = p.eyeOpen[1] = 0.96f;
        p.gazeX[0] = p.gazeX[1] = -0.72f;
        p.gazeY[0] = p.gazeY[1] = -0.80f;
        p.browY[0] = -6.0f; p.browY[1] = 1.0f;
        p.browAngle[0] = 0.12f; p.browAngle[1] = 0.12f;
        p.mouthSmile = -0.12f; p.mouthWidth = 0.58f;
        p.dots = 1.0f;
        p.gazeDrift = 0.0f;
        setAccent(p, 130, 175, 255);
        break;
    case 15: // 180 ANGRY 愤怒
        p.eyeOpen[0] = p.eyeOpen[1] = 0.82f;
        p.lidSlope = 0.78f;
        p.browY[0] = p.browY[1] = 1.0f;
        p.browAngle[0] = p.browAngle[1] = 0.92f;
        p.pupilScale = 0.90f;
        p.mouthSmile = -0.45f; p.mouthOpen = 0.34f; p.mouthWidth = 0.96f; p.mouthTeeth = 0.85f;
        p.angerMark = 1.0f;
        p.shakeAmp = 1.0f;
        p.gazeDrift = 0.0f;
        setAccent(p, 255, 90, 60);
        break;
    case 16: // 190 FURIOUS 加倍愤怒
        p.eyeOpen[0] = p.eyeOpen[1] = 0.88f;
        p.lidSlope = 1.00f;
        p.browY[0] = p.browY[1] = 3.0f;
        p.browAngle[0] = p.browAngle[1] = 1.00f;
        p.pupilScale = 0.80f;
        p.mouthSmile = -0.30f; p.mouthOpen = 0.68f; p.mouthWidth = 1.10f; p.mouthTeeth = 1.0f;
        p.angerMark = 1.5f;
        p.shakeAmp = 2.2f;
        p.gazeDrift = 0.0f;
        setAccent(p, 255, 45, 35);
        break;
    case 17: // 200 WORSHIP 崇拜
        p.eyeStar = 1.0f;
        p.eyeOpen[0] = p.eyeOpen[1] = 0.0f;
        p.eyeSize[0] = p.eyeSize[1] = 1.02f;
        p.browY[0] = p.browY[1] = -6.0f;
        p.browAngle[0] = p.browAngle[1] = -0.25f;
        p.mouthSmile = 0.75f; p.mouthOpen = 0.26f; p.mouthWidth = 0.66f;
        p.sparkle = 1.0f; p.hearts = 0.20f; p.blush = 0.55f;
        p.bounceAmp = 2.0f; p.bounceSpeed = 4.5f;
        p.gazeDrift = 0.0f;
        p.allowBlink = 0;
        setAccent(p, 255, 210, 90);
        break;
    default: // 220 CHARGING 充电
        p.eyeSleep = 1.0f;
        p.eyeOpen[0] = p.eyeOpen[1] = 0.0f;
        p.browY[0] = p.browY[1] = -1.0f;
        p.browAngle[0] = p.browAngle[1] = -0.20f;
        p.mouthSmile = 0.55f; p.mouthWidth = 0.58f;
        p.blush = 0.32f;
        p.battery = 1.0f;
        p.bounceAmp = 1.4f; p.bounceSpeed = 2.0f;
        p.gazeDrift = 0.0f;
        p.allowBlink = 0;
        setAccent(p, 80, 255, 150);
        break;
    }
}

// ---------------------------------------------------------------------------
//  FaceAnimator
// ---------------------------------------------------------------------------

FaceAnimator::FaceAnimator() {
    setExpression(0, true, 0);
    nextBlinkMs_ = 1400;
}

int FaceAnimator::count() const { return kExprCount; }
int FaceAnimator::expressionId(int idx) const { return kExprs[idx].id; }
const char* FaceAnimator::expressionName(int idx) const { return kExprs[idx].name; }
unsigned FaceAnimator::expressionHoldMs(int idx) const { return kExprs[idx].holdMs; }
int FaceAnimator::currentId() const { return kExprs[idx_].id; }
const char* FaceAnimator::currentName() const { return kExprs[idx_].name; }

void FaceAnimator::setAutoCycle(bool on) { autoCycle_ = on; }

void FaceAnimator::setTarget(int idx, bool immediate, uint32_t nowMs) {
    idx_ = ((idx % kExprCount) + kExprCount) % kExprCount;
    loadExpression(idx_, target_);
    exprStartMs_ = nowMs;
    if (immediate) {
        cur_ = target_;
    }
}

void FaceAnimator::setExpression(int idx, bool immediate, uint32_t nowMs) {
    setTarget(idx, immediate, nowMs);
}

void FaceAnimator::nextExpression(uint32_t nowMs) {
    setTarget(idx_ + 1, false, nowMs);
}

void FaceAnimator::smoothParams(Params& cur, const Params& tgt, float k) {
#define SM(field) cur.field += (tgt.field - cur.field) * k
    SM(eyeOpen[0]); SM(eyeOpen[1]);
    SM(eyeSize[0]); SM(eyeSize[1]);
    SM(eyeArc[0]); SM(eyeArc[1]);
    SM(eyeSleep); SM(eyeStar); SM(eyeX); SM(lidSlope);
    SM(irisScale); SM(pupilScale);
    SM(gazeX[0]); SM(gazeX[1]); SM(gazeY[0]); SM(gazeY[1]);
    SM(browY[0]); SM(browY[1]); SM(browAngle[0]); SM(browAngle[1]);
    SM(mouthSmile); SM(mouthOpen); SM(mouthWidth); SM(mouthWavy); SM(mouthTeeth);
    SM(blush); SM(tear); SM(sparkle); SM(hearts); SM(zzz);
    SM(question); SM(angerMark); SM(dots); SM(battery); SM(glitch);
    SM(bounceAmp); SM(bounceSpeed); SM(shakeAmp); SM(gazeDrift);
    SM(accentR); SM(accentG); SM(accentB); SM(bgStrength);
#undef SM
    // eyeArc/eyeStar/eyeX/eyeSleep 是开关量，靠较快的线性收敛避免拖尾
    cur.eyeArc[0] = (fabsf(cur.eyeArc[0] - tgt.eyeArc[0]) < 0.02f) ? tgt.eyeArc[0] : cur.eyeArc[0];
    cur.eyeArc[1] = (fabsf(cur.eyeArc[1] - tgt.eyeArc[1]) < 0.02f) ? tgt.eyeArc[1] : cur.eyeArc[1];
    cur.eyeStar = (fabsf(cur.eyeStar - tgt.eyeStar) < 0.02f) ? tgt.eyeStar : cur.eyeStar;
    cur.eyeX = (fabsf(cur.eyeX - tgt.eyeX) < 0.02f) ? tgt.eyeX : cur.eyeX;
    cur.eyeSleep = (fabsf(cur.eyeSleep - tgt.eyeSleep) < 0.02f) ? tgt.eyeSleep : cur.eyeSleep;
    cur.allowBlink = tgt.allowBlink;
}

void FaceAnimator::updateBlink(uint32_t nowMs) {
    if (blinking_) {
        if (nowMs - blinkStartMs_ >= 190) {
            blinking_ = false;
            rng_ = rng_ * 1664525u + 1013904223u;
            nextBlinkMs_ = nowMs + 2200 + (rng_ % 2600);
        }
    } else if (cur_.allowBlink && target_.eyeOpen[0] > 0.55f && target_.eyeOpen[1] > 0.55f &&
               nowMs >= nextBlinkMs_ && nowMs > 600) {
        blinking_ = true;
        blinkStartMs_ = nowMs;
    }
}

void FaceAnimator::update(uint32_t nowMs) {
    if (lastUpdateMs_ == 0) lastUpdateMs_ = nowMs;
    uint32_t dtMs = nowMs - lastUpdateMs_;
    if (dtMs > 120) dtMs = 120;
    lastUpdateMs_ = nowMs;
    float dt = dtMs / 1000.0f;
    float k = 1.0f - expf(-dt * 8.0f);
    smoothParams(cur_, target_, k);
    updateBlink(nowMs);
    if (autoCycle_ && nowMs - exprStartMs_ >= kExprs[idx_].holdMs) {
        nextExpression(nowMs);
    }
}

void FaceAnimator::render(uint16_t* fb, uint32_t nowMs) {
    float t = nowMs / 1000.0f;
    float rel = (nowMs - exprStartMs_) / 1000.0f;
    int ar = clampi((int)cur_.accentR, 0, 255);
    int ag = clampi((int)cur_.accentG, 0, 255);
    int ab = clampi((int)cur_.accentB, 0, 255);
    uint16_t accent = rgb565(ar, ag, ab);

    // 闪烁：在自动眨眼时压扁眼睛
    float blinkMul = 1.0f;
    if (blinking_) {
        uint32_t bms = nowMs - blinkStartMs_;
        if (bms < 90) blinkMul = 1.0f - bms / 90.0f;
        else blinkMul = (bms - 90) / 100.0f;
        blinkMul = clampf(blinkMul, 0.0f, 1.0f);
        if (blinkMul < 0.08f) blinkMul = 0.08f;
    }

    float ox = sinf(t * 54.0f) * cur_.shakeAmp + sinf(t * 82.0f) * 1.2f * cur_.glitch;
    float oy = -sinf(t * cur_.bounceSpeed) * cur_.bounceAmp;
    if (cur_.bounceAmp < 0.05f) oy = 0.0f;

    drawBackground(fb, cur_.accentR, cur_.accentG, cur_.accentB, cur_.bgStrength);

    // 眼睛周围柔光
    int glowA = 20 + (int)(8.0f * (0.5f + 0.5f * sinf(t * 2.1f)));
    blendEllipseFb(fb, EYE_LX + ox, EYE_Y + oy, 48.0f, 46.0f, accent, glowA);
    blendEllipseFb(fb, EYE_RX + ox, EYE_Y + oy, 48.0f, 46.0f, accent, glowA);

    for (int side = 0; side < 2; ++side) {
        float cx = (side == 0 ? EYE_LX : EYE_RX) + ox;
        float cy = EYE_Y + oy;
        float size = cur_.eyeSize[side];
        if (cur_.eyeX > 0.5f) {
            drawCrossEye(fb, cx, cy, size, mix565(0xFFFF, accent, 150));
        } else if (cur_.eyeStar > 0.5f) {
            float rot = sinf(t * 2.2f + side * 0.5f) * 0.10f;
            drawStarEye(fb, cx, cy, 27.0f * size, rot, accent);
        } else if (cur_.eyeArc[side] > 0.5f) {
            drawArchEye(fb, cx, cy, size, false, accent);
        } else if (cur_.eyeSleep > 0.5f) {
            drawArchEye(fb, cx, cy, size, true, accent);
        } else {
            float open = cur_.eyeOpen[side];
            if (cur_.allowBlink && cur_.eyeOpen[side] > 0.5f) open *= blinkMul;
            float gx = cur_.gazeX[side] + cur_.gazeDrift * sinf(t * 0.72f + side * 0.31f);
            float gy = cur_.gazeY[side] + cur_.gazeDrift * 0.55f * sinf(t * 0.49f + 1.3f + side * 0.2f);
            drawOpenEye(fb, cx, cy, open, size, cur_.lidSlope, side,
                        gx, gy, cur_.irisScale, cur_.pupilScale, accent);
        }
    }

    float browY[2] = {cur_.browY[0], cur_.browY[1]};
    float browA[2] = {cur_.browAngle[0], cur_.browAngle[1]};
    drawBrows(fb, this, ox, oy, browY, browA, accent, blinkMul);

    drawBlush(fb, ox, oy, cur_.blush);
    drawMouth(fb, ox, oy, cur_.mouthSmile, cur_.mouthOpen, cur_.mouthWidth,
              cur_.mouthWavy, cur_.mouthTeeth, accent, t);

    drawTears(fb, cur_.tear, ox, oy, t);
    drawZzz(fb, cur_.zzz, t, accent);
    drawHearts(fb, cur_.hearts, t, accent);
    drawSparkles(fb, cur_.sparkle, t, accent);
    drawQuestion(fb, cur_.question, t, accent);
    drawAngerMark(fb, cur_.angerMark, t, accent);
    drawDots(fb, cur_.dots, t, accent);
    drawBattery(fb, cur_.battery, t, accent);
    drawGlitch(fb, cur_.glitch, t, accent);
    (void)rel;
}
