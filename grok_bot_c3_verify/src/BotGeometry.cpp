#include "BotGeometry.h"
namespace bot {
Matrix Matrix::operator*(const Matrix& n) const {
    return {a * n.a + c * n.b, b * n.a + d * n.b,     a * n.c + c * n.d,
            b * n.c + d * n.d, a * n.x + c * n.y + x, b * n.x + d * n.y + y};
}
Matrix Matrix::rotate(float degrees) {
    float r = degrees * kPi / 180, c = std::cos(r), s = std::sin(r);
    return {c, s, -s, c, 0, 0};
}
Vec2 centroid(const Vec2* p, int n) {
    Vec2 c{};
    for (int i = 0; i < n; i++)
        c = c + p[i];
    return c * (1.0f / n);
}
EyeAxes eyeAxes(const Vec2* p) {
    EyeAxes r{};
    r.center = centroid(p, 48);
    float xx = 0, yy = 0, xy = 0;
    for (int i = 0; i < 48; i++) {
        Vec2 q = p[i] - r.center;
        xx += q.x * q.x;
        yy += q.y * q.y;
        xy += q.x * q.y;
    }
    xx /= 48;
    yy /= 48;
    xy /= 48;
    float eigen = (xx + yy + std::sqrt(std::max(0.0f, (xx - yy) * (xx - yy) + 4 * xy * xy))) / 2;
    r.ux = 1;
    r.uy = 0;
    if (std::abs(xy) > 1e-9f || std::abs(xx - yy) > 1e-9f) {
        r.ux = eigen - yy;
        r.uy = xy;
        float h = std::hypot(r.ux, r.uy);
        if (h == 0)
            h = 1;
        r.ux /= h;
        r.uy /= h;
    } else if (yy > xx) {
        r.ux = 0;
        r.uy = 1;
    }
    if (r.uy < 0 || (r.uy == 0 && r.ux < 0)) {
        r.ux = -r.ux;
        r.uy = -r.uy;
    }
    for (int i = 0; i < 48; i++) {
        Vec2 q = p[i] - r.center;
        r.halfLen = std::max(r.halfLen, std::abs(q.x * r.ux + q.y * r.uy));
        r.halfWidth = std::max(r.halfWidth, std::abs(-q.x * r.uy + q.y * r.ux));
    }
    return r;
}
void capsule(Vec2* dst, const EyeAxes& a) {
    float straight = std::max(0.0f, a.halfLen - a.halfWidth);
    for (int i = 0; i < 48; i++) {
        float angle = i * 2 * kPi / 48, c = std::cos(angle), s = std::sin(angle);
        float g = c * a.ux + s * a.uy, f = -c * a.uy + s * a.ux;
        float radial = a.halfWidth / std::max(std::abs(f), 1e-6f);
        if (radial * std::abs(g) > straight + 1e-6f || !std::isfinite(radial)) {
            float t = (g >= 0 ? 1 : -1) * straight * g;
            radial = t + std::sqrt(std::max(0.0f, t * t - straight * straight + a.halfWidth * a.halfWidth));
        }
        dst[i] = {a.center.x + radial * g * a.ux - radial * f * a.uy,
                  a.center.y + radial * g * a.uy + radial * f * a.ux};
    }
}
void lerpEye(Vec2* dst, const Vec2* a, const Vec2* b, float t) {
    t = clamp(t);
    if (t == 0) {
        std::memcpy(dst, a, 48 * sizeof(Vec2));
        return;
    }
    if (t == 1) {
        std::memcpy(dst, b, 48 * sizeof(Vec2));
        return;
    }
    EyeAxes aa = eyeAxes(a), bb = eyeAxes(b), r{};
    float start = std::atan2(aa.uy, aa.ux), delta = std::atan2(bb.uy, bb.ux) - start;
    while (delta > kPi / 2)
        delta -= kPi;
    while (delta < -kPi / 2)
        delta += kPi;
    float angle = start + delta * t;
    r.ux = std::cos(angle);
    r.uy = std::sin(angle);
    r.center = aa.center + (bb.center - aa.center) * t;
    r.halfWidth = std::max(.35f, mix(aa.halfWidth, bb.halfWidth, t));
    r.halfLen = mix(std::max(0.0f, aa.halfLen - aa.halfWidth), std::max(0.0f, bb.halfLen - bb.halfWidth), t) +
                r.halfWidth;
    capsule(dst, r);
}
void matchEyes(Vec2 eyes[2][48], float minimum) {
    EyeAxes a[2] = {eyeAxes(eyes[0]), eyeAxes(eyes[1])};
    float w = std::max(minimum, std::max(a[0].halfWidth, a[1].halfWidth));
    for (int i = 0; i < 2; i++)
        if (a[i].halfWidth < .92f * w) {
            a[i].halfLen = std::max(0.0f, a[i].halfLen - a[i].halfWidth) + w;
            a[i].halfWidth = w;
            capsule(eyes[i], a[i]);
        }
}
void workingEyes(Vec2 eyes[2][48], int expression) {
    if (expression == 7 || expression == 16) {
        EyeAxes a[2] = {eyeAxes(eyes[0]), eyeAxes(eyes[1])},
                b[2] = {eyeAxes(eyePoses[0][0]), eyeAxes(eyePoses[0][1])};
        float angles[2], base[2], delta[2];
        for (int i = 0; i < 2; i++) {
            angles[i] = std::atan2(a[i].uy, a[i].ux);
            base[i] = std::atan2(b[i].uy, b[i].ux);
            delta[i] = angles[i] - base[i];
            while (delta[i] > kPi / 2)
                delta[i] -= kPi;
            while (delta[i] < -kPi / 2)
                delta[i] += kPi;
        }
        float mean = (delta[0] + delta[1]) / 2;
        for (int i = 0; i < 2; i++) {
            float angle = base[i] + mean - angles[i];
            while (angle > kPi / 2)
                angle -= kPi;
            while (angle < -kPi / 2)
                angle += kPi;
            float c = std::cos(angle), s = std::sin(angle);
            for (auto& p : eyes[i]) {
                Vec2 v = p - a[i].center;
                p = a[i].center + Vec2{v.x * c - v.y * s, v.x * s + v.y * c};
            }
        }
    }
    for (int i = 0; i < 2; i++) {
        EyeAxes a = eyeAxes(eyes[i]), b = eyeAxes(eyePoses[0][i]);
        float k = std::min(1.0f, 1.05f / std::max(a.halfLen / std::max(b.halfLen, 1e-6f),
                                                  a.halfWidth / std::max(b.halfWidth, 1e-6f)));
        if (k < .999f)
            for (auto& p : eyes[i])
                p = a.center + (p - a.center) * k;
    }
    EyeAxes left = eyeAxes(eyes[0]), right = eyeAxes(eyes[1]);
    right.halfLen = left.halfLen;
    right.halfWidth = left.halfWidth;
    capsule(eyes[1], right);
}
static void solidRadii(float* dst, const Shape& shape, float angle) {
    float raw[96], c = std::cos(angle), s = std::sin(angle);
    for (int i = 0; i < 96; i++) {
        float x = (circleRing[i].x - HC) / HC, y = (circleRing[i].y - HC) / HC, radius = 0;
        for (int j = 0; j < shape.solidCount; j++) {
            const float* v = shape.solid[j];
            float px = v[0] * c + v[2] * s, py = v[1], dot = x * px + y * py,
                  disc = dot * dot - px * px - py * py + v[3] * v[3];
            if (disc > 0)
                radius = std::max(radius, dot + std::sqrt(disc));
        }
        raw[i] = radius;
    }
    for (int i = 0; i < 96; i++)
        dst[i] = (raw[(i + 94) % 96] + 4 * raw[(i + 95) % 96] + 6 * raw[i] + 4 * raw[(i + 1) % 96] +
                  raw[(i + 2) % 96]) /
                 16;
}
void turnRing(Vec2* dst, const Shape& shape, float angle) {
    if (shape.solidCount) {
        float base[96], r[96], temp[96];
        solidRadii(base, shape, 0);
        solidRadii(r, shape, angle);
        for (int i = 0; i < 96; i++)
            r[i] = clamp((r[i] + 12) / (base[i] + 12), .32f, 1.5f);
        for (int n = 0; n < 3; n++) {
            for (int i = 0; i < 96; i++)
                temp[i] = (r[(i + 94) % 96] + 4 * r[(i + 95) % 96] + 6 * r[i] + 4 * r[(i + 1) % 96] +
                           r[(i + 2) % 96]) /
                          16;
            std::memcpy(r, temp, sizeof(r));
        }
        for (int i = 0; i < 96; i++)
            dst[i] = Vec2{HC, HC} + (shape.ring[i] - Vec2{HC, HC}) * r[i];
    } else {
        float scale = shape.sides ? 1 + (std::cos(mod(angle, 2 * kPi / shape.sides) - kPi / shape.sides) /
                                             std::cos(kPi / shape.sides) -
                                         1) *
                                            .45f
                                  : 1;
        for (int i = 0; i < 96; i++)
            dst[i] = {HC + (shape.ring[i].x - HC) * scale, shape.ring[i].y};
    }
}
Vec2 spanAt(const Shape& s, float y) {
    float i = clamp((y - s.spanTop) / (s.spanBottom - s.spanTop) * 160 - .5f, 0, 159);
    int n = int(i);
    return s.spans[n] + (s.spans[std::min(n + 1, 159)] - s.spans[n]) * (i - n);
}
Vec2 ringSpan(const Vec2* ring, float y) {
    float left = -INFINITY, right = INFINITY;
    for (int i = 0; i < 96; i++) {
        Vec2 a = ring[i], b = ring[(i + 1) % 96];
        if ((a.y <= y) == (b.y <= y))
            continue;
        float x = a.x + (b.x - a.x) * (y - a.y) / (b.y - a.y);
        if (x <= HC)
            left = std::max(left, x);
        else
            right = std::min(right, x);
    }
    return {std::isfinite(left) ? left : HC, std::isfinite(right) ? right : HC};
}
Face lerpFace(Face a, Face b, float t) {
    return {mix(a.x, b.x, t),   mix(a.y, b.y, t),     mix(a.sx, b.sx, t),
            mix(a.sy, b.sy, t), mix(a.eye, b.eye, t), mix(a.leftDX, b.leftDX, t)};
}
int findState(const char* name) {
    for (int i = 0; i < 35; i++)
        if (!std::strcmp(stateSpecs[i].name, name))
            return i;
    return -1;
}
int findShape(const char* name) {
    for (int i = 0; i < 25; i++)
        if (!std::strcmp(shapes[i].name, name))
            return i;
    return -1;
}
} // namespace bot
