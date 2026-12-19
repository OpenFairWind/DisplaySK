#include "layout.h"

#include <math.h>
#include <stdio.h>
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
};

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
    else return false;
    w->rev++;
    return true;
}

/* ---------------------------------------------------------------- values -- */

static bool fresh(const layout_t *L, const lpath_t *p, int64_t now)
{
    return p->ts != 0 && (L->stale_s <= 0 || now - p->ts <= (int64_t)L->stale_s * 1000);
}

bool layout_widget_num(const layout_t *L, const lwidget_t *w, int64_t now, double *si)
{
    if (w->path >= 0) {
        const lpath_t *p = &L->paths[w->path];
        if (!fresh(L, p, now)) return false;
        if (p->kind == V_NUM) { *si = p->num; return isfinite(p->num); }
        if (p->kind == V_BOOL) { *si = p->num; return true; }
        return false;
    }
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
    if (p->kind == V_STR) { scopy(out, p->str, n); return SIDE_NONE; }
    if (p->kind == V_BOOL) { scopy(out, p->num ? "ON" : "OFF", n); return SIDE_NONE; }
    return unit_format(w->unit, w->dec, p->num, out, n);
}
