#pragma once
/*
 * Display model built from the compiled MDL layout (JSON v2 from the
 * displaysk-editor plugin). Pure C + cJSON, no ESP-IDF deps (host-testable).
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
#define L_STR          64   /* string values: notification messages are longer than L_TEXT */
#define L_MAX_EXTRA    6    /* further paths of a widget that shows several values ("p") */
#define L_MAX_ZONES    4
#define L_MAX_OPTS     6
#define L_MAX_SELECT   16   /* select and autopilot widgets (more are skipped) */
#define L_MAX_HIST     16   /* graphs: graph widgets, and values with "mins" */
#define L_HIST_N       120  /* points per graph */
#define L_MAX_TABS     8    /* pages in a tab bar */
#define L_MAX_ROWS     4    /* values of a card */
#define L_MAX_PLANS    4    /* drawings of the boat, all together: */
#define L_MAX_SHAPES   160
#define L_MAX_POINTS   2000
#define L_SHAPE_POINTS 64

typedef enum {
    U_RAW, U_KN, U_MS, U_KMH, U_DEG, U_ANGLE, U_BEARING,
    U_M, U_FT, U_NM, U_C, U_V, U_A, U_PCT,
    U_W, U_HZ, U_L
} unit_t;

typedef enum {
    WT_VALUE, WT_TEXT, WT_BUTTON, WT_BAR, WT_DIAL, WT_SLIDER, WT_LED,
    /* drawn by widgets.c */
    WT_POSITION, WT_CLOCK, WT_COMPASS, WT_WIND, WT_HEEL, WT_HORIZON, WT_GRAPH, WT_SELECT, WT_TIMER, WT_BATTERY, WT_ALERT,
    WT_AUTOPILOT,
    WT_TABS, WT_SWITCH, WT_DIMMER, WT_STEPPER, WT_CARD, WT_FLOW, WT_TANK, WT_BOAT
} wtype_t;

/* What the entries of lwidget_t.extra[] are, by type (mdl.js expandPaths) */
enum { PX_LON = 0 };                                  /* position: path is the latitude */
enum { PX_COG = 0, PX_WPT };                          /* compass */
enum { PX_AWS = 0, PX_TWA, PX_TWS, PX_HDG };          /* wind: path is the apparent angle */
enum { PX_PITCH = 0 };                                /* horizon: path is the roll */
enum { PX_VOLT = 0, PX_AMP, PX_TEMP, PX_LEFT };       /* battery: path is the state of charge */
enum { PX_MSG = 0 };                                  /* alert: path is the state */
enum { PX_TGT = 0, PX_TGT_HDG, PX_TGT_AWA, PX_MODE, PX_ENGAGED, PX_HEAD };   /* autopilot: path is the state */
enum { PX_SWITCH = 0 };                               /* dimmer: path is the level */
enum { PX_CAP = 0 };                                  /* tank: path is the level (0..1) */

typedef enum { DIR_RIGHT, DIR_LEFT, DIR_UP, DIR_DOWN } dir_t;

typedef enum { Z_NONE, Z_NOMINAL, Z_WARN, Z_ALARM } zstate_t;
typedef struct { float lo, hi; uint8_t state; } lzone_t;   /* display units; -INFINITY / INFINITY = open */

typedef enum { CF_TIME, CF_HM, CF_DATE, CF_DATETIME } clockfmt_t;
/* The buttons of an autopilot widget: the four corrections, STANDBY, then the modes
   (its options), then tack to port and to starboard when the layout asks for them. */
enum { AP_M10, AP_M1, AP_P1, AP_P10, AP_STANDBY, AP_MODES };
#define AP_CONFIRM_MS 4000   /* a mode or a tack needs a second tap within this time */

typedef enum { TM_STARTSTOP, TM_SYNC, TM_RESET, TM_BUTTONS } timerbtn_t;

enum { EV_CLICK = 1, EV_LONG = 2, EV_PRESS = 4, EV_RELEASE = 8, EV_CHANGE = 16 };

/* Theme color slots; C_RGB = literal color */
typedef enum { C_NONE, C_BG, C_FG, C_DIM, C_ACCENT, C_PANEL, C_PORT, C_STBD, C_LINE, C_RGB, C_SLOTS = C_RGB } cslot_t;
typedef struct { uint8_t slot; uint32_t rgb; } lcolor_t;

typedef enum { V_NONE, V_NUM, V_BOOL, V_STR } vkind_t;

typedef struct {
    char path[L_PATH];
    uint8_t kind;
    double num;
    char str[L_STR];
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
    int16_t extra[L_MAX_EXTRA];   /* index in paths[] or -1; see PX_* */
    lzone_t zones[L_MAX_ZONES];
    uint8_t nzones, clock_fmt;
    bool minmax, vert, tacks;     /* tacks: an autopilot with tack buttons */
    int16_t tz;                   /* minutes added to UTC */
    int16_t tack;                 /* degrees, 0 = no bands */
    float mins;                   /* graph length, timer start; 0 = none */
    float step;                   /* stepper, display units */
    float idle;                   /* flow: SI, no arrows below it */
    float cap;                    /* tank: litres, 0 = from its path */
    uint8_t dir;                  /* flow: dir_t */
    bool since, swatch;           /* tank and battery: change since start; switch: two colors */
    uint8_t runit[L_MAX_ROWS], rdec[L_MAX_ROWS], nrows;   /* card */
    uint16_t tabs;                /* tab bar: bit n = page n */
    int8_t plan;                  /* boat: index in plans[] or -1 */
    int8_t hist, sel;             /* index in hist[] / sel[] or -1 */
    char label[L_LABEL];
    char text[L_TEXT];
    /* runtime overrides set by commands */
    bool hidden, has_local;
    double local;
    uint32_t rev;
    /* recorded extremes (minmax), display units */
    bool has_mm;
    float vmin, vmax;
    /* the first value since start or reset (since), SI */
    bool has_start;
    float start;
    /* race timer: running = counts to tm_zero (ms clock); stopped = tm_left ms to go */
    bool tm_run;
    int64_t tm_zero;
    int32_t tm_left;
} lwidget_t;

/* A graph: the last L_HIST_N points, display units, NAN where there was no data. */
typedef struct {
    int16_t widget;
    int32_t step_ms;
    int64_t next;       /* when the current point closes; 0 = not started */
    double acc;
    uint32_t cnt;
    uint16_t head, n;   /* next slot, points stored */
    float v[L_HIST_N];
} lhist_t;

typedef struct { uint8_t n; char opt[L_MAX_OPTS][L_LABEL]; char val[L_MAX_OPTS][L_LABEL]; } lselect_t;

typedef struct { char id[L_ID]; char title[L_TITLE]; uint16_t first, count; } lpage_t;

/* A drawing of the boat: shapes in plan units, painted in order. */
typedef enum { SH_POLY, SH_LINE, SH_TEXT } shkind_t;
typedef struct {
    uint8_t kind, font, align, sw;   /* sw: outline width, plan units */
    lcolor_t fill, stroke, on;       /* on: replaces fill (of a line: stroke) while state is on */
    int16_t state;                   /* index in paths[] or -1 */
    uint16_t first, n;               /* points: pts[2 * first] ... */
    char text[L_TITLE];
} lshape_t;
typedef struct { char id[L_ID]; int16_t w, h; uint16_t first, count; } lplan_t;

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
    int nhist;
    lhist_t hist[L_MAX_HIST];
    int nsel;
    lselect_t sel[L_MAX_SELECT];
    int nplans, nshapes, npoints;
    lplan_t plans[L_MAX_PLANS];
    lshape_t shapes[L_MAX_SHAPES];
    int16_t pts[2 * L_MAX_POINTS];
    uint8_t smooth[L_MAX_POINTS];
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

/* Positions, the attitude and notifications arrive as objects; the layout names their members
   (navigation.position.latitude). The path of the object, to subscribe to, into out: true;
   false when path is not a member of one. Same rule as mdl.js objectOf(). */
bool layout_object_path(const char *path, char *out, size_t n);
/* Must every change of paths[path] reach the display at once? True for the controls and the states
   (switch, button, lamp, alert, autopilot...), false for what is only measured: the server may
   thin that out, as long as the last value comes. */
bool layout_path_every(const layout_t *L, int path);
/* A JSON value from Signal K: a scalar, an object (each member) or null (clears an object's
   members: a notification that went away). Returns how many paths of the layout it set. */
int layout_set_json(layout_t *L, const char *path, const cJSON *val, int64_t now_ms);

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

/* The same for a value given by path index (extra[]) */
bool layout_path_num(const layout_t *L, int path, int64_t now, double *si);

/* Record graphs and extremes; call often (ui.c refresh, 10 Hz), whatever page is shown. */
void layout_tick(layout_t *L, int64_t now);
/* A new layout keeps the graphs, extremes and timers of the widgets it still has (same id, path…). */
void layout_carry(layout_t *dst, const layout_t *src);
/* Graph point i, 0 = oldest */
float layout_hist_at(const lhist_t *h, int i);

/* Most severe zone a value (display units) is in */
zstate_t layout_zone(const lwidget_t *w, double disp);
/* Notification state: Z_NONE = no alarm, Z_WARN, Z_ALARM; -1 = unknown or no data */
int layout_alert_level(const layout_t *L, int path);
/* Option a select widget's path selects, or -1 */
int layout_select_index(const layout_t *L, const lwidget_t *w);
/* Is the switch at this path on? 1, 0, or -1 when nothing was heard. Never stale. With the two
   options of a switch widget (w->sel) their values decide; w may be NULL. */
int layout_switch(const layout_t *L, const lwidget_t *w, int path);
/* Change since the first value, SI; false when there is none yet */
bool layout_since(const layout_t *L, const lwidget_t *w, int64_t now, double *si);
/* Size of a tank in litres, 0 = not known */
double layout_tank_litres(const layout_t *L, const lwidget_t *w);
/* The value after d presses of + (or -, d < 0) from si: on the grid of steps, inside min..max */
double layout_step(const lwidget_t *w, double si, int d);

/* What an autopilot widget shows. Its state is the last one heard: when it is older than the
   stale time it is kept but no longer fresh (drawn dim), because some pilots send it only
   when it changes. */
typedef struct {
    bool known, engaged, fresh;
    int opt;             /* the option that is active, or -1 */
    bool wind;           /* steering to a wind angle */
    bool has_num, num_fresh;
    double num;          /* rad: the target, or the heading when not engaged */
    char name[L_TEXT];   /* AUTO, STANDBY, ... or -- */
} lpilot_t;
void layout_pilot(const layout_t *L, const lwidget_t *w, int64_t now, lpilot_t *out);

/* Race timer: ms to the start (negative = since the start), and its three buttons */
int64_t layout_timer_ms(const lwidget_t *w, int64_t now);
void layout_timer_press(lwidget_t *w, timerbtn_t b, int64_t now);
void layout_timer_text(int64_t ms, char *out, size_t n);          /* 5:00, +0:12 */

/* 40.853333 -> 40°51.200'N ("--" when out of range) */
void layout_coord_text(double deg, bool lon, char *out, size_t n);
/* ISO 8601 UTC + tz minutes -> "14:05:09" / "14:05" and "21 Dec 2026"; false when not a date */
bool layout_clock_text(const char *iso, int tz_min, clockfmt_t f, char *time, size_t nt, char *date, size_t nd);

/* Amber, for warnings: not a theme color (dark red at night like any literal color) */
#define L_WARN_RGB 0xFFB000

/* Resolve a color for the current palette (literal colors are tinted red at night). */
uint32_t layout_color(const layout_t *L, lcolor_t c, cslot_t fallback);
uint32_t layout_slot(const layout_t *L, cslot_t s);
