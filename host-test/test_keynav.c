/* keynav.c: arrow-key navigation between rectangles. */
#include <assert.h>
#include <stdio.h>

#include "keynav.h"

#define R(x, y, w, h) { (x), (y), (x) + (w) - 1, (y) + (h) - 1 }

int main(void)
{
    /* nothing to move to */
    assert(keynav_first(NULL, 0) == -1);
    assert(keynav_move(NULL, 0, -1, KN_DOWN) == -1);

    /* a 2x2 grid, listed out of reading order */
    const kn_rect_t g[] = { R(400, 300, 300, 200), R(0, 0, 300, 200), R(400, 0, 300, 200), R(0, 300, 300, 200) };
    assert(keynav_first(g, 4) == 1);                  /* top-left */
    assert(keynav_move(g, 4, -1, KN_RIGHT) == 1);     /* no focus yet: the first */
    assert(keynav_move(g, 4, 1, KN_RIGHT) == 2);
    assert(keynav_move(g, 4, 1, KN_DOWN) == 3);
    assert(keynav_move(g, 4, 2, KN_DOWN) == 0);
    assert(keynav_move(g, 4, 0, KN_LEFT) == 3);
    assert(keynav_move(g, 4, 0, KN_UP) == 2);
    assert(keynav_move(g, 4, 2, KN_RIGHT) == -1);     /* edge: no wrap */
    assert(keynav_move(g, 4, 1, KN_UP) == -1);
    assert(keynav_move(g, 4, 1, KN_LEFT) == -1);

    /* the same row wins over a nearer widget in the next row */
    const kn_rect_t row[] = { R(0, 0, 100, 80), R(900, 0, 100, 80), R(150, 100, 100, 80) };
    assert(keynav_move(row, 3, 0, KN_RIGHT) == 1);
    assert(keynav_move(row, 3, 0, KN_DOWN) == 2);

    /* a tall widget beside short ones is "right", not "down" */
    const kn_rect_t tall[] = { R(0, 0, 200, 100), R(300, 0, 200, 600), R(0, 150, 200, 100) };
    assert(keynav_move(tall, 3, 0, KN_DOWN) == 2);
    assert(keynav_move(tall, 3, 2, KN_RIGHT) == 1);
    assert(keynav_move(tall, 3, 1, KN_LEFT) == 2);    /* both overlap its rows: the nearer centre */

    /* Settings-like: header buttons on the right, a full-width list below */
    const kn_rect_t s[] = {
        R(800, 20, 200, 76),  /* 0 Forget */
        R(1040, 20, 200, 76), /* 1 Close */
        R(1040, 200, 200, 76),/* 2 Server */
        R(24, 320, 1232, 76), /* 3 row 1 */
        R(24, 404, 1232, 76), /* 4 row 2 */
    };
    assert(keynav_move(s, 5, 1, KN_DOWN) == 2);
    assert(keynav_move(s, 5, 2, KN_DOWN) == 3);
    assert(keynav_move(s, 5, 3, KN_DOWN) == 4);
    assert(keynav_move(s, 5, 4, KN_UP) == 3);
    assert(keynav_move(s, 5, 3, KN_UP) == 2);
    assert(keynav_move(s, 5, 0, KN_RIGHT) == 1);
    assert(keynav_move(s, 5, 1, KN_LEFT) == 0);
    assert(keynav_move(s, 5, 4, KN_DOWN) == -1);

    /* huge coordinates do not overflow */
    const kn_rect_t big[] = { R(-2000000000, 0, 10, 10), R(2000000000, 0, 10, 10) };
    assert(keynav_move(big, 2, 0, KN_RIGHT) == 1);
    assert(keynav_move(big, 2, 1, KN_LEFT) == 0);

    printf("test_keynav: all passed\n");
    return 0;
}
