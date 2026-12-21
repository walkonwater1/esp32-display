#pragma once
#include "BotConfig.h"
#include "BotGeometry.h"

namespace bot {
struct Spring {
    float x = 0, v = 0, target = 0;
    void set(float value) {
        x = target = value;
        v = 0;
    }
    void step(float frequency, float damping, float dt) {
        v += (-2 * damping * frequency * v - frequency * frequency * (x - target)) * dt;
        x += v * dt;
        if (!std::isfinite(x) || !std::isfinite(v)) {
            x = target;
            v = 0;
        }
    }
};
enum ItemKind { Hidden, Circle, SmoothRing, SmoothLine, Polygon, StaticPath };
struct DrawItem {
    ItemKind kind = Hidden;
    Matrix transform;
    Vec2 points[96]{};
    int count = 0;
    const PathCommand* commands = nullptr;
    int commandCount = 0;
    float radius = 0, stroke = 1.75f, opacity = 1;
    bool fill = false, nonScaling = true, roundCaps = false;
    float arc = 1; // Fraction of a circle, beginning at twelve o'clock.
};
struct Scene {
    DrawItem extras[15]; // Original SVG order: 2 heads, 5 rings, 5 parts, 3 glyphs.
    DrawItem head, eyes[2];
    Matrix headTransform;
    float headOpacity = 1, viewSize = 259, presentationScale = 1;
};
struct TrailPoint {
    float x, y, angle, z;
};
struct Particle {
    Vec2 position{}, velocity{};
    double life = 0, maximum = 0, retreat = 0;
    float radius = 0, rotation = 0, rotationSpeed = 0;
    float opacity = 0, drawRadius = 0;
    uint8_t color = 0;
    bool round = false, star = false, orbit = false;
    float hue = 0, hueSpan = 0, hueVelocity = 0;
    float angle = 0, angularVelocity = 0, tilt = 0, roll = 0, orbitRadius = 0, radialVelocity = 0, follow = 0,
          carry = 0, arc = 0;
    TrailPoint history[BOT_TRAIL_HISTORY];
    int historyCount = 0;
};
struct FaceTune {
    float size = 1, gap = 1, height = 1, eyeWidth = 1, eyeHeight = 1;
};

class Motion {
  public:
    Motion();
    void reset(uint32_t seed = 1);
    bool setState(int value, double atMs = -1);
    bool setState(const char* value) { return setState(findState(value)); }
    bool setShape(int value);
    bool setShape(const char* value) { return setShape(findShape(value)); }
    void setDisplaySize(float pixels); // Logical CSS size; zoom does not restart the engine.
    void setSmoothPresentation(bool enabled) { smoothPresentation_ = enabled; }
    void setGaze(float normalizedX, float normalizedY, bool active);
    void blink();
    void spin(int turns = 1, int direction = 0);
    void bounce();
    void burst();
    void tick(); // Exactly one 60Hz reference frame, even if rendering is skipped.
    int state() const { return state_; }
    int shape() const { return shape_; }
    uint64_t frame() const { return frame_; }
    double timeMs() const { return frame_ * 1000.0 / 60.0; }
    uint32_t randomState() const { return rng_; }
    const Scene& scene() const { return scene_; }
    const Particle* particles() const { return particles_; }
    int particleCount() const { return particleCount_; }
    uint32_t overflowCount() const { return overflow_; }
    float particleScale() const { return smallBoost_; }
    // Exposed numeric samples make the host/reference comparison independent of rasterization.
    const Spring* springs() const { return springs_; }

  private:
    enum {
        Expression,
        Roll,
        ShiftX,
        ShiftY,
        Squash,
        Lid,
        EyeSize,
        GazeX,
        GazeY,
        MorphAmount,
        MorphMix,
        ShapeMix,
        MorphSpin,
        Hum,
        Spin,
        SpringCount
    };
    Spring springs_[SpringCount];
    Scene scene_;
    uint32_t rng_ = 1, overflow_ = 0;
    uint64_t frame_ = 0;
    int state_ = Idle, lastState_ = -1, shape_ = 0, oldShape_ = 0, expression_ = 0, poolIndex_ = 0,
        shapeAction_ = 0;
    double stateStart_ = 0, nextExpression_ = 0, nextBlink_ = 0, nextSpin_ = 0, nextImpulse_ = 0,
           nextNod_ = 0, nodEnd_ = 0, drowsyStart_ = 0, nextGaze_ = 0, nextWink_ = 0, winkStart_ = -1e9,
           nextPlay_ = 0, nextCelebrate_ = 0, angryEnd_ = 0;
    struct BlinkEvent {
        double at;
        float value;
    };
    BlinkEvent blinks_[64];
    int blinkCount_ = 0;
    int winkEye_ = 0;
    float expressionSpeed_ = 7;
    Vec2 eyeFrom_[2][48], eyeTo_[2][48], oldRing_[96];
    Face oldFace_;
    float oldTilt_ = 1, oldBelt_ = HC, belt_ = HC;
    FaceTune tune_;
    FaceTune targetTune_;
    bool smoothPresentation_ = false;
    float shapeScale_ = 1;
    bool matchStroke_ = false, lowEyes_ = false;
    Morph morph_ = None, previousMorph_ = None, stateMorph_ = None;
    bool morphRest_ = false, morphWasActive_ = false;
    double morphStart_ = 0, morphRestStart_ = 0, morphChange_ = 0;
    float morphTurns_ = 0, morphDirection_ = 1;
    bool spinActive_ = false, wakeBurst_ = false, wildShape_ = false;
    enum SpinKind { NoSpin, SpinDizzy, SpinWild, SpinBounce };
    SpinKind spinKind_ = NoSpin;
    double specialStart_ = 0, bounceStart_ = -1;
    int specialTurns_ = 0, specialDirection_ = 1;
    float spinAngle_ = 0, manualAngle_ = 0, extraRoll_ = 0, extraX_ = 0, extraY_ = 0, extraRotation_ = 0,
          extraEyeX_ = 0, extraEyeY_ = 0, bounceY_ = 0;
    bool manualSpin_ = false;
    Vec2 gaze_{}, gazeTarget_{};
    bool gazeActive_ = false;
    float displaySize_ = 80, knownDisplaySize_ = 380, smallBoost_ = 1;
    double sizeChecked_ = 0;
    float humAngle_ = 0;
    int receiveCycle_ = -1;
    float receiveAngle_ = -.7f;
    Vec2 writing_[64];
    int writingCount_ = 0;
    Particle particles_[BOT_MAX_PARTICLES];
    int particleCount_ = 0;
    float previousSpin_ = 0, spinVelocity_ = 0, laneHue_ = 0;
    bool trailStarted_ = false;
    struct Lane {
        float tilt, roll;
    };
    Lane lanes_[3];
    int laneCount_ = 0, trailCount_ = 4;
    struct Spawn {
        double at;
        int index;
    };
    Spawn spawns_[12];
    int spawnCount_ = 0;
    double random();
    double range(double a, double b) { return a + random() * (b - a); }
    int randomSign() { return random() < .5f ? -1 : 1; }
    float signedRange(float a, float b) {
        int sign = randomSign();
        return sign * range(a, b);
    }
    void presentation();
    void expression(int value, float speed = 7);
    void special(SpinKind kind);
    void updateTargets(double now);
    void updateScene(double now);
    void updateMorph(Morph kind, float amount, double now, float headRadius);
    void updateParticles(double now, double dt);
    void particleBurst(float count, float strength = 1, float curl = 0);
    void setLanes(int count);
    void spawnTrail(float angle, int direction, int index);
    Vec2 orbitPoint(const Particle& p, float angle) const;
    float morphWeight(Morph kind) const;
    struct PencilPose {
        float x, y, wig, rotation;
        bool lift;
    };
    PencilPose pencilPose(double now) const;
};
} // namespace bot
