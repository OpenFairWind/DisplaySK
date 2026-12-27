/*
 * Drawn widgets (widgets.h). Everything here is lines, arcs, triangles, rectangles
 * and text drawn in LV_EVENT_DRAW_MAIN from wgt_t.d, a snapshot wgt_update() fills.
 *
 * Angles: LVGL's, in degrees, clockwise from 3 o'clock. "up" is -90.
 */
#include "widgets.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "plan.h"
#include "src/lvgl_private.h"   /* lv_image_cache_drop(): not in lvgl.h in 9.6 */

LV_FONT_DECLARE(font_value_220);
LV_FONT_DECLARE(font_value_160);
LV_FONT_DECLARE(font_value_120);
LV_FONT_DECLARE(font_value_80);

#define NVAL     5
#define RAD(a)   ((a) * 0.017453292519943295f)
#define SKY_RGB  0x1C6FB8
#define LAND_RGB 0x7A4A1E
#define DEG      "\xC2\xB0"

/* what is on screen; compared as bytes, so always filled from a zeroed struct */
typedef struct {
    bool ok[NVAL], has[NVAL];     /* value known; path set */
    float v[NVAL];
    int8_t side[NVAL];
    uint8_t zone;
    int8_t cur, level;
    bool run;
    char s[NVAL][32];
    char msg[L_STR];
    char label[L_LABEL];
    uint32_t seq;                 /* graph: changes with every point */
    float lo, hi;
    uint32_t fg, dim, line, accent, port, stbd, warn, bg, panel, sky, land, on;   /* on: text on the accent color */
    uint32_t c0, c1;              /* switch: its colors when off and on */
} snap_t;

struct wgt {
    lv_obj_t *obj;
    wgt_kind_t kind;
    lwidget_t w;                  /* as built: geometry, range, zones */
    lselect_t sel;
    snap_t d;
    int8_t hot;
    int8_t armed;                 /* autopilot: the button that waits for its second tap, -1 = none */
    int64_t armed_at;
    uint16_t npts;
    float *pts;                   /* graph points, oldest first */
    /* what was asked for with a stepper or a dimmer, shown until Signal K says it or WANT_MS pass */
    bool has_want, dragging;
    double want, was;             /* SI; was: the value before, for the keyboard's Esc */
    int64_t want_at;
    int ntabs;
    char (*tab)[L_TITLE];
    /* the drawing of a boat, painted when a light changes */
    lv_image_dsc_t img;
    uint8_t *pic;
    bool no_pic;                  /* no memory for it */
    int nwords;
    struct word { int16_t x, y; uint8_t font, align; uint32_t rgb; char t[L_TITLE]; } *words;
};
#define WANT_MS 2000

typedef struct { lv_layer_t *layer; int x, y, w, h; } box_t;

/* ------------------------------------------------------------- drawing -- */

static lv_color_t rgb(uint32_t c) { return lv_color_hex(c); }

static void line(const box_t *b, float x1, float y1, float x2, float y2, uint32_t c, int width, lv_opa_t opa)
{
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.p1.x = lroundf(x1); d.p1.y = lroundf(y1);
    d.p2.x = lroundf(x2); d.p2.y = lroundf(y2);
    d.color = rgb(c);
    d.width = width;
    d.opa = opa;
    d.round_start = d.round_end = width > 2;
    lv_draw_line(b->layer, &d);
}

static void arc(const box_t *b, float cx, float cy, float r, float a0, float a1, uint32_t c, int width)
{
    if (r < 1 || a1 - a0 < 0.5f) return;
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = lroundf(cx); d.center.y = lroundf(cy);
    d.radius = (uint16_t)r;
    d.width = width;
    d.color = rgb(c);
    if (a1 - a0 >= 360) { d.start_angle = 0; d.end_angle = 360; }
    else {
        while (a0 < 0) { a0 += 360; a1 += 360; }
        while (a0 >= 360) { a0 -= 360; a1 -= 360; }
        d.start_angle = lroundf(a0);
        d.end_angle = lroundf(a1);
    }
    lv_draw_arc(b->layer, &d);
}

static void tri(const box_t *b, float x1, float y1, float x2, float y2, float x3, float y3, uint32_t c)
{
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.p[0].x = lroundf(x1); d.p[0].y = lroundf(y1);
    d.p[1].x = lroundf(x2); d.p[1].y = lroundf(y2);
    d.p[2].x = lroundf(x3); d.p[2].y = lroundf(y3);
    d.color = rgb(c);
    lv_draw_triangle(b->layer, &d);
}

static void rect(const box_t *b, float x, float y, float w, float h, uint32_t c, lv_opa_t opa, int radius, int border, uint32_t bc)
{
    if (w < 1 || h < 1) return;
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = rgb(c);
    d.bg_opa = opa;
    d.radius = radius;
    d.border_width = border;
    d.border_color = rgb(bc);
    lv_area_t a = { lroundf(x), lroundf(y), lroundf(x + w) - 1, lroundf(y + h) - 1 };
    lv_draw_rect(b->layer, &d, &a);
}

/* a triangle on the ring of a dial: tip at radius rt, base at rb, half as wide as hw px */
static void pointer(const box_t *b, float cx, float cy, float a, float rt, float rb, float hw, uint32_t c)
{
    float s = sinf(RAD(a)), k = cosf(RAD(a));
    tri(b, cx + rt * k, cy + rt * s, cx + rb * k - hw * s, cy + rb * s + hw * k, cx + rb * k + hw * s, cy + rb * s - hw * k, c);
}

static int text_w(const char *t, const lv_font_t *f)
{
    lv_point_t p;
    lv_text_get_size(&p, t, f, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    return p.x;
}

/* al: 0 left, 1 centre, 2 right of x; y is the middle of the line */
static void text(const box_t *b, const char *t, const lv_font_t *f, uint32_t c, float x, float y, int al)
{
    if (!t[0]) return;
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.text = t;
    d.text_local = 1;
    d.font = f;
    d.color = rgb(c);
    int w = text_w(t, f) + 2, h = lv_font_get_line_height(f);
    int x0 = lroundf(al == 0 ? x : al == 1 ? x - w / 2.0f : x - w);
    lv_area_t a = { x0, lroundf(y - h / 2.0f), x0 + w - 1, 0 };
    a.y2 = a.y1 + h - 1;
    lv_draw_label(b->layer, &d, &a);
}

static const lv_font_t *const k_text[] = { &lv_font_montserrat_48, &lv_font_montserrat_40, &lv_font_montserrat_28, &lv_font_montserrat_20 };
static const lv_font_t *const k_num[] = { &font_value_220, &font_value_160, &font_value_120, &font_value_80 };

static const lv_font_t *fit_text(const char *t, int w, int h)
{
    for (int i = 0; i < 3; i++) if (lv_font_get_line_height(k_text[i]) <= h && text_w(t, k_text[i]) <= w) return k_text[i];
    return k_text[3];
}

/* the largest digit font that fits, or a text font when none does or t has other characters */
static const lv_font_t *fit_num(const char *t, int w, int h)
{
    bool num = true;
    for (const char *s = t; *s && num; s++) {
        if ((uint8_t)s[0] == 0xC2 && (uint8_t)s[1] == 0xB0) s++;
        else num = strchr("0123456789.-+ PS:'NEW", *s) != NULL;
    }
    for (int i = 0; num && i < 4; i++) if (lv_font_get_line_height(k_num[i]) <= h && text_w(t, k_num[i]) <= w) return k_num[i];
    return fit_text(t, w, h);
}

static const lv_font_t *label_font(int h)
{
    return h >= 240 ? &lv_font_montserrat_40 : h >= 140 ? &lv_font_montserrat_28 : &lv_font_montserrat_20;
}

static uint32_t side_color(const snap_t *d, int i, uint32_t def)
{
    if (!d->ok[i]) return d->line;
    return d->side[i] < 0 ? d->port : d->side[i] > 0 ? d->stbd : def;
}

static uint32_t zone_color(const snap_t *d, uint8_t z, uint32_t def)
{
    return z == Z_ALARM ? d->port : z == Z_WARN ? d->warn : z == Z_NOMINAL ? d->stbd : def;
}

/* the widget's label, top left; returns the height it takes */
static int head(const wgt_t *g, const box_t *b)
{
    if (!g->d.label[0]) return 0;
    const lv_font_t *f = label_font(g->w.h);
    int h = lv_font_get_line_height(f);
    text(b, g->d.label, f, g->d.dim, b->x, b->y + h / 2.0f, 0);
    return h;
}

/* ------------------------------------------------------------- widgets -- */

static void draw_position(const wgt_t *g, const box_t *b)
{
    int hh = head(g, b), rh = (b->h - hh) / 2;
    const snap_t *d = &g->d;
    /* one size for both: the longitude is the longer */
    const lv_font_t *f = fit_num(d->ok[1] ? d->s[1] : d->s[0], b->w, rh);
    for (int i = 0; i < 2; i++) {
        text(b, d->s[i], f, d->ok[i] ? d->fg : d->line, b->x + b->w / 2.0f, b->y + hh + rh * (i + 0.5f), 1);
    }
}

static void draw_clock(const wgt_t *g, const box_t *b)
{
    int hh = head(g, b), h = b->h - hh;
    const snap_t *d = &g->d;
    uint32_t c = d->ok[0] ? d->fg : d->line;
    float cx = b->x + b->w / 2.0f, y = b->y + hh;
    if (g->w.clock_fmt == CF_DATE) { text(b, d->s[1], fit_text(d->s[1], b->w, h), c, cx, y + h / 2.0f, 1); return; }
    int dh = 0;
    if (g->w.clock_fmt == CF_DATETIME && d->ok[0]) {
        const lv_font_t *f = fit_text(d->s[1], b->w, h / 3);
        dh = lv_font_get_line_height(f);
        text(b, d->s[1], f, d->dim, cx, b->y + b->h - dh / 2.0f, 1);
    }
    text(b, d->s[0], fit_num(d->s[0], b->w, h - dh), c, cx, y + (h - dh) / 2.0f, 1);
}

/* text inside a ring of radius r, at angle a: as far out as its size allows */
static void ring_text(const box_t *b, const char *t, const lv_font_t *f, uint32_t c, float cx, float cy, float r, float a)
{
    float s = sinf(RAD(a)), k = cosf(RAD(a));
    float rr = r - fabsf(k) * text_w(t, f) * 0.5f - fabsf(s) * lv_font_get_line_height(f) * 0.42f - 6;
    text(b, t, f, c, cx + rr * k, cy + rr * s, 1);
}

/* a ring with a tick every 10 degrees; off turns it */
static void ring(const box_t *b, const snap_t *d, float cx, float cy, float r, float off)
{
    arc(b, cx, cy, r, 0, 360, d->line, 4);
    for (int a = 0; a < 360; a += 10) {
        bool major = a % 30 == 0;
        float t = RAD(a + off - 90), s = sinf(t), k = cosf(t), len = major ? r / 8 : r / 16;
        line(b, cx + (r - 4) * k, cy + (r - 4) * s, cx + (r - 4 - len) * k, cy + (r - 4 - len) * s, major ? d->fg : d->dim, major ? 5 : 2, LV_OPA_COVER);
    }
}

static void draw_compass(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    float r = (b->w < b->h ? b->w : b->h) / 2.0f, cx = b->x + b->w / 2.0f, cy = b->y + b->h / 2.0f;
    float hdg = d->ok[0] ? d->v[0] : 0;
    r -= 2;
    if (d->label[0]) text(b, d->label, label_font(b->h / 2), d->dim, b->x, b->y + 16, 0);
    ring(b, d, cx, cy, r, -hdg);
    static const char *const card[12] = { "N", "30", "60", "E", "120", "150", "S", "210", "240", "W", "300", "330" };
    const lv_font_t *fl = r >= 220 ? &lv_font_montserrat_40 : r >= 130 ? &lv_font_montserrat_28 : &lv_font_montserrat_20;
    for (int i = 0; i < 12; i++) {
        bool cardinal = i % 3 == 0;
        if (!cardinal && r < 130) continue;
        ring_text(b, card[i], cardinal ? fl : (r >= 220 ? &lv_font_montserrat_28 : &lv_font_montserrat_20),
             !d->ok[0] ? d->line : i == 0 ? d->port : cardinal ? d->fg : d->dim, cx, cy, r * 0.875f - 4, i * 30 - hdg - 90);
    }
    if (d->ok[0] && d->ok[1]) pointer(b, cx, cy, d->v[1] - hdg - 90, r * 0.97f, r * 0.82f, r * 0.07f, d->accent);
    if (d->ok[0] && d->ok[2]) pointer(b, cx, cy, d->v[2] - hdg - 90, r * 0.97f, r * 0.82f, r * 0.07f, d->stbd);
    pointer(b, cx, cy, -90, r * 0.84f, r, r * 0.08f, d->ok[0] ? d->fg : d->line);   /* the lubber line */
    const lv_font_t *f = fit_num("000" DEG, (int)(r * 0.95f), (int)(r * 0.75f));
    text(b, d->s[0], f, d->ok[0] ? d->fg : d->line, cx, cy, 1);
}

/* label over value in a corner of a round widget, in the room the circle leaves */
static void corner(const wgt_t *g, const box_t *b, float cy, float r, int i, const char *label, bool right, bool bottom)
{
    const snap_t *d = &g->d;
    if (!d->has[i]) return;
    static const lv_font_t *const fs[] = { &lv_font_montserrat_48, &lv_font_montserrat_40, &lv_font_montserrat_28, &lv_font_montserrat_20 };
    const lv_font_t *f = fs[3];
    int lh = lv_font_get_line_height(fs[3]);
    for (int k = 0; k < 4; k++) {
        int hh = lh + lv_font_get_line_height(fs[k]);
        float dy = bottom ? b->y + b->h - hh - cy : cy - (b->y + hh);
        float room = b->w / 2.0f - (dy >= r ? 0 : dy <= 0 ? r : sqrtf(r * r - dy * dy));
        if (text_w(d->s[i], fs[k]) + 6 <= room) { f = fs[k]; break; }
    }
    int vh = lv_font_get_line_height(f);
    float x = right ? b->x + b->w : b->x, y = bottom ? b->y + b->h - lh - vh : b->y;
    text(b, label, fs[3], d->dim, x, y + lh / 2.0f, right ? 2 : 0);
    text(b, d->s[i], f, side_color(d, i, d->fg), x, y + lh + vh / 2.0f, right ? 2 : 0);
}

static void draw_wind(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    float r = (b->w < b->h ? b->w : b->h) / 2.0f - 2, cx = b->x + b->w / 2.0f, cy = b->y + b->h / 2.0f;
    if (g->w.tack) {   /* close-hauled: +-20 degrees around the tacking angle */
        float t0 = g->w.tack - 20 < 0 ? 0 : g->w.tack - 20, t1 = g->w.tack + 20;
        arc(b, cx, cy, r, -90 - t1, -90 - t0, d->port, (int)(r / 9));
        arc(b, cx, cy, r, -90 + t0, -90 + t1, d->stbd, (int)(r / 9));
    }
    ring(b, d, cx, cy, r, 0);
    if (r >= 130) {
        const lv_font_t *fl = r >= 220 ? &lv_font_montserrat_28 : &lv_font_montserrat_20;
        for (int a = 30; a < 360; a += 30) {
            char t[12];
            snprintf(t, sizeof t, "%d", a > 180 ? 360 - a : a);
            ring_text(b, t, fl, d->dim, cx, cy, r * 0.875f - 4, a - 90);
        }
    }
    const lv_font_t *fa = r >= 180 ? &lv_font_montserrat_28 : &lv_font_montserrat_20;
    /* true wind under apparent */
    for (int k = 1; k >= 0; k--) {
        int i = k ? 1 + PX_TWA : 0;
        if (!d->ok[i]) continue;
        float a = d->v[i] - 90, hw = r * (k ? 0.10f : 0.13f);
        pointer(b, cx, cy, a, r * (k ? 0.64f : 0.55f), r * 0.98f, hw, k ? d->accent : d->fg);
        if (r >= 100) text(b, k ? "T" : "A", fa, k ? d->on : d->bg, cx + r * 0.87f * cosf(RAD(a)), cy + r * 0.87f * sinf(RAD(a)), 1);
    }
    /* the middle: apparent wind speed, or the angle when there is no speed path */
    int m = d->has[1 + PX_AWS] ? 1 + PX_AWS : 0;
    const lv_font_t *f = fit_num(strlen(d->s[m]) < 4 ? "00.0" : d->s[m], (int)(r * 0.96f), (int)(r * 0.6f));
    text(b, d->s[m], f, side_color(d, m, d->fg), cx, cy, 1);
    char lab[24];
    snprintf(lab, sizeof lab, m ? "AWS %s" : "AWA", unit_label((unit_t)g->w.unit));
    text(b, lab, r >= 220 ? &lv_font_montserrat_28 : &lv_font_montserrat_20, d->dim, cx, cy + r * 0.32f, 1);
    if (m) corner(g, b, cy, r, 0, "AWA", false, false);
    corner(g, b, cy, r, 1 + PX_TWA, "TWA", true, false);
    corner(g, b, cy, r, 1 + PX_TWS, "TWS", false, true);
    corner(g, b, cy, r, 1 + PX_HDG, "HDG", true, true);
}

/* zones of the widget as arcs: a(v) = a0 + (v - lo) / (hi - lo) * sweep */
static void zone_arcs(const wgt_t *g, const box_t *b, float cx, float cy, float r, int width, float lo, float hi, float a0, float sweep)
{
    for (int z = Z_NOMINAL; z <= Z_ALARM; z++) {   /* the most severe on top */
        for (int i = 0; i < g->w.nzones; i++) {
            if (g->w.zones[i].state != z) continue;
            float f0 = (g->w.zones[i].lo - lo) / (hi - lo), f1 = (g->w.zones[i].hi - lo) / (hi - lo);
            f0 = f0 > 0 ? f0 : 0; f1 = f1 < 1 ? f1 : 1;
            if (f1 <= f0) continue;
            float x = a0 + f0 * sweep, y = a0 + f1 * sweep;
            arc(b, cx, cy, r, x < y ? x : y, x < y ? y : x, zone_color(&g->d, z, 0), width);
        }
    }
}

static void draw_heel(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    int hh = head(g, b);
    float max = g->w.max, v = d->ok[0] ? d->v[0] : 0;
    int fine = b->h >= 260 ? 54 : 0;   /* the +-5 degree level, for trimming */
    float r = b->w / 1.8f, room = b->h - hh - fine - 10;
    if (r > room) r = room;
    float cx = b->x + b->w / 2.0f, cy = b->y + b->h - 4 - r - (room - r) / 2;
    if (fine) {
        float fw = b->w * 0.42f, fy = b->y + hh + 30 + (room - r) / 4, fx = v / 5;
        rect(b, cx - fw, fy - 5, 2 * fw, 10, d->line, LV_OPA_COVER, 5, 0, 0);
        for (int i = -5; i <= 5; i++) line(b, cx + i * fw / 5, fy - (i % 5 ? 9 : 16), cx + i * fw / 5, fy + (i % 5 ? 9 : 16), d->dim, i % 5 ? 2 : 4, LV_OPA_COVER);
        fx = fx < -1 ? -1 : fx > 1 ? 1 : fx;
        if (d->ok[0]) rect(b, cx + fx * fw - 13, fy - 13, 26, 26, side_color(d, 0, d->fg), LV_OPA_COVER, 13, 0, 0);
    }
    /* a clinometer: 0 at the bottom, starboard to the right, 60 degrees of arc each way */
    int band = (int)(r / 14) + 4;
    arc(b, cx, cy, r, 90, 150, d->port, band);
    arc(b, cx, cy, r, 30, 90, d->stbd, band);
    if (g->w.nzones) zone_arcs(g, b, cx, cy, r - band - 3, band, -max, max, 150, -120);
    int step = max <= 15 ? 5 : max <= 50 ? 10 : 30;
    const lv_font_t *fl = r >= 220 ? &lv_font_montserrat_28 : &lv_font_montserrat_20;
    float in = r - band * (g->w.nzones ? 2 : 1) - 6;
    for (int t = -(int)max / step * step; t <= max; t += step) {
        float a = RAD(90 - t / max * 60), s = sinf(a), k = cosf(a);
        line(b, cx + in * k, cy + in * s, cx + (in - r / 14) * k, cy + (in - r / 14) * s, d->fg, 4, LV_OPA_COVER);
        char num[12];
        snprintf(num, sizeof num, "%d", t < 0 ? -t : t);
        float rr = in - r / 14 - lv_font_get_line_height(fl) * 0.6f;
        text(b, num, fl, d->dim, cx + rr * k, cy + rr * s, 1);
    }
    if (d->ok[0]) {
        float c = v < -max ? -max : v > max ? max : v;
        pointer(b, cx, cy, 90 - c / max * 60, r, r * 0.74f, r * 0.055f, d->fg);
    }
    const lv_font_t *f = fit_num("00" DEG "S", (int)(r * 0.9f), (int)(r * 0.5f));
    text(b, d->s[0], f, d->zone >= Z_WARN ? zone_color(d, d->zone, d->fg) : side_color(d, 0, d->fg), cx, cy + r * 0.3f, 1);
}

static void draw_horizon(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    float r = (b->w < b->h ? b->w : b->h) / 2.0f - 2, cx = b->x + b->w / 2.0f, cy = b->y + b->h / 2.0f;
    bool ok = d->ok[0] || d->ok[1];
    if (!ok) {
        arc(b, cx, cy, r, 0, 360, d->line, 6);
        text(b, "--", fit_num("--", (int)r, (int)r), d->line, cx, cy, 1);
    } else {
        /* the disc is sky; the land is the segment under a chord. Starboard down: the
           horizon turns counter-clockwise. Bow up: it sinks. 30 degrees of pitch to the rim. */
        float roll = d->ok[0] ? d->v[0] : 0, pitch = d->ok[1] ? d->v[1] : 0;
        float px = r / 30, p = pitch * px, lim = r * 0.92f;
        p = p > lim ? lim : p < -lim ? -lim : p;
        float s = sinf(RAD(-roll)), k = cosf(RAD(-roll));      /* along the horizon: (k, s); down: (-s, k) */
        float half = acosf(p / r) * 57.29578f;                 /* chord ends at 90 - roll -+ half */
        float a0 = 90 - roll - half, a1 = 90 - roll + half;
        arc(b, cx, cy, r, 0, 360, d->sky, (int)r + 1);
        arc(b, cx, cy, r, a0, a1, d->land, (int)r + 1);
        tri(b, cx, cy, cx + r * cosf(RAD(a0)), cy + r * sinf(RAD(a0)), cx + r * cosf(RAD(a1)), cy + r * sinf(RAD(a1)), p >= 0 ? d->sky : d->land);
        float hx = cx - s * p, hy = cy + k * p, hl = sqrtf(r * r - p * p);
        line(b, hx - k * hl, hy - s * hl, hx + k * hl, hy + s * hl, d->fg, 4, LV_OPA_COVER);
        for (int t = -20; t <= 20; t += 5) {                   /* pitch ladder */
            float q = p - t * px, l = r * (t % 10 ? 0.12f : 0.24f);
            if (t == 0 || q * q + l * l > r * r * 0.6f) continue;
            line(b, cx - s * q - k * l, cy + k * q - s * l, cx - s * q + k * l, cy + k * q + s * l, d->fg, 3, LV_OPA_COVER);
        }
        arc(b, cx, cy, r, 0, 360, d->line, 6);
        for (int t = -60; t <= 60; t += 10) {                  /* heel scale, fixed to the boat */
            float a = RAD(t - 90), l = t % 30 ? r * 0.06f : r * 0.11f;
            line(b, cx + (r - 6) * cosf(a), cy + (r - 6) * sinf(a), cx + (r - 6 - l) * cosf(a), cy + (r - 6 - l) * sinf(a), d->fg, 3, LV_OPA_COVER);
        }
        pointer(b, cx, cy, -90 - roll, r * 0.88f, r * 0.76f, r * 0.05f, d->warn);
        line(b, cx - r * 0.42f, cy, cx - r * 0.14f, cy, d->warn, 8, LV_OPA_COVER);   /* the boat */
        line(b, cx + r * 0.14f, cy, cx + r * 0.42f, cy, d->warn, 8, LV_OPA_COVER);
        rect(b, cx - 6, cy - 6, 12, 12, d->warn, LV_OPA_COVER, 6, 0, 0);
    }
    if (d->label[0]) text(b, d->label, label_font(b->h / 2), d->dim, b->x, b->y + 16, 0);
    corner(g, b, cy, r, 0, "HEEL", false, true);
    corner(g, b, cy, r, 1, "PITCH", true, true);
}

/* the points of a graph as a line in a box; breaks where there was no data or an angle wraps */
static void plot(const wgt_t *g, const box_t *b, float x, float y, float w, float h, float lo, float hi, uint32_t c, int width)
{
    float px = 0, py = 0, pv = NAN;
    bool wrap = g->w.unit == U_ANGLE || g->w.unit == U_BEARING;
    for (int i = 0; i < g->npts; i++) {
        float v = g->pts[i];
        if (!isfinite(v)) { pv = NAN; continue; }
        float f = (v - lo) / (hi - lo);
        f = f < 0 ? 0 : f > 1 ? 1 : f;
        float nx = x + w * (L_HIST_N - g->npts + i) / (L_HIST_N - 1.0f), ny = y + h * (1 - f);
        if (isfinite(pv) && !(wrap && fabsf(v - pv) > 180)) line(b, px, py, nx, ny, c, width, LV_OPA_COVER);
        px = nx; py = ny; pv = v;
    }
}

static void draw_graph(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    const lv_font_t *f = label_font(g->w.h), *fs = &lv_font_montserrat_20;
    int hh = lv_font_get_line_height(f) + 6, fh = lv_font_get_line_height(fs);
    char t[48];
    const char *ul = unit_label((unit_t)g->w.unit);
    snprintf(t, sizeof t, "%s%s%s", d->label, ul[0] && d->label[0] ? "  " : "", ul);
    text(b, t, f, d->dim, b->x, b->y + hh / 2.0f - 3, 0);
    text(b, d->s[0], f, d->zone >= Z_WARN ? zone_color(d, d->zone, d->fg) : side_color(d, 0, d->fg), b->x + b->w, b->y + hh / 2.0f - 3, 2);
    char lo[32], hi[32];
    snprintf(lo, sizeof lo, "%.*f", g->w.dec, (double)d->lo);
    snprintf(hi, sizeof hi, "%.*f", g->w.dec, (double)d->hi);
    int lw = text_w(lo, fs), lw2 = text_w(hi, fs), foot = b->h >= 180 ? fh + 4 : 0;
    if (lw2 > lw) lw = lw2;
    float x = b->x + lw + 12, y = b->y + hh + 4, w = b->x + b->w - x - 4, h = b->y + b->h - y - foot - 4;
    if (w < 20 || h < 20) return;
    for (int z = Z_NOMINAL; z <= Z_ALARM; z++) {
        for (int i = 0; i < g->w.nzones; i++) {
            if (g->w.zones[i].state != z) continue;
            float a = (g->w.zones[i].lo - d->lo) / (d->hi - d->lo), e = (g->w.zones[i].hi - d->lo) / (d->hi - d->lo);
            a = a > 0 ? a : 0; e = e < 1 ? e : 1;
            if (e > a) rect(b, x, y + h * (1 - e), w, h * (e - a), zone_color(d, z, 0), LV_OPA_30, 0, 0, 0);
        }
    }
    for (int i = 0; i <= 2; i++) line(b, x, y + h * i / 2, x + w, y + h * i / 2, d->line, 2, LV_OPA_COVER);
    text(b, hi, fs, d->dim, x - 10, y + fh / 2.0f - 4, 2);
    text(b, lo, fs, d->dim, x - 10, y + h - fh / 2.0f + 4, 2);
    if (foot) {
        snprintf(t, sizeof t, "-%g min", (double)g->w.mins);
        text(b, t, fs, d->dim, x, b->y + b->h - fh / 2.0f, 0);
        text(b, "now", fs, d->dim, x + w, b->y + b->h - fh / 2.0f, 2);
    }
    plot(g, b, x, y, w, h, d->lo, d->hi, d->accent, 4);
}

static float pilot_row(const wgt_t *g, const box_t *b)   /* height of its rows of buttons */
{
    float h = b->h * (g->w.tacks ? 0.16f : 0.2f);
    return h < 40 ? 40 : h > 110 ? 110 : h;
}

/* where button i is */
static void button_box(const wgt_t *g, const box_t *b, int i, float *x, float *y, float *w, float *h)
{
    int n = wgt_buttons(g);
    float gap = 10;
    float top = b->y, hh = b->h;
    bool column;
    if (g->w.type == WT_AUTOPILOT) {   /* corrections, tacks, then STANDBY and the modes at the bottom */
        int rows = g->w.tacks ? 3 : 2, modes = g->sel.n, tack0 = AP_MODES + modes, row, col, cols;
        float rh = pilot_row(g, b);
        if (i < AP_STANDBY) { row = 0; col = i; cols = 4; }
        else if (i < tack0) { row = rows - 1; col = i - AP_STANDBY; cols = modes + 1; }
        else { row = 1; col = i - tack0; cols = 2; }
        *w = (b->w - gap * (cols - 1)) / (float)cols;
        *h = rh;
        *x = b->x + col * (*w + gap);
        *y = b->y + b->h - rh * (rows - row) - gap * (rows - row - 1);
        return;
    }
    if (g->w.type == WT_TABS) {
        *w = b->w / (float)n;
        *h = b->h;
        *x = b->x + i * *w;
        *y = b->y;
        return;
    }
    if (g->w.type == WT_STEPPER || g->w.type == WT_DIMMER) {
        int lh = g->d.label[0] ? lv_font_get_line_height(label_font(g->w.h)) + 4 : 0;
        top += lh;
        hh -= lh;
        if (g->w.type == WT_DIMMER && g->w.vert) {   /* the track, and under it the button */
            float bh = hh * 0.2f < 44 ? 44 : hh * 0.2f > 72 ? 72 : hh * 0.2f, tw = b->w > 160 ? 160 : b->w;
            *w = tw;
            *x = b->x + (b->w - tw) / 2;
            *h = i == 0 ? bh : hh - bh - gap;
            *y = i == 0 ? top + hh - bh : top;
            return;
        }
        *h = hh > 110 ? 110 : hh;
        *y = top + (hh - *h) / 2;
        if (g->w.type == WT_STEPPER) {
            *w = *h * 1.2f > b->w * 0.28f ? b->w * 0.28f : *h * 1.2f;
            *x = i == 0 ? b->x : b->x + b->w - *w;
        } else {
            float bw = b->w * 0.28f > 130 ? 130 : b->w * 0.28f;
            *w = i == 0 ? bw : b->w - bw - gap;
            *x = i == 0 ? b->x : b->x + bw + gap;
        }
        return;
    }
    if (g->w.type == WT_TIMER) {
        hh = b->h * 0.3f;
        if (hh < 48) hh = 48;
        if (hh > 110) hh = 110;
        top = b->y + b->h - hh;
        column = false;
    } else {
        int lh = g->d.label[0] ? lv_font_get_line_height(label_font(g->w.h)) + 6 : 0;
        top += lh;
        hh -= lh;
        column = hh > b->w * 0.8f;
        for (int k = 0; k < n && !column; k++) {   /* names too long side by side */
            column = hh / n >= 34 && text_w(g->sel.opt[k], k_text[3]) + 12 > b->w / n;
        }
        if (column) gap = hh / n < 60 ? 4 : 10;
    }
    *w = column ? b->w : (b->w - gap * (n - 1)) / (float)n;
    *h = column ? (hh - gap * (n - 1)) / n : hh;
    *x = column ? b->x : b->x + i * (*w + gap);
    *y = column ? top + i * (*h + gap) : top;
}

static void draw_buttons(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    static const char *const tm[TM_BUTTONS] = { "START", "SYNC", "RESET" };
    int n = wgt_buttons(g);
    float x, y, w, h;
    const lv_font_t *f = k_text[1];
    for (int i = 0; i < n; i++) {   /* one size for all of them */
        const char *t = g->w.type == WT_TIMER ? tm[i] : g->sel.opt[i];
        button_box(g, b, i, &x, &y, &w, &h);
        const lv_font_t *k = fit_text(t, (int)w - 16, (int)h - 4 < lv_font_get_line_height(f) ? (int)h - 4 : lv_font_get_line_height(f));
        if (lv_font_get_line_height(k) < lv_font_get_line_height(f)) f = k;
    }
    for (int i = 0; i < n; i++) {
        bool on = i == d->cur, hot = i == g->hot;
        const char *t = g->w.type == WT_TIMER ? (i == 0 && d->run ? "PAUSE" : tm[i]) : g->sel.opt[i];
        button_box(g, b, i, &x, &y, &w, &h);
        rect(b, x, y, w, h, on ? d->accent : d->panel, LV_OPA_COVER, 14, hot ? 8 : 3, hot ? d->stbd : on ? d->accent : d->line);
        text(b, t, f, on ? d->on : d->fg, x + w / 2, y + h / 2, 1);
    }
}

static void draw_select(const wgt_t *g, const box_t *b)
{
    head(g, b);
    draw_buttons(g, b);
}

static void draw_timer(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    float x, y, w, h;
    int hh = head(g, b);
    button_box(g, b, 0, &x, &y, &w, &h);
    int room = (int)(y - b->y) - hh;
    text(b, d->s[0], fit_num(d->s[0], b->w, room), zone_color(d, d->zone, d->fg), b->x + b->w / 2.0f, b->y + hh + room / 2.0f, 1);
    draw_buttons(g, b);
}

static void draw_pilot(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    static const char *const fix[] = { "-10", "-1", "+1", "+10", "STANDBY" };
    int hh = head(g, b), n = wgt_buttons(g), tack0 = AP_MODES + g->sel.n;
    float x, y, w, h;
    /* the state: green while the pilot steers, dim when it was not confirmed lately */
    const lv_font_t *fl = label_font(g->w.h);
    if (!hh) hh = lv_font_get_line_height(fl);
    text(b, d->s[1], fl, !d->ok[1] ? d->line : d->run ? d->stbd : d->fg, b->x + b->w, b->y + hh / 2.0f, 2);
    /* the number: the target, or the heading in standby; under it the heading or why a command failed */
    button_box(g, b, 0, &x, &y, &w, &h);
    int room = (int)(y - b->y) - hh - 6;
    int fh = room >= 170 ? 48 : room >= 96 ? 28 : 0;
    const lv_font_t *fs = fh == 48 ? k_text[1] : k_text[3];
    int nh = room - 2 * fh;
    float cx = b->x + b->w / 2.0f, top = b->y + hh;
    bool alone = d->msg[0] && !fh;     /* no room for both: the message */
    if (fh) text(b, d->s[2], fs, d->dim, cx, top + fh / 2.0f, 1);
    if (!alone) text(b, d->s[0], fit_num(d->s[0], b->w, nh), side_color(d, 0, d->fg), cx, top + fh + nh / 2.0f, 1);
    if (d->msg[0]) text(b, d->msg, fit_text(d->msg, b->w, fh ? fh : room), d->warn, cx, fh ? y - 6 - fh / 2.0f : top + room / 2.0f, 1);
    else if (fh) text(b, d->s[3], fs, d->dim, cx, y - 6 - fh / 2.0f, 1);

    const lv_font_t *f = k_text[1];
    for (int i = AP_STANDBY; i < n; i++) {   /* one size for the words */
        const char *t = i == AP_STANDBY ? fix[i] : i < tack0 ? g->sel.opt[i - AP_MODES] : i == tack0 ? "TACK PORT" : "TACK STBD";
        button_box(g, b, i, &x, &y, &w, &h);
        const lv_font_t *k = fit_text(t, (int)w - 16, (int)h - 4);
        if (lv_font_get_line_height(k) < lv_font_get_line_height(f)) f = k;
    }
    for (int i = 0; i < n; i++) {
        const char *t = i <= AP_STANDBY ? fix[i] : i < tack0 ? g->sel.opt[i - AP_MODES] : i == tack0 ? "TACK PORT" : "TACK STBD";
        bool armed = i == d->level, on = !armed && i == d->cur, hot = i == g->hot;
        bool off = !d->run && (i < AP_STANDBY || i >= tack0);   /* these need the pilot engaged */
        uint32_t c = armed ? d->bg : on ? d->on : off ? d->line : d->fg;
        uint32_t edge = hot ? d->stbd : armed ? d->warn : i == AP_STANDBY ? d->port : on ? d->accent : d->line;
        if (armed) t = "CONFIRM";
        button_box(g, b, i, &x, &y, &w, &h);
        rect(b, x, y, w, h, armed ? d->warn : on ? d->accent : d->panel, LV_OPA_COVER, 14, hot ? 8 : i == AP_STANDBY ? 5 : 3, edge);
        text(b, t, armed ? fit_text(t, (int)w - 12, (int)h - 4) : i < AP_STANDBY ? fit_text("+10", (int)w - 16, (int)h - 4) : f, c, x + w / 2, y + h / 2, 1);
    }
}

static void draw_bolt(const box_t *b, float x, float m, float u, uint32_t c)
{
    tri(b, x + u * 0.15f, m - u, x - u * 0.45f, m + u * 0.18f, x + u * 0.1f, m + u * 0.18f, c);
    tri(b, x - u * 0.15f, m + u, x + u * 0.45f, m - u * 0.18f, x - u * 0.1f, m - u * 0.18f, c);
}

static void draw_battery(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    int hh = head(g, b), cells = 0;
    for (int i = 1; i < NVAL; i++) cells += d->ok[i];
    int sh = d->msg[0] ? lv_font_get_line_height(k_text[3]) + 4 : 0;   /* "since start" */
    if (b->h - hh - 6 - sh < 60) sh = 0;
    if (sh) text(b, d->msg, k_text[3], d->dim, b->x + b->w / 2.0f, b->y + b->h - sh / 2.0f, 1);
    float h = b->h - hh - 6 - sh, y = b->y + hh + 6;
    int fh = h >= 200 ? 52 : h >= 90 ? 36 : 0;
    int rows = cells > 2 && b->w < 520 ? 2 : 1;
    if (!cells || h - fh * rows < 40) rows = h - fh < 40 ? 0 : (cells > 0);
    float bh = h - fh * rows, nub = b->w * 0.025f + 4, bw = b->w - nub;
    if (bh > bw * 0.6f) bh = bw * 0.6f;
    rect(b, b->x + bw - 2, y + bh * 0.3f, nub, bh * 0.4f, d->line, LV_OPA_COVER, 4, 0, 0);
    rect(b, b->x, y, bw, bh, d->bg, LV_OPA_COVER, 14, 5, d->line);
    float f = d->ok[0] ? d->v[0] / 100 : 0;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    rect(b, b->x + 9, y + 9, (bw - 18) * f, bh - 18, zone_color(d, d->zone, d->stbd), LV_OPA_COVER, 8, 0, 0);
    /* the percentage in the background's color where the charge is behind it: at night all is red */
    const lv_font_t *fp = fit_num(d->s[0], (int)bw - 40, (int)bh - 10);
    lv_area_t clip = b->layer->_clip_area, part = clip;
    int edge = lroundf(b->x + 9 + (bw - 18) * f);
    if (part.x1 < edge) part.x1 = edge;
    b->layer->_clip_area = part;
    bool bolt = d->run && bh >= 40;   /* charging: at the right end, two colors like the text */
    float u = bh * 0.3f > 34 ? 34 : bh * 0.3f, bx = b->x + bw - 16 - u * 0.5f;
    if (part.x1 <= part.x2) {
        text(b, d->s[0], fp, d->ok[0] ? d->fg : d->line, b->x + bw / 2, y + bh / 2, 1);
        if (bolt) draw_bolt(b, bx, y + bh / 2, u, d->warn);
    }
    part = clip;
    if (part.x2 >= edge) part.x2 = edge - 1;
    b->layer->_clip_area = part;
    if (part.x1 <= part.x2) {
        text(b, d->s[0], fp, d->bg, b->x + bw / 2, y + bh / 2, 1);
        if (bolt) draw_bolt(b, bx, y + bh / 2, u, d->bg);
    }
    b->layer->_clip_area = clip;
    if (!rows || !cells) return;
    int per = (cells + rows - 1) / rows, k = 0;
    float cw = b->w / (float)per;
    int fi = fh >= 52 ? 1 : 2;   /* k_text[] */
    for (int i = 1; i < NVAL; i++) while (d->ok[i] && fi < 3 && text_w(d->s[i], k_text[fi]) + 10 > cw) fi++;
    for (int i = 1; i < NVAL && k < per * rows; i++) {
        if (!d->ok[i]) continue;
        text(b, d->s[i], k_text[fi], i == 1 + PX_AMP && d->v[i] > 0 ? d->stbd : d->fg, b->x + cw * (k % per + 0.5f), y + bh + fh * (k / per + 0.5f), 1);
        k++;
    }
}

static void draw_alert(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    bool bad = d->level >= Z_WARN;
    uint32_t c = zone_color(d, bad ? d->level : Z_NONE, d->panel);
    /* on the filled panel the text is the page's background: readable by day and by night */
    uint32_t tc = bad ? d->bg : d->level < 0 ? d->line : d->stbd, lc = bad ? d->bg : d->dim;
    if (bad || g->w.bg.slot == C_NONE) rect(b, b->x, b->y, b->w, b->h, c, LV_OPA_COVER, 14, bad ? 0 : 3, d->line);
    const lv_font_t *fl = label_font(g->w.h);
    int lh = d->label[0] ? lv_font_get_line_height(fl) : 0, pad = 12;
    text(b, d->label, fl, lc, b->x + pad, b->y + pad + lh / 2.0f, 0);
    int room = b->h - 2 * pad - lh, mh = d->msg[0] ? room / 2 : 0;
    const lv_font_t *f = fit_text(d->s[0], b->w - 2 * pad, room - mh);
    text(b, d->s[0], f, tc, b->x + b->w / 2.0f, b->y + pad + lh + (room - mh) / 2.0f, 1);
    if (!mh) return;
    /* the message wraps; smaller when it needs more lines than there is room for */
    const lv_font_t *fm = k_text[3];
    lv_point_t sz = { 0, 0 };
    for (int i = 1; i < 4; i++) {
        lv_text_get_size(&sz, d->msg, k_text[i], 0, 0, b->w - 2 * pad, LV_TEXT_FLAG_NONE);
        fm = k_text[i];
        if (sz.y <= mh) break;
    }
    lv_draw_label_dsc_t l;
    lv_draw_label_dsc_init(&l);
    l.text = d->msg;
    l.text_local = 1;
    l.font = fm;
    l.color = rgb(bad ? d->bg : d->fg);
    l.align = LV_TEXT_ALIGN_CENTER;
    int y = b->y + b->h - pad - mh + (sz.y < mh ? (mh - sz.y) / 2 : 0);
    lv_area_t a = { b->x + pad, y, b->x + b->w - pad - 1, y + sz.y - 1 };
    lv_draw_label(b->layer, &l, &a);
}

static void draw_tabs(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    int n = wgt_buttons(g);
    float x, y, w, h;
    const lv_font_t *f = k_text[1];
    button_box(g, b, 0, &x, &y, &w, &h);
    for (int i = 0; i < n; i++) {
        const lv_font_t *k = fit_text(g->tab[i], (int)w - 12, (int)h - 8);
        if (lv_font_get_line_height(k) < lv_font_get_line_height(f)) f = k;
    }
    line(b, b->x, b->y + b->h - 2, b->x + b->w, b->y + b->h - 2, d->line, 2, LV_OPA_COVER);
    for (int i = 0; i < n; i++) {
        bool on = i == d->cur;
        button_box(g, b, i, &x, &y, &w, &h);
        if (on) rect(b, x + 4, y + h - 6, w - 8, 6, d->accent, LV_OPA_COVER, 3, 0, 0);
        if (i == g->hot) rect(b, x + 2, y, w - 4, h - 8, d->panel, LV_OPA_COVER, 10, 6, d->stbd);
        text(b, g->tab[i], f, on ? d->fg : d->dim, x + w / 2, y + (h - 6) / 2, 1);
    }
}

static void draw_switch(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    bool beside = b->h < 90, on = d->cur == 1;
    float ph, pw, px, py;
    const char *t = d->cur < 0 ? "--" : g->sel.n == 2 ? g->sel.opt[d->cur] : on ? "ON" : "OFF";
    if (beside) {
        ph = b->h > 64 ? 64 : b->h;
        pw = ph * 2.4f > b->w * 0.5f ? b->w * 0.5f : ph * 2.4f;
        if (!d->label[0]) { px = b->x + (b->w - pw) / 2; } else { px = b->x + b->w - pw; }
        py = b->y + (b->h - ph) / 2;
        text(b, d->label, fit_text(d->label, (int)(b->w - pw) - 12, b->h > 34 ? 34 : b->h), d->fg, b->x, b->y + b->h / 2.0f, 0);
    } else {
        int lh = d->label[0] ? (b->h >= 160 ? 40 : 28) : 0;
        text(b, d->label, fit_text(d->label, b->w, lh), d->fg, b->x + b->w / 2.0f, b->y + lh / 2.0f, 1);
        float room = b->h - lh - (lh ? 8 : 0);
        ph = room > 90 ? 90 : room;
        pw = ph * 2.4f > b->w ? b->w : ph * 2.4f;
        px = b->x + (b->w - pw) / 2;
        py = b->y + b->h - room + (room - ph) / 2;
    }
    if (g->w.swatch) {   /* two dots, the chosen one in a ring */
        float r = ph / 2 > pw / 4 - 4 ? pw / 4 - 4 : ph / 2;
        for (int i = 0; i < 2; i++) {
            float cx = px + pw * (i ? 0.75f : 0.25f), cy = py + ph / 2, q = r - 9;
            if (i == d->cur) rect(b, cx - r, cy - r, 2 * r, 2 * r, d->bg, LV_OPA_TRANSP, LV_RADIUS_CIRCLE, 4, d->fg);
            rect(b, cx - q, cy - q, 2 * q, 2 * q, i ? d->c1 : d->c0, LV_OPA_COVER, LV_RADIUS_CIRCLE, 2, d->line);
        }
        return;
    }
    rect(b, px, py, pw, ph, on ? d->c1 : d->c0, LV_OPA_COVER, LV_RADIUS_CIRCLE, 3, on ? d->c1 : d->line);
    float k = ph - 14;
    if (d->cur < 0) { text(b, t, fit_text(t, (int)pw, (int)ph), d->line, px + pw / 2, py + ph / 2, 1); return; }
    rect(b, on ? px + pw - 7 - k : px + 7, py + 7, k, k, on ? d->on : d->dim, LV_OPA_COVER, LV_RADIUS_CIRCLE, 0, 0);
    text(b, t, fit_text(t, (int)(pw - k) - 34, (int)ph - 6), on ? d->on : d->dim, on ? px + (pw - k) / 2 : px + (pw + k) / 2, py + ph / 2, 1);
}

static void draw_stepper(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    float x, y, w, h;
    head(g, b);
    for (int i = 0; i < 2; i++) {
        button_box(g, b, i, &x, &y, &w, &h);
        bool hot = i == g->hot;
        uint32_t c = d->ok[0] ? d->fg : d->line;
        float l = (w < h ? w : h) * 0.22f, cx = x + w / 2, cy = y + h / 2;
        rect(b, x, y, w, h, d->panel, LV_OPA_COVER, 14, hot ? 8 : 3, hot ? d->stbd : d->line);
        line(b, cx - l, cy, cx + l, cy, c, 6, LV_OPA_COVER);
        if (i) line(b, cx, cy - l, cx, cy + l, c, 6, LV_OPA_COVER);
    }
    const char *u = unit_label((unit_t)g->w.unit);
    const lv_font_t *fu = h >= 70 ? k_text[2] : k_text[3];
    int uw = u[0] ? text_w(u, fu) + 8 : 0, room = (int)(b->w - 2 * w) - 20;
    const lv_font_t *f = fit_num(d->s[0], room - uw, (int)h);
    int nw = text_w(d->s[0], f);
    float x0 = b->x + (b->w - nw - uw) / 2.0f, cy = y + h / 2;
    text(b, d->s[0], f, !d->ok[0] ? d->line : d->run ? d->accent : d->fg, x0, cy, 0);
    text(b, u, fu, d->dim, x0 + nw + 8, cy + lv_font_get_line_height(f) * 0.2f, 0);
}

static void draw_dimmer(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    float x, y, w, h;
    bool on = d->cur == 1, hot = g->hot >= 0;
    if (g->w.vert) {
        const lv_font_t *f = b->w < 130 ? k_text[3] : label_font(g->w.h);
        text(b, d->label, fit_text(d->label, b->w, lv_font_get_line_height(f)), d->dim, b->x + b->w / 2.0f, b->y + lv_font_get_line_height(f) / 2.0f, 1);
    } else head(g, b);
    button_box(g, b, 0, &x, &y, &w, &h);
    const char *t = d->cur < 0 ? "--" : on ? "ON" : "OFF";
    rect(b, x, y, w, h, on ? d->accent : d->panel, LV_OPA_COVER, 14, 3, on ? d->accent : d->line);
    text(b, t, fit_text("OFF", (int)w - 12, (int)h - 4), on ? d->on : d->cur < 0 ? d->line : d->fg, x + w / 2, y + h / 2, 1);
    button_box(g, b, 1, &x, &y, &w, &h);
    float f = d->ok[0] ? d->v[0] / 100 : 0;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    rect(b, x, y, w, h, d->panel, LV_OPA_COVER, 14, hot ? 8 : 3, hot ? d->stbd : d->line);
    float iw = w - 16, ih = h - 16;
    uint32_t c = on || g->dragging ? d->accent : d->line;
    if (g->w.vert) rect(b, x + 8, y + 8 + ih * (1 - f), iw, ih * f, c, LV_OPA_COVER, 8, 0, 0);
    else rect(b, x + 8, y + 8, iw * f, ih, c, LV_OPA_COVER, 8, 0, 0);
    text(b, d->s[0], fit_text("100%", (int)w - 16, (int)h - 8), d->ok[0] ? d->fg : d->line, x + w / 2, y + h / 2, 1);
}

static void draw_card(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    int hh = head(g, b), n = g->w.nrows;
    if (hh) hh += 4;
    float rh = (b->h - hh) / (float)n;
    const lv_font_t *f = k_text[0];
    for (int i = 0; i < n; i++) {   /* one size for all of them */
        const lv_font_t *k = fit_text(d->s[i], b->w, (int)rh);
        if (lv_font_get_line_height(k) < lv_font_get_line_height(f)) f = k;
    }
    for (int i = 0; i < n; i++) text(b, d->s[i], f, d->ok[i] ? d->fg : d->line, b->x + b->w / 2.0f, b->y + hh + rh * (i + 0.5f), 1);
}

#define FLOW_GAP 48
static void draw_flow(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    bool vert = g->w.dir >= DIR_UP;
    float r = 7, cx = b->x + b->w / 2.0f, cy = b->y + b->h / 2.0f;
    float len = (vert ? b->h : b->w) - 2 * r - 2, a0 = (vert ? b->y : b->x) + r + 1;
    uint32_t c = d->cur ? d->accent : d->line;
    if (len < 4) return;
    if (vert) line(b, cx, a0, cx, a0 + len, c, 4, LV_OPA_COVER); else line(b, a0, cy, a0 + len, cy, c, 4, LV_OPA_COVER);
    for (int i = 0; i < 2; i++) {
        float p = a0 + (i ? len : 0);
        rect(b, (vert ? cx : p) - r, (vert ? p : cy) - r, 2 * r, 2 * r, c, LV_OPA_COVER, LV_RADIUS_CIRCLE, 0, 0);
    }
    if (!d->cur) return;
    /* the way the arrows go: dir, turned round when the value is negative */
    float way = (g->w.dir == DIR_RIGHT || g->w.dir == DIR_DOWN ? 1 : -1) * d->cur, hw = (vert ? b->w : b->h) / 2.0f;
    if (hw > 11) hw = 11;
    int n = (int)(len / FLOW_GAP) + 1;
    for (int i = 0; i < n; i++) {
        float p = fmodf(i * len / n + d->seq * (len / n) / 5, len);
        if (way < 0) p = len - p;
        p += a0;
        if (p < a0 + 14 || p > a0 + len - 14) continue;
        if (vert) tri(b, cx, p + way * 10, cx - hw, p - way * 8, cx + hw, p - way * 8, d->fg);
        else tri(b, p + way * 10, cy, p - way * 8, cy - hw, p - way * 8, cy + hw, d->fg);
    }
}

static void draw_tank(const wgt_t *g, const box_t *b)
{
    const snap_t *d = &g->d;
    const lv_font_t *fl = label_font(g->w.h);
    int hh = lv_font_get_line_height(fl);
    text(b, d->label, fl, d->dim, b->x, b->y + hh / 2.0f, 0);
    text(b, d->s[0], fl, !d->ok[0] ? d->line : zone_color(d, d->zone >= Z_WARN ? d->zone : Z_NONE, d->fg), b->x + b->w, b->y + hh / 2.0f, 2);
    float y = b->y + hh + 4, room = b->h - hh - 4;
    const lv_font_t *fs = room >= 130 ? k_text[2] : k_text[3];
    int lh = lv_font_get_line_height(fs) + 2;
    bool litres = d->s[1][0] && room >= lh + 12, since = d->msg[0] && room >= lh * (litres ? 2 : 1) + 12;
    float bh = room - lh * (litres + since) - 6;
    if (bh > 48) bh = 48;
    if (litres) { text(b, d->s[1], fs, d->fg, b->x, y + lh / 2.0f, 0); y += lh; }
    float f = d->ok[0] ? d->v[0] / 100 : 0;
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    int r = bh / 2 > 8 ? 8 : (int)(bh / 2);
    rect(b, b->x, y, b->w, bh, d->line, LV_OPA_COVER, r, 0, 0);
    rect(b, b->x, y, b->w * f, bh, zone_color(d, d->zone, d->accent), LV_OPA_COVER, r, 0, 0);
    if (since) text(b, d->msg, fs, d->dim, b->x, y + bh + 4 + lh / 2.0f, 0);
}

static void draw_boat(const wgt_t *g, const box_t *b)
{
    int hh = head(g, b);
    if (!g->pic) { text(b, "--", k_text[0], g->d.line, b->x + b->w / 2.0f, b->y + b->h / 2.0f, 1); return; }
    int w = g->img.header.w, h = g->img.header.h, x = b->x + (b->w - w) / 2, y = b->y + hh + (b->h - hh - h) / 2;
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &g->img;
    lv_area_t a = { x, y, x + w - 1, y + h - 1 };
    lv_draw_image(b->layer, &d, &a);
    for (int i = 0; i < g->nwords; i++) {
        const struct word *q = &g->words[i];
        const lv_font_t *f = q->font >= 48 ? k_text[0] : q->font >= 40 ? k_text[1] : q->font >= 28 ? k_text[2] : k_text[3];
        text(b, q->t, f, q->rgb, x + q->x, y + q->y, q->align);
    }
}

static void draw_bar_zones(const wgt_t *g, const box_t *b)
{
    float lo = g->w.min, hi = g->w.max;
    for (int z = Z_NOMINAL; z <= Z_ALARM; z++) {
        for (int i = 0; i < g->w.nzones; i++) {
            if (g->w.zones[i].state != z) continue;
            float f0 = (g->w.zones[i].lo - lo) / (hi - lo), f1 = (g->w.zones[i].hi - lo) / (hi - lo);
            f0 = f0 > 0 ? f0 : 0; f1 = f1 < 1 ? f1 : 1;
            if (f1 <= f0) continue;
            if (g->w.vert) rect(b, b->x, b->y + b->h * (1 - f1), b->w, b->h * (f1 - f0), zone_color(&g->d, z, 0), LV_OPA_COVER, 0, 0, 0);
            else rect(b, b->x + b->w * f0, b->y, b->w * (f1 - f0), b->h, zone_color(&g->d, z, 0), LV_OPA_COVER, 0, 0, 0);
        }
    }
}

static box_t box_of(const wgt_t *g, lv_layer_t *layer)
{
    lv_area_t a;
    lv_obj_get_coords(g->obj, &a);
    return (box_t){ layer, a.x1, a.y1, lv_area_get_width(&a), lv_area_get_height(&a) };
}

static void draw_cb(lv_event_t *e)
{
    const wgt_t *g = lv_event_get_user_data(e);
    box_t b = box_of(g, lv_event_get_layer(e));
    if (b.w < 6 || b.h < 6) return;
    if (g->kind == WGT_SPARK) {
        /* half accent, half background, but opaque: overlapping line ends would show as dots */
        uint32_t c = ((g->d.accent >> 1) & 0x7F7F7F) + ((g->d.bg >> 1) & 0x7F7F7F);
        if (g->npts > 1) plot(g, &b, b.x, b.y, b.w, b.h, g->d.lo, g->d.hi, c, 4);
        return;
    }
    if (g->kind == WGT_BAR_ZONES) { draw_bar_zones(g, &b); return; }
    if (g->kind == WGT_DIAL_ZONES) {
        float r = (b.w < b.h ? b.w : b.h) / 2.0f;
        zone_arcs(g, &b, b.x + b.w / 2.0f, b.y + b.h / 2.0f, r, (int)(r / 14) + 3, g->w.min, g->w.max, g->w.rot, g->w.sweep);
        return;
    }
    if (g->w.type != WT_FLOW && (b.w < 40 || b.h < 24)) return;
    switch (g->w.type) {
    case WT_POSITION: draw_position(g, &b); break;
    case WT_CLOCK:    draw_clock(g, &b); break;
    case WT_COMPASS:  draw_compass(g, &b); break;
    case WT_WIND:     draw_wind(g, &b); break;
    case WT_HEEL:     draw_heel(g, &b); break;
    case WT_HORIZON:  draw_horizon(g, &b); break;
    case WT_GRAPH:    draw_graph(g, &b); break;
    case WT_SELECT:   draw_select(g, &b); break;
    case WT_TIMER:    draw_timer(g, &b); break;
    case WT_BATTERY:  draw_battery(g, &b); break;
    case WT_ALERT:    draw_alert(g, &b); break;
    case WT_AUTOPILOT: draw_pilot(g, &b); break;
    case WT_TABS:     draw_tabs(g, &b); break;
    case WT_SWITCH:   draw_switch(g, &b); break;
    case WT_DIMMER:   draw_dimmer(g, &b); break;
    case WT_STEPPER:  draw_stepper(g, &b); break;
    case WT_CARD:     draw_card(g, &b); break;
    case WT_FLOW:     draw_flow(g, &b); break;
    case WT_TANK:     draw_tank(g, &b); break;
    case WT_BOAT:     draw_boat(g, &b); break;
    default: break;
    }
}

static void delete_cb(lv_event_t *e)
{
    wgt_t *g = lv_event_get_user_data(e);
    if (g->pic) lv_image_cache_drop(&g->img);
    lv_free(g->pic);
    lv_free(g->words);
    lv_free(g->tab);
    lv_free(g->pts);
    lv_free(g);
}

/* ------------------------------------------------------------ snapshot -- */

/* value i of the snapshot: number, text and side, in unit u */
static void take(snap_t *d, int i, const layout_t *L, int path, int64_t now, unit_t u, int dec, float step)
{
    double si;
    d->has[i] = path >= 0;
    if (!layout_path_num(L, path, now, &si)) { strcpy(d->s[i], "--"); return; }
    double v = unit_to_display(u, si);
    if (!isfinite(v)) { strcpy(d->s[i], "--"); return; }
    d->ok[i] = true;
    d->v[i] = step > 0 ? roundf((float)v / step) * step : (float)v;   /* no redraw for less than this */
    if (d->v[i] == 0) d->v[i] = 0;                                     /* no -0: compared as bytes */
    d->side[i] = (int8_t)unit_format(u, dec, si, d->s[i], sizeof(d->s[i]));
}

static void add_suffix(char *s, size_t n, const char *suffix)
{
    size_t l = strlen(s);
    if (strcmp(s, "--")) snprintf(s + l, n - l, "%s", suffix);
}

/* copy the points and choose the scale */
static void take_graph(wgt_t *g, snap_t *d, const layout_t *L, const lwidget_t *w)
{
    if (w->hist < 0) return;
    const lhist_t *h = &L->hist[w->hist];
    d->seq = (uint32_t)h->next ^ ((uint32_t)h->head << 20) ^ h->n;
    if (d->seq == g->d.seq && g->npts == h->n) { d->lo = g->d.lo; d->hi = g->d.hi; return; }
    float lo = INFINITY, hi = -INFINITY;
    g->npts = g->pts ? h->n : 0;
    for (int i = 0; i < g->npts; i++) {
        float v = g->pts[i] = layout_hist_at(h, i);
        if (!isfinite(v)) continue;
        if (v < lo) lo = v;
        if (v > hi) hi = v;
    }
    if (w->type == WT_GRAPH && w->max > w->min) { d->lo = w->min; d->hi = w->max; return; }
    if (lo > hi) { d->lo = 0; d->hi = 1; return; }
    /* a flat line stays flat: never zoom in further than ten steps of the last decimal */
    float least = 10 * powf(10, -(float)w->dec), pad = (hi - lo) * 0.08f, mid = (lo + hi) / 2;
    if (hi - lo + 2 * pad < least) { lo = mid - least / 2; hi = mid + least / 2; }
    else { lo -= pad; hi += pad; }
    d->lo = lo;
    d->hi = hi;
}

/* "Since start -30%"; the change in display units */
static void since_text(snap_t *d, double v, const char *unit)
{
    char t[24];
    if (!isfinite(v) || fabs(v) > 1e6) return;
    if (fabs(v) < 0.5) strcpy(t, "0");
    else snprintf(t, sizeof t, "%+.0f", v);
    snprintf(d->msg, sizeof d->msg, "Since start %s%s", t, unit);
}

/* The value to show for a stepper or a dimmer: what was asked for, while Signal K does not say it yet. */
static bool wanted(wgt_t *g, int64_t now, bool ok, double *si)
{
    if (!g->has_want) return false;
    if (!g->dragging && (now - g->want_at >= WANT_MS || (ok && fabs(*si - g->want) <= 1e-6 * (1 + fabs(g->want))))) {
        g->has_want = false;
        return false;
    }
    *si = g->want;
    return true;
}

/* Paint a drawing for the size of its widget. Not often: when it is first shown and when a light changes. */
static void paint_plan(wgt_t *g, const layout_t *L, const lwidget_t *w)
{
    static float xy[2 * PLAN_MAX_FLAT];
    const lplan_t *P = &L->plans[w->plan];
    int hh = w->label[0] ? lv_font_get_line_height(label_font(w->h)) : 0;
    float k = w->w / (float)P->w, k2 = (w->h - hh) / (float)P->h;
    if (k2 < k) k = k2;
    int pw = (int)(P->w * k), ph = (int)(P->h * k);
    if (pw < 8 || ph < 8 || pw > 2048 || ph > 2048) { g->no_pic = true; return; }
    if (!g->pic) {
        g->pic = lv_malloc((size_t)pw * ph * 3);
        g->words = lv_malloc_zeroed(sizeof(*g->words) * (P->count ? P->count : 1));
        if (!g->pic || !g->words) {
            lv_free(g->pic);
            g->pic = NULL;
            g->no_pic = true;
            return;
        }
        g->img.header.magic = LV_IMAGE_HEADER_MAGIC;
        g->img.header.cf = LV_COLOR_FORMAT_RGB888;
        g->img.header.w = pw;
        g->img.header.h = ph;
        g->img.header.stride = pw * 3;
        g->img.data_size = (uint32_t)pw * ph * 3;
        g->img.data = g->pic;
    }
    plan_pic_t pic = { g->pic, pw, ph, pw * 3 };
    plan_clear(&pic, layout_color(L, w->bg, C_BG));
    g->nwords = 0;
    for (int i = P->first; i < P->first + P->count; i++) {
        const lshape_t *S = &L->shapes[i];
        const int16_t *pts = &L->pts[2 * S->first];
        bool on = layout_switch(L, NULL, S->state) == 1;
        if (S->kind == SH_TEXT) {
            struct word *q = &g->words[g->nwords++];
            q->x = (int16_t)(pts[0] * k);
            q->y = (int16_t)(pts[1] * k);
            q->font = S->font;
            q->align = S->align;
            q->rgb = layout_color(L, on ? S->on : S->fill, C_DIM);
            memcpy(q->t, S->text, sizeof q->t);
            continue;
        }
        int n = plan_flatten(pts, &L->smooth[S->first], S->n, S->kind == SH_POLY, xy);
        for (int j = 0; j < 2 * n; j++) xy[j] *= k;
        if (S->kind == SH_POLY && (on || S->fill.slot != C_NONE)) plan_fill(&pic, xy, n, layout_color(L, on ? S->on : S->fill, C_ACCENT));
        if (S->kind == SH_LINE) plan_stroke(&pic, xy, n, false, S->sw * k, layout_color(L, on ? S->on : S->stroke, C_FG));
        else if (S->stroke.slot != C_NONE) plan_stroke(&pic, xy, n, true, S->sw * k, layout_color(L, S->stroke, C_FG));
    }
    lv_image_cache_drop(&g->img);
}

/* changes whenever the drawing has to be painted again */
static uint32_t plan_seq(const layout_t *L, const lwidget_t *w)
{
    const lplan_t *P = &L->plans[w->plan];
    uint32_t h = 2166136261u ^ (L->night_mode ? 7 : 3);
    for (int i = P->first; i < P->first + P->count; i++) h = (h ^ (layout_switch(L, NULL, L->shapes[i].state) == 1 ? 2 : 1)) * 16777619u;
    return (h ^ layout_color(L, w->bg, C_BG)) | 1;
}

void wgt_update(wgt_t *g, const layout_t *L, const lwidget_t *w, int64_t now)
{
    if (!g) return;
    static snap_t d;   /* LVGL task only */
    memset(&d, 0, sizeof d);
    d.cur = d.level = -1;
    d.fg = layout_color(L, w->color, C_FG);
    d.dim = layout_slot(L, C_DIM);
    d.line = layout_slot(L, C_LINE);
    d.accent = layout_color(L, g->kind == WGT_WIDGET && w->type != WT_GRAPH ? (lcolor_t){ 0 } : w->color, C_ACCENT);
    d.port = layout_slot(L, C_PORT);
    d.stbd = layout_slot(L, C_STBD);
    d.bg = layout_slot(L, C_BG);
    d.panel = layout_slot(L, C_PANEL);
    d.warn = layout_color(L, (lcolor_t){ C_RGB, L_WARN_RGB }, C_ACCENT);
    d.sky = layout_color(L, (lcolor_t){ C_RGB, SKY_RGB }, C_ACCENT);
    d.land = layout_color(L, (lcolor_t){ C_RGB, LAND_RGB }, C_PANEL);
    if (L->night_mode) d.sky = d.bg;       /* dark sky, dim land */
    d.on = L->night_mode ? d.bg : layout_slot(L, C_FG);
    snprintf(d.label, sizeof d.label, "%s", w->label);
    if (w->type == WT_GRAPH) d.fg = layout_slot(L, C_FG);

    if (g->kind == WGT_SPARK) take_graph(g, &d, L, w);
    else if (g->kind == WGT_WIDGET) switch (w->type) {
    case WT_POSITION: {
        double lat, lon;
        d.ok[0] = layout_path_num(L, w->path, now, &lat);
        d.ok[1] = layout_path_num(L, w->extra[PX_LON], now, &lon);
        layout_coord_text(d.ok[0] ? lat : NAN, false, d.s[0], sizeof d.s[0]);
        layout_coord_text(d.ok[1] ? lon : NAN, true, d.s[1], sizeof d.s[1]);
        for (int i = 0; i < 2; i++) if (d.s[i][0] == '-') d.ok[i] = false;
        break;
    }
    case WT_CLOCK: {
        const lpath_t *p = w->path >= 0 ? &L->paths[w->path] : NULL;
        bool live = p && p->kind == V_STR && p->ts && (L->stale_s <= 0 || now - p->ts <= (int64_t)L->stale_s * 1000);
        d.ok[0] = live && layout_clock_text(p->str, w->tz, (clockfmt_t)w->clock_fmt, d.s[0], sizeof d.s[0], d.s[1], sizeof d.s[1]);
        if (!d.ok[0]) { strcpy(d.s[0], "--"); strcpy(d.s[1], "--"); }
        break;
    }
    case WT_COMPASS:
        take(&d, 0, L, w->path, now, U_BEARING, 0, 0.5f);
        take(&d, 1, L, w->extra[PX_COG], now, U_BEARING, 0, 0.5f);
        take(&d, 2, L, w->extra[PX_WPT], now, U_BEARING, 0, 0.5f);
        break;
    case WT_WIND:
        take(&d, 0, L, w->path, now, U_ANGLE, 0, 0.5f);
        take(&d, 1 + PX_AWS, L, w->extra[PX_AWS], now, (unit_t)w->unit, w->dec, 0);
        take(&d, 1 + PX_TWA, L, w->extra[PX_TWA], now, U_ANGLE, 0, 0.5f);
        take(&d, 1 + PX_TWS, L, w->extra[PX_TWS], now, (unit_t)w->unit, w->dec, 0);
        take(&d, 1 + PX_HDG, L, w->extra[PX_HDG], now, U_BEARING, 0, 0.5f);
        d.v[1 + PX_AWS] = d.v[1 + PX_TWS] = 0;   /* shown as text only */
        break;
    case WT_HEEL:
        take(&d, 0, L, w->path, now, U_ANGLE, 0, 0.1f);
        if (d.ok[0]) d.zone = layout_zone(w, d.v[0]);
        break;
    case WT_HORIZON:
        take(&d, 0, L, w->path, now, U_ANGLE, 0, 0.2f);
        take(&d, 1, L, w->extra[PX_PITCH], now, U_DEG, 0, 0.2f);
        break;
    case WT_GRAPH: {
        take(&d, 0, L, w->path, now, (unit_t)w->unit, w->dec, 0);
        if (d.ok[0]) d.zone = layout_zone(w, d.v[0]);
        d.v[0] = 0;
        take_graph(g, &d, L, w);
        break;
    }
    case WT_SELECT:
        d.cur = (int8_t)layout_select_index(L, w);
        break;
    case WT_TIMER: {
        int64_t ms = layout_timer_ms(w, now);
        layout_timer_text(ms, d.s[0], sizeof d.s[0]);
        d.run = w->tm_run;
        d.zone = ms <= 0 ? (w->tm_run ? Z_NOMINAL : Z_NONE) : !w->tm_run ? Z_NONE : ms <= 10000 ? Z_ALARM : ms <= 60000 ? Z_WARN : Z_NONE;
        break;
    }
    case WT_BATTERY: {
        double s;
        take(&d, 0, L, w->path, now, U_PCT, 0, 0.5f);
        add_suffix(d.s[0], sizeof d.s[0], "%");
        if (layout_since(L, w, now, &s)) since_text(&d, s * 100, "%");
        d.run = layout_path_num(L, w->extra[PX_AMP], now, &s) && s > 0.05;
        if (d.ok[0]) d.zone = w->nzones ? layout_zone(w, d.v[0]) : d.v[0] <= 20 ? Z_ALARM : d.v[0] <= 40 ? Z_WARN : Z_NONE;
        take(&d, 1 + PX_VOLT, L, w->extra[PX_VOLT], now, U_V, 1, 0.1f);
        add_suffix(d.s[1 + PX_VOLT], sizeof d.s[0], " V");
        take(&d, 1 + PX_AMP, L, w->extra[PX_AMP], now, U_A, 1, 0.1f);
        add_suffix(d.s[1 + PX_AMP], sizeof d.s[0], " A");
        take(&d, 1 + PX_TEMP, L, w->extra[PX_TEMP], now, U_C, 0, 1);
        add_suffix(d.s[1 + PX_TEMP], sizeof d.s[0], " " DEG "C");
        /* time left, only while it means something */
        if (layout_path_num(L, w->extra[PX_LEFT], now, &s) && s > 0 && s < 100 * 3600) {
            int m = (int)(s / 60);
            d.ok[1 + PX_LEFT] = true;
            snprintf(d.s[1 + PX_LEFT], sizeof d.s[0], "%d h %02d", m / 60, m % 60);
        }
        break;
    }
    case WT_ALERT: {
        d.level = (int8_t)layout_alert_level(L, w->path);
        const lpath_t *p = w->path >= 0 ? &L->paths[w->path] : NULL, *q = w->extra[PX_MSG] >= 0 ? &L->paths[w->extra[PX_MSG]] : NULL;
        if (d.level >= Z_WARN) {
            size_t i = 0;
            for (; p->str[i] && i < sizeof d.s[0] - 1; i++) d.s[0][i] = p->str[i] >= 'a' && p->str[i] <= 'z' ? p->str[i] - 32 : p->str[i];
            if (q && q->kind == V_STR) snprintf(d.msg, sizeof d.msg, "%s", q->str);
        } else {
            strcpy(d.s[0], d.level == Z_NONE ? "OK" : "--");
        }
        break;
    }
    case WT_AUTOPILOT: {
        lpilot_t p;
        layout_pilot(L, w, now, &p);
        if (g->armed >= 0 && (now - g->armed_at >= AP_CONFIRM_MS || (!p.engaged && g->armed >= AP_MODES + g->sel.n))) g->armed = -1;
        d.level = g->armed;
        d.run = p.engaged;
        d.cur = !p.known || !p.fresh ? -1 : !p.engaged ? AP_STANDBY : p.opt >= 0 ? AP_MODES + p.opt : -1;
        d.ok[1] = p.fresh;
        snprintf(d.s[1], sizeof d.s[1], "%s", p.name);
        d.ok[0] = p.has_num && p.num_fresh;
        if (p.has_num) d.side[0] = (int8_t)unit_format(p.wind ? U_ANGLE : U_BEARING, 0, p.num, d.s[0], sizeof d.s[0]);
        else strcpy(d.s[0], "--");
        strcpy(d.s[2], !p.engaged ? "HEADING" : p.wind ? "WIND TARGET" : "TARGET");
        double hdg;
        if (p.engaged && layout_path_num(L, w->extra[PX_HEAD], now, &hdg)) {
            char t[24];
            unit_format(U_BEARING, 0, hdg, t, sizeof t);
            snprintf(d.s[3], sizeof d.s[3], "HDG %s", t);
        }
        snprintf(d.msg, sizeof d.msg, "%s", w->text);
        break;
    }
    case WT_TABS: {
        int k = 0;
        for (int i = 0; i < L_MAX_PAGES; i++) {
            if (!(w->tabs >> i & 1)) continue;
            if (i == w->page) d.cur = (int8_t)k;
            k++;
        }
        break;
    }
    case WT_SWITCH:
        d.cur = (int8_t)layout_switch(L, w, w->path);
        d.c0 = layout_color(L, w->offcolor, w->swatch ? C_FG : C_PANEL);
        d.c1 = layout_color(L, w->oncolor, w->swatch ? C_PORT : C_ACCENT);
        break;
    case WT_DIMMER: {
        double si = 0;
        bool ok = layout_path_num(L, w->path, now, &si);
        ok |= d.run = wanted(g, now, ok, &si);
        /* a dimmer changes rarely: keep the last level that was heard */
        if (!ok && w->path >= 0 && L->paths[w->path].ts && L->paths[w->path].kind == V_NUM) { si = L->paths[w->path].num; ok = isfinite(si); }
        d.cur = (int8_t)layout_switch(L, NULL, w->extra[PX_SWITCH]);
        if (d.cur < 0 && ok) d.cur = si > 0;     /* no switch of its own */
        d.ok[0] = ok;
        d.v[0] = ok ? roundf((float)(si * 100)) : 0;
        if (ok) snprintf(d.s[0], sizeof d.s[0], "%.0f%%", (double)(d.v[0] < 0 ? 0 : d.v[0] > 999 ? 999 : d.v[0]));
        else strcpy(d.s[0], "--");
        break;
    }
    case WT_STEPPER: {
        double si = 0;
        bool ok = layout_path_num(L, w->path, now, &si);
        if (!ok && w->path >= 0 && L->paths[w->path].ts && L->paths[w->path].kind == V_NUM) { si = L->paths[w->path].num; ok = isfinite(si); }
        g->was = si;
        ok |= d.run = wanted(g, now, ok, &si);
        d.ok[0] = ok;
        if (ok) unit_format((unit_t)w->unit, w->dec, si, d.s[0], sizeof d.s[0]);
        else strcpy(d.s[0], "--");
        break;
    }
    case WT_CARD:
        for (int i = 0; i < w->nrows; i++) {
            int p = i ? w->extra[i - 1] : w->path;
            const lpath_t *q = p >= 0 ? &L->paths[p] : NULL;
            const char *u = unit_label((unit_t)w->runit[i]);
            char t[34];
            take(&d, i, L, p, now, (unit_t)w->runit[i], w->rdec[i], 0);
            d.v[i] = 0;
            if (d.ok[i] && q->kind == V_BOOL) snprintf(d.s[i], sizeof d.s[i], "%s", q->num ? "ON" : "OFF");
            else if (d.ok[i] && u[0]) { snprintf(t, sizeof t, "%s%s", strcmp(u, "%") ? " " : "", u); add_suffix(d.s[i], sizeof d.s[i], t); }
            else if (q && q->kind == V_STR && q->ts && q->str[0]) { d.ok[i] = true; snprintf(d.s[i], sizeof d.s[i], "%.31s", q->str); }
        }
        break;
    case WT_FLOW: {
        double v;
        d.cur = 0;
        if (!layout_path_num(L, w->path, now, &v) || fabs(v) < w->idle || v == 0) break;
        d.cur = v > 0 ? 1 : -1;
        d.seq = (uint32_t)(now / 200 % 5);
        break;
    }
    case WT_TANK: {
        double cap = layout_tank_litres(L, w), v;
        take(&d, 0, L, w->path, now, U_PCT, 0, 0.5f);
        add_suffix(d.s[0], sizeof d.s[0], "%");
        if (d.ok[0]) d.zone = layout_zone(w, d.v[0]);
        if (cap > 0) {
            if (d.ok[0] && layout_path_num(L, w->path, now, &v) && fabs(v) < 100) snprintf(d.s[1], sizeof d.s[1], "%.0f / %.0f l", v * cap, cap);
            else snprintf(d.s[1], sizeof d.s[1], "-- / %.0f l", cap);
        }
        if (layout_since(L, w, now, &v)) since_text(&d, cap > 0 ? v * cap : v * 100, cap > 0 ? " l" : "%");
        break;
    }
    case WT_BOAT:
        d.seq = plan_seq(L, w);
        if (d.seq != g->d.seq && !g->no_pic) paint_plan(g, L, w);
        break;
    default: break;
    }
    if (!memcmp(&d, &g->d, sizeof d)) return;
    g->d = d;
    lv_obj_invalidate(g->obj);
}

/* ------------------------------------------------------------- objects -- */

wgt_t *wgt_create(lv_obj_t *parent, const lwidget_t *w, wgt_kind_t kind)
{
    wgt_t *g = lv_malloc_zeroed(sizeof(*g));
    if (!g) return NULL;
    g->kind = kind;
    g->w = *w;
    g->hot = g->armed = -1;
    if (w->hist >= 0) g->pts = lv_malloc_zeroed(sizeof(float) * L_HIST_N);   /* NULL: an empty graph */
    g->obj = lv_obj_create(parent);
    lv_obj_remove_style_all(g->obj);
    lv_obj_set_size(g->obj, lv_pct(100), lv_pct(100));
    lv_obj_set_scrollable(g->obj, false);
    lv_obj_set_clickable(g->obj, false);
    lv_obj_add_event_cb(g->obj, draw_cb, LV_EVENT_DRAW_MAIN, g);
    lv_obj_add_event_cb(g->obj, delete_cb, LV_EVENT_DELETE, g);
    return g;
}

void wgt_set_options(wgt_t *g, const lselect_t *s) { if (g) g->sel = *s; }

void wgt_set_tabs(wgt_t *g, const layout_t *L)
{
    if (!g || g->tab || !(g->tab = lv_malloc_zeroed(sizeof(*g->tab) * L_MAX_TABS))) return;
    for (int i = 0; i < L->npages && g->ntabs < L_MAX_TABS; i++) {
        if (g->w.tabs >> i & 1) memcpy(g->tab[g->ntabs++], L->pages[i].title, L_TITLE);
    }
}

int wgt_tab_page(const wgt_t *g, int button)
{
    for (int i = 0; g && i < L_MAX_PAGES; i++) if ((g->w.tabs >> i & 1) && button-- == 0) return i;
    return -1;
}

lv_obj_t *wgt_obj(wgt_t *g) { return g ? g->obj : NULL; }

int wgt_buttons(const wgt_t *g)
{
    if (!g || g->kind != WGT_WIDGET) return 0;
    if (g->w.type == WT_AUTOPILOT) return AP_MODES + g->sel.n + (g->w.tacks ? 2 : 0);
    if (g->w.type == WT_TABS) return g->ntabs;
    if (g->w.type == WT_STEPPER || g->w.type == WT_DIMMER) return 2;   /* - and +; the switch and the level */
    return g->w.type == WT_TIMER ? TM_BUTTONS : g->w.type == WT_SELECT ? g->sel.n : 0;
}

int wgt_hit(wgt_t *g, const lv_point_t *p)
{
    float x, y, w, h;
    int n = wgt_buttons(g);
    if (!n) return -1;
    box_t b = box_of(g, NULL);
    for (int i = 0; i < n; i++) {
        button_box(g, &b, i, &x, &y, &w, &h);
        if (p->x >= x && p->x < x + w && p->y >= y && p->y < y + h) return i;
    }
    return -1;
}

void wgt_set_hot(wgt_t *g, int button)
{
    if (!g || g->hot == button) return;
    g->hot = (int8_t)button;
    lv_obj_invalidate(g->obj);
}

int wgt_hot(const wgt_t *g) { return g ? g->hot : -1; }
int wgt_current(const wgt_t *g)
{
    if (g && g->w.type == WT_AUTOPILOT) return AP_STANDBY;   /* the keyboard starts on the safe one */
    return g && g->d.cur >= 0 ? g->d.cur : 0;
}

void wgt_button_area(wgt_t *g, int i, lv_area_t *a)
{
    float x, y, w, h;
    box_t b = box_of(g, NULL);
    button_box(g, &b, i, &x, &y, &w, &h);
    *a = (lv_area_t){ (int32_t)x, (int32_t)y, (int32_t)(x + w) - 1, (int32_t)(y + h) - 1 };
}

/* A wet screen can press a button by itself. So what makes the boat turn a lot needs two
   taps, while STANDBY always goes out at the first one, whatever the display knows. */
bool wgt_pilot_press(wgt_t *g, int i, int64_t now, const char **event, int *value)
{
    static const int step[] = { -10, -1, 1, 10 };
    int tack0 = AP_MODES + g->sel.n;
    bool armed = g->armed == i && now - g->armed_at < AP_CONFIRM_MS;
    if (i < 0 || i >= wgt_buttons(g)) return false;
    g->armed = -1;
    *value = 0;
    if (i == AP_STANDBY) { *event = "standby"; return true; }
    if ((i < AP_STANDBY || i >= tack0) && !g->d.run) return false;
    if (i < AP_STANDBY) { *event = "adjust"; *value = step[i]; return true; }
    if (!armed) { g->armed = (int8_t)i; g->armed_at = now; return false; }
    *event = i < tack0 ? "mode" : "tack";
    *value = i < tack0 ? i - AP_MODES : i == tack0 ? -1 : 1;
    return true;
}

bool wgt_step_press(wgt_t *g, int i, int64_t now, double *si)
{
    if (!g || i < 0 || i > 1 || !g->d.ok[0]) return false;   /* not known: nothing to add to */
    /* quick taps add up, before Signal K confirms the first */
    double from = g->has_want && now - g->want_at < WANT_MS ? g->want : g->was;
    *si = g->want = layout_step(&g->w, from, i ? 1 : -1);
    g->has_want = true;
    g->want_at = now;
    return true;
}

static void set_level(wgt_t *g, double v)
{
    g->want = v < 0 ? 0 : v > 1 ? 1 : v;
    g->has_want = g->dragging = true;
}

bool wgt_dim_drag(wgt_t *g, const lv_point_t *p, bool first)
{
    if (!g || g->w.type != WT_DIMMER) return false;
    float x, y, w, h;
    box_t b = box_of(g, NULL);
    button_box(g, &b, 1, &x, &y, &w, &h);
    if (first && !(p->x >= x && p->x < x + w && p->y >= y && p->y < y + h)) return false;
    if (!first && !g->dragging) return false;
    double v = g->w.vert ? 1 - (p->y - y - 8) / (h - 16) : (p->x - x - 8) / (w - 16);
    set_level(g, round(v * 100) / 100);
    return true;
}

void wgt_dim_nudge(wgt_t *g, int d)
{
    if (!g || g->w.type != WT_DIMMER) return;
    set_level(g, (g->dragging ? g->want : g->d.ok[0] ? g->d.v[0] / 100.0 : 0) + d * 0.05);
}

bool wgt_dim_end(wgt_t *g, bool keep, int64_t now, double *si)
{
    if (!g || !g->dragging) return false;
    g->dragging = false;
    g->has_want = keep;
    g->want_at = now;
    *si = g->want;
    return keep;
}

int wgt_switch_next(const wgt_t *g) { return !(g && g->d.cur == 1); }
