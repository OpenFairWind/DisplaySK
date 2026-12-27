/* Host test for plan.c (the boat's drawings):
   gcc -I../firmware/main test_plan.c ../firmware/main/plan.c -lm && ./a.out */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "plan.h"

#define W 100
#define H 60
static uint8_t mem[W * H * 3 + 64];
static plan_pic_t pic = { mem, W, H, W * 3 };

static uint32_t at(int x, int y) { const uint8_t *p = mem + y * W * 3 + x * 3; return (uint32_t)p[2] << 16 | p[1] << 8 | p[0]; }
static void start(void) { memset(mem, 0xA5, sizeof mem); plan_clear(&pic, 0); }
static void guard(void) { for (size_t i = W * H * 3; i < sizeof mem; i++) assert(mem[i] == 0xA5); }
static double inked(void) { double s = 0; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) s += (at(x, y) & 255) / 255.0; return s; }

int main(void)
{
    static float xy[2 * PLAN_MAX_FLAT];
    /* the same numbers as test.js planFlatten() */
    int16_t p[] = { 0, 0, 100, 0, 100, 50, 0, 50 };
    uint8_t sharp[4] = { 0 }, one[4] = { 0, 1, 0, 0 };
    assert(plan_flatten(p, sharp, 4, true, xy) == 5 && xy[8] == 0 && xy[9] == 0);
    assert(plan_flatten(p, sharp, 4, false, xy) == 4 && xy[6] == 0 && xy[7] == 50);
    int n = plan_flatten(p, one, 4, false, xy);
    assert(n == 18);
    assert(fabs(xy[8] - 56.25) < 1e-3 && fabs(xy[9] + 3.125) < 1e-3);      /* half way to the smooth point */
    assert(fabs(xy[16] - 100) < 1e-3 && fabs(xy[17]) < 1e-3);              /* the curve goes through it */
    assert(plan_flatten(p, one, 0, true, xy) == 0);

    /* a filled box: right colors, right area, nothing outside */
    start();
    float box[] = { 10, 10, 50, 10, 50, 30, 10, 30 };
    plan_fill(&pic, box, 4, 0x1020FF);
    assert(at(30, 20) == 0x1020FF && at(9, 20) == 0 && at(50, 20) == 0 && at(30, 9) == 0 && at(30, 30) == 0);
    start();
    float half[] = { 10.5f, 10, 20.5f, 10, 20.5f, 20, 10.5f, 20 };        /* edges in the middle of a pixel */
    plan_fill(&pic, half, 4, 0xFFFFFF);
    assert(fabs(inked() - 100) < 1 && (at(10, 15) & 255) > 110 && (at(10, 15) & 255) < 145);
    start();                                                                /* a notch stays open */
    float notch[] = { 10, 10, 50, 10, 50, 50, 30, 20, 10, 50 };
    plan_fill(&pic, notch, 5, 0xFFFFFF);
    assert(at(30, 40) == 0 && at(30, 15) == 0xFFFFFF && at(12, 40) != 0);

    /* lines: width, open and closed */
    start();
    plan_stroke(&pic, box, 4, false, 4, 0xFFFFFF);
    assert(at(30, 10) == 0xFFFFFF && at(30, 20) == 0 && at(10, 20) == 0);  /* the last side is open */
    plan_stroke(&pic, box, 4, true, 4, 0xFFFFFF);
    assert(at(10, 20) == 0xFFFFFF);

    /* larger than the picture, outside of it, hostile numbers: clipped, returns, nothing written past the end */
    float big[] = { -5000, -5000, 9000, -5000, 9000, 9000, -5000, 9000 };
    start();
    plan_fill(&pic, big, 4, 0xFFFFFF);
    assert(inked() == W * H);
    start();
    plan_stroke(&pic, big, 4, true, 50, 0xFFFFFF);
    float off[] = { 200, 200, 300, 200, 300, 300 };
    plan_fill(&pic, off, 3, 0xFFFFFF);
    assert(inked() == 0);
    float bad[] = { NAN, 0, 50, INFINITY, 20, 1e30f };
    plan_fill(&pic, bad, 3, 0xFFFFFF);
    plan_stroke(&pic, bad, 3, true, 5, 0xFFFFFF);
    float dot[] = { 20, 20, 20, 20, 20, 20 };
    plan_fill(&pic, dot, 3, 0xFFFFFF);
    plan_stroke(&pic, dot, 3, true, 1e9f, 0xFFFFFF);
    guard();
    printf("plan tests passed\n");
    return 0;
}
