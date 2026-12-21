#include "BotMotion.h"
namespace bot {
static Morph stateMorph(int s) {
    switch (s) {
    case Thinking:
        return Dots;
    case Orbit:
        return OrbitDots;
    case Radar:
        return RadarRings;
    case Progress:
        return ProgressRing;
    case Spawning:
        return Gather;
    case Dictating:
        return Wave;
    case Sending:
        return Send;
    case Receiving:
        return Receive;
    case Uploading:
        return Dock;
    case Writing:
        return Pencil;
    case Alerting:
        return Bang;
    case PoweringDown:
        return Standby;
    default:
        return None;
    }
}
Motion::Motion() {
    reset();
}
void Motion::reset(uint32_t seed) {
    // Reset counters and active data explicitly; matrices and springs have nonzero defaults.
    rng_ = seed ? seed : 1;
    frame_ = 0;
    overflow_ = 0;
    state_ = Idle;
    lastState_ = -1;
    shape_ = oldShape_ = 0;
    smoothPresentation_ = false;
    expression_ = poolIndex_ = 0;
    for (auto& s : springs_)
        s.set(0);
    for (int i : {Expression, Squash, Lid, EyeSize, ShapeMix, MorphMix})
        springs_[i].set(1);
    std::memcpy(eyeFrom_, eyePoses[0], sizeof(eyeFrom_));
    std::memcpy(eyeTo_, eyePoses[0], sizeof(eyeTo_));
    std::memcpy(oldRing_, shapes[0].ring, sizeof(oldRing_));
    oldFace_ = shapes[0].face;
    oldTilt_ = shapes[0].tiltScale;
    oldBelt_ = belt_ = shapes[0].beltRadius;
    stateStart_ = nextExpression_ = nextBlink_ = nextSpin_ = nextImpulse_ = nextNod_ = nodEnd_ =
        drowsyStart_ = nextGaze_ = nextWink_ = nextCelebrate_ = angryEnd_ = 0;
    winkStart_ = -1e9;
    blinkCount_ = 0;
    winkEye_ = 0;
    expressionSpeed_ = 7;
    morph_ = previousMorph_ = stateMorph_ = None;
    morphRest_ = morphWasActive_ = false;
    morphStart_ = morphRestStart_ = 0;
    morphChange_ = -1e9;
    morphTurns_ = 0;
    morphDirection_ = 1;
    spinActive_ = wakeBurst_ = wildShape_ = false;
    spinKind_ = NoSpin;
    specialStart_ = 0;
    bounceStart_ = -1;
    specialTurns_ = 0;
    specialDirection_ = 1;
    spinAngle_ = manualAngle_ = extraRoll_ = extraX_ = extraY_ = extraRotation_ = extraEyeX_ = extraEyeY_ =
        bounceY_ = 0;
    manualSpin_ = false;
    gaze_ = gazeTarget_ = {};
    gazeActive_ = false;
    displaySize_ = 80;
    knownDisplaySize_ = 380;
    smallBoost_ = 1;
    sizeChecked_ = 0;
    humAngle_ = 0;
    receiveCycle_ = -1;
    receiveAngle_ = -.7f;
    writingCount_ = 0;
    particleCount_ = 0;
    previousSpin_ = spinVelocity_ = laneHue_ = 0;
    trailStarted_ = false;
    laneCount_ = 0;
    trailCount_ = 4;
    spawnCount_ = 0;
    nextPlay_ = range(2500, 5000);
    range(0, 2 * kPi); // Original particle constructor consumes one random value.
    shapeAction_ = int(range(0, 5));
    scene_ = Scene{};
    presentation();
}
double Motion::random() {
    uint32_t e = (rng_ += 0x6d2b79f5u);
    e = (e ^ (e >> 15)) * (1u | e);
    e ^= e + (e ^ (e >> 7)) * (61u | e);
    return double(e ^ (e >> 14)) / 4294967296.0;
}
bool Motion::setState(int value, double atMs) {
    if (value < 0 || value >= 35)
        return false;
    if (state_ != value) {
        state_ = value;
        stateStart_ = atMs >= 0 ? atMs : timeMs();
        presentation();
    }
    return true;
}
bool Motion::setShape(int value) {
    if (value < 0 || value >= 25)
        return false;
    shape_ = value;
    presentation();
    return true;
}
void Motion::setDisplaySize(float pixels) {
    if (std::isfinite(pixels) && pixels > 0)
        displaySize_ = pixels;
}
void Motion::setGaze(float x, float y, bool active) {
    if (std::isfinite(x) && std::isfinite(y)) {
        gazeTarget_ = {22 * clamp(x, -.6f, .6f), 14 * clamp(y, -.6f, .6f)};
        gazeActive_ = active;
    }
}
void Motion::presentation() {
    const FaceTune previous = tune_;
    tune_ = {.86f, 1.18f, 1, .96f, .92f};
    lowEyes_ = state_ == Drowsy || state_ == Bored || state_ == Sad;
    matchStroke_ = lowEyes_ || state_ == Suspicious || state_ == Confused;
    switch (state_) {
    case Idle:
    case Working:
        tune_ = {1, 1, 1, 1.2f, 1.16f};
        break;
    case Angry:
        tune_ = {.78f, 1.28f, 1, .88f, .84f};
        break;
    case Suspicious:
        tune_ = {.82f, 1.24f, 1, .9f, .92f};
        break;
    case Confused:
        tune_ = {.84f, 1.2f, 1, .9f, .92f};
        break;
    case Scared:
        tune_ = {.8f, 1.18f, 1, .9f, .88f};
        break;
    case Surprised:
        tune_ = {.76f, 1.18f, 1, .86f, .86f};
        break;
    case Excited:
        tune_ = {.78f, 1.18f, 1, .88f, .88f};
        break;
    case Celebrate:
        tune_ = {.74f, 1.18f, 1, .84f, .84f};
        break;
    case Happy:
        tune_ = {.76f, 1.18f, 1, .86f, .84f};
        break;
    case Curious:
        tune_.size = .84f;
        break;
    case Playful:
        tune_.size = .84f;
        tune_.gap = 1.2f;
        break;
    default:
        if (lowEyes_)
            tune_.size = .92f;
        break;
    }
    targetTune_ = tune_;
    if (smoothPresentation_) tune_ = previous;
    shapeScale_ = 1;
    const char* name = shapes[shape_].name;
    if (!std::strcmp(name, "blob"))
        shapeScale_ = .92f;
    else if (!std::strcmp(name, "pebble") || !std::strcmp(name, "egg") || !std::strcmp(name, "clover"))
        shapeScale_ = .96f;
    else if (!std::strcmp(name, "squircle") || !std::strcmp(name, "square"))
        shapeScale_ = .84f;
    else if (!std::strcmp(name, "wedge") || !std::strcmp(name, "hex"))
        shapeScale_ = .94f;
    else if (!std::strcmp(name, "sparkle"))
        shapeScale_ = 1.12f;
    else if (!std::strcmp(name, "heart"))
        shapeScale_ = 1.1f;
    else if (!std::strcmp(name, "star6"))
        shapeScale_ = 1.08f;
}
void Motion::expression(int value, float speed) {
    if (value == expression_ && springs_[Expression].target == 1)
        return;
    float t = clamp(springs_[Expression].x);
    for (int i = 0; i < 2; i++)
        lerpEye(eyeFrom_[i], eyeFrom_[i], eyeTo_[i], t);
    std::memcpy(eyeTo_, eyePoses[value], sizeof(eyeTo_));
    if (state_ == Working)
        workingEyes(eyeTo_, value);
    if (matchStroke_)
        matchEyes(eyeTo_, lowEyes_ ? 8.6f : 0);
    expression_ = value;
    springs_[Expression].set(0);
    springs_[Expression].target = 1;
    expressionSpeed_ = speed;
}
void Motion::blink() {
    double now = timeMs();
    const float at[] = {0, 70, 150, 300};
    const float values[] = {.05f, .05f, 1.08f, 1};
    if (blinkCount_ + 6 > 64) {
        overflow_++;
        return;
    }
    for (int i = 0; i < 4; i++)
        blinks_[blinkCount_++] = {now + at[i], values[i]};
    if (random() < .14f) {
        blinks_[blinkCount_++] = {now + 370, .05f};
        blinks_[blinkCount_++] = {now + 480, 1};
    }
}
void Motion::spin(int turns, int direction) {
    if (!direction)
        direction = random() < .5f ? 1 : -1;
    if (!spinActive_) {
        spinActive_ = true;
        springs_[Spin].set(0);
        springs_[Spin].target = turns * 2 * kPi * direction;
    }
}
void Motion::bounce() {
    if (bounceStart_ < 0)
        bounceStart_ = timeMs();
}
void Motion::burst() {
    particleBurst(22, 1.1f, .3f);
}
void Motion::special(SpinKind kind) {
    if (spinKind_ != NoSpin)
        return;
    specialDirection_ = random() < .5f ? 1 : -1;
    specialTurns_ = kind == SpinDizzy ? int(std::floor(range(3, 4) + .5f)) : kind == SpinWild ? 9 : 1;
    spinKind_ = kind;
    specialStart_ = timeMs();
}
void Motion::updateTargets(double now) {
    const auto& spec = stateSpecs[state_];
    float t = float(now), i = float(now / 1000), l = float((now - stateStart_) / 1000);
    auto& roll = springs_[Roll];
    auto& px = springs_[ShiftX];
    auto& py = springs_[ShiftY];
    auto& scale = springs_[Squash];
    if (lastState_ != state_) {
        lastState_ = state_;
        poolIndex_ = 0;
        nextExpression_ = now + range(spec.expression[0], spec.expression[1]);
        nextBlink_ = now + range(1500, 7000);
        nextSpin_ = now + (state_ == Excited     ? range(400, 1100)
                           : state_ == Searching ? range(800, 1600)
                           : state_ == Working   ? range(1200, 2400)
                                                 : range(6000, 10000));
        nextImpulse_ = now + range(500, 1200);
        nextNod_ = now + range(1200, 2200);
        drowsyStart_ = 0;
        nextGaze_ = now + range(500, 1400);
        nextWink_ = now + range(3000, 8000);
        receiveCycle_ = -1;
        writingCount_ = 0;
        wakeBurst_ = false;
        if (state_ == Celebrate)
            nextCelebrate_ = now + 140;
        if (state_ != Waking && state_ != Sleeping) {
            if (state_ != Drowsy)
                blink();
            expression(int(spec.pool[0]), state_ == Excited ? 10 : 8);
        }
    }
    if (state_ == Celebrate && spinKind_ == NoSpin && now >= nextCelebrate_) {
        special(SpinWild);
        nextCelebrate_ = now + 6200;
    }
    if (now >= nextPlay_) {
        bool celebrate = state_ == Happy || state_ == Excited || state_ == Proud, play = state_ == Playful;
        if ((celebrate || play) && !spinActive_ && bounceStart_ < 0 && spinKind_ == NoSpin) {
            float r = random();
            if (celebrate) {
                if (r < .55f)
                    spin();
                else
                    special(SpinBounce);
            } else {
                if (r < .34f)
                    special(SpinBounce);
                else if (r < .62f)
                    bounce();
                else if (r < .86f)
                    special(SpinDizzy);
                else
                    spin();
            }
        }
        nextPlay_ = now + range(9000, 18000);
    }
    float lid = 1, eye = 1;
    switch (state_) {
    case Sleeping: {
        bool sleeping = expression_ == 13 || expression_ == 22 || expression_ == 4;
        if (!sleeping)
            expression(13, 5.8f);
        float e = std::min(l / 2, 1.0f), r = std::sin(clamp(l / .5f) * kPi);
        roll.target = 4 * e + 2 * std::sin(.25f * i);
        px.target = -2 * e;
        py.target = 8 * e + 3 * std::sin(.55f * i) - 5 * r;
        scale.target = 1 + .016f * std::sin(.55f * i) + .05f * r;
        break;
    }
    case Waking:
        if (l < .75f) {
            expression(3, 6.6f);
            eye = 1 + .08f * clamp(l / .6f);
            py.target = 4 - 10 * clamp(l / .75f);
            px.target = roll.target = 0;
            scale.target = 1.02f;
            if (l > .2f && !wakeBurst_) {
                particleBurst(range(9, 13), .8f);
                wakeBurst_ = true;
            }
        } else if (l < 1.45f) {
            expression(0);
            py.target = 0;
            scale.target = 1;
        } else {
            float v = std::min((l - 1.45f) / .65f, 1.0f);
            expression(0, 7.2f);
            roll.target = 6 * std::sin(v * kPi * 3) * (1 - v);
            py.target = 2 * std::sin(.9f * i);
        }
        break;
    case Idle:
        roll.target = 1.5f * std::sin(.5f * i) + .6f * std::sin(.17f * i);
        px.target = std::sin(.27f * i);
        py.target = 1.2f * std::sin(.85f * i);
        scale.target = 1 + .007f * std::sin(.85f * i);
        break;
    case Listening:
        roll.target = 8 + 1.5f * std::sin(.5f * i);
        px.target = 2;
        py.target = -2 + .8f * std::sin(.8f * i);
        scale.target = 1.015f;
        if (now >= nextNod_) {
            nodEnd_ = now + 380;
            nextNod_ = now + range(1800, 3200);
        }
        if (now < nodEnd_) {
            float v = 1 - float(nodEnd_ - now) / 380;
            py.target += 4.5f * std::sin(v * kPi);
            roll.target += 2 * std::sin(v * kPi);
        }
        break;
    case Thinking:
        roll.target = -9 + 5 * std::sin(.35f * i);
        px.target = 5 * std::sin(.3f * i);
        py.target = 2.5f * std::sin(.6f * i);
        scale.target = 1;
        break;
    case Searching: {
        float v = std::sin(1.3f * i);
        roll.target = 13 * v;
        px.target = 7 * v;
        py.target = 3 * std::sin(1.7f * i);
        scale.target = 1;
        if (now >= nextSpin_) {
            spin();
            nextSpin_ = now + range(4000, 7000);
        }
        break;
    }
    case Working: {
        float v = std::sin(i * kPi * 3.2f);
        roll.target = 4 + 2.5f * v;
        px.target = 3;
        py.target = 1.5f + 3 * std::max(0.0f, v);
        scale.target = 1 - .02f * std::max(0.0f, v);
        if (now >= nextSpin_) {
            spin(1, 1);
            nextSpin_ = now + range(6000, 9000);
        }
        break;
    }
    case Excited: {
        float v = mod(2.2f * i);
        py.target = -10 * std::sin(v * kPi) + 2;
        scale.target = v < .1f ? .92f : v < .3f ? 1.05f : 1;
        px.target = 4 * std::sin(1.1f * i);
        eye = 1.06f;
        if (now >= nextSpin_) {
            spin();
            nextSpin_ = now + range(2800, 5000);
        }
        roll.target = 7 * std::sin(i * kPi * 2.2f);
        break;
    }
    case Surprised: {
        float v = std::min(l / 1.2f, 1.0f);
        px.target = -4 * (1 - v);
        py.target = -8 * (1 - v);
        scale.target = l < .2f ? 1.08f : 1;
        eye = 1.15f - .08f * v;
        roll.target = 1.5f * std::sin(11 * i) * (1 - v);
        break;
    }
    case Suspicious:
        roll.target = -6 + 3 * std::sin(.3f * i);
        px.target = -4 * std::sin(.25f * i);
        py.target = 1 + 1.2f * std::sin(.45f * i);
        scale.target = 1;
        lid = .85f;
        if (now >= nextImpulse_) {
            roll.v += 30;
            nextImpulse_ = now + range(4000, 7000);
        }
        break;
    case Angry:
        if (now >= nextImpulse_) {
            angryEnd_ = now + 420;
            py.v += 70;
            nextImpulse_ = now + range(1800, 3200);
        }
        roll.target = now < angryEnd_ ? 4.5f * std::sin(.05f * t) : 0;
        px.target = 0;
        py.target = 3.5f;
        scale.target = .975f;
        break;
    case Drowsy:
        roll.target = 2.5f * std::sin(.32f * i);
        px.target = 1.5f * std::sin(.2f * i);
        py.target = 6 + 2.2f * std::sin(.36f * i);
        scale.target = 1 + .022f * std::sin(.36f * i);
        lid = .34f + .07f * std::sin(.8f * i);
        if (now >= nextNod_ && !drowsyStart_)
            drowsyStart_ = now;
        if (drowsyStart_) {
            float v = float((now - drowsyStart_) / 1000);
            if (v < 1.7f) {
                float u = v / 1.7f, r = u * u;
                py.target = 6 + 19 * r + 2.2f * std::sin(u * kPi * 2.5f) * (1 - u);
                roll.target = 10 * r;
                lid = .34f - r * .3f;
                scale.target = 1 - .045f * r;
            } else if (v < 2) {
                float u = std::sin((v - 1.7f) / .3f * kPi);
                py.target = 25 - 7 * u;
                roll.target = 10 - 4 * u;
                lid = .04f + .42f * u;
            } else if (v < 3.5f) {
                float u = (v - 2) / 1.5f, r = 1 - std::pow(1 - u, 2.2f);
                py.target = 25 - 19 * r;
                roll.target = 10 * (1 - r);
                lid = .46f - .12f * r;
                if (u > .32f && u < .46f)
                    lid = .05f;
            } else {
                drowsyStart_ = 0;
                nextNod_ = now + range(1500, 3500);
            }
        }
        break;
    case Happy: {
        float v = std::sin(2.4f * i);
        roll.target = 3 * std::sin(1.2f * i);
        px.target = 2.5f * std::sin(1.1f * i);
        py.target = -3 * std::abs(v);
        scale.target = 1 + .02f * v;
        eye = 1.05f;
        break;
    }
    case Curious:
        roll.target = 10 + 6 * std::sin(.7f * i);
        px.target = 5 * std::sin(.6f * i);
        py.target = -2 + 1.5f * std::sin(.9f * i);
        scale.target = 1.01f;
        eye = 1.08f;
        if (now >= nextNod_) {
            nodEnd_ = now + 440;
            nextNod_ = now + range(1600, 2800);
        }
        if (now < nodEnd_) {
            float v = 1 - float(nodEnd_ - now) / 440;
            px.target += 8 * std::sin(v * kPi);
            roll.target += 5 * std::sin(v * kPi);
        }
        break;
    case Confused: {
        float v = std::sin(.8f * i);
        roll.target = 12 * v;
        px.target = 3 * v;
        py.target = 2 * std::sin(.5f * i);
        scale.target = 1;
        lid = .9f;
        if (now >= nextImpulse_) {
            roll.v += 22;
            nextImpulse_ = now + range(2600, 4200);
        }
        break;
    }
    case Bored:
        roll.target = -3 + 4 * std::sin(.25f * i);
        px.target = 4 * std::sin(.2f * i);
        py.target = 5 + 1.5f * std::sin(.35f * i);
        scale.target = .99f;
        lid = .6f;
        eye = .98f;
        if (now >= nextImpulse_) {
            nodEnd_ = now + 600;
            nextImpulse_ = now + range(4000, 7000);
        }
        if (now < nodEnd_) {
            float v = 1 - float(nodEnd_ - now) / 600;
            scale.target = 1 + .05f * std::sin(v * kPi);
            py.target += 3 * std::sin(v * kPi);
        }
        break;
    case Proud:
        roll.target = 2.5f * std::sin(.4f * i);
        px.target = 2 * std::sin(.35f * i);
        py.target = -4 + std::sin(.6f * i);
        scale.target = 1.03f;
        eye = 1.02f;
        lid = .9f;
        break;
    case Shy:
        roll.target = -8 + 3 * std::sin(.5f * i);
        px.target = -3 + 2 * std::sin(.4f * i);
        py.target = 3;
        scale.target = .98f;
        eye = .95f;
        lid = .85f;
        break;
    case Sad:
        roll.target = 3 + 2 * std::sin(.3f * i);
        px.target = 1.5f * std::sin(.25f * i);
        py.target = 7 + std::sin(.4f * i);
        scale.target = .97f;
        lid = .7f;
        eye = .97f;
        break;
    case Laughing: {
        float v = std::sin(i * kPi * 6.4f);
        roll.target = 4 * v;
        px.target = 2 * std::sin(2 * i);
        py.target = -5 * std::abs(v);
        scale.target = 1 + .03f * v;
        lid = .7f;
        break;
    }
    case Scared:
        roll.target = 2 * std::sin(.04f * t);
        px.target = -2 + 1.5f * std::sin(.05f * t);
        py.target = 2 + std::sin(1.5f * i);
        scale.target = .97f;
        eye = 1.12f;
        lid = 1.05f;
        break;
    case Playful:
        roll.target = 8 * std::sin(1.4f * i);
        px.target = 4 * std::sin(1.1f * i);
        py.target = -3 * std::abs(std::sin(2.2f * i));
        scale.target = 1 + .015f * std::sin(2.2f * i);
        eye = 1.06f;
        if (now >= nextSpin_) {
            spin();
            nextSpin_ = now + range(3500, 6000);
        }
        break;
    case Celebrate:
        roll.target = px.target = 0;
        py.target = -2.5f * std::abs(std::sin(1.6f * i));
        scale.target = 1;
        eye = lid = 1.1f;
        break;
    case Humming:
        roll.target = 2 * std::sin(.4f * i);
        px.target = 1.5f * std::sin(.3f * i);
        py.target = 1.5f * std::sin(.7f * i);
        scale.target = 1;
        break;
    default:
        roll.target = px.target = py.target = 0;
        scale.target = 1;
        break;
    }
    if (now >= nextGaze_) {
        float x = 0, y = 0, lo = 2500, hi = 5000;
        switch (state_) {
        case Idle:
            lo = 2500;
            hi = 5500;
            break;
        case Listening:
            x = 15 * range(-.3f, .3f);
            y = 9 * range(-.25f, .25f);
            lo = 2200;
            hi = 4200;
            break;
        case Thinking:
            x = signedRange(.5f, 1) * 15;
            y = -9 * range(.4f, 1);
            lo = 1500;
            hi = 2800;
            break;
        case Searching:
            x = signedRange(.7f, 1) * 15;
            y = 9 * range(-1, 1);
            lo = 550;
            hi = 1150;
            break;
        case Working:
            x = 15 * range(-.4f, .4f);
            y = 9 * range(.4f, 1);
            lo = 1200;
            hi = 2400;
            break;
        case Excited:
            x = 15 * range(-1, 1);
            y = 9 * range(-1, .3f);
            lo = 700;
            hi = 1400;
            break;
        case Surprised:
            lo = 1600;
            hi = 2600;
            break;
        case Suspicious:
            x = 15 * randomSign();
            y = 2.7f;
            lo = 2200;
            hi = 4200;
            break;
        case Angry:
            x = 15 * range(-.2f, .2f);
            y = 1.8f;
            lo = 1800;
            hi = 3200;
            break;
        case Drowsy:
            x = 15 * range(-.4f, .4f);
            y = 9 * range(.4f, 1);
            lo = 2500;
            hi = 4500;
            break;
        case Happy:
            x = 15 * range(-.7f, .7f);
            y = -9 * range(0, .6f);
            lo = 1800;
            hi = 3400;
            break;
        case Curious:
            x = signedRange(.6f, 1) * 15;
            y = 9 * range(-1, 1);
            lo = 950;
            hi = 1900;
            break;
        case Confused:
            x = signedRange(.5f, 1) * 15;
            y = 9 * range(-.6f, 1);
            lo = 1100;
            hi = 2300;
            break;
        case Bored:
            x = signedRange(.7f, 1) * 15;
            y = 9 * range(.4f, .9f);
            lo = 3000;
            hi = 6000;
            break;
        case Proud:
            x = 15 * range(-.3f, .3f);
            y = -9 * range(.3f, .7f);
            lo = 2600;
            hi = 4600;
            break;
        case Shy:
            x = signedRange(.6f, 1) * 15;
            y = 9 * range(.5f, 1);
            lo = 2000;
            hi = 4000;
            break;
        case Sad:
            x = 15 * range(-.3f, .3f);
            y = 9 * range(.6f, 1);
            lo = 2800;
            hi = 5000;
            break;
        case Laughing:
            x = 15 * range(-.5f, .5f);
            y = -9 * range(.2f, .6f);
            lo = 800;
            hi = 1700;
            break;
        case Scared:
            x = signedRange(.7f, 1) * 15;
            y = 9 * range(-.6f, .6f);
            lo = 450;
            hi = 1050;
            break;
        case Playful:
            x = signedRange(.5f, 1) * 15;
            y = -9 * range(0, .6f);
            lo = 900;
            hi = 1800;
            break;
        default:
            x = 15 * range(-.4f, .4f);
            y = 9 * range(-.3f, .3f);
            break;
        }
        springs_[GazeX].target = x;
        springs_[GazeY].target = y;
        nextGaze_ = now + range(lo, hi);
    }
    if ((state_ == Idle || state_ == Happy || state_ == Excited || state_ == Curious || state_ == Playful) &&
        now >= nextWink_) {
        winkStart_ = now;
        winkEye_ = random() < .5f ? 0 : 1;
        nextWink_ = now + range(4500, 10000);
    }
    manualSpin_ = false;
    extraRoll_ = extraX_ = extraY_ = extraRotation_ = extraEyeX_ = extraEyeY_ = 0;
    if (spinKind_ != NoSpin) {
        float e = float((now - specialStart_) / 1000), turns = float(specialTurns_),
              dir = float(specialDirection_);
        if (spinKind_ == SpinDizzy) {
            float duration = .55f + .16f * turns;
            if (e < duration) {
                float q = e / duration;
                manualAngle_ = turns * 2 * kPi * dir * q * q;
                manualSpin_ = true;
            } else if (e < duration + 1.5f) {
                float q = e - duration, fade = std::pow(1 - q / 1.5f, 1.3f);
                extraRoll_ = 17 * std::sin(10 * q) * dir * fade;
                extraX_ = 10 * std::cos(10 * q) * dir * fade;
                extraY_ = 3 * std::sin(20 * q) * fade;
                lid = .46f + .14f * std::sin(21 * q);
                eye = 1.03f;
            } else
                spinKind_ = NoSpin;
        } else if (spinKind_ == SpinWild) {
            float speed = (turns * 2 * kPi + .5f) / (.15f + 2 + .3125f);
            if (e < 5.49f) {
                float angle;
                if (e < .24f)
                    angle = -.5f * (1 - std::cos(e / .24f * kPi)) / 2;
                else if (e < .54f) {
                    float q = e - .24f;
                    angle = -.5f + speed * q * q / .6f;
                } else if (e < 2.54f)
                    angle = -.5f + speed * (.15f + (e - .24f - .3f));
                else if (e < 3.79f)
                    angle = -.5f + speed * (.15f + 2) +
                            1.25f * speed * (1 - std::pow(1 - (e - .24f - 2.3f) / 1.25f, 4)) / 4;
                else
                    angle = turns * 2 * kPi;
                manualAngle_ = angle * dir;
                manualSpin_ = true;
                float n = 0;
                if (e > 2.54f) {
                    float q = std::min((e - .24f - 2.3f) / 1.25f, 1.0f);
                    n = q < .4f ? 0 : std::pow((q - .4f) / .6f, 2);
                    if (e >= 3.79f)
                        n = std::pow(1 - (e - 3.79f) / 1.7f, 1.6f);
                }
                float q = std::max(e - .24f - 2.3f, 0.0f);
                extraRotation_ = angle / (turns * 2 * kPi) * 1080 * dir;
                extraRoll_ = 11 * std::sin(9.2f * q) * dir * n;
                extraX_ = (std::cos(9.2f * q) - 1) * 6 * dir * n;
                extraY_ = 2.6f * std::sin(18.4f * q) * n;
                extraEyeX_ = 13 * std::sin(11.5f * q) * dir * n;
                extraEyeY_ = (std::cos(9 * q) - 1) * 3.5f * n;
                lid = 1.14f - .44f * n + .1f * std::sin(16 * q) * n;
                eye = 1.12f - .09f * n;
            } else
                spinKind_ = NoSpin;
        } else if (e < .7f) {
            manualAngle_ = turns * 2 * kPi * dir * ease(e / .7f);
            manualSpin_ = true;
        } else {
            bounce();
            spinKind_ = NoSpin;
        }
    }
    bounceY_ = 0;
    if (bounceStart_ >= 0) {
        float e = float((now - bounceStart_) / 1000);
        const float duration[] = {.5f, .382f, .27f, .177f}, height[] = {48, 28, 14, 6};
        if (e >= 1.329f)
            bounceStart_ = -1;
        else {
            int k = 0;
            while (k < 3 && e >= duration[k])
                e -= duration[k++];
            float q = e / duration[k];
            bounceY_ = -4 * height[k] * q * (1 - q);
        }
    }
    if (state_ != Waking && state_ != Sleeping && now >= nextExpression_) {
        poolIndex_ = (poolIndex_ + 1 + int(std::floor(range(0, spec.poolCount - 1)))) % spec.poolCount;
        expression(int(spec.pool[poolIndex_]), state_ == Searching || state_ == Excited ? 10 : 6);
        nextExpression_ = now + range(spec.expression[0], spec.expression[1]);
    }
    if (spec.blink[1] && now >= nextBlink_) {
        blink();
        nextBlink_ = now + range(spec.blink[0], spec.blink[1]);
    }
    bool event = false;
    float value = 0;
    int consumed = 0;
    while (consumed < blinkCount_ && now >= blinks_[consumed].at) {
        event = true;
        value = blinks_[consumed++].value;
    }
    if (consumed) {
        blinkCount_ -= consumed;
        std::memmove(blinks_, blinks_ + consumed, blinkCount_ * sizeof(BlinkEvent));
    }
    if (lowEyes_)
        lid = std::max(lid, .8f);
    if (state_ == Working)
        eye *= 1 + .14f * smooth(clamp((-springs_[GazeX].x - .5f) / 4.5f)) *
                       smooth(clamp((springs_[GazeY].x - 3) / 6));
    if (event)
        springs_[Lid].target = value;
    else if (!blinkCount_)
        springs_[Lid].target = lid;
    springs_[EyeSize].target = eye;
    if (state_ == Suspicious || state_ == Confused)
        expression(14, 10);
    else if (lowEyes_)
        expression(4, 10);
}
void Motion::tick() {
    frame_++;
    if (smoothPresentation_) {
        // Expression contours already use springs. Ease their size/gap as well,
        // so idle's larger eyes do not jump when the next reaction begins.
        tune_.size = mix(tune_.size, targetTune_.size, .1f);
        tune_.gap = mix(tune_.gap, targetTune_.gap, .1f);
        tune_.height = mix(tune_.height, targetTune_.height, .1f);
        tune_.eyeWidth = mix(tune_.eyeWidth, targetTune_.eyeWidth, .1f);
        tune_.eyeHeight = mix(tune_.eyeHeight, targetTune_.eyeHeight, .1f);
    } else {
        tune_ = targetTune_;
    }
    double now = timeMs();
    Morph target = stateMorph(state_);
    if (target != stateMorph_) {
        stateMorph_ = target;
        morphStart_ = now;
        morphRest_ = false;
    }
    bool active = target != None;
    if (target != None && (state_ == Progress || state_ == Spawning)) {
        int duration = state_ == Progress ? 2500 : 2000;
        if (!morphRest_ && now - morphStart_ > duration) {
            morphRest_ = true;
            morphRestStart_ = now;
        } else if (morphRest_ && now - morphRestStart_ > 1500) {
            morphRest_ = false;
            morphStart_ = now;
        }
        active = !morphRest_;
    }
    springs_[MorphAmount].target = active;
    if (target != None && target != morph_) {
        if (morph_ != None && springs_[MorphAmount].x > .02f) {
            previousMorph_ = morph_;
            springs_[MorphMix].set(0);
            springs_[MorphMix].target = 1;
        } else {
            previousMorph_ = None;
            springs_[MorphMix].set(1);
        }
        morph_ = target;
        morphChange_ = now;
    }
    if (target == None && springs_[MorphAmount].x < .004f)
        morph_ = previousMorph_ = None;
    if (springs_[MorphMix].x > .996f)
        previousMorph_ = None;
    if (active != morphWasActive_) {
        if (active)
            morphDirection_ = random() < .5f ? 1 : -1;
        morphTurns_ += kPi * morphDirection_;
        springs_[MorphSpin].target = morphTurns_;
        morphWasActive_ = active;
    }
    updateTargets(now);
    // Preserve the source's ceil subdivision, including the occasional third
    // substep caused by binary representation of 1000/60 milliseconds.
    double delta = (now - (frame_ - 1) * 1000.0 / 60.0) / 1000;
    int subdivisions = std::max(1, int(std::ceil(delta / (1.0 / 120))));
    float dt = float(delta / subdivisions);
    for (int step = 0; step < subdivisions; step++) {
        springs_[Expression].step(expressionSpeed_, 1, dt);
        if (spinActive_)
            springs_[Spin].step(6.2f, 1, dt);
        const float freq[] = {0, 5, 3.5f, 4, 10, 26, 9, 13, 13, 14, 11, 10, 14, 6};
        const float damp[] = {0, .9f, 1, 1, .8f, 1, .85f, 1, 1, 1, 1, 1, 1, 1};
        for (int j = 1; j < 14; j++)
            springs_[j].step(freq[j], damp[j], dt);
    }
    updateScene(now);
    if (now - sizeChecked_ >= 500) {
        sizeChecked_ = now;
        knownDisplaySize_ = displaySize_ * scene_.presentationScale;
        smallBoost_ = clamp(std::pow(340 / knownDisplaySize_, .7f), 1, 2.6f);
    }
    bool humming = state_ == Humming;
    springs_[Hum].target = humming;
    if (humming) {
        float t = float((now - stateStart_) / 1000);
        float speed = t < .5f    ? 7 * ease(t / .5f)
                      : t < 1.3f ? 7 - 5.4f * ease((t - .5f) / .8f)
                                 : 1.6f + .3f * std::sin(.5f * t);
        humAngle_ += speed / 60;
    }
    if (spinActive_)
        spinAngle_ = springs_[Spin].x;
    else if (manualSpin_)
        spinAngle_ = manualAngle_;
    else if (humming)
        spinAngle_ = humAngle_;
    updateParticles(now, delta);
}
} // namespace bot
