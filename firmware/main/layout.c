#include "layout.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RAD2DEG 57.29577951308232
#define DEG "\xC2\xB0"

/* Compiled from the plugin's MDL for a single "Sail" page (see signalk-plugin/mdl.js). */
static const char k_default_json[] =
    "{\"v\":2,\"w\":720,\"h\":1280,\"swipe\":\"horizontal\",\"tapnext\":false,\"indicator\":\"top\",\"stale\":5,\""
    "themes\":{\"day\":{\"bg\":\"#000000\",\"fg\":\"#ffffff\",\"dim\":\"#a0a0a0\",\"accent\":\"#0a84ff\",\"panel\":\""
    "#141414\",\"port\":\"#ff3b30\",\"stbd\":\"#30d158\",\"line\":\"#303030\"},\"night\":{\"bg\":\"#000000\",\"fg\":"
    "\"#b00000\",\"dim\":\"#600000\",\"accent\":\"#7a0000\",\"panel\":\"#120000\",\"port\":\"#b00000\",\"stbd\":\"#b"
    "00000\",\"line\":\"#300000\"}},\"pages\":[{\"id\":\"sail\",\"title\":\"Sail\",\"widgets\":[{\"id\":\"bsp\",\"t\":"
    "\"value\",\"label\":\"BSP\",\"path\":\"navigation.speedThroughWater\",\"unit\":\"kn\",\"dec\":1,\"x\":0,\"y\":"
    "0,\"w\":720,\"h\":320,\"sep\":true},{\"id\":\"twa\",\"t\":\"value\",\"label\":\"TWA\",\"path\":\"environment.wi"
    "nd.angleTrueWater\",\"unit\":\"angle\",\"dec\":0,\"x\":0,\"y\":320,\"w\":720,\"h\":320,\"sep\":true},{\"id\":"
    "\"tws\",\"t\":\"value\",\"label\":\"TWS\",\"path\":\"environment.wind.speedTrue\",\"unit\":\"kn\",\"dec\":1,\"x"
    "\":0,\"y\":640,\"w\":720,\"h\":320,\"sep\":true},{\"id\":\"dpt\",\"t\":\"value\",\"label\":\"DEPTH\",\"path\":\"en"
    "vironment.depth.belowTransducer\",\"unit\":\"m\",\"dec\":1,\"x\":0,\"y\":960,\"w\":720,\"h\":320}]}]}";

/* ----------------------------------------------------------------- units -- */

static const struct { const char *name; unit_t u; const char *label; } k_units[] = {
    {"raw", U_RAW, ""},   {"kn", U_KN, "kn"},  {"m/s", U_MS, "m/s"}, {"km/h", U_KMH, "km/h"},
    {"deg", U_DEG, ""},   {"angle", U_ANGLE, ""}, {"bearing", U_BEARING, ""},
    {"m", U_M, "m"},      {"ft", U_FT, "ft"},  {"nm", U_NM, "nm"},
    {"C", U_C, DEG "C"},  {"V", U_V, "V"},     {"A", U_A, "A"},     {"%", U_PCT, "%"},
    {"W", U_W, "W"},      {"Hz", U_HZ, "Hz"},  {"l", U_L, "l"},
};
#define N_UNITS (sizeof(k_units) / sizeof(k_units[0]))

unit_t unit_parse(const char *s)
{
    for (size_t i = 0; s && i < N_UNITS; i++) if (strcmp(s, k_units[i].name) == 0) return k_units[i].u;
    return U_RAW;
}

const char *unit_label(unit_t u)
{
    for (size_t i = 0; i < N_UNITS; i++) if (k_units[i].u == u) return k_units[i].label;
    return "";
}

double unit_to_display(unit_t u, double v)
{
    switch (u) {
    case U_KN:  return v * 1.9438444924;
    case U_KMH: return v * 3.6;
    case U_DEG: return v * RAD2DEG;
    case U_ANGLE:
        /* fmod, not a loop: v - 360 == v for huge values and a loop would never end */
        v = fmod(v * RAD2DEG, 360.0);
        if (v > 180.0) v -= 360.0;
        if (v < -180.0) v += 360.0;
        return v;
    case U_BEARING:
        v = fmod(v * RAD2DEG, 360.0);
        return v < 0 ? v + 360.0 : v;
    case U_FT:  return v * 3.280839895;
    case U_NM:  return v / 1852.0;
    case U_C:   return v - 273.15;
    case U_PCT: return v * 100.0;
    case U_L:   return v * 1000.0;
    default:    return v;
    }
}

double unit_to_si(unit_t u, double v)
{
    switch (u) {
    case U_KN:  return v / 1.9438444924;
    case U_KMH: return v / 3.6;
    case U_DEG: case U_ANGLE: case U_BEARING: return v / RAD2DEG;
    case U_FT:  return v / 3.280839895;
    case U_NM:  return v * 1852.0;
    case U_C:   return v + 273.15;
    case U_PCT: return v / 100.0;
    case U_L:   return v / 1000.0;
    default:    return v;
    }
}

side_t unit_format(unit_t u, int dec, double si, char *out, size_t n)
{
    if (dec < 0) dec = 0;
    if (dec > 3) dec = 3;
    double p = pow(10, dec);
    double v = unit_to_display(u, si);
    const char *suffix = "";
    side_t side = SIDE_NONE;

    if (!isfinite(v)) {   /* NaN or Infinity from a malformed delta */
        snprintf(out, n, "--");
        return SIDE_NONE;
    }

    if (u == U_DEG) suffix = DEG;
    if (u == U_BEARING) {
        if (round(v * p) / p >= 360.0) v = 0;   /* 359.7 -> "0" */
        suffix = DEG;
    }
    if (u == U_ANGLE) {
        if (round(v * p) != 0 && fabs(v) < 180.0 - 0.5 / p) {
            side = v < 0 ? SIDE_PORT : SIDE_STBD;
            suffix = v < 0 ? DEG "P" : DEG "S";
        } else {
            suffix = DEG;
        }
        v = fabs(v);
    }
    if (fabs(v) < 0.5 / p) v = 0;   /* no "-0.0" */
    snprintf(out, n, "%.*f%s", dec, v, suffix);
    return side;
}

/* ---------------------------------------------------------------- colors -- */

static const char *k_slots[C_SLOTS] = { "", "bg", "fg", "dim", "accent", "panel", "port", "stbd", "line" };

static uint32_t hex(const char *s)
{
    uint32_t v = 0;
    for (int i = 1; i <= 6 && s[i]; i++) {
        char c = s[i];
        v = v * 16 + (c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0');
    }
    return v;
}

static lcolor_t color_parse(const cJSON *j)
{
    lcolor_t c = { C_NONE, 0 };
    if (!cJSON_IsString(j)) return c;
    const char *s = j->valuestring;
    if (s[0] == '#' && strlen(s) == 7) { c.slot = C_RGB; c.rgb = hex(s); return c; }
    for (int i = 1; i < C_SLOTS; i++) if (strcmp(s, k_slots[i]) == 0) { c.slot = i; return c; }
    return c;
}

uint32_t layout_slot(const layout_t *L, cslot_t s)
{
    if (s <= C_NONE || s >= C_SLOTS) s = C_FG;
    return L->night_mode ? L->night[s] : L->day[s];
}

uint32_t layout_color(const layout_t *L, lcolor_t c, cslot_t fallback)
{
    if (c.slot == C_NONE) return layout_slot(L, fallback);
    if (c.slot != C_RGB) return layout_slot(L, (cslot_t)c.slot);
    if (!L->night_mode) return c.rgb;
    /* keep night vision: literal colors become dark red of similar brightness */
    uint32_t r = (c.rgb >> 16) & 0xFF, g = (c.rgb >> 8) & 0xFF, b = c.rgb & 0xFF;
    uint32_t lum = (r * 77 + g * 150 + b * 29) >> 8;
    return ((lum * 3 / 4) & 0xFF) << 16;
}

/* ----------------------------------------------------------------- parse -- */

static void scopy(char *dst, const char *src, size_t n)
{
    if (!src) src = "";
    strncpy(dst, src, n - 1);
    dst[n - 1] = 0;
}

static const char *jstr(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsString(v) ? v->valuestring : NULL;
}

static double jnum(const cJSON *o, const char *k, double def)
{
    const cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsNumber(v) ? v->valuedouble : def;
}

static bool jbool(const cJSON *o, const char *k, bool def)
{
    const cJSON *v = cJSON_GetObjectItem(o, k);
    return cJSON_IsBool(v) ? cJSON_IsTrue(v) : def;
}

static int path_index(layout_t *L, const char *p)
{
    if (!p || !p[0]) return -1;
    for (int i = 0; i < L->npaths; i++) if (strcmp(L->paths[i].path, p) == 0) return i;
    if (L->npaths >= L_MAX_PATHS) return -1;
    lpath_t *e = &L->paths[L->npaths];
    memset(e, 0, sizeof(*e));
    scopy(e->path, p, sizeof(e->path));
    return L->npaths++;
}

static void theme_parse(uint32_t *dst, const cJSON *t)
{
    for (int i = 1; i < C_SLOTS; i++) {
        const char *s = jstr(t, k_slots[i]);
        if (s && s[0] == '#') dst[i] = hex(s);
    }
}

static const struct { const char *n; uint8_t t; } k_types[] = {
    {"value", WT_VALUE}, {"text", WT_TEXT}, {"button", WT_BUTTON}, {"bar", WT_BAR},
    {"dial", WT_DIAL}, {"slider", WT_SLIDER}, {"led", WT_LED},
    {"position", WT_POSITION}, {"clock", WT_CLOCK}, {"compass", WT_COMPASS}, {"wind", WT_WIND},
    {"heel", WT_HEEL}, {"horizon", WT_HORIZON}, {"graph", WT_GRAPH}, {"select", WT_SELECT},
    {"timer", WT_TIMER}, {"battery", WT_BATTERY}, {"alert", WT_ALERT}, {"autopilot", WT_AUTOPILOT},
    {"tabs", WT_TABS}, {"switch", WT_SWITCH}, {"dimmer", WT_DIMMER}, {"stepper", WT_STEPPER},
    {"card", WT_CARD}, {"flow", WT_FLOW}, {"tank", WT_TANK}, {"boat", WT_BOAT},
};

static float finite_or(const cJSON *j, float def)
{
    return cJSON_IsNumber(j) && isfinite(j->valuedouble) ? (float)j->valuedouble : def;
}

/* The keys only some widgets have. False: skip the widget (no room for it, or unusable). */
static bool parse_more(layout_t *L, lwidget_t *w, const cJSON *wj)
{
    const cJSON *e;
    int n = 0;
    for (int k = 0; k < L_MAX_EXTRA; k++) w->extra[k] = -1;
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(wj, "p")) {
        if (n >= L_MAX_EXTRA) break;
        w->extra[n++] = path_index(L, cJSON_IsString(e) ? e->valuestring : NULL);
    }
    cJSON_ArrayForEach(e, cJSON_GetObjectItem(wj, "zones")) {
        if (w->nzones >= L_MAX_ZONES) break;
        const cJSON *st = cJSON_GetArrayItem(e, 2);
        if (!cJSON_IsString(st)) continue;
        uint8_t z = !strcmp(st->valuestring, "alarm") ? Z_ALARM : !strcmp(st->valuestring, "warn") ? Z_WARN
                  : !strcmp(st->valuestring, "nominal") ? Z_NOMINAL : Z_NONE;
        if (z == Z_NONE) continue;
        w->zones[w->nzones++] = (lzone_t){ finite_or(cJSON_GetArrayItem(e, 0), -INFINITY),
                                           finite_or(cJSON_GetArrayItem(e, 1), INFINITY), z };
    }
    w->minmax = jbool(wj, "minmax", false);
    w->vert = jbool(wj, "vert", false);
    w->tacks = jbool(wj, "tacks", false);
    const char *f = jstr(wj, "fmt");
    w->clock_fmt = !f ? CF_TIME : !strcmp(f, "hm") ? CF_HM : !strcmp(f, "date") ? CF_DATE : !strcmp(f, "datetime") ? CF_DATETIME : CF_TIME;
    double tz = jnum(wj, "tz", 0);
    w->tz = tz >= -720 && tz <= 840 ? (int16_t)tz : 0;
    double tack = jnum(wj, "tack", 0);
    w->tack = tack >= 0 && tack <= 90 ? (int16_t)tack : 0;
    double mins = jnum(wj, "mins", w->type == WT_GRAPH ? 10 : w->type == WT_TIMER ? 5 : 0);
    w->mins = mins >= 1 && mins <= 1440 ? (float)mins : w->type == WT_GRAPH ? 10 : w->type == WT_TIMER ? 5 : 0;
    w->hist = w->sel = -1;
    if (w->type == WT_TIMER) w->tm_left = (int32_t)(w->mins * 60000);
    if ((w->type == WT_GRAPH || w->type == WT_VALUE) && w->mins > 0) {
        if (L->nhist < L_MAX_HIST) {
            lhist_t *h = &L->hist[L->nhist];
            memset(h, 0, sizeof(*h));
            h->widget = L->nwidgets;
            h->step_ms = (int32_t)(w->mins * 60000 / L_HIST_N);
            w->hist = L->nhist++;
        }
    }
    w->since = jbool(wj, "since", false);
    w->swatch = jbool(wj, "swatch", false);
    double v = jnum(wj, "step", 1);
    w->step = v >= 0.001 && v <= 1e6 ? (float)v : 1;
    v = jnum(wj, "idle", 0.1);
    w->idle = v >= 0 && v <= 1e9 ? (float)v : 0.1f;
    v = jnum(wj, "cap", 0);
    w->cap = v > 0 && v <= 1e6 ? (float)v : 0;
    const char *dir = jstr(wj, "dir");
    w->dir = !dir ? DIR_RIGHT : !strcmp(dir, "left") ? DIR_LEFT : !strcmp(dir, "up") ? DIR_UP : !strcmp(dir, "down") ? DIR_DOWN : DIR_RIGHT;
    if (w->type == WT_CARD) {
        const cJSON *units = cJSON_GetObjectItem(wj, "units"), *decs = cJSON_GetObjectItem(wj, "decs");
        w->nrows = 1 + n > L_MAX_ROWS ? L_MAX_ROWS : 1 + n;
        for (int k = 0; k < w->nrows; k++) {
            const cJSON *u = cJSON_GetArrayItem(units, k), *d = cJSON_GetArrayItem(decs, k);
            w->runit[k] = unit_parse(cJSON_IsString(u) ? u->valuestring : NULL);
            w->rdec[k] = cJSON_IsNumber(d) && d->valuedouble >= 0 && d->valuedouble <= 3 ? (uint8_t)d->valuedouble : 1;
        }
    }
    if (w->type == WT_TABS) {
        cJSON_ArrayForEach(e, cJSON_GetObjectItem(wj, "pages")) {
            if (cJSON_IsNumber(e) && e->valuedouble >= 0 && e->valuedouble < L->npages) w->tabs |= 1u << (int)e->valuedouble;
        }
        int k = 0;   /* the first L_MAX_TABS of them */
        for (int i = 0; i < 16; i++) if ((w->tabs >> i & 1) && ++k > L_MAX_TABS) w->tabs &= ~(1u << i);
        if (!w->tabs) return false;
    }
    w->plan = -1;
    if (w->type == WT_BOAT) {
        const char *id = jstr(wj, "plan");
        for (int i = 0; id && i < L->nplans; i++) if (!strcmp(L->plans[i].id, id)) w->plan = i;
        if (w->plan < 0) return false;
    }
    if (w->type == WT_SELECT || w->type == WT_AUTOPILOT || (w->type == WT_SWITCH && cJSON_GetObjectItem(wj, "opts"))) {
        if (L->nsel >= L_MAX_SELECT) return false;
        lselect_t *s = &L->sel[L->nsel];
        memset(s, 0, sizeof(*s));
        const cJSON *opts = cJSON_GetObjectItem(wj, "opts"), *vals = cJSON_GetObjectItem(wj, "vals");
        for (int k = 0; k < L_MAX_OPTS; k++) {
            const cJSON *o = cJSON_GetArrayItem(opts, k), *v = cJSON_GetArrayItem(vals, k);
            if (!cJSON_IsString(o) || !cJSON_IsString(v)) break;
            scopy(s->opt[k], o->valuestring, L_LABEL);
            scopy(s->val[k], v->valuestring, L_LABEL);
            s->n++;
        }
        if (s->n == 0 || (w->type == WT_SWITCH && s->n != 2)) return false;
        w->sel = L->nsel++;
    }
    if (w->type == WT_HEEL && !(w->max >= 5 && w->max <= 90)) w->max = 40;
    /* a graph's scale is fixed only when the layout gives both ends */
    if (w->type == WT_GRAPH && !(cJSON_IsNumber(cJSON_GetObjectItem(wj, "min")) && cJSON_IsNumber(cJSON_GetObjectItem(wj, "max")))) {
        w->min = w->max = 0;
    }
    return true;
}

static int16_t coord16(double v) { return !isfinite(v) ? 0 : v < -32000 ? -32000 : v > 32000 ? 32000 : (int16_t)lround(v); }

/* The drawings. What does not fit or makes no sense is left out; the rest is drawn. */
static void plans_parse(layout_t *L, const cJSON *plans)
{
    const cJSON *pj, *sj, *e;
    cJSON_ArrayForEach(pj, plans) {
        if (L->nplans >= L_MAX_PLANS) return;
        lplan_t *P = &L->plans[L->nplans];
        double w = jnum(pj, "w", 0), h = jnum(pj, "h", 0);
        if (!(w >= 1 && w <= 8192 && h >= 1 && h <= 8192)) continue;
        scopy(P->id, jstr(pj, "id"), sizeof(P->id));
        P->w = (int16_t)w;
        P->h = (int16_t)h;
        P->first = L->nshapes;
        L->nplans++;
        cJSON_ArrayForEach(sj, cJSON_GetObjectItem(pj, "shapes")) {
            if (L->nshapes >= L_MAX_SHAPES) break;
            const char *k = jstr(sj, "k"), *s = jstr(sj, "s");
            int kind = !k ? -1 : !strcmp(k, "poly") ? SH_POLY : !strcmp(k, "line") ? SH_LINE : !strcmp(k, "text") ? SH_TEXT : -1;
            const cJSON *pts = cJSON_GetObjectItem(sj, "pts");
            int n = cJSON_GetArraySize(pts) / 2;
            if (kind < 0 || n < (kind == SH_POLY ? 3 : kind == SH_LINE ? 2 : 1) || n > L_SHAPE_POINTS || L->npoints + n > L_MAX_POINTS) continue;
            lshape_t *S = &L->shapes[L->nshapes++];
            memset(S, 0, sizeof(*S));
            S->kind = kind;
            S->first = L->npoints;
            S->n = n;
            int i = 0;
            size_t ns = s ? strlen(s) : 0;
            cJSON_ArrayForEach(e, pts) {
                if (i >= 2 * n) break;
                L->pts[2 * L->npoints + i] = coord16(cJSON_IsNumber(e) ? e->valuedouble : 0);
                i++;
            }
            for (i = 0; i < n; i++) L->smooth[L->npoints + i] = (size_t)i < ns && s[i] == '1';
            L->npoints += n;
            S->fill = color_parse(cJSON_GetObjectItem(sj, "fill"));
            S->stroke = color_parse(cJSON_GetObjectItem(sj, "stroke"));
            S->on = color_parse(cJSON_GetObjectItem(sj, "on"));
            double sw = jnum(sj, "sw", 3), font = jnum(sj, "font", 20);
            S->sw = sw >= 1 && sw <= 100 ? (uint8_t)sw : 3;
            S->font = font >= 20 && font <= 48 ? (uint8_t)font : 20;
            const char *al = jstr(sj, "align");
            S->align = !al ? 1 : !strcmp(al, "left") ? 0 : !strcmp(al, "right") ? 2 : 1;
            S->state = path_index(L, jstr(sj, "state"));
            scopy(S->text, jstr(sj, "text"), sizeof(S->text));
        }
        P->count = L->nshapes - P->first;
    }
}

uint32_t layout_hash(const char *s)
{
    uint32_t h = 2166136261u;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    return h;
}

bool layout_parse(layout_t *L, const cJSON *root, char *err, size_t errlen)
{
    memset(L, 0, sizeof(*L));
    L->w = 720; L->h = 1280; L->swipe = 1; L->indicator = 1; L->stale_s = 5;
    static const uint32_t day[C_SLOTS] = {0, 0x000000, 0xFFFFFF, 0xA0A0A0, 0x0A84FF, 0x141414, 0xFF3B30, 0x30D158, 0x303030};
    static const uint32_t night[C_SLOTS] = {0, 0x000000, 0xB00000, 0x600000, 0x7A0000, 0x120000, 0xB00000, 0xB00000, 0x300000};
    memcpy(L->day, day, sizeof(day));
    memcpy(L->night, night, sizeof(night));

    if (jnum(root, "v", 0) != 2) { snprintf(err, errlen, "layout version must be 2"); return false; }
    L->w = (int)jnum(root, "w", 720);
    L->h = (int)jnum(root, "h", 1280);
    const char *sw = jstr(root, "swipe");
    L->swipe = !sw || strcmp(sw, "horizontal") == 0 ? 1 : strcmp(sw, "vertical") == 0 ? 2 : 0;
    const char *ind = jstr(root, "indicator");
    L->indicator = !ind || strcmp(ind, "top") == 0 ? 1 : strcmp(ind, "bottom") == 0 ? 2 : 0;
    L->tapnext = jbool(root, "tapnext", false);
    L->stale_s = (int)jnum(root, "stale", 5);
    /* the plugin adds "rot" per display; without it: portrait layouts turn the landscape panel by 90 */
    L->screen_rot = ((int)jnum(root, "rot", L->h > L->w ? 90 : 0) % 360 + 360) % 360;
    L->screen_rot -= L->screen_rot % 90;

    const cJSON *themes = cJSON_GetObjectItem(root, "themes");
    theme_parse(L->day, cJSON_GetObjectItem(themes, "day"));
    theme_parse(L->night, cJSON_GetObjectItem(themes, "night"));

    const cJSON *pages = cJSON_GetObjectItem(root, "pages");
    if (!cJSON_IsArray(pages) || cJSON_GetArraySize(pages) == 0) { snprintf(err, errlen, "no pages"); return false; }

    const cJSON *pg;
    cJSON_ArrayForEach(pg, pages) {
        if (L->npages >= L_MAX_PAGES) break;
        lpage_t *P = &L->pages[L->npages];
        scopy(P->id, jstr(pg, "id"), sizeof(P->id));
        scopy(P->title, jstr(pg, "title"), sizeof(P->title));
        P->first = L->nwidgets;
        L->npages++;
    }

    plans_parse(L, cJSON_GetObjectItem(root, "plans"));

    /* second pass for widgets (goto needs every page id) */
    int pi = 0;
    cJSON_ArrayForEach(pg, pages) {
        if (pi >= L->npages) break;
        lpage_t *P = &L->pages[pi];
        P->first = L->nwidgets;
        const cJSON *wj;
        cJSON_ArrayForEach(wj, cJSON_GetObjectItem(pg, "widgets")) {
            if (L->nwidgets >= L_MAX_WIDGETS) { snprintf(err, errlen, "too many widgets"); return false; }
            lwidget_t *w = &L->wd[L->nwidgets];
            memset(w, 0, sizeof(*w));
            const char *t = jstr(wj, "t");
            bool known = false;
            for (size_t k = 0; t && k < sizeof(k_types) / sizeof(k_types[0]); k++) {
                if (strcmp(t, k_types[k].n) == 0) { w->type = k_types[k].t; known = true; }
            }
            if (!known) continue;   /* newer widget type: skip, keep the rest */
            scopy(w->id, jstr(wj, "id"), sizeof(w->id));
            w->page = pi;
            w->x = (int16_t)jnum(wj, "x", 0);
            w->y = (int16_t)jnum(wj, "y", 0);
            w->w = (int16_t)jnum(wj, "w", 100);
            w->h = (int16_t)jnum(wj, "h", 100);
            w->radius = (int16_t)jnum(wj, "radius", 0);
            w->path = path_index(L, jstr(wj, "path"));
            w->state = path_index(L, jstr(wj, "state"));
            w->unit = unit_parse(jstr(wj, "unit"));
            w->dec = (uint8_t)jnum(wj, "dec", 1);
            w->font = (uint8_t)jnum(wj, "font", 0);
            const char *al = jstr(wj, "align");
            w->align = !al ? (w->type == WT_TEXT ? 0 : 1) : strcmp(al, "left") == 0 ? 0 : strcmp(al, "right") == 0 ? 2 : 1;
            w->sep = jbool(wj, "sep", false);
            w->labels = jbool(wj, "labels", true);
            w->min = (float)jnum(wj, "min", 0);
            w->max = (float)jnum(wj, "max", w->type == WT_DIAL ? 360 : 100);
            w->sweep = (int16_t)jnum(wj, "sweep", 270);
            w->rot = (int16_t)jnum(wj, "rot", 135);
            w->ticks = (int16_t)jnum(wj, "ticks", 21);
            w->major = (int16_t)jnum(wj, "major", 5);
            w->color = color_parse(cJSON_GetObjectItem(wj, "color"));
            w->bg = color_parse(cJSON_GetObjectItem(wj, "bg"));
            w->oncolor = color_parse(cJSON_GetObjectItem(wj, "oncolor"));
            w->offcolor = color_parse(cJSON_GetObjectItem(wj, "offcolor"));
            scopy(w->label, jstr(wj, "label"), sizeof(w->label));
            scopy(w->text, jstr(wj, "text"), sizeof(w->text));

            const cJSON *e;
            cJSON_ArrayForEach(e, cJSON_GetObjectItem(wj, "ev")) {
                if (!cJSON_IsString(e)) continue;
                const char *s = e->valuestring;
                w->events |= !strcmp(s, "click") ? EV_CLICK : !strcmp(s, "long") ? EV_LONG :
                             !strcmp(s, "press") ? EV_PRESS : !strcmp(s, "release") ? EV_RELEASE :
                             !strcmp(s, "change") ? EV_CHANGE : 0;
            }
            const char *g = jstr(wj, "goto");
            w->goto_page = !g ? GOTO_NONE : !strcmp(g, "next") ? GOTO_NEXT : !strcmp(g, "prev") ? GOTO_PREV
                         : (int8_t)layout_page_index(L, g);
            if (!parse_more(L, w, wj)) continue;
            L->nwidgets++;
        }
        P->count = L->nwidgets - P->first;
        pi++;
    }
    return true;
}

void layout_default(layout_t *L)
{
    cJSON *j = cJSON_Parse(k_default_json);
    char err[64];
    layout_parse(L, j, err, sizeof(err));
    cJSON_Delete(j);
    L->gen = 1;
}

int layout_page_index(const layout_t *L, const char *id)
{
    for (int i = 0; id && i < L->npages; i++) if (strcmp(L->pages[i].id, id) == 0) return i;
    return GOTO_NONE;
}

int layout_find_widget(const layout_t *L, const char *id)
{
    for (int i = 0; id && i < L->nwidgets; i++) if (strcmp(L->wd[i].id, id) == 0) return i;
    return -1;
}

int layout_set_path(layout_t *L, const char *path, vkind_t kind, double num, const char *str, int64_t now)
{
    for (int i = 0; i < L->npaths; i++) {
        lpath_t *p = &L->paths[i];
        if (strcmp(p->path, path) != 0) continue;
        p->kind = kind;
        p->num = num;
        scopy(p->str, kind == V_STR ? str : "", sizeof(p->str));
        p->ts = now ? now : 1;
        return i;
    }
    return -1;
}

/* length of the object part of a member path, 0 = not a member */
static size_t object_len(const char *path)
{
    static const char *const any[] = { "latitude", "longitude", "altitude", "roll", "pitch", "yaw" };
    const char *dot = strrchr(path, '.');
    if (!dot || dot == path) return 0;
    for (size_t i = 0; i < sizeof(any) / sizeof(any[0]); i++) if (!strcmp(dot + 1, any[i])) return dot - path;
    if (!strncmp(path, "notifications.", 14) && dot > path + 14 && (!strcmp(dot + 1, "state") || !strcmp(dot + 1, "message"))) return dot - path;
    return 0;
}

bool layout_object_path(const char *path, char *out, size_t n)
{
    size_t len = object_len(path);
    if (!len || len >= n) return false;
    memcpy(out, path, len);
    out[len] = 0;
    return true;
}

bool layout_path_every(const layout_t *L, int path)
{
    for (int i = 0; i < L->nwidgets; i++) {
        const lwidget_t *w = &L->wd[i];
        if (w->state == path) return true;
        switch (w->type) {
        case WT_TEXT: case WT_BUTTON: case WT_SLIDER: case WT_LED: case WT_SELECT: case WT_ALERT:
        case WT_AUTOPILOT: case WT_SWITCH: case WT_DIMMER: case WT_STEPPER:
            if (w->path == path) return true;
            for (int k = 0; k < L_MAX_EXTRA; k++) {
                if (w->extra[k] == path && !(w->type == WT_AUTOPILOT && k == PX_HEAD)) return true;   /* the heading is measured */
            }
            break;
        default:
            break;
        }
    }
    for (int i = 0; i < L->nshapes; i++) {
        if (L->shapes[i].state == path) return true;
    }
    return false;
}

static int set_scalar(layout_t *L, const char *path, const cJSON *v, int64_t now)
{
    if (cJSON_IsNumber(v)) return layout_set_path(L, path, V_NUM, v->valuedouble, NULL, now) >= 0;
    if (cJSON_IsBool(v)) return layout_set_path(L, path, V_BOOL, cJSON_IsTrue(v), NULL, now) >= 0;
    if (cJSON_IsString(v)) return layout_set_path(L, path, V_STR, 0, v->valuestring, now) >= 0;
    return 0;
}

int layout_set_json(layout_t *L, const char *path, const cJSON *val, int64_t now)
{
    int n = 0;
    if (cJSON_IsObject(val)) {
        const cJSON *m;
        size_t len = strlen(path);
        char p[L_PATH];
        cJSON_ArrayForEach(m, val) {
            if (!m->string || len + 1 + strlen(m->string) >= sizeof(p)) continue;
            snprintf(p, sizeof(p), "%s.%s", path, m->string);
            if (cJSON_IsNull(m)) layout_set_path(L, p, V_NONE, 0, NULL, now);
            else n += set_scalar(L, p, m, now);
        }
    } else if (cJSON_IsNull(val)) {   /* no value any more: an object's members */
        /* A plain path keeps its last number until it is stale: one source may send null while
         * another sends the value. The autopilot's own paths are cleared at once: no target in standby. */
        bool pilot = !strncmp(path, "steering.autopilot.", 19);
        size_t len = strlen(path);
        for (int i = 0; i < L->npaths; i++) {
            lpath_t *p = &L->paths[i];
            if ((pilot && !strcmp(p->path, path)) || (object_len(p->path) == len && !strncmp(p->path, path, len))) { p->kind = V_NONE; p->num = 0; p->str[0] = 0; p->ts = now ? now : 1; }
        }
    } else {
        n = set_scalar(L, path, val, now);
    }
    return n;
}

bool layout_command(layout_t *L, const char *id, const char *prop, const cJSON *v)
{
    int i = layout_find_widget(L, id);
    if (i < 0 || !prop) return false;
    lwidget_t *w = &L->wd[i];
    if (!strcmp(prop, "text") && cJSON_IsString(v)) scopy(w->text, v->valuestring, sizeof(w->text));
    else if (!strcmp(prop, "color")) w->color = color_parse(v);
    else if (!strcmp(prop, "bg")) w->bg = color_parse(v);
    else if (!strcmp(prop, "visible")) w->hidden = !cJSON_IsTrue(v);
    else if (!strcmp(prop, "value") && cJSON_IsNumber(v)) { w->has_local = true; w->local = v->valuedouble; }
    else if (!strcmp(prop, "reset")) {   /* start the extremes, the graph and the timer again */
        w->has_mm = w->has_start = false;
        if (w->hist >= 0) { lhist_t *h = &L->hist[w->hist]; h->n = h->head = 0; h->cnt = 0; h->acc = 0; h->next = 0; }
        if (w->type == WT_TIMER) layout_timer_press(w, TM_RESET, 0);
    }
    else return false;
    w->rev++;
    return true;
}

/* ---------------------------------------------------------------- values -- */

static bool fresh(const layout_t *L, const lpath_t *p, int64_t now)
{
    return p->ts != 0 && (L->stale_s <= 0 || now - p->ts <= (int64_t)L->stale_s * 1000);
}

bool layout_path_num(const layout_t *L, int path, int64_t now, double *si)
{
    if (path < 0) return false;
    const lpath_t *p = &L->paths[path];
    if (!fresh(L, p, now)) return false;
    if (p->kind == V_NUM) { *si = p->num; return isfinite(p->num); }
    if (p->kind == V_BOOL) { *si = p->num; return true; }
    return false;
}

bool layout_widget_num(const layout_t *L, const lwidget_t *w, int64_t now, double *si)
{
    if (w->path >= 0) return layout_path_num(L, w->path, now, si);
    if (w->has_local) { *si = w->local; return true; }
    return false;
}

bool layout_path_truthy(const layout_t *L, int path, int64_t now)
{
    (void)now;
    if (path < 0) return false;
    const lpath_t *p = &L->paths[path];
    if (p->ts == 0) return false;   /* switch states are not "stale": they change rarely */
    if (p->kind == V_STR) return p->str[0] != 0;
    return p->num != 0;
}

side_t layout_widget_text(const layout_t *L, const lwidget_t *w, int64_t now, char *out, size_t n)
{
    if (w->path < 0) {
        if (w->has_local) return unit_format(w->unit, w->dec, w->local, out, n);
        scopy(out, w->type == WT_TEXT ? w->text : "--", n);
        return SIDE_NONE;
    }
    const lpath_t *p = &L->paths[w->path];
    if (!fresh(L, p, now)) {
        /* a text widget with static text falls back to it */
        scopy(out, (w->type == WT_TEXT && w->text[0]) ? w->text : "--", n);
        return SIDE_NONE;
    }
    if (p->kind == V_NONE) { scopy(out, "--", n); return SIDE_NONE; }
    if (p->kind == V_STR) { scopy(out, p->str, n); return SIDE_NONE; }
    if (p->kind == V_BOOL) { scopy(out, p->num ? "ON" : "OFF", n); return SIDE_NONE; }
    return unit_format(w->unit, w->dec, p->num, out, n);
}

/* ------------------------------------------------ graphs and extremes -- */

void layout_tick(layout_t *L, int64_t now)
{
    double si;
    for (int i = 0; i < L->nwidgets; i++) {
        lwidget_t *w = &L->wd[i];
        if (!w->minmax && w->hist < 0 && !w->since) continue;
        bool ok = layout_widget_num(L, w, now, &si);
        if (ok && w->since && !w->has_start) { w->start = (float)si; w->has_start = true; }
        float v = ok ? (float)unit_to_display(w->unit, si) : NAN;
        if (!isfinite(v)) ok = false;
        if (ok && w->minmax) {
            if (!w->has_mm) { w->vmin = w->vmax = v; w->has_mm = true; }
            if (v < w->vmin) w->vmin = v;
            if (v > w->vmax) w->vmax = v;
        }
        if (w->hist < 0) continue;
        lhist_t *h = &L->hist[w->hist];
        if (h->next == 0) h->next = now + h->step_ms;
        if (ok) {
            /* angles wrap: their mean means nothing, keep the last one */
            if (w->unit == U_ANGLE || w->unit == U_BEARING) { h->acc = v; h->cnt = 1; }
            else { h->acc += v; h->cnt++; }
        }
        if (now < h->next) continue;
        h->v[h->head] = h->cnt ? (float)(h->acc / h->cnt) : NAN;
        h->head = (h->head + 1) % L_HIST_N;
        if (h->n < L_HIST_N) h->n++;
        h->acc = 0;
        h->cnt = 0;
        h->next += h->step_ms;
        if (h->next <= now) h->next = now + h->step_ms;   /* was away for a while */
    }
}

float layout_hist_at(const lhist_t *h, int i)
{
    if (i < 0 || i >= h->n) return NAN;
    return h->v[(h->head + L_HIST_N - h->n + i) % L_HIST_N];
}

void layout_carry(layout_t *dst, const layout_t *src)
{
    for (int i = 0; i < dst->nwidgets; i++) {
        lwidget_t *d = &dst->wd[i];
        if (!d->minmax && d->hist < 0 && !d->since && d->type != WT_TIMER) continue;
        int k = layout_find_widget(src, d->id);
        if (k < 0) continue;
        const lwidget_t *s = &src->wd[k];
        if (s->type != d->type) continue;
        if (d->type == WT_TIMER) {
            if (s->mins == d->mins) { d->tm_run = s->tm_run; d->tm_zero = s->tm_zero; d->tm_left = s->tm_left; }
            continue;
        }
        if (s->unit != d->unit || s->path < 0 || d->path < 0 || strcmp(src->paths[s->path].path, dst->paths[d->path].path)) continue;
        if (d->since && s->since) { d->has_start = s->has_start; d->start = s->start; }
        if (d->minmax && s->minmax) { d->has_mm = s->has_mm; d->vmin = s->vmin; d->vmax = s->vmax; }
        if (d->hist >= 0 && s->hist >= 0 && s->mins == d->mins) {
            dst->hist[d->hist] = src->hist[s->hist];
            dst->hist[d->hist].widget = i;
        }
    }
}

/* --------------------------------------------------- zones and states -- */

zstate_t layout_zone(const lwidget_t *w, double v)
{
    zstate_t z = Z_NONE;
    if (!isfinite(v)) return z;
    for (int i = 0; i < w->nzones; i++) {
        if (v >= w->zones[i].lo && v <= w->zones[i].hi && w->zones[i].state > z) z = (zstate_t)w->zones[i].state;
    }
    return z;
}

int layout_alert_level(const layout_t *L, int path)
{
    if (path < 0) return -1;
    const lpath_t *p = &L->paths[path];   /* sent only when it changes: never stale */
    if (p->ts == 0) return -1;
    if (p->kind == V_NONE) return Z_NONE;  /* cleared */
    if (p->kind != V_STR) return -1;
    if (!strcmp(p->str, "nominal") || !strcmp(p->str, "normal")) return Z_NONE;
    if (!strcmp(p->str, "alert") || !strcmp(p->str, "warn")) return Z_WARN;
    if (!strcmp(p->str, "alarm") || !strcmp(p->str, "emergency")) return Z_ALARM;
    return -1;
}

int layout_select_index(const layout_t *L, const lwidget_t *w)
{
    if (w->path < 0 || w->sel < 0) return -1;
    const lpath_t *p = &L->paths[w->path];   /* like a switch: never stale */
    if (p->ts == 0 || p->kind == V_NONE) return -1;
    const lselect_t *s = &L->sel[w->sel];
    for (int i = 0; i < s->n; i++) {
        const char *v = s->val[i];
        if (p->kind == V_STR) { if (!strcmp(v, p->str)) return i; continue; }
        if (p->kind == V_BOOL && (!strcmp(v, p->num ? "true" : "false") || !strcmp(v, p->num ? "1" : "0"))) return i;
        if (p->kind == V_NUM) {
            char *end;
            double d = strtod(v, &end);
            if (end != v && !*end && d == p->num) return i;
        }
    }
    return -1;
}

int layout_switch(const layout_t *L, const lwidget_t *w, int path)
{
    static const char *const off[] = { "", "0", "off", "false", "standby", "disabled" };
    if (path < 0) return -1;
    const lpath_t *p = &L->paths[path];
    if (p->ts == 0 || p->kind == V_NONE) return -1;
    if (w && w->sel >= 0) return layout_select_index(L, w);
    if (p->kind != V_STR) return p->num != 0 && !isnan(p->num);
    for (size_t i = 0; i < sizeof(off) / sizeof(off[0]); i++) {
        const char *a = off[i], *b = p->str;
        while (*a && (*b == *a || (*b >= 'A' && *b <= 'Z' && *b + 32 == *a))) a++, b++;
        if (!*a && !*b) return 0;
    }
    return 1;
}

bool layout_since(const layout_t *L, const lwidget_t *w, int64_t now, double *si)
{
    double v;
    if (!w->since || !w->has_start || !layout_widget_num(L, w, now, &v)) return false;
    *si = v - w->start;
    return true;
}

double layout_tank_litres(const layout_t *L, const lwidget_t *w)
{
    if (w->cap > 0) return w->cap;
    int i = w->extra[PX_CAP];
    if (i < 0 || !L->paths[i].ts || L->paths[i].kind != V_NUM) return 0;   /* sent once: never stale */
    double l = L->paths[i].num * 1000;
    return l > 0 && l <= 1e6 ? l : 0;
}

double layout_step(const lwidget_t *w, double si, int d)
{
    double step = w->step, v = unit_to_display((unit_t)w->unit, si);
    /* 9.7 with a step of 1: + gives 10, - gives 9 */
    double k = v / step, at = round(k);
    if (fabs(k - at) > 1e-3) at = d > 0 ? floor(k) : ceil(k);
    v = (at + d) * step;
    if (v < w->min) v = w->min;
    if (v > w->max) v = w->max;
    return unit_to_si((unit_t)w->unit, v);
}

/* --------------------------------------------------------- autopilot -- */

static const lpath_t *str_path(const layout_t *L, int i)
{
    return i >= 0 && L->paths[i].ts && L->paths[i].kind == V_STR && L->paths[i].str[0] ? &L->paths[i] : NULL;
}

static bool pilot_off(const char *s)
{
    static const char *const off[] = { "standby", "off", "disabled", "disengaged" };
    for (size_t i = 0; i < sizeof(off) / sizeof(off[0]); i++) if (!strcmp(s, off[i])) return true;
    return false;
}

void layout_pilot(const layout_t *L, const lwidget_t *w, int64_t now, lpilot_t *o)
{
    memset(o, 0, sizeof(*o));
    o->opt = -1;
    strcpy(o->name, "--");
    const lpath_t *st = str_path(L, w->path), *md = str_path(L, w->extra[PX_MODE]);
    int e = w->extra[PX_ENGAGED];
    const lpath_t *en = e >= 0 && L->paths[e].ts && L->paths[e].kind == V_BOOL ? &L->paths[e] : NULL;
    const char *mode = NULL;
    if (st || en) {
        o->known = true;
        /* the state first: "engaged" may be an old value from another source */
        o->engaged = st && pilot_off(st->str) ? false : en ? en->num != 0 : true;
        o->fresh = fresh(L, st ? st : en, now);
        if (!o->engaged) strcpy(o->name, "STANDBY");
        else {
            /* some pilots name the mode in "state", others say "enabled" there and use "mode" */
            const lpath_t *c[2] = { st, md };
            for (int k = 0; k < 2 && o->opt < 0 && w->sel >= 0; k++) {
                const lselect_t *s = &L->sel[w->sel];
                for (int i = 0; c[k] && i < s->n && o->opt < 0; i++) if (!strcmp(s->val[i], c[k]->str)) { o->opt = i; mode = c[k]->str; }
            }
            if (!mode) mode = md ? md->str : st ? st->str : "engaged";
            const char *n = o->opt >= 0 ? L->sel[w->sel].opt[o->opt] : mode;
            size_t i = 0;
            for (; n[i] && i < sizeof(o->name) - 1; i++) o->name[i] = n[i] >= 'a' && n[i] <= 'z' ? n[i] - 32 : n[i];
            o->name[i] = 0;
            o->wind = strstr(mode, "wind") || strstr(mode, "Wind");
        }
    }
    int num = w->extra[PX_HEAD];
    if (o->engaged) {
        int a = o->wind ? w->extra[PX_TGT_AWA] : w->extra[PX_TGT_HDG], b = w->extra[PX_TGT];
        double v;
        num = layout_path_num(L, a, now, &v) ? a : layout_path_num(L, b, now, &v) ? b
            : a >= 0 && L->paths[a].ts && L->paths[a].kind == V_NUM ? a : b;
    }
    if (num < 0 || !L->paths[num].ts || L->paths[num].kind != V_NUM || !isfinite(L->paths[num].num)) return;
    o->num_fresh = fresh(L, &L->paths[num], now);
    o->has_num = o->engaged || o->num_fresh;   /* an old heading is no heading */
    o->num = L->paths[num].num;
}

/* ---------------------------------------------------------- race timer -- */

int64_t layout_timer_ms(const lwidget_t *w, int64_t now) { return w->tm_run ? w->tm_zero - now : w->tm_left; }

void layout_timer_press(lwidget_t *w, timerbtn_t b, int64_t now)
{
    int64_t left = layout_timer_ms(w, now);
    if (b == TM_RESET) {
        w->tm_run = false;
        w->tm_left = (int32_t)(w->mins * 60000);
    } else if (b == TM_SYNC) {   /* the committee's signal: to the nearest whole minute */
        if (left <= 0) return;   /* already started */
        left = (left + 30000) / 60000 * 60000;
        w->tm_left = (int32_t)left;
        w->tm_zero = now + left;
    } else if (w->tm_run) {
        w->tm_run = false;
        w->tm_left = (int32_t)(left < -86400000 ? -86400000 : left);
    } else {
        w->tm_run = true;
        w->tm_zero = now + left;
    }
}

void layout_timer_text(int64_t ms, char *out, size_t n)
{
    /* counting down, 0:01 stays until the start; after it, +0:00 is the first second */
    int64_t s = ms > 0 ? (ms + 999) / 1000 : -ms / 1000;
    if (s > 999 * 60 + 59) s = 999 * 60 + 59;
    snprintf(out, n, "%s%d:%02d", ms > 0 ? "" : "+", (int)(s / 60), (int)(s % 60));
}

/* -------------------------------------------------- position and clock -- */

void layout_coord_text(double deg, bool lon, char *out, size_t n)
{
    if (!isfinite(deg) || fabs(deg) > (lon ? 180.0 : 90.0)) { snprintf(out, n, "--"); return; }
    long t = lround(fabs(deg) * 60000.0);   /* 1/1000 minute: 59.9996' carries into the degrees */
    long m = t % 60000;
    snprintf(out, n, "%0*ld" DEG "%02ld.%03ld'%c", lon ? 3 : 2, t / 60000, m / 1000, m % 1000,
             deg < 0 ? (lon ? 'W' : 'S') : (lon ? 'E' : 'N'));
}

/* days since 1970-01-01, and back (proleptic Gregorian) */
static long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    int era = y / 400, yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    return era * 146097L + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}

static void civil_from_days(long z, int *y, int *m, int *d)
{
    z += 719468;
    long era = z / 146097;
    int doe = (int)(z - era * 146097);
    int yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    int doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *d = doy - (153 * mp + 2) / 5 + 1;
    *m = mp < 10 ? mp + 3 : mp - 9;
    *y = (int)(yoe + era * 400) + (*m <= 2);
}

bool layout_clock_text(const char *iso, int tz, clockfmt_t f, char *time, size_t nt, char *date, size_t nd)
{
    static const char mon[12][4] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    static const char pat[] = "dddd-dd-ddTdd:dd:dd";
    for (size_t i = 0; pat[i]; i++) {
        if (!iso || (pat[i] == 'd' ? iso[i] < '0' || iso[i] > '9' : iso[i] != pat[i])) return false;
    }
#define D2(i) ((iso[i] - '0') * 10 + iso[(i) + 1] - '0')
    int y = D2(0) * 100 + D2(2), mo = D2(5), d = D2(8), h = D2(11), mi = D2(14), s = D2(17);
#undef D2
    if (y < 1600 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59 || s > 60) return false;
    long min = days_from_civil(y, mo, d) * 1440 + h * 60 + mi + tz;
    if (s == 60) { s = 0; min++; }   /* leap second */
    long days = min >= 0 ? min / 1440 : -((-min + 1439) / 1440);
    int left = (int)(min - days * 1440);
    civil_from_days(days, &y, &mo, &d);
    if (f == CF_TIME) snprintf(time, nt, "%02d:%02d:%02d", left / 60, left % 60, s);
    else snprintf(time, nt, "%02d:%02d", left / 60, left % 60);
    snprintf(date, nd, "%d %s %d", d, mon[mo - 1], y);
    return true;
}
