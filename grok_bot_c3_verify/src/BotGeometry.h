#pragma once
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace bot {
constexpr float kPi = 3.14159265358979323846f;
constexpr float HC = 114.2705f;
struct Vec2 {
    float x, y;
};
inline Vec2 operator+(Vec2 a, Vec2 b) {
    return {a.x + b.x, a.y + b.y};
}
inline Vec2 operator-(Vec2 a, Vec2 b) {
    return {a.x - b.x, a.y - b.y};
}
inline Vec2 operator*(Vec2 a, float s) {
    return {a.x * s, a.y * s};
}
inline float clamp(float x, float a = 0, float b = 1) {
    return std::min(b, std::max(a, x));
}
inline float mix(float a, float b, float t) {
    return a + (b - a) * t;
}
inline float length(Vec2 p) {
    return std::hypot(p.x, p.y);
}
inline float smooth(float t) {
    return t * t * (3 - 2 * t);
}
inline float ease(float t) {
    return t < .5f ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3) / 2;
}
inline float out(float t) {
    return 1 - std::pow(1 - t, 3);
}
inline float back(float t) {
    return 1 + 2.70158f * std::pow(t - 1, 3) + 1.70158f * std::pow(t - 1, 2);
}
inline float mod(float x, float y = 1) {
    return std::fmod(std::fmod(x, y) + y, y);
}
struct PathCommand {
    char op;
    float p[6];
};
struct Face {
    float x = 0, y = 0, sx = 1, sy = 1, eye = 1, leftDX = 0;
};
struct Shape {
    const char* name;
    const PathCommand* path;
    int pathCount;
    const Vec2* ring;
    const Vec2* spans;
    Face face;
    float top, bottom, spanTop, spanBottom, beltRadius, tiltScale;
    int sides;
    const float (*solid)[4];
    int solidCount;
};
struct StateSpec {
    const char* name;
    float pool[6];
    int poolCount;
    float blink[2], expression[2];
};
extern const Shape shapes[25];
extern const Vec2 eyePoses[25][2][48];
extern const Vec2 circleRing[96];
extern const StateSpec stateSpecs[35];
enum State {
    Sleeping,
    Waking,
    Idle,
    Listening,
    Thinking,
    Searching,
    Working,
    Excited,
    Surprised,
    Suspicious,
    Angry,
    Drowsy,
    Happy,
    Curious,
    Confused,
    Bored,
    Proud,
    Shy,
    Sad,
    Laughing,
    Scared,
    Playful,
    Celebrate,
    Orbit,
    Radar,
    Progress,
    Spawning,
    Humming,
    Dictating,
    Writing,
    Sending,
    Receiving,
    Uploading,
    Alerting,
    PoweringDown
};
enum Morph {
    None = -1,
    Dots,
    OrbitDots,
    RadarRings,
    ProgressRing,
    Gather,
    Wave,
    Send,
    Receive,
    Dock,
    Ball,
    Whirl,
    Pencil,
    Bang,
    Standby
};
struct Matrix {
    float a = 1, b = 0, c = 0, d = 1, x = 0, y = 0;
    Vec2 apply(Vec2 p) const { return {a * p.x + c * p.y + x, b * p.x + d * p.y + y}; }
    Matrix operator*(const Matrix& n) const;
    static Matrix translate(float x, float y) { return {1, 0, 0, 1, x, y}; }
    static Matrix scale(float x, float y) { return {x, 0, 0, y, 0, 0}; }
    static Matrix rotate(float degrees);
};
struct EyeAxes {
    Vec2 center;
    float ux, uy, halfLen, halfWidth;
};
Vec2 centroid(const Vec2* p, int n);
EyeAxes eyeAxes(const Vec2* p);
void capsule(Vec2* dst, const EyeAxes& a);
void lerpEye(Vec2* dst, const Vec2* a, const Vec2* b, float t);
void matchEyes(Vec2 eyes[2][48], float minimum = 0);
void workingEyes(Vec2 eyes[2][48], int expression);
void turnRing(Vec2* dst, const Shape& shape, float angle);
Vec2 spanAt(const Shape& shape, float y);
Vec2 ringSpan(const Vec2* ring, float y);
Face lerpFace(Face a, Face b, float t);
int findState(const char* name);
int findShape(const char* name);
} // namespace bot
