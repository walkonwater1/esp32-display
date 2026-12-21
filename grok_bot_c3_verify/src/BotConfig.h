#pragma once
// ESP32-C3 (no PSRAM) adaptation of BotAnimationReference.
// Limits are compile-time so the animation core fits in internal SRAM.
#ifndef BOT_MAX_WIDTH
#define BOT_MAX_WIDTH 96
#endif
#ifndef BOT_MAX_HEIGHT
#define BOT_MAX_HEIGHT 96
#endif
#ifndef BOT_MAX_PARTICLES
#define BOT_MAX_PARTICLES 16
#endif
#ifndef BOT_TRAIL_HISTORY
#define BOT_TRAIL_HISTORY 16
#endif
#ifndef BOT_MAX_EDGES
#define BOT_MAX_EDGES 512
#endif
#ifndef BOT_MAX_CROSSINGS
#define BOT_MAX_CROSSINGS 512
#endif
#ifndef BOT_MAX_VERTICES
#define BOT_MAX_VERTICES 256
#endif
#ifndef BOT_RASTER_SAMPLES
#define BOT_RASTER_SAMPLES 2
#endif
static_assert(BOT_RASTER_SAMPLES >= 1 && BOT_RASTER_SAMPLES <= 16, "Invalid raster samples");
static_assert(BOT_MAX_WIDTH > 0 && BOT_MAX_WIDTH <= 1024, "Invalid Bot width");
static_assert(BOT_MAX_HEIGHT > 0 && BOT_MAX_HEIGHT <= 1024, "Invalid Bot height");
static_assert(BOT_MAX_PARTICLES > 0 && BOT_MAX_PARTICLES <= 144, "Invalid particle count");
static_assert(BOT_TRAIL_HISTORY > 2 && BOT_TRAIL_HISTORY <= 48, "Invalid trail history");
