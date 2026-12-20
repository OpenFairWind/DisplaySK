#pragma once
/* Arrow-key navigation between rectangles on the screen (page widgets in view
   mode, buttons and text fields in Settings). Pure logic, host-tested
   (host-test/test_keynav.c). */
#include <stdint.h>

typedef struct { int32_t x1, y1, x2, y2; } kn_rect_t;   /* inclusive corners */

typedef enum { KN_UP, KN_DOWN, KN_LEFT, KN_RIGHT } kn_dir_t;

/* The rectangle to move to from r[cur] in direction dir: the nearest one that
   lies that way, preferring the same row (left/right) or column (up/down).
   -1 when there is none (no wrap). cur < 0 or >= n: keynav_first(). */
int keynav_move(const kn_rect_t *r, int n, int cur, kn_dir_t dir);

/* The top-left rectangle (smallest top, then smallest left); -1 when n <= 0. */
int keynav_first(const kn_rect_t *r, int n);
