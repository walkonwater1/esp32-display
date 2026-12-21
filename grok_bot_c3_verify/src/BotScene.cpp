#include "BotMotion.h"
namespace bot {
static float rounded(float value, int decimals) {
    float k = decimals == 1 ? 10 : decimals == 2 ? 100 : decimals == 3 ? 1000 : 10000;
    return std::round(value * k) / k;
}
static Matrix pose(float x, float y, float degrees, float sx, float sy) {
    return Matrix::translate(rounded(x, 2), rounded(y, 2)) * Matrix::rotate(rounded(degrees, 2)) *
           Matrix::scale(rounded(sx, 4), rounded(sy, 4)) * Matrix::translate(-HC, -HC);
}
static void circle(DrawItem& d, float x, float y, float radius, float opacity) {
    d = DrawItem{};
    d.kind = Circle;
    d.transform = Matrix::translate(rounded(x, 1), rounded(y, 1));
    d.radius = rounded(radius, 2);
    d.opacity = rounded(opacity, 3);
}
static void ring(DrawItem& d, float radius, float stroke, float opacity) {
    circle(d, HC, HC, radius, opacity);
    d.stroke = stroke;
    d.nonScaling = false;
}
static void smallHead(DrawItem& d, float x, float y, float scale, float opacity) {
    d = DrawItem{};
    d.kind = SmoothRing;
    d.count = 96;
    std::memcpy(d.points, circleRing, sizeof(d.points));
    d.transform = Matrix::translate(rounded(x, 1), rounded(y, 1)) *
                  Matrix::scale(rounded(scale, 4), rounded(scale, 4)) * Matrix::translate(-HC, -HC);
    d.opacity = rounded(opacity, 3);
}
struct DotPulse {
    float lift, pop, tone;
};
static DotPulse pulse(double now, double change, int index, float amount) {
    float d = std::abs(mod(float((now - change) / 1400) + .119f) - index / 3.0f);
    d = std::min(d, 1 - d);
    float n = std::exp(-(d * d) / .045f);
    return {9 * n * amount, 1 + (.84f + .22f * n - 1), 1 - .5f * (1 - n)};
}
float Motion::morphWeight(Morph kind) const {
    float a = clamp(springs_[MorphAmount].x), t = clamp(springs_[MorphMix].x);
    if (kind == morph_)
        return a * t;
    if (t < .999f && kind == previousMorph_)
        return a * (1 - t);
    return 0;
}
Motion::PencilPose Motion::pencilPose(double now) const {
    float elapsed = float(now - stateStart_), r = mod(elapsed / 2500);
    if (r < .68f) {
        float t = r / .68f, a = clamp(t / .08f) * clamp((1 - t) / .08f);
        return {-54 + smooth(t) * 118, 26, 3.2f * std::sin(24 * t) * a, 17 + std::sin(.0006f * elapsed),
                false};
    }
    float a = ease((r - .68f) / .32f);
    return {64 - 118 * a, 26 - 20 * std::sin(a * kPi), 0,
            17 - 2 * std::sin(a * kPi) + std::sin(.0006f * elapsed), true};
}
void Motion::updateScene(double now) {
    float blend = clamp(springs_[Expression].x), angle = 0;
    bool turning = false;
    if (spinActive_) {
        angle = springs_[Spin].x;
        turning = true;
        if (std::abs(springs_[Spin].target - angle) < .004f && std::abs(springs_[Spin].v) < .015f) {
            spinActive_ = wildShape_ = false;
            angle = 0;
            turning = false;
        }
    }
    if (manualSpin_) {
        angle += manualAngle_;
        turning = true;
    }
    bool morphTurning = springs_[MorphAmount].x > .001f ||
                        std::abs(springs_[MorphSpin].target - springs_[MorphSpin].x) > .01f;
    bool surfaceTurn = morphTurning || turning;
    float surfaceAngle = (morphTurning ? springs_[MorphSpin].x : 0) + (turning ? angle : 0);
    const Shape& shape = shapes[shape_];
    if (shape_ != oldShape_) {
        float t = ease(clamp(springs_[ShapeMix].x));
        const Shape& previous = shapes[oldShape_];
        for (int j = 0; j < 96; j++)
            oldRing_[j] = oldRing_[j] + (previous.ring[j] - oldRing_[j]) * t;
        oldFace_ = lerpFace(oldFace_, previous.face, t);
        oldTilt_ = mix(oldTilt_, previous.tiltScale, t);
        oldBelt_ = mix(oldBelt_, previous.beltRadius, t);
        oldShape_ = shape_;
        springs_[ShapeMix].set(0);
        springs_[ShapeMix].target = 1;
        wildShape_ = false;
        shapeAction_ = (shapeAction_ + 1) % 5;
        switch (shapeAction_) {
        case 0:
            spin();
            break;
        case 1:
            wildShape_ = true;
            spin(2);
            break;
        case 2:
            special(SpinBounce);
            break;
        case 3:
            special(SpinDizzy);
            break;
        default:
            spin();
            particleBurst(16, .95f, .3f);
            break;
        }
    }
    float shapeBlend = ease(clamp(springs_[ShapeMix].x));
    bool changing = shapeBlend < .999f;
    Vec2 outline[96];
    for (int j = 0; j < 96; j++)
        outline[j] = changing ? oldRing_[j] + (shape.ring[j] - oldRing_[j]) * shapeBlend : shape.ring[j];
    Face face = changing ? lerpFace(oldFace_, shape.face, shapeBlend) : shape.face;
    face.sx *= tune_.gap;
    face.sy *= tune_.height;
    face.eye *= tune_.size;
    float tilt = changing ? mix(oldTilt_, shape.tiltScale, shapeBlend) : shape.tiltScale;
    belt_ = changing ? mix(oldBelt_, shape.beltRadius, shapeBlend) : shape.beltRadius;
    bool deformed = turning && !changing && (shape.solidCount || shape.sides);
    if (deformed)
        turnRing(outline, shape, angle);
    float top = shape.top, bottom = shape.bottom;
    if (changing || deformed) {
        top = INFINITY;
        bottom = -INFINITY;
        for (auto p : outline) {
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
        }
    }
    auto span = [&](float y) { return changing || deformed ? ringSpan(outline, y) : spanAt(shape, y); };
    Vec2 centers[2];
    float widths[2]{};
    for (int eye = 0; eye < 2; eye++) {
        auto& item = scene_.eyes[eye];
        item = DrawItem{};
        item.kind = SmoothRing;
        item.count = 48;
        lerpEye(item.points, eyeFrom_[eye], eyeTo_[eye], blend);
        centers[eye] = centroid(item.points, 48);
        for (int p = 0; p < 48; p++)
            widths[eye] = std::max(widths[eye], std::abs(item.points[p].x - centers[eye].x));
    }
    float separation = std::abs(centers[1].x - (centers[0].x + face.leftDX)) * face.sx;
    float eyeLimit = widths[0] + widths[1] > .5f ? clamp(separation / (widths[0] + widths[1]), .35f, 4) : 4;
    bool broad = shape_ == 1 || shape_ == 6 || shape_ == 17;
    float fix[2]{};
    if (state_ == Working && surfaceTurn && broad) {
        float x[2];
        bool visible[2];
        for (int j = 0; j < 2; j++) {
            Vec2 edge = span(clamp(HC + face.y + (centers[j].y - HC) * face.sy, top + 2, bottom - 2));
            float radius = std::max((edge.y - edge.x) / 2, 12.0f),
                  theta = std::asin(clamp((centers[j].x + (j == 0 ? face.leftDX : 0) - HC) * face.sx / radius,
                                          -1, 1)) +
                          surfaceAngle;
            x[j] = (edge.x + edge.y) / 2 + radius * std::sin(theta);
            visible[j] = std::cos(theta) > .02f;
        }
        if (visible[0] && visible[1] && x[1] - x[0] < separation) {
            float q = (separation - (x[1] - x[0])) / 2;
            fix[0] = -q;
            fix[1] = q;
        }
    }
    for (int eye = 0; eye < 2; eye++) {
        auto& item = scene_.eyes[eye];
        Vec2 center = centers[eye];
        float lid = std::max(springs_[Lid].x, .04f);
        if (eye == winkEye_ && now < winkStart_ + 320) {
            float t = float((now - winkStart_) / 320);
            lid = std::max(lid * (t < .42f ? 1 - t / .42f : (t - .42f) / .58f), .04f);
        }
        float ox = center.x + (eye == 0 ? face.leftDX : 0), cx = HC + face.x, x = (ox - HC) * face.sx,
              cy = clamp(HC + face.y + (center.y - HC) * face.sy, top + 2, bottom - 2);
        // presentation() uses eyeTopology=true and pose==poseHome. The relative
        // rotation matrix is identity, but spherical depth and surface turning remain.
        float nx = (ox - HC) / HC, ny = (HC - center.y) / HC,
              z = std::sqrt(std::max(0.0f, 1 - nx * nx - ny * ny));
        if (z == 0)
            z = .02f;
        bool visible = z > .02f;
        float compression = 1, edgeWeight = smooth(clamp(z / .5f));
        if (surfaceTurn) {
            Vec2 edge = span(cy);
            float radius = std::max((edge.y - edge.x) / 2, 12.0f);
            cx = (edge.x + edge.y) / 2;
            float initial = std::asin(clamp(x / radius, -1, 1)), theta = initial + surfaceAngle,
                  c = std::cos(theta);
            visible = c > .02f;
            compression = std::max(c, .02f) / std::max(std::cos(initial), .02f);
            x = radius * std::sin(theta);
            edgeWeight = smooth(clamp(c / .5f));
        }
        float pop = 1 + .07f * std::sin(blend * kPi);
        Vec2 drift = {1.4f * std::sin(.00042f * float(now) + eye) +
                          .5f * std::sin(.001f * float(now) + 2 * eye),
                      .9f * std::sin(.00058f * float(now) + eye)};
        Vec2 target = gazeActive_ ? gazeTarget_ : Vec2{};
        gaze_ = gaze_ + (target - gaze_) * .16f;
        drift = drift + gaze_ +
                Vec2{springs_[GazeX].x * (gazeActive_ ? .2f : 1) + extraEyeX_,
                     springs_[GazeY].x * (gazeActive_ ? .2f : 1) + extraEyeY_};
        float size =
            std::min(clamp(springs_[EyeSize].x, .2f, 2) * clamp(.92f / shapeScale_, .25f, 4), eyeLimit / pop);
        float sx = std::min(size * clamp(tune_.eyeWidth, .2f, 3), eyeLimit / pop),
              sy = size * clamp(tune_.eyeHeight, .2f, 3);
        float boundX = clamp(compression * sx * pop, .02f, 2.4f), boundY = clamp(lid * sy * pop, .02f, 2.4f);
        float margin = 21 * boundY + 2, y = clamp(cy + drift.y * face.sy, top + margin, bottom - margin),
              left = -INFINITY, right = INFINITY;
        for (int p = 0; p < 48; p += 2) {
            float dx = (item.points[p].x - center.x) * boundX;
            Vec2 edge = span(y + (item.points[p].y - center.y) * boundY);
            left = std::max(left, edge.x - dx);
            right = std::min(right, edge.y - dx);
        }
        float requested = cx + x + fix[eye] + drift.x * face.sx,
              limited = left <= right ? clamp(requested, left, right) : (left + right) / 2,
              finalX = limited + (requested - limited) * (1 - edgeWeight);
        float drawX = clamp(sx * pop, .02f, 2.4f) * (surfaceTurn && broad ? compression : 1),
              drawY = clamp(lid * sy * pop, .02f, 2.4f);
        item.transform = Matrix::translate(rounded(finalX, 2), rounded(y, 2)) *
                         Matrix::scale(rounded(drawX, 4), rounded(drawY, 4)) *
                         Matrix::translate(-rounded(center.x, 2), -rounded(center.y, 2));
        if (!visible || springs_[MorphAmount].x >= .5f)
            item.kind = Hidden;
    }
    float amount = clamp(springs_[MorphAmount].x), transition = clamp(springs_[MorphMix].x),
          circleMix = clamp(amount / .62f);
    Morph previous = transition < .999f ? previousMorph_ : None;
    bool pencil = morph_ == Pencil || previous == Pencil;
    auto& head = scene_.head;
    head = DrawItem{};
    bool authored =
        shape_ == 16 || shape_ == 20 || shape_ == 21 || shape_ == 22 || shape_ == 23 || shape_ == 24;
    if (circleMix <= 0 && !changing && (!deformed || authored)) {
        head.kind = StaticPath;
        head.commands = shape.path;
        head.commandCount = shape.pathCount;
    } else {
        head.kind = SmoothRing;
        head.count = 96;
        for (int p = 0; p < 96; p++) {
            Vec2 goal = circleRing[p];
            if (pencil) {
                Vec2 tip = Vec2{2 * HC, 2 * HC} - shapes[18].ring[(p + 48) % 96];
                Vec2 from = previous == Pencil ? tip : circleRing[p],
                     to = morph_ == Pencil ? tip : circleRing[p];
                goal = from + (to - from) * ease(transition);
            }
            head.points[p] = outline[p] + (goal - outline[p]) * ease(circleMix);
        }
    }
    for (auto& item : scene_.extras)
        item.kind = Hidden;
    const float radii[] = {22, 19, 19, 19, 19, 16, 20, 20, 20, 18, 15, 17, 13, 13};
    float radius = morph_ == None
                       ? 19
                       : mix(previous == None ? radii[morph_] : radii[previous], radii[morph_], transition);
    DotPulse dot = pulse(now, morphChange_, 1, amount);
    float dots = morphWeight(Dots);
    float sizing =
        morph_ == Dots || previous == Dots ? 1 + (dot.pop - 1) * (dots / std::max(amount, .001f)) : 1;
    float elapsed = float(now - stateStart_), receive = morphWeight(Receive), send = morphWeight(Send),
          bang = morphWeight(Bang), pen = morphWeight(Pencil);
    if (receive > .004f)
        sizing *= 1 + .11f * std::sin(clamp((mod(elapsed / 1700) - .58f) / .34f) * kPi) * receive;
    if (send > .004f) {
        float t = mod(elapsed / 1500);
        sizing *= 1 + ((t < .18f ? -.06f * std::sin(t / .18f * kPi) : 0) +
                       (t >= .18f && t < .42f ? .05f * std::sin((t - .18f) / .24f * kPi) : 0)) *
                          send;
    }
    if (bang > .004f)
        sizing *= 1 + .04f * std::exp(-mod(elapsed / 1000, 2.2f) * 5.5f) * bang;
    float mx = 0, my = 0, mr = 0;
    if (pen > .004f) {
        auto p = pencilPose(now);
        mx += p.x * pen;
        my += (p.y + .5f * p.wig) * pen;
        mr += p.rotation * pen;
    }
    if (bang > .004f)
        my += 58 * bang;
    float scale = radius / HC * sizing, rest = 1 - amount;
    scene_.headTransform =
        pose(HC + (springs_[ShiftX].x + extraX_) * rest + mx * amount,
             HC + (springs_[ShiftY].x + bounceY_ + extraY_) * rest - dot.lift * dots + my * amount,
             (springs_[Roll].x + extraRoll_) * rest * tilt + extraRotation_ * rest + mr * amount,
             rest + scale * amount, springs_[Squash].x * rest + scale * amount);
    float dim = (.28f + .2f * std::sin(.0016f * float(now))) * morphWeight(Standby);
    scene_.headOpacity = rounded((1 - (1 - dot.tone) * dots) * (1 - dim), 3);
    for (int k = Dots; k <= Standby; k++) {
        float w = morphWeight(Morph(k));
        if (w > .004f)
            updateMorph(Morph(k), w, now, radius);
    }
    const float zoom[] = {1.5f,  1.14f, 1.14f, 1.32f, 1.15f, 1.42f, 1.12f,
                          1.12f, 1.3f,  1.22f, 1.45f, 1.18f, 1.28f, 1.75f};
    float adaptive = 1 - smooth(clamp((knownDisplaySize_ - 44) / 90));
    float targetZoom = morph_ == None ? 1 : zoom[morph_],
          previousZoom = previous == None ? targetZoom : zoom[previous];
    scene_.viewSize =
        rounded(259 / (1 + (mix(previousZoom, targetZoom, transition) - 1) * amount * adaptive), 2);
    scene_.presentationScale = shapeScale_ * 259 / 229;
    float hum = clamp(springs_[Hum].x);
    if (hum > .01f) {
        for (int k = 0; k < 2; k++) {
            float r = .85f * humAngle_ + k * kPi, a = .55f + .45f * clamp((std::cos(r) + 1) / 2);
            circle(scene_.extras[10 + k], HC + belt_ * std::sin(r), HC - .38f * belt_ * std::cos(r) - 8,
                   7.5f * a * hum, (.3f + .7f * a) * hum);
        }
    } else {
        // The source reuses these two parts for humming and hides them after every morph update.
        scene_.extras[10].kind = Hidden;
        scene_.extras[11].kind = Hidden;
    }
}
// These two small glyphs are the source's SVG arcs converted to cubic arcs.
static const PathCommand pencilGlyph[] = {
    {'M', {HC - 15, HC - 29}},
    {'C', {HC - 15, HC - 37.284271f, HC - 8.284271f, HC - 44, HC, HC - 44}},
    {'C', {HC + 8.284271f, HC - 44, HC + 15, HC - 37.284271f, HC + 15, HC - 29}},
    {'L', {HC + 15, HC + 29}},
    {'C', {HC + 15, HC + 37.284271f, HC + 8.284271f, HC + 44, HC, HC + 44}},
    {'C', {HC - 8.284271f, HC + 44, HC - 15, HC + 37.284271f, HC - 15, HC + 29}},
    {'Z', {}}};
static const PathCommand alertGlyph[] = {
    {'M', {HC - 15, HC - 33}},
    {'C', {HC - 15, HC - 41.284271f, HC - 8.284271f, HC - 48, HC, HC - 48}},
    {'C', {HC + 8.284271f, HC - 48, HC + 15, HC - 41.284271f, HC + 15, HC - 33}},
    {'L', {HC + 8.5f, HC + 39.5f}},
    {'C', {HC + 8.5f, HC + 44.19442f, HC + 4.69442f, HC + 48, HC, HC + 48}},
    {'C', {HC - 4.69442f, HC + 48, HC - 8.5f, HC + 44.19442f, HC - 8.5f, HC + 39.5f}},
    {'Z', {}}};
void Motion::updateMorph(Morph kind, float t, double now, float headRadius) {
    float time = float(now), elapsed = float(now - stateStart_), r = out(t), a = back(t);
    auto* e = scene_.extras;
    switch (kind) {
    case Dots:
        for (int k = 0; k < 2; k++) {
            float v = clamp((t - .12f * k) / (1 - .12f * k));
            if (v <= .004f)
                continue;
            DotPulse p = pulse(now, morphChange_, k ? 2 : 0, t);
            smallHead(e[k], HC + (k ? 62 : -62) * back(v), HC - p.lift, 22 * out(v) * p.pop / HC * 1.02f,
                      out(v) * p.tone);
        }
        break;
    case OrbitDots:
        for (int k = 0; k < 5; k++) {
            float theta = .0017f * time + k * 2 * kPi / 5, c = std::cos(theta), n = .5f + .5f * clamp(c);
            circle(e[7 + k], HC + 52 * a * std::sin(theta), HC - .42f * 52 * a * c, std::max(12 * n * r, .3f),
                   clamp((c + .4f) / .6f, .18f, 1) * r);
        }
        break;
    case RadarRings:
        for (int k = 0; k < 3; k++) {
            float v = mod(time / 1300 + k / 3.0f);
            ring(e[2 + k], rounded(headRadius + (104 - headRadius) * v, 1), rounded(3.4f * (1 - .55f * v), 2),
                 r * (1 - v) * .9f);
        }
        break;
    case ProgressRing: {
        float progress = clamp(float(now - morphStart_) / 2500), v = clamp(progress / .85f);
        ring(e[5], rounded(62 * a, 1), 5, .16f * r);
        ring(e[6], rounded(62 * a, 1), 5, r);
        e[6].arc = v;
        break;
    }
    case Gather:
        for (int k = 0; k < 5; k++) {
            float v = clamp((float(now - morphStart_) / 2000 - .09f * k) / .62f);
            if (v >= 1)
                continue;
            float s = out(v), theta = 2.4f * k + 2.2f * v, d = 96 * (1 - s);
            circle(e[7 + k], HC + d * std::cos(theta), HC + d * std::sin(theta) * .8f,
                   9 * (.5f + .5f * s) * r, r * clamp(5 * v) * (1 - .25f * s));
        }
        break;
    case Wave: {
        const int positions[] = {-2, -1, 1, 2};
        for (int k = 0; k < 4; k++) {
            int p = positions[k];
            float s = clamp((t - .1f * std::abs(p)) / (1 - .1f * std::abs(p)));
            if (s <= .004f)
                continue;
            float wave = (.42f + .29f * std::sin(.0021f * time) * std::sin(.0034f * time) +
                          .29f * std::sin(.0013f * time + 1.7f)) *
                         (.55f + .45f * std::sin(.012f * time - 1.05f * std::abs(p)));
            float radius = (7 + 9 * clamp(wave, .08f, 1)) * out(s), lift = 6 * clamp(wave) * s;
            if (k < 2)
                smallHead(e[k], HC + 44 * p * back(s), HC - lift, radius / HC * 1.02f, s);
            else
                circle(e[7 + k - 2], HC + 44 * p * back(s), HC - lift, radius, s);
        }
        break;
    }
    case Send: {
        float cycle = mod(elapsed / 1500), u = clamp((cycle - .18f) / .55f), v = u * u * (.4f + .6f * u);
        if (u > 0 && u < 1)
            circle(e[7], HC + .74f * 108 * v, HC - .62f * 108 * v, 10 * (1 - .55f * v) * r, r * (1 - v * v));
        float q = clamp((cycle - .26f) / .55f), s = q * q * (.4f + .6f * q);
        if (u > 0 && q > 0 && q < 1)
            circle(e[8], HC + .74f * 108 * s, HC - .62f * 108 * s, 5 * (1 - .6f * s) * r, .3f * r * (1 - s));
        float pulse = clamp((cycle - .18f) / .3f);
        if (pulse > 0 && pulse < 1)
            ring(e[2], rounded(20 + 34 * out(pulse), 1), rounded(2.8f * (1 - pulse), 2),
                 r * (1 - pulse) * .8f);
        break;
    }
    case Receive: {
        int cycle = int(std::floor(elapsed / 1700));
        if (cycle != receiveCycle_) {
            receiveCycle_ = cycle;
            receiveAngle_ = range(-1.25f * kPi, .25f * kPi);
        }
        float phase = mod(elapsed / 1700), u = clamp(phase / .6f), v = out(u), c = std::cos(receiveAngle_),
              s = std::sin(receiveAngle_), distance = 108 * (1 - v);
        if (u < 1) {
            float wig = 18 * std::sin(u * kPi) * (1 - .7f * v);
            circle(e[7], HC + c * distance - s * wig, HC + s * distance + c * wig, (3.5f + 6.5f * v) * r,
                   r * clamp(3.5f * u) * (.3f + .7f * v));
        }
        float pulse = clamp((phase - .58f) / .32f);
        if (pulse > 0 && pulse < 1)
            ring(e[3], rounded(20 + 26 * out(pulse), 1), rounded(2.8f * (1 - pulse), 2),
                 r * (1 - pulse) * .8f);
        break;
    }
    case Dock:
        for (int k = 0; k < 2; k++) {
            float v = clamp((elapsed / 1000 - (.2f + 1.3f * k)) / .9f);
            if (v <= 0)
                continue;
            float s = out(v), angle = .001f * time * 1.1f + k * kPi;
            float x = HC + 42 * std::sin(angle),
                  y = HC + 21 * std::cos(angle) + 2 * std::sin(.003f * time + k);
            circle(e[7 + k], mix(HC - 120 + 30 * k, x, s), mix(HC + 95, y, s), (7 + 3 * s) * r,
                   r * clamp(4 * v));
        }
        break;
    case Pencil: {
        auto p = pencilPose(now);
        float angle = (p.rotation - 90) * kPi / 180;
        auto& pen = e[12];
        pen = DrawItem{};
        pen.kind = StaticPath;
        pen.commands = pencilGlyph;
        pen.commandCount = 7;
        pen.fill = true;
        pen.stroke = 0;
        pen.opacity = rounded(clamp(1.6f * t - .3f), 3);
        pen.transform = Matrix::translate(rounded(HC + (p.x + 68 * std::cos(angle)) * t, 1),
                                          rounded(HC + (p.y + .15f * p.wig + 68 * std::sin(angle)) * t, 1)) *
                        Matrix::rotate(rounded(p.rotation * t, 1)) *
                        Matrix::scale(rounded(r, 3), rounded(r, 3)) * Matrix::translate(-HC, -HC);
        if (t > .6f && !p.lift) {
            Vec2 point = {HC + p.x, HC + p.y + p.wig + 19};
            if (!writingCount_ || length(point - writing_[writingCount_ - 1]) > 2.4f) {
                if (writingCount_ == 64) {
                    std::memmove(writing_, writing_ + 1, 63 * sizeof(Vec2));
                    writingCount_--;
                }
                writing_[writingCount_++] = point;
            } else
                writing_[writingCount_ - 1] = point;
        } else if (writingCount_) {
            int n = std::min(writingCount_, 2);
            writingCount_ -= n;
            std::memmove(writing_, writing_ + n, writingCount_ * sizeof(Vec2));
        }
        if (writingCount_ >= 2) {
            auto& line = e[13];
            line = DrawItem{};
            line.kind = SmoothLine;
            line.count = writingCount_;
            std::memcpy(line.points, writing_, writingCount_ * sizeof(Vec2));
            line.stroke = 6;
            line.nonScaling = false;
            line.roundCaps = true;
            line.opacity = rounded(clamp(1.2f * t), 3);
        }
        break;
    }
    case Bang: {
        auto& glyph = e[14];
        glyph = DrawItem{};
        glyph.kind = StaticPath;
        glyph.commands = alertGlyph;
        glyph.commandCount = 7;
        glyph.fill = true;
        glyph.stroke = 0;
        float seconds = elapsed / 1000, fade = std::exp(-mod(seconds, 2.2f) * 5.5f),
              rot = 2.2f * std::sin(42 * seconds) * fade, s = rounded(clamp(1.2f * t), 3);
        glyph.transform = Matrix::translate(0, rounded(-26 - (1 - out(clamp(1.1f * t))) * 70, 1)) *
                          Matrix::translate(HC, HC - 74) * Matrix::rotate(rounded(rot, 2)) *
                          Matrix::translate(-HC, -HC + 74) * Matrix::translate(HC, HC) * Matrix::scale(s, s) *
                          Matrix::translate(-HC, -HC);
        glyph.opacity = rounded(clamp(1.5f * t - .2f), 3);
        break;
    }
    case Standby: {
        float v = .5f + .5f * std::sin(.0016f * time);
        circle(e[11], HC, HC, 26 + 7 * v, r * (.06f + .1f * v));
        if (t < .995f)
            ring(e[4], rounded(104 - 88 * r, 1), 2.4f, (1 - r) * .5f);
        break;
    }
    default:
        break;
    }
}
} // namespace bot
