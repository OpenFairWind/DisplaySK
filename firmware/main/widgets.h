#pragma once
/*
 * The drawn widgets: position, clock, compass, wind, heel, horizon, graph, select,
 * timer, battery, alert and autopilot, and the parts the older widgets borrow (a graph behind a
 * number, colored zones on dials and bars). Each is one LVGL object that draws itself
 * from a snapshot of its values, so it never reads g_layout while LVGL renders.
 *
 * LVGL task only. The functions that take a layout_t are called with g_layout_mtx held.
 */
#include <stdbool.h>
#include "layout.h"
#include "lvgl.h"

typedef enum {
    WGT_WIDGET,       /* the widget itself, by its type */
    WGT_SPARK,        /* the graph behind a value */
    WGT_DIAL_ZONES,   /* zone arcs on a dial */
    WGT_BAR_ZONES,    /* zone strip along a bar */
} wgt_kind_t;

typedef struct wgt wgt_t;

static inline bool wgt_is(uint8_t type) { return type >= WT_POSITION; }

/* A child of parent that fills its content area; freed with its object. NULL: out of memory. */
wgt_t *wgt_create(lv_obj_t *parent, const lwidget_t *w, wgt_kind_t kind);
/* The choices of a select widget (layout_t.sel[]). */
void wgt_set_options(wgt_t *g, const lselect_t *s);
lv_obj_t *wgt_obj(wgt_t *g);
/* Take the values to show; redraws only when something changed. */
void wgt_update(wgt_t *g, const layout_t *L, const lwidget_t *w, int64_t now);

/* Buttons inside a widget (the options of a select, the timer's three): how many, which one
   is at a screen point (-1 = none), and which one the keyboard is on (-1 = none). */
int wgt_buttons(const wgt_t *g);
int wgt_hit(wgt_t *g, const lv_point_t *p);
void wgt_set_hot(wgt_t *g, int button);
int wgt_hot(const wgt_t *g);
/* Where a button is on the screen. */
void wgt_button_area(wgt_t *g, int button, lv_area_t *a);
/* A button of an autopilot widget was pressed: true = send this event. False: it asks for a
   second press first (a mode, a tack), or does nothing now (a correction with the pilot off). */
bool wgt_pilot_press(wgt_t *g, int button, int64_t now, const char **event, int *value);
/* The button the widget's state stands for: the selected option, STANDBY of an autopilot, or 0. */
int wgt_current(const wgt_t *g);
