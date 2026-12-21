#include "BotMotion.h"
namespace bot {
Vec2 Motion::orbitPoint(const Particle& p, float angle) const {
    float x = p.orbitRadius * std::sin(angle), y = -p.orbitRadius * std::cos(angle) * std::sin(p.tilt),
          c = std::cos(p.roll), s = std::sin(p.roll);
    return {HC + x * c - y * s, HC + x * s + y * c};
}
void Motion::setLanes(int count) {
    float roll = range(-.85f, .85f);
    laneCount_ = count;
    for (int i = 0; i < count; i++) {
        lanes_[i].tilt = range(.16f, .5f);
        lanes_[i].roll = roll + i * kPi / count + range(-.12f, .12f);
    }
    trailCount_ = count > 1 ? 3 * count : int(std::floor(range(3, 5) + .5f));
    laneHue_ = range(0, 360);
}
void Motion::spawnTrail(float angle, int direction, int index) {
    if (particleCount_ > BOT_MAX_PARTICLES * 3 / 4)
        return;
    if (!laneCount_)
        setLanes(1);
    if (particleCount_ >= BOT_MAX_PARTICLES) {
        overflow_++;
        return;
    }
    auto& p = particles_[particleCount_++];
    p = Particle{};
    const auto& lane = lanes_[index % laneCount_];
    p.position = {HC, HC};
    p.maximum = 9;
    p.radius = trailCount_ <= 3 ? range(8, 10.5f) : trailCount_ == 4 ? range(6.6f, 8.6f) : range(5.6f, 7.4f);
    p.rotation = range(0, 360);
    p.rotationSpeed = range(-240, 240);
    p.color = std::min(int(random() * 6), 5);
    p.round = true;
    p.orbit = true;
    p.hue = laneHue_ + 360 * index / float(std::max(trailCount_, 1)) + range(-14, 14);
    float span = range(45, 95);
    p.hueSpan = span * (random() < .5f ? 1 : -1);
    float velocity = range(18, 42);
    p.hueVelocity = velocity * (random() < .5f ? 1 : -1);
    p.angle = angle;
    p.angularVelocity = direction * range(.5f, 1.1f);
    p.tilt = lane.tilt + range(-.04f, .04f);
    p.roll = lane.roll + range(-.05f, .05f);
    p.orbitRadius =
        116 * belt_ / HC +
        (index / laneCount_) * (38.0f / std::max(int(std::ceil(float(trailCount_) / laneCount_)) - 1, 1)) +
        range(-1.5f, 1.5f);
    p.radialVelocity = range(0, 2.5f);
    p.follow = range(.74f, .94f);
    p.arc = range(2.2f, 3.4f);
}
void Motion::particleBurst(float count, float strength, float curl) {
    if (particleCount_ > BOT_MAX_PARTICLES * 5 / 6)
        return;
    for (int i = 0; i < count; i++) {
        float angle = i / count * 2 * kPi + range(-.35f, .35f), radius = range(96, 116) * belt_ / HC,
              speed = range(170, 360) * strength;
        float tangentX = -std::sin(angle), tangentY = std::cos(angle), bend = curl * speed * .2f;
        bool star = random() < .18f;
        if (particleCount_ >= BOT_MAX_PARTICLES) {
            overflow_++;
            return;
        }
        auto& p = particles_[particleCount_++];
        p = Particle{};
        p.position = {HC + std::cos(angle) * radius, HC + std::sin(angle) * radius};
        p.velocity = {std::cos(angle) * speed + tangentX * bend,
                      float(std::sin(angle) * speed + tangentY * bend - range(20, 75))};
        p.maximum = range(.45f, .85f);
        p.radius = star ? range(4, 7) : range(3.5f, 8);
        p.rotation = range(0, 360);
        p.rotationSpeed = range(-260, 260);
        p.color = star ? 6 : std::min(int(random() * 6), 5);
        p.round = !star && random() < .3f;
        p.star = star;
    }
}
void Motion::updateParticles(double now, double dt) {
    float delta = spinAngle_ - previousSpin_;
    if (!std::isfinite(delta) || std::abs(delta) > 1.2f)
        delta = 0;
    previousSpin_ = spinAngle_;
    bool was = std::abs(spinVelocity_) >= .9f;
    spinVelocity_ = dt > 0 ? delta / dt : 0;
    bool spinning = std::abs(spinVelocity_) >= .9f;
    if (!was && spinning) {
        setLanes(spinKind_ == SpinWild || wildShape_ || state_ == Humming ? 3 : 1);
        trailStarted_ = false;
    }
    if (was && !spinning)
        spawnCount_ = 0;
    if (!trailStarted_ && std::abs(spinVelocity_) >= 5) {
        trailStarted_ = true;
        spawnCount_ = 0;
        for (int i = 0; i < trailCount_; i++)
            spawns_[spawnCount_++] = {now + i * range(55, 105), i};
    }
    while (spawnCount_ && now >= spawns_[0].at) {
        int index = spawns_[0].index;
        spawnCount_--;
        std::memmove(spawns_, spawns_ + 1, spawnCount_ * sizeof(Spawn));
        float angle = spinAngle_ - range(0, .18f);
        spawnTrail(angle, spinVelocity_ < 0 ? -1 : 1, index);
    }
    int kept = 0;
    for (int index = 0; index < particleCount_; index++) {
        auto& p = particles_[index];
        p.life += dt;
        float life = clamp(p.life / p.maximum);
        if (p.orbit) {
            bool retire = !spinning || life > .55f;
            p.retreat = std::max(0.0, std::min(1.0, p.retreat + (retire ? dt / .5 : -dt / .35)));
            if (p.retreat >= 1)
                continue;
        } else if (p.life >= p.maximum)
            continue;
        if (p.orbit) {
            if (spinning) {
                p.carry = spinVelocity_ * p.follow;
                p.angle += spinVelocity_ * dt * p.follow + p.angularVelocity * dt;
            } else {
                p.angle += (p.carry + p.angularVelocity) * dt;
                p.carry *= std::exp(-2.6f * dt);
                p.angularVelocity *= std::exp(-2.6f * dt);
            }
            p.orbitRadius += p.radialVelocity * dt;
            p.position = orbitPoint(p, p.angle);
            float depth = std::cos(p.angle) * std::cos(p.tilt), size = .72f + .28f * clamp(depth),
                  entry = std::min(p.life / .34, 1.0);
            p.drawRadius = std::max(float(p.radius * size * 1.7f * smallBoost_ * smooth(entry) *
                                          (1 - .72f * p.retreat * p.retreat)),
                                    .5f);
            p.opacity = std::min(1.0, p.life / .26);
            TrailPoint history[BOT_TRAIL_HISTORY + 24];
            int count = p.historyCount;
            std::memcpy(history, p.history, count * sizeof(TrailPoint));
            float previous = count ? history[count - 1].angle : p.angle, difference = p.angle - previous;
            int steps = std::min(int(std::ceil(std::abs(difference) / .09f)), 24);
            for (int i = 1; i <= steps; i++) {
                float a = previous + difference * i / steps;
                Vec2 v = orbitPoint(p, a);
                history[count++] = {v.x, v.y, a, std::cos(a) * std::cos(p.tilt)};
            }
            if (!count)
                history[count++] = {p.position.x, p.position.y, p.angle, depth};
            float arc = p.arc * (1 - smooth(p.retreat));
            int start = 0;
            while (count - start > 2 && std::abs(p.angle - history[start].angle) > arc)
                start++;
            float excess = std::abs(p.angle - history[start].angle) - arc;
            if (count - start >= 2 && excess > 0) {
                float a = history[start].angle + (p.angle - history[start].angle < 0 ? -1 : 1) * excess;
                Vec2 v = orbitPoint(p, a);
                history[start] = {v.x, v.y, a, std::cos(a) * std::cos(p.tilt)};
            }
            start = std::max(start, count - BOT_TRAIL_HISTORY);
            p.historyCount = count - start;
            std::memcpy(p.history, history + start, p.historyCount * sizeof(TrailPoint));
        } else {
            p.position = p.position + p.velocity * dt;
            float drag = std::pow(.94f, 60 * dt);
            p.velocity.x *= drag;
            p.velocity.y = p.velocity.y * drag + 40 * dt;
            float age = p.life / p.maximum;
            p.opacity = age < .1f ? age / .1f : std::pow(1 - (age - .1f) / .9f, 1.7f);
            p.drawRadius = std::max(p.radius * (1 - .4f * age), .5f);
            if (p.star)
                p.rotation += p.rotationSpeed * dt;
        }
        if (kept != index)
            particles_[kept] = p;
        kept++;
    }
    particleCount_ = kept;
}
} // namespace bot
