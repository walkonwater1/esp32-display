#include "BotRenderer.h"
namespace bot {
bool validView(const ViewConfig& v) {
    return v.width > 0 && v.width <= 100000 && v.height > 0 && v.height <= 100000 && std::isfinite(v.zoom) &&
           v.zoom >= .01f && v.zoom <= 100 && std::isfinite(v.offsetX) && std::abs(v.offsetX) <= 100000 &&
           std::isfinite(v.offsetY) && std::abs(v.offsetY) <= 100000 && std::isfinite(v.botSize) &&
           v.botSize > 0 && v.botSize <= 100000 && std::isfinite(v.pixelAspect) && v.pixelAspect >= .1f &&
           v.pixelAspect <= 10 && std::isfinite(v.strokeScale) &&
           v.strokeScale >= .1f && v.strokeScale <= 2;
}
Matrix viewMatrix(const ViewConfig& v, float viewSize, float presentationScale, int targetWidth,
                  int targetHeight) {
    float fit = std::min(targetWidth * v.pixelAspect / v.width, float(targetHeight) / v.height) * v.zoom;
    float scale = fit * v.botSize / viewSize * presentationScale;
    return Matrix::translate(targetWidth / 2.0f + v.offsetX, targetHeight / 2.0f + v.offsetY) *
           Matrix::scale((v.mirrorX ? -1 : 1) * scale / v.pixelAspect, scale) *
           Matrix::translate(-114.5f, -114.5f);
}
bool Renderer::begin(uint8_t* memory) {
    if (!memory)
        return false;
    clip_ = memory;
    groupColor_ = memory + FRAME_BYTES;
    groupAlpha_ = memory + 2 * FRAME_BYTES;
    setGamma(1);
    return true;
}
bool Renderer::setSize(int width, int height) {
    if (width < 1 || width > MAX_WIDTH || height < 1 || height > MAX_HEIGHT)
        return false;
    width_ = width;
    height_ = height;
    return true;
}
void Renderer::setGamma(float gamma) {
    if (!std::isfinite(gamma) || gamma < .1f || gamma > 5)
        return;
    for (int i = 0; i < 256; i++)
        grayMap_[i] = uint8_t(std::round(std::pow(i / 255.0f, gamma) * 255));
}
void Renderer::edge(Vec2 a, Vec2 b) {
    if (a.y == b.y)
        return;
    if (edgeCount_ >= BOT_MAX_EDGES) {
        overflows_++;
        return;
    }
    edges_[edgeCount_++] = {a.x, a.y, b.x, b.y};
}
void Renderer::vertex(Vec2 p) {
    if (vertexCount_ && length(p - vertices_[vertexCount_ - 1]) < 1e-5f)
        return;
    if (vertexCount_ >= BOT_MAX_VERTICES) {
        overflows_++;
        return;
    }
    vertices_[vertexCount_++] = p;
}
void Renderer::cubic(Vec2 a, Vec2 b, Vec2 c, Vec2 d, int depth) {
    // Replace curves wholly outside the visible half-plane with their chord.
    // This preserves winding inside the screen and bounds work even at large zoom.
    float minX = std::min(std::min(a.x, b.x), std::min(c.x, d.x));
    float maxX = std::max(std::max(a.x, b.x), std::max(c.x, d.x));
    float minY = std::min(std::min(a.y, b.y), std::min(c.y, d.y));
    float maxY = std::max(std::max(a.y, b.y), std::max(c.y, d.y));
    if (maxX < -clipMargin_ || minX > width_ + clipMargin_ || maxY < -clipMargin_ ||
        minY > height_ + clipMargin_) {
        vertex(d);
        return;
    }
    Vec2 line = d - a;
    float squared = line.x * line.x + line.y * line.y;
    float cross1 = std::abs((b.x - d.x) * line.y - (b.y - d.y) * line.x),
          cross2 = std::abs((c.x - d.x) * line.y - (c.y - d.y) * line.x);
    if (depth >= 12 || ((cross1 + cross2) * (cross1 + cross2) <= .0025f * squared && squared > 1e-10f) ||
        (squared < 1e-10f && length(b - a) + length(c - a) < .05f)) {
        vertex(d);
        return;
    }
    Vec2 ab = (a + b) * .5f, bc = (b + c) * .5f, cd = (c + d) * .5f, abc = (ab + bc) * .5f,
         bcd = (bc + cd) * .5f, mid = (abc + bcd) * .5f;
    cubic(a, ab, abc, mid, depth + 1);
    cubic(mid, bcd, cd, d, depth + 1);
}
void Renderer::flatten(const DrawItem& item, const Matrix& m) {
    vertexCount_ = 0;
    if (item.kind == Circle) {
        float radius = item.radius * std::max(std::hypot(m.a, m.b), std::hypot(m.c, m.d));
        int segments =
            std::max(12, std::min(512, int(std::ceil(2 * kPi * std::sqrt(std::max(radius, 1.0f) / .4f)))));
        int count = std::max(1, int(std::ceil(segments * item.arc)));
        for (int i = 0; i <= count; i++) {
            float angle = -kPi / 2 + 2 * kPi * item.arc * i / count;
            vertex(m.apply({std::cos(angle) * item.radius, std::sin(angle) * item.radius}));
        }
    } else if (item.kind == SmoothRing || item.kind == SmoothLine) {
        bool closed = item.kind == SmoothRing;
        int n = item.count;
        if (n < 2)
            return;
        int decimals = closed ? 100 : 10;
        auto round = [&](Vec2 p) {
            return Vec2{std::round(p.x * decimals) / decimals, std::round(p.y * decimals) / decimals};
        };
        vertex(m.apply(round(item.points[0])));
        for (int i = 0; i < (closed ? n : n - 1); i++) {
            Vec2 a = item.points[closed ? (i + n - 1) % n : std::max(i - 1, 0)], b = item.points[i],
                 c = item.points[(i + 1) % n], d = item.points[closed ? (i + 2) % n : std::min(i + 2, n - 1)];
            cubic(m.apply(round(b)), m.apply(round(b + (c - a) * (1.0f / 6))),
                  m.apply(round(c - (d - b) * (1.0f / 6))), m.apply(round(c)));
        }
    } else if (item.kind == Polygon) {
        for (int i = 0; i < item.count; i++)
            vertex(m.apply(item.points[i]));
    } else if (item.kind == StaticPath) {
        Vec2 current{}, start{};
        for (int i = 0; i < item.commandCount; i++) {
            const auto& c = item.commands[i];
            switch (c.op) {
            case 'M':
                current = {c.p[0], c.p[1]};
                start = current;
                vertex(m.apply(current));
                break;
            case 'L':
                current = {c.p[0], c.p[1]};
                vertex(m.apply(current));
                break;
            case 'Q': {
                Vec2 control = {c.p[0], c.p[1]}, end = {c.p[2], c.p[3]};
                cubic(m.apply(current), m.apply(current + (control - current) * (2.0f / 3)),
                      m.apply(end + (control - end) * (2.0f / 3)), m.apply(end));
                current = end;
                break;
            }
            case 'C': {
                Vec2 end = {c.p[4], c.p[5]};
                cubic(m.apply(current), m.apply({c.p[0], c.p[1]}), m.apply({c.p[2], c.p[3]}), m.apply(end));
                current = end;
                break;
            }
            case 'Z':
                current = start;
                break;
            default:
                break;
            }
        }
    }
}
void Renderer::makeEdges(const DrawItem& item, float stroke) {
    edgeCount_ = 0;
    int n = vertexCount_;
    if (n < 2)
        return;
    bool closed = item.kind != SmoothLine && (item.kind != Circle || item.arc >= 1);
    if (closed && length(vertices_[0] - vertices_[n - 1]) < 1e-4f)
        n--;
    if (item.fill) {
        for (int i = 0; i < n; i++)
            edge(vertices_[i], vertices_[(i + 1) % n]);
        return;
    }
    if (stroke <= 0)
        return;
    float half = stroke / 2;
    // Offset the polyline into a single stroke outline. Adjacent curved segments
    // share their joins, so antialiasing never double-darkens overlaps.
    auto offset = [&](int i, float sign) {
        Vec2 p = vertices_[i], previous = vertices_[closed ? (i + n - 1) % n : std::max(i - 1, 0)],
             next = vertices_[closed ? (i + 1) % n : std::min(i + 1, n - 1)];
        Vec2 a = p - previous, b = next - p;
        float la = length(a), lb = length(b);
        if (!la) {
            a = b;
            la = lb;
        }
        if (!lb) {
            b = a;
            lb = la;
        }
        if (!la)
            return p;
        Vec2 na = {-a.y / la, a.x / la}, nb = {-b.y / lb, b.x / lb}, bisector = na + nb;
        float denominator = bisector.x * nb.x + bisector.y * nb.y;
        if (std::abs(denominator) < .001f)
            return p + nb * (half * sign);
        float scale = half / denominator;
        float miter = length(bisector) * std::abs(scale);
        if (miter > 4 * half)
            scale *= 4 * half / miter;
        return p + bisector * (scale * sign);
    };
    for (int i = 0; i < n - 1; i++) {
        edge(offset(i, 1), offset(i + 1, 1));
        edge(offset(i + 1, -1), offset(i, -1));
    }
    if (closed) {
        edge(offset(n - 1, 1), offset(0, 1));
        edge(offset(0, -1), offset(n - 1, -1));
    } else {
        edge(offset(n - 1, 1), offset(n - 1, -1));
        edge(offset(0, -1), offset(0, 1));
    }
    if (!closed && item.roundCaps) {
        for (int k : {0, n - 1}) {
            Vec2 center = vertices_[k];
            for (int i = 0; i < 20; i++) {
                float a = i * 2 * kPi / 20, b = (i + 1) * 2 * kPi / 20;
                edge(center + Vec2{std::cos(b), std::sin(b)} * half,
                     center + Vec2{std::cos(a), std::sin(a)} * half);
            }
        }
    }
}
void Renderer::raster(uint8_t* color, uint8_t* alpha, uint8_t gray, float opacity, const uint8_t* clip,
                      bool mask) {
    if (!edgeCount_ || opacity <= 0)
        return;
    float top = INFINITY, bottom = -INFINITY, left = INFINITY, right = -INFINITY;
    for (int i = 0; i < edgeCount_; i++) {
        top = std::min(top, std::min(edges_[i].y0, edges_[i].y1));
        bottom = std::max(bottom, std::max(edges_[i].y0, edges_[i].y1));
        left = std::min(left, std::min(edges_[i].x0, edges_[i].x1));
        right = std::max(right, std::max(edges_[i].x0, edges_[i].x1));
    }
    int y0 = int(clamp(std::floor(top), 0, height_)), y1 = int(clamp(std::ceil(bottom), 0, height_));
    int x0 = int(clamp(std::floor(left), 0, width_)), x1 = int(clamp(std::ceil(right), 0, width_));
    if (x0 == x1 || y0 == y1)
        return;
    for (int y = y0; y < y1; y++) {
        std::fill(coverage_, coverage_ + width_, 0);
        int rowEdgeCount = 0;
        for (int i = 0; i < edgeCount_; i++) {
            const auto& e = edges_[i];
            if (std::min(e.y0, e.y1) < y + 1 && std::max(e.y0, e.y1) > y) {
                if (rowEdgeCount < BOT_MAX_EDGES) rowEdges_[rowEdgeCount++] = i;
                else overflows_++;
            }
        }
        for (int sample = 0; sample < BOT_RASTER_SAMPLES; sample++) {
            float sy = y + (sample + .5f) / BOT_RASTER_SAMPLES;
            int count = 0;
            for (int i = 0; i < rowEdgeCount; i++) {
                const auto& e = edges_[rowEdges_[i]];
                if ((e.y0 <= sy) == (e.y1 <= sy))
                    continue;
                if (count < BOT_MAX_CROSSINGS) crossings_[count++] = {e.x0 + (sy - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0),
                                      e.y1 > e.y0 ? 1 : -1};
                else overflows_++;
            }
            std::sort(crossings_, crossings_ + count,
                      [](const Crossing& a, const Crossing& b) { return a.x < b.x; });
            int winding = 0;
            float start = 0;
            for (int i = 0; i < count; i++) {
                int old = winding;
                winding += crossings_[i].winding;
                if (!old && winding)
                    start = crossings_[i].x;
                else if (old && !winding) {
                    float end = clamp(crossings_[i].x, 0, width_);
                    start = clamp(start, 0, width_);
                    int from = int(std::floor(start)), to = std::min(width_, int(std::ceil(end)));
                    for (int x = from; x < to; x++)
                        coverage_[x] +=
                            std::max(0.0f, std::min(end, float(x + 1)) - std::max(start, float(x))) / float(BOT_RASTER_SAMPLES);
                }
            }
        }
        for (int x = x0; x < x1; x++) {
            if (coverage_[x] <= 0)
                continue;
            int pos = y * width_ + x;
            float a = clamp(coverage_[x]) * opacity;
            if (clip)
                a *= clip[pos] / 255.0f;
            if (a <= 0)
                continue;
            if (mask) {
                color[pos] = uint8_t(std::round(clamp(a) * 255));
                continue;
            }
            float ink = gray;
            if (gradient_.enabled) {
                Vec2 d = gradient_.to - gradient_.from;
                float denominator = d.x * d.x + d.y * d.y;
                float t =
                    denominator > 1e-8f
                        ? clamp(((x + .5f - gradient_.from.x) * d.x + (y + .5f - gradient_.from.y) * d.y) /
                                denominator)
                        : 0;
                float p = t * 4;
                int j = std::min(int(p), 3);
                ink = mix(gradient_.gray[j], gradient_.gray[j + 1], p - j);
            }
            // Offscreen group planes store premultiplied gray and alpha.
            color[pos] = uint8_t(std::round(ink * a + color[pos] * (1 - a)));
            if (alpha)
                alpha[pos] = uint8_t(std::round(255 * a + alpha[pos] * (1 - a)));
        }
    }
}
void Renderer::draw(const DrawItem& item, const Matrix& transform, float strokeScale, uint8_t* color,
                    uint8_t* alpha, uint8_t gray, const uint8_t* clip) {
    if (item.kind == Hidden || item.opacity <= 0)
        return;
    Matrix m = transform * item.transform;
    float scale = item.nonScaling ? strokeScale : std::sqrt(std::abs(m.a * m.d - m.b * m.c));
    scale *= strokeScale_;
    clipMargin_ = item.fill ? 1 : item.stroke * scale * 4 + 1;
    flatten(item, m);
    makeEdges(item, item.stroke * scale);
    raster(color, alpha, gray, item.opacity, clip);
}
static float hslGray(float hue, float light) {
    float h = mod(std::round(hue), 360) / 60, l = std::round(light) / 100,
          c = (1 - std::abs(2 * l - 1)) * .56f, x = c * (1 - std::abs(mod(h, 2) - 1)), m = l - c / 2;
    float r = 0, g = 0, b = 0;
    if (h < 1) {
        r = c;
        g = x;
    } else if (h < 2) {
        r = x;
        g = c;
    } else if (h < 3) {
        g = c;
        b = x;
    } else if (h < 4) {
        g = x;
        b = c;
    } else if (h < 5) {
        r = x;
        b = c;
    } else {
        r = c;
        b = x;
    }
    return 255 * (.2126f * (r + m) + .7152f * (g + m) + .0722f * (b + m));
}
void Renderer::particle(const Particle& p, const Matrix& m, bool front, uint8_t* frame, uint8_t* alpha) {
    if (p.orbit) {
        if (p.historyCount < 2)
            return;
        int count = p.historyCount;
        float total = 0;
        for (int i = 1; i < count; i++)
            total += length(Vec2{p.history[i].x - p.history[i - 1].x, p.history[i].y - p.history[i - 1].y});
        if (total < 2)
            return;
        float width = std::min(p.drawRadius, .34f * total);
        Vec2 normals[BOT_TRAIL_HISTORY];
        for (int i = 0; i < count; i++) {
            const auto& a = p.history[std::max(0, i - 1)];
            const auto& b = p.history[std::min(count - 1, i + 1)];
            Vec2 direction = {b.x - a.x, b.y - a.y};
            float len = length(direction);
            if (!len)
                len = 1;
            normals[i] = Vec2{-direction.y / len, direction.x / len} *
                         (width * (.5f + float(i) / (count - 1) * .5f) / 2);
        }
        gradient_.enabled = true;
        gradient_.from = m.apply({p.history[0].x, p.history[0].y});
        gradient_.to = m.apply({p.history[count - 1].x, p.history[count - 1].y});
        for (int i = 0; i < 5; i++)
            gradient_.gray[i] =
                hslGray(p.hue + p.hueVelocity * p.life + i / 4.0f * p.hueSpan, 56 + 11 * i / 4.0f);
        edgeCount_ = 0;
        for (int start = 0; start < count;) {
            bool side = p.history[start].z >= 0;
            int end = start;
            while (end + 1 < count && (p.history[end + 1].z >= 0) == side)
                end++;
            int a = std::max(start - 1, 0), b = std::min(end + 1, count - 1);
            if (side == front && b > a) {
                Vec2 first{}, last{};
                bool started = false;
                auto append = [&](Vec2 v) {
                    v.x = std::round(v.x * 10) / 10;
                    v.y = std::round(v.y * 10) / 10;
                    v = m.apply(v);
                    if (started)
                        edge(last, v);
                    else {
                        first = v;
                        started = true;
                    }
                    last = v;
                };
                for (int i = a; i <= b; i++)
                    append(Vec2{p.history[i].x, p.history[i].y} + normals[i]);
                if (b == count - 1) {
                    float angle = std::atan2(normals[b].y, normals[b].x),
                          radius = std::max(length(normals[b]), .2f);
                    for (int j = 1; j < 9; j++) {
                        float t = angle - j * kPi / 8;
                        append(Vec2{p.history[b].x, p.history[b].y} +
                               Vec2{std::cos(t), std::sin(t)} * radius);
                    }
                }
                for (int i = b; i >= a; i--)
                    append(Vec2{p.history[i].x, p.history[i].y} - normals[i]);
                if (a == 0) {
                    float angle = std::atan2(-normals[a].y, -normals[a].x),
                          radius = std::max(length(normals[a]), .2f);
                    for (int j = 1; j < 9; j++) {
                        float t = angle - j * kPi / 8;
                        append(Vec2{p.history[a].x, p.history[a].y} +
                               Vec2{std::cos(t), std::sin(t)} * radius);
                    }
                }
                edge(last, first);
            }
            start = end + 1;
        }
        raster(frame, alpha, 255, p.opacity, nullptr);
        gradient_.enabled = false;
    } else if (!front) {
        static const uint8_t colors[] = {140, 143, 159, 183, 131, 164, 197};
        DrawItem& d = drawItem_;
        d = DrawItem{};
        d.fill = true;
        d.stroke = 0;
        d.opacity = p.opacity;
        float radius = std::round(p.drawRadius * 100) / 100;
        Vec2 position = {std::round(p.position.x * 10) / 10, std::round(p.position.y * 10) / 10};
        if (p.star) {
            d.kind = Polygon;
            d.count = 10;
            for (int i = 0; i < 10; i++) {
                float a = -kPi / 2 + i * kPi / 5, r = i % 2 ? .42f : 1;
                d.points[i] = {std::round(std::cos(a) * r * 1000) / 1000,
                               std::round(std::sin(a) * r * 1000) / 1000};
            }
            d.transform = Matrix::translate(position.x, position.y) *
                          Matrix::rotate(std::round(p.rotation * 10) / 10) * Matrix::scale(radius, radius);
        } else if (p.round) {
            d.kind = Circle;
            d.radius = radius;
            d.transform = Matrix::translate(position.x, position.y);
        } else {
            float w = std::round(std::max(2 * radius, std::min(.05f * length(p.velocity), 30.0f)) * 10) / 10,
                  h = std::round(1.5f * radius * 10) / 10;
            float r = h / 2, straight = std::max(0.0f, (w - h) / 2);
            d.kind = Polygon;
            d.count = 32;
            for (int i = 0; i < 16; i++) {
                float a = -kPi / 2 + i * kPi / 15;
                d.points[i] = {straight + r * std::cos(a), r * std::sin(a)};
                d.points[16 + i] = {-straight - r * std::cos(a), -r * std::sin(a)};
            }
            d.transform =
                Matrix::translate(position.x, position.y) *
                Matrix::rotate(std::round(180 * std::atan2(p.velocity.y, p.velocity.x) / kPi * 10) / 10);
        }
        draw(d, m, 1, frame, alpha, colors[p.color]);
    }
}
bool Renderer::renderScene(const Motion& motion, const ViewConfig& view, uint8_t* frame, uint8_t* alpha) {
    if (!clip_ || !frame || !validView(view))
        return false;
    uint32_t before = overflows_;
    strokeScale_ = view.strokeScale;
    std::memset(frame, 0, frameBytes());
    if (alpha)
        std::memset(alpha, 0, frameBytes());
    const auto& scene = motion.scene();
    Matrix m = viewMatrix(view, scene.viewSize, scene.presentationScale, width_, height_);
    float fit =
        std::min(width_ * view.pixelAspect / view.width, float(height_) / view.height) * view.zoom;
    float strokeScale =
        fit * scene.presentationScale; // SVG non-scaling-stroke followed by outer CSS/view scaling.
    if (view.particles)
        for (int i = 0; i < motion.particleCount(); i++)
            particle(motion.particles()[i], m, false, frame, alpha);
    for (int i = 0; i < 15; i++) {
        DrawItem& d = drawItem_;
        d = scene.extras[i];
        if (view.solid && (i < 2 || (i >= 7 && i < 12))) {
            d.fill = true;
            d.stroke = 0;
        }
        draw(d, m, strokeScale, frame, alpha, 255);
    }
    std::memset(clip_, 0, frameBytes());
    std::memset(groupColor_, 0, frameBytes());
    std::memset(groupAlpha_, 0, frameBytes());
    Matrix head = m * scene.headTransform;
    DrawItem& mask = drawItem_;
    mask = scene.head;
    mask.fill = true;
    clipMargin_ = 1;
    flatten(mask, head);
    makeEdges(mask, 0);
    raster(clip_, nullptr, 255, 1, nullptr, true);
    DrawItem& body = drawItem_;
    body = scene.head;
    if (view.solid) {
        body.fill = true;
        body.stroke = 0;
    }
    draw(body, head, strokeScale, groupColor_, groupAlpha_, 255);
    for (int i = 0; i < 2; i++) {
        DrawItem& eye = drawItem_;
        eye = scene.eyes[i];
        if (view.solid) {
            eye.fill = true;
            eye.stroke = 0;
        }
        draw(eye, head, strokeScale, groupColor_, groupAlpha_, view.solid ? 0 : 255, clip_);
    }
    for (int i = 0; i < frameBytes(); i++) {
        if (!groupAlpha_[i])
            continue;
        float a = groupAlpha_[i] / 255.0f * scene.headOpacity;
        frame[i] = uint8_t(std::round(groupColor_[i] * scene.headOpacity + frame[i] * (1 - a)));
        if (alpha)
            // Match the color operation order to avoid a one-level floating-point rounding mismatch.
            alpha[i] = uint8_t(std::round(groupAlpha_[i] * scene.headOpacity + alpha[i] * (1 - a)));
    }
    if (view.particles)
        for (int i = 0; i < motion.particleCount(); i++)
            particle(motion.particles()[i], m, true, frame, alpha);
    return before == overflows_;
}
bool Renderer::renderOverlay(const Motion& motion, const ViewConfig& view, uint8_t* gray, uint8_t* alpha) {
    if (!alpha || view.invert || gray == alpha)
        return false;
    return renderScene(motion, view, gray, alpha);
}
bool Renderer::render(const Motion& motion, const ViewConfig& view, uint8_t* frame) {
    if (!renderScene(motion, view, frame, nullptr))
        return false;
    for (int i = 0; i < frameBytes(); i++)
        frame[i] = grayMap_[view.invert ? 255 - frame[i] : frame[i]];
    return true;
}
} // namespace bot
