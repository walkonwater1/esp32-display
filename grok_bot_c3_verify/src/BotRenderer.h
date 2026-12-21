#pragma once
#include "BotConfig.h"
#include "BotMotion.h"
namespace bot {
constexpr int LCD_WIDTH = 20, LCD_HEIGHT = 20;
constexpr int MAX_WIDTH = BOT_MAX_WIDTH, MAX_HEIGHT = BOT_MAX_HEIGHT;
constexpr int FRAME_BYTES = MAX_WIDTH * MAX_HEIGHT;
struct ViewConfig {
    int width = 20, height = 20;
    float zoom = 1, offsetX = 0, offsetY = 0;
    float botSize = 20;    // Side of the Bot's logical SVG viewport; independent of canvas size.
    float strokeScale = 1; // Multiplier for SVG stroke widths, 0.1..2.
    float pixelAspect = 1; // Physical pixel width / height; calibrate against the real panel.
    bool solid = true, invert = false, mirrorX = false;
    bool particles = true;
};
bool validView(const ViewConfig& view);
Matrix viewMatrix(const ViewConfig& view, float svgViewSize, float presentationScale,
                  int targetWidth = LCD_WIDTH, int targetHeight = LCD_HEIGHT);
class Renderer {
  public:
    bool begin(uint8_t* workingMemory); // Three maximum-size scratch planes, WORK_BYTES bytes.
    bool setSize(int width, int height); // Output up to MAX_WIDTH x MAX_HEIGHT; invalid sizes leave it intact.
    int width() const { return width_; }
    int height() const { return height_; }
    int frameBytes() const { return width_ * height_; }
    bool render(const Motion& motion, const ViewConfig& view, uint8_t* frame);
    // Each output has width()*height() bytes, packed by row with stride width().
    // Gray is premultiplied by alpha; black eyes remain opaque.
    // Overlay preserves Gray8 coverage, ignores gamma, and rejects invert=true.
    bool renderOverlay(const Motion& motion, const ViewConfig& view, uint8_t* premultipliedGray,
                       uint8_t* alpha);
    void setGamma(float gamma);
    uint32_t overflowCount() const { return overflows_; }
    static constexpr int WORK_BYTES = FRAME_BYTES * 3;

  private:
    struct Edge {
        float x0, y0, x1, y1;
    };
    struct Crossing {
        float x;
        int winding;
    };
    Edge edges_[BOT_MAX_EDGES];
    uint16_t rowEdges_[BOT_MAX_EDGES]; // Only edges crossing the current physical pixel row.
    Crossing crossings_[BOT_MAX_CROSSINGS];
    float coverage_[MAX_WIDTH];
    int width_ = LCD_WIDTH, height_ = LCD_HEIGHT;
    int edgeCount_ = 0;
    Vec2 vertices_[BOT_MAX_VERTICES];
    int vertexCount_ = 0;
    uint32_t overflows_ = 0;
    float clipMargin_ = 1;
    float strokeScale_ = 1;
    uint8_t *clip_ = nullptr, *groupColor_ = nullptr, *groupAlpha_ = nullptr;
    uint8_t grayMap_[256]{};
    void edge(Vec2 a, Vec2 b);
    void vertex(Vec2 p);
    void cubic(Vec2 a, Vec2 b, Vec2 c, Vec2 d, int depth = 0);
    void flatten(const DrawItem& item, const Matrix& transform);
    void makeEdges(const DrawItem& item, float stroke);
    void draw(const DrawItem& item, const Matrix& transform, float strokeScale, uint8_t* color,
              uint8_t* alpha, uint8_t gray, const uint8_t* clip = nullptr);
    struct Gradient {
        bool enabled = false;
        Vec2 from{}, to{};
        float gray[5]{};
    };
    Gradient gradient_;
    DrawItem drawItem_; // Reuse copies instead of placing several large items on the loop stack.
    void raster(uint8_t* color, uint8_t* alpha, uint8_t gray, float opacity, const uint8_t* clip,
                bool mask = false);
    void particle(const Particle& p, const Matrix& transform, bool front, uint8_t* color, uint8_t* alpha);
    bool renderScene(const Motion& motion, const ViewConfig& view, uint8_t* color, uint8_t* alpha);
};
} // namespace bot
