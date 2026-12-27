#pragma once
/*
 * The boat's side and top plans (layout_t.plans): outlines to straight segments, and
 * antialiased polygons and lines painted into an RGB888 picture.
 * Pure C, no LVGL or ESP-IDF (host-tested: host-test/test_plan.c).
 */
#include <stdbool.h>
#include <stdint.h>

#define PLAN_MAX_FLAT 520   /* L_SHAPE_POINTS in 8 steps each, and the first one */

typedef struct { uint8_t *px; int w, h, stride; } plan_pic_t;   /* 3 bytes per pixel: blue, green, red */

/* n points (x, y pairs) to straight segments; a stretch next to a smooth point becomes a curve.
   out holds 2 * PLAN_MAX_FLAT numbers. Returns the points written. Same as mdl.js planFlatten(). */
int plan_flatten(const int16_t *pts, const uint8_t *smooth, int n, bool closed, float *out);

void plan_clear(const plan_pic_t *p, uint32_t rgb);
/* xy in pixels; parts outside the picture are clipped */
void plan_fill(const plan_pic_t *p, const float *xy, int n, uint32_t rgb);
void plan_stroke(const plan_pic_t *p, const float *xy, int n, bool closed, float width, uint32_t rgb);
