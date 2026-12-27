#include "plan.h"

#include <math.h>
#include <string.h>

/* One caller, the LVGL task: the work areas are static. */
#define MAX_W  2048
#define SUB    4                /* scanlines per pixel row */
static float s_cov[MAX_W + 2];
static struct { float x; int8_t dir; } s_hit[PLAN_MAX_FLAT];

int plan_flatten(const int16_t *pts, const uint8_t *sm, int n, bool closed, float *out)
{
    int k = 0;
    if (n < 1) return 0;
#define P(i, c) ((float)pts[2 * ((((i) % n) + n) % n) + (c)])
#define SMOOTH(i) (sm[(i) % n] && (closed || ((i) > 0 && (i) < n - 1)))
    out[k++] = P(0, 0);
    out[k++] = P(0, 1);
    for (int i = 0; i < (closed ? n : n - 1); i++) {
        bool a = SMOOTH(i), b = SMOOTH(i + 1);
        int steps = a || b ? 8 : 1;
        if (k + 2 * steps > 2 * PLAN_MAX_FLAT) break;
        for (int q = 1; q <= steps; q++) {
            float t = (float)q / steps, h1 = t * t * t - 2 * t * t + t, h2 = 3 * t * t - 2 * t * t * t, h3 = t * t * t - t * t;
            for (int c = 0; c < 2; c++) {
                float p0 = P(i, c), p1 = P(i + 1, c);
                float m0 = a ? (p1 - P(i - 1, c)) / 2 : p1 - p0, m1 = b ? (P(i + 2, c) - p0) / 2 : p1 - p0;
                out[k++] = steps == 1 ? p1 : p0 * (1 - h2) + p1 * h2 + m0 * h1 + m1 * h3;
            }
        }
    }
#undef P
#undef SMOOTH
    return k / 2;
}

void plan_clear(const plan_pic_t *p, uint32_t rgb)
{
    for (int y = 0; y < p->h; y++) {
        uint8_t *q = p->px + (size_t)y * p->stride;
        for (int x = 0; x < p->w; x++, q += 3) { q[0] = rgb; q[1] = rgb >> 8; q[2] = rgb >> 16; }
    }
}

static void blend(uint8_t *q, float cov, uint32_t rgb)
{
    int a = (int)(cov * 256 + 0.5f);
    if (a <= 0) return;
    if (a > 256) a = 256;
    for (int c = 0; c < 3; c++) q[c] += (((int)(rgb >> (8 * c) & 0xFF) - q[c]) * a) >> 8;
}

/* add the part of [x0, x1) that covers each pixel of a row */
static void span(int w, float x0, float x1, float weight)
{
    if (x0 < 0) x0 = 0;
    if (x1 > w) x1 = w;
    if (!(x1 > x0)) return;
    int a = (int)x0, b = (int)x1;
    if (a == b) { s_cov[a] += (x1 - x0) * weight; return; }
    s_cov[a] += (a + 1 - x0) * weight;
    for (int x = a + 1; x < b; x++) s_cov[x] += weight;
    s_cov[b] += (x1 - b) * weight;
}

static bool usable(const plan_pic_t *p, const float *xy, int n)
{
    if (!p->px || p->w < 1 || p->h < 1 || p->w > MAX_W || n < 1 || n > PLAN_MAX_FLAT) return false;
    for (int i = 0; i < 2 * n; i++) if (!isfinite(xy[i]) || fabsf(xy[i]) > 1e6f) return false;
    return true;
}

void plan_fill(const plan_pic_t *p, const float *xy, int n, uint32_t rgb)
{
    if (n < 3 || !usable(p, xy, n)) return;
    float top = xy[1], bot = xy[1];
    for (int i = 1; i < n; i++) { top = fminf(top, xy[2 * i + 1]); bot = fmaxf(bot, xy[2 * i + 1]); }
    int y0 = top < 0 ? 0 : (int)top, y1 = bot > p->h ? p->h : (int)ceilf(bot);
    for (int y = y0; y < y1; y++) {
        memset(s_cov, 0, (p->w + 1) * sizeof(float));
        for (int s = 0; s < SUB; s++) {
            float sy = y + (s + 0.5f) / SUB;
            int k = 0;
            for (int i = 0; i < n; i++) {
                const float *a = &xy[2 * i], *b = &xy[2 * ((i + 1) % n)];
                if ((a[1] <= sy) == (b[1] <= sy)) continue;
                float x = a[0] + (sy - a[1]) * (b[0] - a[0]) / (b[1] - a[1]);
                int j = k++;
                for (; j > 0 && s_hit[j - 1].x > x; j--) s_hit[j] = s_hit[j - 1];
                s_hit[j].x = x;
                s_hit[j].dir = b[1] > a[1] ? 1 : -1;
            }
            int wind = 0;
            for (int i = 0; i + 1 < k; i++) {
                wind += s_hit[i].dir;
                if (wind) span(p->w, s_hit[i].x, s_hit[i + 1].x, 1.0f / SUB);
            }
        }
        uint8_t *q = p->px + (size_t)y * p->stride;
        for (int x = 0; x < p->w; x++, q += 3) if (s_cov[x] > 0) blend(q, s_cov[x], rgb);
    }
}

/* How much of a pixel a round-ended segment of half width r covers */
static float capsule(float px, float py, const float *a, const float *b, float r)
{
    float dx = b[0] - a[0], dy = b[1] - a[1], l = dx * dx + dy * dy;
    float t = l > 0 ? ((px - a[0]) * dx + (py - a[1]) * dy) / l : 0;
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    float ex = px - a[0] - t * dx, ey = py - a[1] - t * dy;
    float c = r + 0.5f - sqrtf(ex * ex + ey * ey);
    return c < 0 ? 0 : c > 1 ? 1 : c;
}

void plan_stroke(const plan_pic_t *p, const float *xy, int n, bool closed, float width, uint32_t rgb)
{
    if (n < 2 || !usable(p, xy, n)) return;
    float r = width < 1 ? 0.5f : width / 2, R = r + 1, top = xy[1], bot = xy[1];
    for (int i = 1; i < n; i++) { top = fminf(top, xy[2 * i + 1]); bot = fmaxf(bot, xy[2 * i + 1]); }
    int y0 = top - R < 0 ? 0 : (int)(top - R), y1 = bot + R > p->h ? p->h : (int)ceilf(bot + R), m = closed ? n : n - 1;
    for (int y = y0; y < y1; y++) {
        memset(s_cov, 0, (p->w + 1) * sizeof(float));
        float cy = y + 0.5f;
        for (int i = 0; i < m; i++) {
            const float *a = &xy[2 * i], *b = &xy[2 * ((i + 1) % n)];
            /* the stretch of the segment within reach of this row, and so its pixels */
            float t0 = 0, t1 = 1, dy = b[1] - a[1];
            if (dy != 0) {
                float u = (cy - R - a[1]) / dy, v = (cy + R - a[1]) / dy;
                t0 = fmaxf(0, fminf(u, v));
                t1 = fminf(1, fmaxf(u, v));
                if (t0 > t1) continue;
            } else if (fabsf(cy - a[1]) > R) continue;
            float xa = a[0] + t0 * (b[0] - a[0]), xb = a[0] + t1 * (b[0] - a[0]);
            float lo = fminf(xa, xb) - R, hi = fmaxf(xa, xb) + R;
            int x0 = lo < 0 ? 0 : (int)lo, x1 = hi > p->w ? p->w : (int)ceilf(hi);
            for (int x = x0; x < x1; x++) {
                float c = capsule(x + 0.5f, cy, a, b, r);
                if (c > s_cov[x]) s_cov[x] = c;   /* a joint is painted once */
            }
        }
        uint8_t *q = p->px + (size_t)y * p->stride;
        for (int x = 0; x < p->w; x++, q += 3) if (s_cov[x] > 0) blend(q, s_cov[x], rgb);
    }
}
