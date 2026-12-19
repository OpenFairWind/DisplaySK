#pragma once
/*
 * Display model built from the compiled MDL layout (JSON v2 from the
 * signalk-mast-display plugin). Pure C + cJSON, no ESP-IDF deps (host-testable).
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "cJSON.h"

#define L_MAX_PAGES    16
#define L_MAX_WIDGETS  160
#define L_MAX_PATHS    128
#define L_ID           16
#define L_TITLE        24
#define L_TEXT         32
#define L_LABEL        16
#define L_PATH         96

typedef enum {
    U_RAW, U_KN, U_MS, U_KMH, U_DEG, U_ANGLE, U_BEARING,
    U_M, U_FT, U_NM, U_C, U_V, U_A, U_PCT
} unit_t;

typedef enum { WT_VALUE, WT_TEXT, WT_BUTTON, WT_BAR, WT_DIAL, WT_SLIDER, WT_LED } wtype_t;

enum { EV_CLICK = 1, EV_LONG = 2, EV_PRESS = 4, EV_RELEASE = 8, EV_CHANGE = 16 };

/* Theme color slots; C_RGB = literal color */
typedef enum { C_NONE, C_BG, C_FG, C_DIM, C_ACCENT, C_PANEL, C_PORT, C_STBD, C_LINE, C_RGB, C_SLOTS = C_RGB } cslot_t;
typedef struct { uint8_t slot; uint32_t rgb; } lcolor_t;

typedef enum { V_NONE, V_NUM, V_BOOL, V_STR } vkind_t;

typedef struct {
    char path[L_PATH];
    uint8_t kind;
    double num;
    char str[L_TEXT];
    int64_t ts;        /* ms, 0 = never */
} lpath_t;

#define GOTO_NONE (-1)
#define GOTO_NEXT (-2)
#define GOTO_PREV (-3)

typedef enum { SIDE_NONE = 0, SIDE_PORT = -1, SIDE_STBD = 1 } side_t;

typedef struct {
    char id[L_ID];
    uint8_t type, page;
    int16_t x, y, w, h, radius;
    int16_t path, state;          /* index in paths[] or -1 */
    uint8_t unit, dec, font, align; /* font 0 = auto; align 0 left, 1 center, 2 right */
    uint8_t events;
    int8_t goto_page;
    bool sep, labels;
    float min, max;
    int16_t sweep, rot, ticks, major;
    lcolor_t color, bg, oncolor, offcolor;
    char label[L_LABEL];
    char text[L_TEXT];
    /* runtime overrides set by commands */
    bool hidden, has_local;
    double local;
    uint32_t rev;
} lwidget_t;

typedef struct { char id[L_ID]; char title[L_TITLE]; uint16_t first, count; } lpage_t;

typedef struct {
    int w, h;             /* logical size: h > w = portrait, w > h = landscape */
    int screen_rot;       /* 0/90/180/270: rotation the display applies (plugin: orientation + mounting) */
    uint8_t swipe;        /* 0 off, 1 horizontal, 2 vertical */
    uint8_t indicator;    /* 0 off, 1 top, 2 bottom */
    bool tapnext;
    int stale_s;
    uint32_t day[C_SLOTS], night[C_SLOTS];
    int npages;
    lpage_t pages[L_MAX_PAGES];
    int nwidgets;
    lwidget_t wd[L_MAX_WIDGETS];
    int npaths;
    lpath_t paths[L_MAX_PATHS];
    /* state */
    int current;
    bool night_mode;
    uint32_t gen;         /* bumped on every new layout */
    uint32_t hash;        /* hash of the JSON the layout came from */
    double cmd_seq;
} layout_t;

/* Build L from the compiled JSON. Returns false and fills err on error. */
bool layout_parse(layout_t *L, const cJSON *root, char *err, size_t errlen);
/* Built-in single "Sail" page used until the plugin answers. */
void layout_default(layout_t *L);
uint32_t layout_hash(const char *s);

int layout_page_index(const layout_t *L, const char *id);
int layout_find_widget(const layout_t *L, const char *id);

/* Store a value received from Signal K. Returns the path index or -1. */
int layout_set_path(layout_t *L, const char *path, vkind_t kind, double num, const char *str, int64_t now_ms);

/* Apply one command {id, prop, value}. Returns false if unknown. */
bool layout_command(layout_t *L, const char *id, const char *prop, const cJSON *value);

/* Units */
unit_t unit_parse(const char *s);
const char *unit_label(unit_t u);
double unit_to_display(unit_t u, double si);      /* angle: signed -180..180, bearing 0..360 */
double unit_to_si(unit_t u, double disp);
side_t unit_format(unit_t u, int dec, double si, char *out, size_t n);

/* Widget value helpers (fresh = received less than stale_s ago, or set by command) */
bool layout_widget_num(const layout_t *L, const lwidget_t *w, int64_t now, double *si);
bool layout_path_truthy(const layout_t *L, int path, int64_t now);
/* Text a value/text widget should show; returns port/starboard side. */
side_t layout_widget_text(const layout_t *L, const lwidget_t *w, int64_t now, char *out, size_t n);

/* Resolve a color for the current palette (literal colors are tinted red at night). */
uint32_t layout_color(const layout_t *L, lcolor_t c, cslot_t fallback);
uint32_t layout_slot(const layout_t *L, cslot_t s);
