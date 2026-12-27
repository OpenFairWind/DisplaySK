/*
 * Renders the layout (pages + widgets) with LVGL, handles swipes between
 * pages and sends touch events from active widgets back to Signal K.
 *
 * Runs entirely in the LVGL task. Reads g_layout under g_layout_mtx.
 */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "esp_timer.h"
#include "hid_boot.h"
#include "keynav.h"
#include "settings_ui.h"
#include "sk_client.h"
#include "splash.h"
#include "widgets.h"

LV_FONT_DECLARE(font_value_220);
LV_FONT_DECLARE(font_value_160);
LV_FONT_DECLARE(font_value_120);
LV_FONT_DECLARE(font_value_80);

static const lv_font_t *const k_num[] = { &font_value_220, &font_value_160, &font_value_120, &font_value_80 };
#define N_NUM 4

typedef struct {
    lv_obj_t *root, *main, *label, *unit, *value, *needle, *range;
    wgt_t *g;           /* the drawn widget, or the graph or zones of another */
    int idx;            /* widget index in g_layout->wd */
    uint32_t rev;
    char last[L_TEXT];
    int8_t num_font;    /* largest numeric font that fits the height */
    int8_t last_on;
    int32_t last_int;
    int8_t last_zone;
    float last_min, last_max;
    bool pressed;
    bool dragged;       /* the current press moved the level of a dimmer: no click */
} wui_t;

static wui_t s_w[L_MAX_WIDGETS];
static lv_obj_t *s_scr[L_MAX_PAGES];
static int s_npages;
static int s_shown = -1;
static uint32_t s_gen;
static int s_night = -1;
static lv_obj_t *s_ind;
static bool s_gesture;     /* a swipe happened during the current press: no click */
static int64_t s_press_ms; /* when the current press on the page began */
/* A tap on the page title (the indicator at the top or bottom, or the warning
   that replaces it) opens settings. With no title shown (indicator=off and no
   warning), holding an empty spot of the page this long does it instead, so
   settings are always reachable. */
#define SETTINGS_HOLD_MS 3000

/* Keyboard focus mode (Enter or Space on a page): the arrows move a frame
   between the page's active widgets, Enter/Space clicks the framed one, Esc
   leaves. On a slider, Enter starts sliding: the arrows move it, Enter keeps
   the value (and sends it), Esc puts it back. */
static bool s_focus_mode;
static int s_focus = -1;     /* widget index in g_layout->wd, -1 = none */
static bool s_edit;          /* sliding the framed slider */
static int32_t s_edit_v0;    /* its value before, for Esc */
#define FOCUS_W 6            /* frame width, drawn inside the widget */
#define SLIDER_STEP 50       /* of 1000: 20 steps over the range */

#ifndef UI_ROTATION_OFFSET
#ifdef CONFIG_MAST_ROTATION_OFFSET
#define UI_ROTATION_OFFSET CONFIG_MAST_ROTATION_OFFSET
#else
#define UI_ROTATION_OFFSET 0
#endif
#endif

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }
static void lock(void) { xSemaphoreTake(g_layout_mtx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(g_layout_mtx); }

static lv_color_t col(const layout_t *L, lcolor_t c, cslot_t fb) { return lv_color_hex(layout_color(L, c, fb)); }
static lv_color_t slot(const layout_t *L, cslot_t s) { return lv_color_hex(layout_slot(L, s)); }

static const lv_font_t *text_font(int px)
{
    if (px >= 48) return &lv_font_montserrat_48;
    if (px >= 40) return &lv_font_montserrat_40;
    if (px >= 28) return &lv_font_montserrat_28;
    return &lv_font_montserrat_20;
}

static const lv_font_t *label_font_for(int h)
{
    return h >= 240 ? &lv_font_montserrat_40 : h >= 140 ? &lv_font_montserrat_28 : &lv_font_montserrat_20;
}

static bool numeric_text(const char *s)
{
    for (; *s; s++) {
        if (strchr("0123456789.-+ PS:'NEW", *s)) continue;
        if ((uint8_t)s[0] == 0xC2 && (uint8_t)s[1] == 0xB0) { s++; continue; }   /* ° */
        return false;
    }
    return true;
}

/* --------------------------------------------------------------- pages -- */

static void focus_page_changed(void);

static void update_indicator(void)
{
    lock();
    const layout_t *L = g_layout;
    sk_auth_t auth = sk_client_auth();
    sk_cert_t cert;
    sk_client_cert(&cert);
    const char *warn = cert.state == SK_CERT_CHANGED ? "SERVER CERTIFICATE CHANGED  -  tap here"
                       : !sk_client_connected()   ? "NO SIGNAL K  -  tap here for settings"
                       : auth == SK_AUTH_PENDING  ? "APPROVE THIS DISPLAY IN SIGNAL K ADMIN"
                       : auth == SK_AUTH_DENIED   ? "SIGNAL K ACCESS DENIED  -  tap here for settings"
                       : auth == SK_AUTH_READONLY ? "SIGNAL K: READ-ONLY ACCESS"
                       : auth == SK_AUTH_REFUSED  ? "SIGNAL K TAKES NO ACCESS REQUESTS"
                                                  : NULL;
    if (warn) {
        if (strcmp(lv_label_get_text(s_ind), warn) != 0) lv_label_set_text(s_ind, warn);
        lv_obj_set_style_text_color(s_ind, slot(L, C_PORT), 0);
        lv_obj_set_hidden(s_ind, false);
    } else if (L->indicator == 0 || s_shown < 0) {
        lv_obj_set_hidden(s_ind, true);
    } else {
        char t[48];
        snprintf(t, sizeof(t), "%s  %d/%d", L->pages[s_shown].title, s_shown + 1, L->npages);
        if (strcmp(lv_label_get_text(s_ind), t) != 0) lv_label_set_text(s_ind, t);
        lv_obj_set_style_text_color(s_ind, slot(L, C_DIM), 0);
        lv_obj_set_hidden(s_ind, false);
    }
    /* the label's padding makes the touch target: keep the text where it was */
    lv_obj_align(s_ind, L->indicator == 2 ? LV_ALIGN_BOTTOM_MID : LV_ALIGN_TOP_MID, 0, 0);
    unlock();
}

static void show_page(int idx, int dir, bool vertical)
{
    if (idx < 0 || idx >= s_npages || idx == s_shown) return;
    lv_screen_load_anim_t a = dir == 0 ? LV_SCREEN_LOAD_ANIM_NONE
                            : vertical ? (dir > 0 ? LV_SCREEN_LOAD_ANIM_MOVE_TOP : LV_SCREEN_LOAD_ANIM_MOVE_BOTTOM)
                                       : (dir > 0 ? LV_SCREEN_LOAD_ANIM_MOVE_LEFT : LV_SCREEN_LOAD_ANIM_MOVE_RIGHT);
    lv_screen_load_anim(s_scr[idx], a, dir ? 220 : 0, 0, false);
    s_shown = idx;
    for (int i = 0; i < L_MAX_WIDGETS; i++) s_w[i].last[0] = 0x7F, s_w[i].last_on = -1, s_w[i].last_int = INT32_MIN;
    update_indicator();
    focus_page_changed();
}

/* Local page change (swipe, goto, tap): show it and tell Signal K. */
static void go_page(int idx, int dir)
{
    lock();
    bool vertical = g_layout->swipe == 2;
    int n = g_layout->npages;
    unlock();
    if (idx < 0 || idx >= n) return;
    sk_client_set_page(idx);
    show_page(idx, dir, vertical);
}

static void step_page(int delta)
{
    lock();
    int n = g_layout->npages;
    unlock();
    if (n < 2 || s_shown < 0) return;
    go_page(((s_shown + delta) % n + n) % n, delta);
}

/* ----------------------------------------------------------- settings -- */

static void focus_leave(void);

static void settings_closed(void)
{
    /* back to the page that was shown; a new layout or palette that arrived
       meanwhile is built by the next refresh() */
    if (s_shown >= 0 && s_shown < s_npages) lv_screen_load(s_scr[s_shown]);
    for (int i = 0; i < L_MAX_WIDGETS; i++) s_w[i].last[0] = 0x7F, s_w[i].last_on = -1, s_w[i].last_int = INT32_MIN;
    lock();
    bool same = g_layout->gen == s_gen && (int)g_layout->night_mode == s_night;
    unlock();
    if (same) update_indicator();   /* else s_shown is the old layout's: the rebuild updates it */
}

static void open_settings(void)
{
    lock();
    const layout_t *L = g_layout;
    settings_colors_t c = {
        .bg = layout_slot(L, C_BG), .fg = layout_slot(L, C_FG), .dim = layout_slot(L, C_DIM),
        .accent = layout_slot(L, C_ACCENT), .panel = layout_slot(L, C_PANEL), .line = layout_slot(L, C_LINE),
        .bad = layout_slot(L, C_PORT), .good = layout_slot(L, C_STBD),
    };
    unlock();
    focus_leave();
    lv_obj_set_hidden(s_ind, true);
    settings_ui_open(&c, settings_closed);
}

static void screen_event_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) {
        s_gesture = false;
        s_press_ms = now_ms();
    } else if (code == LV_EVENT_LONG_PRESSED_REPEAT) {
        bool on_page = lv_event_get_current_target(e) != s_ind;
        if (!s_gesture && on_page && lv_obj_is_hidden(s_ind) && now_ms() - s_press_ms >= SETTINGS_HOLD_MS) {
            s_gesture = true;   /* the release must not count as a tap */
            open_settings();
        }
    } else if (code == LV_EVENT_GESTURE) {
        lv_dir_t d = lv_indev_get_gesture_dir(lv_indev_active());
        lock();
        int swipe = g_layout->swipe;
        unlock();
        int delta = 0;
        if (swipe == 1) delta = d == LV_DIR_LEFT ? 1 : d == LV_DIR_RIGHT ? -1 : 0;
        if (swipe == 2) delta = d == LV_DIR_TOP ? 1 : d == LV_DIR_BOTTOM ? -1 : 0;
        if (delta) {
            s_gesture = true;
            step_page(delta);
        }
    } else if (code == LV_EVENT_CLICKED && !s_gesture) {
        if (lv_event_get_current_target(e) == s_ind) {   /* tap on the page title */
            open_settings();
            return;
        }
        lock();
        bool tap = g_layout->tapnext;
        unlock();
        if (tap) step_page(1);
    }
}

/* ------------------------------------------------------ widget events -- */

static double slider_si(const lwidget_t *w, lv_obj_t *slider)
{
    double disp = w->min + (w->max - w->min) * lv_slider_get_value(slider) / 1000.0;
    return unit_to_si(w->unit, disp);
}

/* A button inside a widget: an option of a select, one of the timer's or of the autopilot's. */
static void press_button(wui_t *u, const lwidget_t *w, const char *page, int b)
{
    if (w->type == WT_TABS) {
        int to = wgt_tab_page(u->g, b);
        if (to >= 0 && to != s_shown) go_page(to, to > s_shown ? 1 : -1);
        return;
    }
    if (w->type == WT_STEPPER) {
        double si;
        if (wgt_step_press(u->g, b, now_ms(), &si)) sk_client_send_event(page, w->id, "change", true, si);
        return;
    }
    if (w->type == WT_DIMMER) {
        if (b == 0) sk_client_send_event(page, w->id, "switch", true, wgt_switch_next(u->g));
        return;
    }
    if (w->type == WT_SELECT) {
        sk_client_send_event(page, w->id, "change", true, b);   /* the plugin knows the option's value */
        return;
    }
    if (w->type == WT_AUTOPILOT) {
        const char *ev;
        int v;
        if (wgt_pilot_press(u->g, b, now_ms(), &ev, &v)) sk_client_send_event(page, w->id, ev, strcmp(ev, "standby") != 0, v);
        return;
    }
    lock();   /* the timer runs in the layout, so it goes on when the page changes */
    if (u->idx < g_layout->nwidgets && g_layout->wd[u->idx].type == WT_TIMER) {
        layout_timer_press(&g_layout->wd[u->idx], (timerbtn_t)b, now_ms());
    }
    unlock();
}

static void widget_event_cb(lv_event_t *e)
{
    wui_t *u = lv_event_get_user_data(e);
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_PRESSED) s_gesture = false;
    /* Only these. LVGL also sends size, style and draw events, some of them from
       lv_obj_update_layout() inside refresh(), which holds the mutex: taking it again
       here would stop the display for good. */
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST &&
        code != LV_EVENT_LONG_PRESSED && code != LV_EVENT_CLICKED && code != LV_EVENT_PRESSING &&
        code != LV_EVENT_VALUE_CHANGED) return;
    if (code == LV_EVENT_PRESSING && !u->dragged) return;

    lock();
    const layout_t *L = g_layout;
    if (u->idx >= L->nwidgets) { unlock(); return; }
    lwidget_t w = L->wd[u->idx];
    char page[L_ID];
    snprintf(page, sizeof(page), "%s", L->pages[w.page].id);
    int npages = L->npages;
    unlock();

    switch (code) {
    case LV_EVENT_PRESSED:
        u->pressed = true;
        u->dragged = false;
        if (w.type == WT_DIMMER) {
            lv_point_t p;
            lv_indev_t *in = lv_indev_active();
            if (in) { lv_indev_get_point(in, &p); u->dragged = wgt_dim_drag(u->g, &p, true); }
            lv_obj_set_gesture_bubble(u->root, !u->dragged);   /* sliding the level must not swipe pages */
        }
        if (w.events & EV_PRESS) sk_client_send_event(page, w.id, "press", false, 0);
        break;
    case LV_EVENT_PRESSING: {   /* the finger on a dimmer */
        lv_point_t p;
        lv_indev_t *in = lv_indev_active();
        if (in) { lv_indev_get_point(in, &p); wgt_dim_drag(u->g, &p, false); }
        break;
    }
    case LV_EVENT_RELEASED:
    case LV_EVENT_PRESS_LOST:
        if (!u->pressed) break;   /* send one release per press */
        u->pressed = false;
        if (w.events & EV_RELEASE) sk_client_send_event(page, w.id, "release", false, 0);
        if (w.type == WT_SLIDER && (w.events & EV_CHANGE)) {
            sk_client_send_event(page, w.id, "change", true, slider_si(&w, u->main));
        }
        double level;
        if (u->dragged && wgt_dim_end(u->g, true, now_ms(), &level)) sk_client_send_event(page, w.id, "change", true, level);
        break;
    case LV_EVENT_LONG_PRESSED:
        if (!s_gesture && (w.events & EV_LONG)) sk_client_send_event(page, w.id, "long", false, 0);
        break;
    case LV_EVENT_CLICKED:
        if (s_gesture || u->dragged) break;
        if (w.type == WT_SWITCH) sk_client_send_event(page, w.id, "change", true, wgt_switch_next(u->g));
        if (wgt_buttons(u->g)) {
            lv_point_t p;
            lv_indev_t *in = lv_indev_active();
            int b = -1;
            if (in) { lv_indev_get_point(in, &p); b = wgt_hit(u->g, &p); }
            if (b >= 0) press_button(u, &w, page, b);
        }
        if (w.events & EV_CLICK) sk_client_send_event(page, w.id, "click", false, 0);
        if (w.goto_page == GOTO_NEXT) step_page(1);
        else if (w.goto_page == GOTO_PREV) step_page(-1);
        else if (w.goto_page >= 0 && w.goto_page < npages) go_page(w.goto_page, w.goto_page > s_shown ? 1 : -1);
        break;
    case LV_EVENT_VALUE_CHANGED:
        if (w.type == WT_SLIDER && u->value) {
            char t[L_TEXT];
            unit_format(w.unit, w.dec, slider_si(&w, u->main), t, sizeof(t));
            lv_label_set_text(u->value, t);
        }
        break;
    default:
        break;
    }
}

/* does a tap on it do something? (its own buttons, an event, another page) */
static bool active(const lwidget_t *w)
{
    return w->events || w->goto_page != GOTO_NONE || w->type == WT_TIMER || w->type == WT_AUTOPILOT || w->type == WT_TABS;
}

static void make_active(wui_t *u, lv_obj_t *obj, const lwidget_t *w)
{
    if (!active(w)) return;
    lv_obj_set_clickable(obj, true);
    lv_obj_add_event_cb(obj, widget_event_cb, LV_EVENT_ALL, u);
}

/* ------------------------------------------------------------- widgets -- */

static lv_obj_t *mk_box(lv_obj_t *parent, const layout_t *L, const lwidget_t *w)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o, w->x, w->y);
    lv_obj_set_size(o, w->w, w->h);
    lv_obj_set_scrollable(o, false);
    lv_obj_set_clickable(o, false);
    lv_obj_set_style_radius(o, w->radius, 0);
    lv_obj_set_style_pad_all(o, w->type == WT_FLOW || w->type == WT_BOAT ? 0 : w->h >= 140 ? 14 : 8, 0);
    if (w->bg.slot != C_NONE) {
        lv_obj_set_style_bg_color(o, col(L, w->bg, C_PANEL), 0);
        lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    }
    if (w->sep) {
        lv_obj_set_style_border_side(o, LV_BORDER_SIDE_BOTTOM, 0);
        lv_obj_set_style_border_width(o, 3, 0);
        lv_obj_set_style_border_color(o, slot(L, C_LINE), 0);
    }
    return o;
}

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *f, lv_color_t c, const char *txt)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c, 0);
    lv_label_set_text(l, txt);
    return l;
}

static void build_widget(lv_obj_t *scr, const layout_t *L, int i)
{
    const lwidget_t *w = &L->wd[i];
    wui_t *u = &s_w[i];
    memset(u, 0, sizeof(*u));
    u->idx = i;
    u->rev = w->rev;
    u->last[0] = 0x7F;
    u->last_on = -1;
    u->last_int = INT32_MIN;
    u->last_zone = -1;
    u->last_min = NAN;
    const lv_font_t *lf = label_font_for(w->h);
    lv_color_t fg = col(L, w->color, C_FG), dim = slot(L, C_DIM);

    switch (w->type) {
    case WT_VALUE: {
        u->root = mk_box(scr, L, w);
        u->label = mk_label(u->root, lf, dim, w->label);
        lv_obj_align(u->label, LV_ALIGN_TOP_LEFT, 0, 0);
        u->unit = mk_label(u->root, lf, dim, unit_label(w->unit));
        lv_obj_align(u->unit, LV_ALIGN_TOP_RIGHT, 0, 0);
        int avail = w->h - 2 * lv_obj_get_style_pad_top(u->root, 0) - lv_font_get_line_height(lf);
        int up = 0;
        if (w->minmax) {   /* "min max" line at the bottom, the number moves up */
            const lv_font_t *rf = label_font_for(w->h / 2);
            u->range = mk_label(u->root, rf, dim, "");
            lv_obj_align(u->range, LV_ALIGN_BOTTOM_MID, 0, 0);
            up = lv_font_get_line_height(rf);
            avail -= up;
        }
        if (w->hist >= 0) {
            u->g = wgt_create(u->root, w, WGT_SPARK);
            if (u->g) lv_obj_move_background(wgt_obj(u->g));
        }
        u->num_font = N_NUM - 1;
        for (int f = 0; f < N_NUM; f++) {
            if (lv_font_get_line_height(k_num[f]) <= avail) { u->num_font = f; break; }
        }
        u->value = mk_label(u->root, k_num[u->num_font], fg, "--");
        lv_obj_align(u->value, LV_ALIGN_CENTER, 0, (lv_font_get_line_height(lf) - up) / 2);
        make_active(u, u->root, w);
        break;
    }
    case WT_TEXT: {
        u->root = mk_box(scr, L, w);
        u->value = mk_label(u->root, text_font(w->font ? w->font : 28), fg, w->text);
        lv_obj_align(u->value, w->align == 0 ? LV_ALIGN_LEFT_MID : w->align == 2 ? LV_ALIGN_RIGHT_MID : LV_ALIGN_CENTER, 0, 0);
        make_active(u, u->root, w);
        break;
    }
    case WT_BUTTON: {
        u->root = u->main = lv_button_create(scr);
        lv_obj_set_pos(u->main, w->x, w->y);
        lv_obj_set_size(u->main, w->w, w->h);
        lv_obj_set_style_radius(u->main, w->radius ? w->radius : 16, 0);
        lv_obj_set_style_shadow_width(u->main, 0, 0);
        lv_obj_set_style_bg_opa(u->main, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(u->main, col(L, w->bg, C_PANEL), 0);
        lv_obj_set_style_border_width(u->main, 3, 0);
        lv_obj_set_style_border_color(u->main, slot(L, C_LINE), 0);
        lv_obj_set_style_bg_color(u->main, slot(L, C_LINE), LV_STATE_PRESSED);
        u->value = mk_label(u->main, text_font(w->font ? w->font : (w->h >= 150 ? 40 : 28)), fg,
                            w->text[0] ? w->text : w->label);
        lv_obj_align(u->value, w->align == 0 ? LV_ALIGN_LEFT_MID : w->align == 2 ? LV_ALIGN_RIGHT_MID : LV_ALIGN_CENTER, 0, 0);
        lv_obj_set_clickable(u->main, false);
        make_active(u, u->main, w);
        break;
    }
    case WT_BAR:
    case WT_SLIDER: {
        u->root = mk_box(scr, L, w);
        u->label = mk_label(u->root, lf, dim, w->label);
        lv_obj_align(u->label, LV_ALIGN_TOP_LEFT, 0, 0);
        u->value = mk_label(u->root, lf, fg, "--");
        lv_obj_align(u->value, LV_ALIGN_TOP_RIGHT, 0, 0);
        u->main = w->type == WT_BAR ? lv_bar_create(u->root) : lv_slider_create(u->root);
        int bh = w->h / 3 < 24 ? 24 : w->h / 3;
        if (w->type == WT_SLIDER && bh > 60) bh = 60;
        lv_obj_set_size(u->main, lv_pct(w->type == WT_SLIDER ? 92 : 100), bh);
        lv_obj_align(u->main, LV_ALIGN_BOTTOM_MID, 0, w->type == WT_SLIDER ? -bh / 3 : 0);
        if (w->vert) {   /* LVGL fills a bar or a slider upwards when it is taller than wide */
            int top = lv_font_get_line_height(lf);
            if (w->w < 280) {   /* narrow: the value under the label */
                lv_obj_align(u->label, LV_ALIGN_TOP_MID, 0, 0);
                lv_obj_align(u->value, LV_ALIGN_TOP_MID, 0, top);
                top *= 2;
            }
            int len = w->h - 2 * lv_obj_get_style_pad_top(u->root, 0) - top - 8;
            bh = w->w / 3 < 24 ? 24 : w->w / 3;
            if (bh > (w->type == WT_SLIDER ? 60 : 160)) bh = w->type == WT_SLIDER ? 60 : 160;
            if (w->type == WT_SLIDER) len -= bh / 2;   /* room for the knob at both ends */
            if (len < bh + 2) len = bh + 2;
            lv_obj_set_size(u->main, bh, len);
            lv_obj_align(u->main, LV_ALIGN_BOTTOM_MID, 0, w->type == WT_SLIDER ? -bh / 4 : 0);
            if (bh > 60) bh = 60;   /* corner radius */
        }
        if (w->type == WT_BAR && w->nzones) {
            u->g = wgt_create(u->root, w, WGT_BAR_ZONES);
            if (u->g && w->vert) {
                lv_obj_set_size(wgt_obj(u->g), 12, lv_obj_get_style_height(u->main, 0));
                lv_obj_align_to(wgt_obj(u->g), u->main, LV_ALIGN_OUT_LEFT_MID, -8, 0);
            } else if (u->g) {
                lv_obj_set_size(wgt_obj(u->g), lv_pct(100), 10);
                lv_obj_align(wgt_obj(u->g), LV_ALIGN_BOTTOM_MID, 0, -bh - 6);
            }
        }
        if (w->type == WT_BAR) lv_bar_set_range(u->main, 0, 1000);
        else lv_slider_set_range(u->main, 0, 1000);
        lv_obj_set_style_radius(u->main, bh / 2, 0);
        lv_obj_set_style_radius(u->main, bh / 2, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(u->main, slot(L, C_LINE), 0);
        lv_obj_set_style_bg_opa(u->main, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(u->main, col(L, w->color, C_ACCENT), LV_PART_INDICATOR);
        lv_obj_set_style_bg_opa(u->main, LV_OPA_COVER, LV_PART_INDICATOR);
        if (w->type == WT_SLIDER) {
            lv_obj_set_style_bg_color(u->main, fg, LV_PART_KNOB);
            lv_obj_set_style_pad_all(u->main, bh / 4, LV_PART_KNOB);
            lv_obj_set_ext_click_area(u->main, bh);
            lv_obj_set_gesture_bubble(u->main, false);   /* dragging the slider must not swipe pages */
            lv_obj_add_event_cb(u->main, widget_event_cb, LV_EVENT_ALL, u);
        } else {
            make_active(u, u->root, w);
        }
        break;
    }
    case WT_DIAL: {
        u->root = mk_box(scr, L, w);
        int d = (w->w < w->h ? w->w : w->h) - 2 * lv_obj_get_style_pad_top(u->root, 0);
        lv_obj_t *s = u->main = lv_scale_create(u->root);
        lv_obj_set_size(s, d, d);
        lv_obj_center(s);
        lv_scale_set_mode(s, LV_SCALE_MODE_ROUND_INNER);
        int32_t lo = (int32_t)w->min, hi = (int32_t)w->max;
        if (hi <= lo) hi = lo + 1;   /* whole numbers: 0..0.5 is empty, and LVGL divides by the range (a crash on x86 players) */
        lv_scale_set_range(s, lo, hi);
        lv_scale_set_angle_range(s, w->sweep);
        lv_scale_set_rotation(s, w->rot);
        lv_scale_set_total_tick_count(s, w->ticks);
        lv_scale_set_major_tick_every(s, w->major);
        lv_scale_set_label_show(s, w->labels);
        if (w->labels && w->sweep >= 360 && w->ticks > 1) {
            /* full circle: the last tick lands on the first, so its label (360 over 0,
               180 over -180) would be printed on top; hide it, as the editor does.
               A one-value section keeps the range, so the needle is unchanged. */
            static lv_style_t s_hidden_label;
            static bool s_hidden_label_init;
            if (!s_hidden_label_init) {
                lv_style_init(&s_hidden_label);
                lv_style_set_text_opa(&s_hidden_label, LV_OPA_TRANSP);
                s_hidden_label_init = true;
            }
            lv_scale_section_t *last = lv_scale_add_section(s);
            lv_scale_set_section_range(s, last, (int32_t)w->max, (int32_t)w->max);
            lv_scale_set_section_style_indicator(s, last, &s_hidden_label);
        }
        lv_obj_set_style_arc_color(s, slot(L, C_LINE), LV_PART_MAIN);
        lv_obj_set_style_arc_width(s, 4, LV_PART_MAIN);
        lv_obj_set_style_line_color(s, slot(L, C_DIM), LV_PART_ITEMS);
        lv_obj_set_style_line_width(s, 3, LV_PART_ITEMS);
        lv_obj_set_style_length(s, d / 30, LV_PART_ITEMS);
        lv_obj_set_style_line_color(s, fg, LV_PART_INDICATOR);
        lv_obj_set_style_line_width(s, 6, LV_PART_INDICATOR);
        lv_obj_set_style_length(s, d / 15, LV_PART_INDICATOR);
        lv_obj_set_style_text_font(s, &lv_font_montserrat_20, LV_PART_INDICATOR);
        lv_obj_set_style_text_color(s, dim, LV_PART_INDICATOR);
        if (w->nzones) {
            u->g = wgt_create(u->root, w, WGT_DIAL_ZONES);
            if (u->g) { lv_obj_set_size(wgt_obj(u->g), d, d); lv_obj_center(wgt_obj(u->g)); lv_obj_move_background(wgt_obj(u->g)); }
        }
        u->needle = lv_line_create(s);
        lv_obj_set_style_line_width(u->needle, d / 40 + 4, 0);
        lv_obj_set_style_line_rounded(u->needle, true, 0);
        lv_obj_set_style_line_color(u->needle, fg, 0);
        /* value and label sit in the lower half, where the needle is least in the way */
        u->num_font = d >= 500 ? 2 : 3;
        u->value = mk_label(u->root, k_num[u->num_font], fg, "--");
        lv_obj_align(u->value, LV_ALIGN_CENTER, 0, d / 5);
        u->label = mk_label(u->root, label_font_for(d / 2), dim, w->label);
        lv_obj_align(u->label, LV_ALIGN_CENTER, 0, d / 5 - lv_font_get_line_height(k_num[u->num_font]) / 2 - 24);
        make_active(u, u->root, w);
        break;
    }
    case WT_LED: {
        u->root = mk_box(scr, L, w);
        int sz = w->h / 2 > 90 ? 90 : w->h / 2;
        u->main = lv_led_create(u->root);
        lv_obj_set_size(u->main, sz, sz);
        lv_obj_align(u->main, LV_ALIGN_LEFT_MID, 8, 0);
        u->label = mk_label(u->root, lf, fg, w->label[0] ? w->label : w->text);
        lv_obj_align(u->label, LV_ALIGN_LEFT_MID, sz + 32, 0);
        make_active(u, u->root, w);
        break;
    }
    default:   /* drawn by widgets.c */
        u->root = mk_box(scr, L, w);
        u->g = wgt_create(u->root, w, WGT_WIDGET);
        if (w->sel >= 0) wgt_set_options(u->g, &L->sel[w->sel]);
        if (w->type == WT_TABS) wgt_set_tabs(u->g, L);
        make_active(u, u->root, w);
        break;
    }
    lv_obj_set_hidden(u->root, w->hidden);
}

/* Apply text/color/visibility overrides from commands. */
static void apply_rev(const layout_t *L, wui_t *u, const lwidget_t *w)
{
    u->rev = w->rev;
    lv_obj_set_hidden(u->root, w->hidden);
    if (w->bg.slot != C_NONE && w->type != WT_BUTTON) {
        lv_obj_set_style_bg_color(u->root, col(L, w->bg, C_PANEL), 0);
        lv_obj_set_style_bg_opa(u->root, LV_OPA_COVER, 0);
    }
    if (w->type == WT_BUTTON) {
        lv_label_set_text(u->value, w->text[0] ? w->text : w->label);
        lv_obj_set_style_text_color(u->value, col(L, w->color, C_FG), 0);
        u->last_on = -1;   /* re-apply bg */
    }
    u->last[0] = 0x7F;      /* force value redraw */
    u->last_int = INT32_MIN;
    u->last_zone = -1;
    u->last_min = NAN;
}

static void fit_value(wui_t *u, const char *txt)
{
    if (!numeric_text(txt)) {
        lv_obj_set_style_text_font(u->value, &lv_font_montserrat_48, 0);
        return;
    }
    lv_obj_update_layout(u->root);   /* sizes are 0 until the first layout pass */
    int32_t avail = lv_obj_get_content_width(u->root);
    for (int f = u->num_font; f < N_NUM; f++) {
        lv_obj_set_style_text_font(u->value, k_num[f], 0);
        lv_obj_update_layout(u->value);
        if (lv_obj_get_width(u->value) <= avail) break;
    }
}

static lv_color_t zone_col(const layout_t *L, zstate_t z, lv_color_t def)
{
    return z == Z_ALARM ? slot(L, C_PORT) : z == Z_WARN ? lv_color_hex(layout_color(L, (lcolor_t){ C_RGB, L_WARN_RGB }, C_ACCENT))
         : z == Z_NOMINAL ? slot(L, C_STBD) : def;
}

/* The zone a value is in. In the alarm zone the whole box is filled: seen from the helm,
   also at night, when port and starboard are the same red. */
static zstate_t show_zone(const layout_t *L, wui_t *u, const lwidget_t *w, int64_t now)
{
    double si;
    zstate_t z = w->nzones && layout_widget_num(L, w, now, &si) ? layout_zone(w, unit_to_display(w->unit, si)) : Z_NONE;
    if ((int8_t)z == u->last_zone) return z;
    u->last_zone = (int8_t)z;
    u->last[0] = 0x7F;   /* the text takes its color again */
    if (!w->nzones || w->type == WT_DIAL) return z;
    bool fill = z == Z_ALARM;
    lv_obj_set_style_bg_color(u->root, fill ? slot(L, C_PORT) : col(L, w->bg, C_PANEL), 0);
    lv_obj_set_style_bg_opa(u->root, fill || w->bg.slot != C_NONE ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_color_t dim = slot(L, fill ? C_BG : C_DIM);
    lv_obj_set_style_text_color(u->label, dim, 0);
    if (u->unit) lv_obj_set_style_text_color(u->unit, dim, 0);
    if (u->range) lv_obj_set_style_text_color(u->range, dim, 0);
    return z;
}

static void refresh_widget(const layout_t *L, wui_t *u, const lwidget_t *w, int64_t now)
{
    if (w->rev != u->rev) apply_rev(L, u, w);
    char txt[L_TEXT];
    double si;

    switch (w->type) {
    case WT_VALUE:
    case WT_TEXT: {
        zstate_t z = Z_NONE;
        if (w->type == WT_VALUE) {
            z = show_zone(L, u, w, now);
            if (u->g) wgt_update(u->g, L, w, now);
            if (u->range && w->has_mm && !(w->vmin == u->last_min && w->vmax == u->last_max)) {
                char lo[L_TEXT], hi[L_TEXT], mm[2 * L_TEXT + 16];
                u->last_min = w->vmin;
                u->last_max = w->vmax;
                unit_format(w->unit, w->dec, unit_to_si(w->unit, w->vmin), lo, sizeof(lo));
                unit_format(w->unit, w->dec, unit_to_si(w->unit, w->vmax), hi, sizeof(hi));
                snprintf(mm, sizeof(mm), "min %s   max %s", lo, hi);
                lv_label_set_text(u->range, mm);
            } else if (u->range && !w->has_mm) {
                lv_label_set_text(u->range, "");
            }
        }
        side_t side = layout_widget_text(L, w, now, txt, sizeof(txt));
        if (!strcmp(txt, u->last)) break;
        strcpy(u->last, txt);
        lv_color_t c = side == SIDE_PORT ? slot(L, C_PORT) : side == SIDE_STBD ? slot(L, C_STBD) : col(L, w->color, C_FG);
        c = z == Z_ALARM ? slot(L, C_BG) : zone_col(L, z, c);
        if (!strcmp(txt, "--")) c = slot(L, C_LINE);
        lv_obj_set_style_text_color(u->value, c, 0);
        lv_label_set_text(u->value, txt);
        if (w->type == WT_VALUE) fit_value(u, txt);
        break;
    }
    case WT_BUTTON: {
        int on = w->state >= 0 ? layout_path_truthy(L, w->state, now) : 0;
        if (on == u->last_on) break;
        u->last_on = on;
        lv_obj_set_style_bg_color(u->main, on ? slot(L, C_ACCENT) : col(L, w->bg, C_PANEL), 0);
        break;
    }
    case WT_BAR:
    case WT_SLIDER: {
        if (w->type == WT_SLIDER && lv_obj_has_state(u->main, LV_STATE_PRESSED)) break;   /* user is dragging */
        if (w->type == WT_SLIDER && s_edit && u == &s_w[s_focus]) break;              /* or sliding it with keys */
        if (w->type == WT_BAR && w->nzones) {
            int8_t was = u->last_zone;
            zstate_t z = show_zone(L, u, w, now);
            if ((int8_t)z != was) {
                lv_obj_set_style_bg_color(u->main, z == Z_ALARM ? slot(L, C_BG) : z == Z_WARN ? zone_col(L, z, slot(L, C_FG)) : col(L, w->color, C_ACCENT), LV_PART_INDICATOR);
                lv_obj_set_style_text_color(u->value, z == Z_ALARM ? slot(L, C_BG) : col(L, w->color, C_FG), 0);
            }
            wgt_update(u->g, L, w, now);
        }
        bool ok = layout_widget_num(L, w, now, &si);
        int32_t v = 0;
        if (ok) {
            double d = (unit_to_display(w->unit, si) - w->min) / (w->max - w->min);
            v = (int32_t)(d < 0 ? 0 : d > 1 ? 1000 : d * 1000);
        }
        if (!ok) strcpy(txt, "--"); else unit_format(w->unit, w->dec, si, txt, sizeof(txt));
        if (v != u->last_int) {
            u->last_int = v;
            if (w->type == WT_BAR) lv_bar_set_value(u->main, v, LV_ANIM_OFF);
            else lv_slider_set_value(u->main, v, LV_ANIM_OFF);
        }
        if (strcmp(txt, u->last)) {
            strcpy(u->last, txt);
            lv_label_set_text(u->value, txt);
        }
        break;
    }
    case WT_DIAL: {
        zstate_t z = show_zone(L, u, w, now);
        if (u->g) wgt_update(u->g, L, w, now);
        bool ok = layout_widget_num(L, w, now, &si);
        side_t side = SIDE_NONE;
        if (ok) side = unit_format(w->unit, w->dec, si, txt, sizeof(txt)); else strcpy(txt, "--");
        if (strcmp(txt, u->last)) {
            strcpy(u->last, txt);
            lv_label_set_text(u->value, txt);
            lv_color_t c = side == SIDE_PORT ? slot(L, C_PORT) : side == SIDE_STBD ? slot(L, C_STBD) : col(L, w->color, C_FG);
            if (z >= Z_WARN) c = zone_col(L, z, c);
            lv_obj_set_style_text_color(u->value, ok ? c : slot(L, C_LINE), 0);
            lv_obj_set_style_line_color(u->needle, ok ? c : slot(L, C_LINE), 0);
        }
        lv_obj_set_hidden(u->needle, !ok);
        int32_t v = ok ? (int32_t)lroundf((float)unit_to_display(w->unit, si)) : INT32_MIN + 1;
        if (ok && v != u->last_int) {
            u->last_int = v;
            if (lv_obj_get_width(u->main) == 0) lv_obj_update_layout(u->main);
            int d = lv_obj_get_width(u->main);
            lv_scale_set_line_needle_value(u->main, u->needle, -(d / 12), v);
        }
        break;
    }
    case WT_LED: {
        int on = layout_path_truthy(L, w->path, now);
        if (on == u->last_on) break;
        u->last_on = on;
        lv_led_set_color(u->main, on ? col(L, w->oncolor, C_STBD) : col(L, w->offcolor, C_LINE));
        if (on) lv_led_on(u->main); else lv_led_off(u->main);
        break;
    }
    default:
        wgt_update(u->g, L, w, now);
        break;
    }
}

/* ---------------------------------------------------------- (re)build -- */

/* Portrait or landscape: rotate the panel so its logical size matches the layout.
   rot comes from the plugin (layout orientation + how the display is mounted),
   plus a fixed offset for panels whose native orientation is portrait. */
static void apply_rotation(const layout_t *L)
{
    lv_display_t *d = lv_display_get_default();
    int r = (L->screen_rot + UI_ROTATION_OFFSET) % 360;
    lv_display_rotation_t want = r == 90 ? LV_DISPLAY_ROTATION_90 : r == 180 ? LV_DISPLAY_ROTATION_180
                               : r == 270 ? LV_DISPLAY_ROTATION_270 : LV_DISPLAY_ROTATION_0;
    if (lv_display_get_rotation(d) != want) lv_display_set_rotation(d, want);
}

static void build(const layout_t *L)
{
    lv_obj_t *old[L_MAX_PAGES];
    int nold = s_npages;
    memcpy(old, s_scr, sizeof(old));

    apply_rotation(L);
    /* if the layout is not exactly the screen size (other HDMI mode), centre it */
    int32_t sw = lv_display_get_horizontal_resolution(lv_display_get_default());
    int32_t sh = lv_display_get_vertical_resolution(lv_display_get_default());
    lv_obj_t *content[L_MAX_PAGES];

    /* s_w[] is rebuilt below: the frame goes with the old objects */
    s_focus_mode = false;
    s_focus = -1;
    s_edit = false;

    s_npages = L->npages;
    for (int p = 0; p < L->npages; p++) {
        lv_obj_t *scr = lv_obj_create(NULL);
        lv_obj_remove_style_all(scr);
        lv_obj_set_style_bg_color(scr, slot(L, C_BG), 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        lv_obj_set_scrollable(scr, false);
        lv_obj_set_gesture_bubble(scr, false);   /* swipes stop here */
        lv_obj_set_press_lock(scr, true);        /* one swipe, one page: the rest of the movement stays with this page
                                                    (LVGL sets this on every object but screens) */
        lv_obj_add_event_cb(scr, screen_event_cb, LV_EVENT_ALL, NULL);
        s_scr[p] = scr;
        content[p] = scr;
        if (L->w != sw || L->h != sh) {
            lv_obj_t *c = lv_obj_create(scr);   /* clicks and swipes on it reach the screen */
            lv_obj_remove_style_all(c);
            lv_obj_set_size(c, L->w, L->h);
            lv_obj_set_pos(c, (sw - L->w) / 2, (sh - L->h) / 2);
            lv_obj_set_scrollable(c, false);
            lv_obj_set_clickable(c, false);
            content[p] = c;
        }
    }
    for (int i = 0; i < L->nwidgets; i++) build_widget(content[L->wd[i].page], L, i);

    int cur = L->current < L->npages ? L->current : 0;
    lv_screen_load(s_scr[cur]);
    s_shown = cur;
    for (int p = 0; p < nold; p++) lv_obj_delete_async(old[p]);
}

static void refresh(lv_timer_t *t)
{
    (void)t;
    /* graphs and extremes go on whatever is shown, Settings included */
    if (xSemaphoreTake(g_layout_mtx, pdMS_TO_TICKS(5)) == pdTRUE) {
        layout_tick(g_layout, now_ms());
        unlock();
    }
    if (settings_ui_is_open()) return;   /* pages wait; settings_closed() brings them back */
    /* Two page changes during one slide (two keys in one batch, a quick swipe
       back): LVGL ignores a load of the screen it is sliding away from, so the
       slide ends on the wrong page. Once it ends, show the right one. */
    if (s_shown >= 0 && s_shown < s_npages && !lv_display_get_screen_loading(lv_display_get_default())
        && lv_screen_active() != s_scr[s_shown]) {
        lv_screen_load(s_scr[s_shown]);
    }
    int64_t now = now_ms();
    splash_poll(sk_client_data_count() > 0, now);
    if (xSemaphoreTake(g_layout_mtx, pdMS_TO_TICKS(5)) != pdTRUE) return;
    const layout_t *L = g_layout;
    bool rebuilt = false;

    if (L->gen != s_gen || (int)L->night_mode != s_night) {
        s_gen = L->gen;
        s_night = L->night_mode;
        build(L);
        rebuilt = true;
    }
    int cur = L->current, shown = s_shown, swipe = L->swipe;
    if (cur != shown) {   /* changed from Signal K */
        unlock();
        show_page(cur, cur > shown ? 1 : -1, swipe == 2);
        lock();
        L = g_layout;
        /* a new layout (or palette) may have arrived while unlocked: s_w[] and the
           screens still belong to the old one, so rebuild on the next tick first */
        if (L->gen != s_gen || (int)L->night_mode != s_night) {
            unlock();
            return;
        }
    }
    if (s_shown >= 0 && s_shown < L->npages) {
        const lpage_t *P = &L->pages[s_shown];
        for (int i = P->first; i < P->first + P->count; i++) refresh_widget(L, &s_w[i], &L->wd[i], now);
    }
    unlock();

    /* after a rebuild the indicator still shows the old page title and palette:
       update it now (it takes g_layout_mtx, so only after the unlock above) */
    static int64_t last_ind;
    if (rebuilt || now - last_ind > 1000) {
        last_ind = now;
        update_indicator();
    }
}

/* ------------------------------------------------------------ keyboard -- */

/* The object that takes a widget's clicks (make_active) and the one framed. */
static lv_obj_t *focus_target(const lwidget_t *w, wui_t *u)
{
    return w->type == WT_SLIDER || w->type == WT_BUTTON ? u->main : u->root;
}

static bool focusable(const lwidget_t *w)
{
    return !w->hidden && active(w);
}

static void frame(int idx, bool on)
{
    if (idx < 0 || idx >= L_MAX_WIDGETS || !s_w[idx].root) return;
    lock();
    const layout_t *L = g_layout;
    lv_color_t c = slot(L, s_edit ? C_STBD : C_ACCENT);
    unlock();
    lv_obj_t *o = s_w[idx].root;
    lv_obj_set_style_outline_width(o, on ? (s_edit ? FOCUS_W + 4 : FOCUS_W) : 0, 0);
    lv_obj_set_style_outline_pad(o, on ? -(s_edit ? FOCUS_W + 4 : FOCUS_W) : 0, 0);   /* inside: never clipped */
    lv_obj_set_style_outline_color(o, c, 0);
    lv_obj_set_style_outline_opa(o, LV_OPA_COVER, 0);
}

static void focus_set(int idx)
{
    if (s_focus == idx) return;
    frame(s_focus, false);
    s_focus = idx;
    frame(s_focus, true);
}

static void edit_drop(wgt_t *g)   /* leave the buttons of a widget; a dimmer goes back to its level */
{
    double si;
    wgt_set_hot(g, -1);
    wgt_dim_end(g, false, now_ms(), &si);
}

static void focus_leave(void)
{
    if (s_edit && s_focus >= 0 && s_w[s_focus].g) edit_drop(s_w[s_focus].g);
    else if (s_edit && s_focus >= 0) {   /* abandoned: the slider goes back */
        lv_slider_set_value(s_w[s_focus].main, s_edit_v0, LV_ANIM_OFF);
        lv_obj_send_event(s_w[s_focus].main, LV_EVENT_VALUE_CHANGED, NULL);
    }
    s_edit = false;
    focus_set(-1);
    s_focus_mode = false;
}

/* Rectangles of the shown page's focusable widgets; idx[] maps them back.
   False when the layout changed under us (s_w[] belongs to the old one). */
static bool page_rects(kn_rect_t *r, int *idx, int *n)
{
    *n = 0;
    lock();
    const layout_t *L = g_layout;
    bool ok = L->gen == s_gen && (int)L->night_mode == s_night && s_shown >= 0 && s_shown < L->npages;
    if (ok) {
        const lpage_t *P = &L->pages[s_shown];
        for (int i = P->first; i < P->first + P->count; i++) {
            const lwidget_t *w = &L->wd[i];
            if (!focusable(w)) continue;
            r[*n] = (kn_rect_t){ w->x, w->y, w->x + w->w - 1, w->y + w->h - 1 };
            idx[(*n)++] = i;
        }
    }
    unlock();
    return ok;
}

/* Enter focus mode on the top-left active widget; false if the page has none. */
static bool focus_enter(void)
{
    static kn_rect_t r[L_MAX_WIDGETS];
    static int idx[L_MAX_WIDGETS];
    int n;
    if (!page_rects(r, idx, &n) || n == 0) return false;
    s_focus_mode = true;
    s_edit = false;
    focus_set(idx[keynav_first(r, n)]);
    return true;
}

static void focus_page_changed(void)
{
    if (!s_focus_mode) return;
    if (s_edit && s_focus >= 0 && s_w[s_focus].g) edit_drop(s_w[s_focus].g);
    s_edit = false;   /* the old page's slider keeps what it showed */
    focus_set(-1);    /* s_focus is this layout's (build() resets it) */
    if (!focus_enter()) s_focus_mode = false;
}

static void focus_move(kn_dir_t dir)
{
    static kn_rect_t r[L_MAX_WIDGETS];
    static int idx[L_MAX_WIDGETS];
    int n, cur = -1;
    if (!page_rects(r, idx, &n)) { focus_leave(); return; }
    for (int k = 0; k < n; k++) if (idx[k] == s_focus) cur = k;
    int k = keynav_move(r, n, cur, dir);
    if (k >= 0) focus_set(idx[k]);
}

static void focus_tab(int d)
{
    static kn_rect_t r[L_MAX_WIDGETS];
    static int idx[L_MAX_WIDGETS];
    int n, cur = -1;
    if (!page_rects(r, idx, &n)) { focus_leave(); return; }
    if (n == 0) return;
    for (int k = 0; k < n; k++) if (idx[k] == s_focus) cur = k;
    focus_set(idx[cur < 0 ? 0 : ((cur + d) % n + n) % n]);
}

/* Enter or Space on the framed widget: what a tap does. */
static void focus_activate(void)
{
    if (s_focus < 0) return;
    lock();
    bool ok = s_focus < g_layout->nwidgets && g_layout->gen == s_gen;
    lwidget_t w = ok ? g_layout->wd[s_focus] : (lwidget_t){ 0 };
    unlock();
    if (!ok) { focus_leave(); return; }
    wui_t *u = &s_w[s_focus];
    if (w.type == WT_SLIDER) {
        if (!s_edit) {   /* start sliding */
            s_edit = true;
            s_edit_v0 = lv_slider_get_value(u->main);
        } else {         /* keep it: a press and a release, as a finger would send */
            s_edit = false;
            lv_obj_send_event(u->main, LV_EVENT_PRESSED, NULL);
            lv_obj_send_event(u->main, LV_EVENT_RELEASED, NULL);
        }
        frame(s_focus, true);
        return;
    }
    if (wgt_buttons(u->g)) {   /* a select, the timer, the autopilot: the arrows choose a button, Enter presses it */
        if (!s_edit) {
            s_edit = true;
            wgt_set_hot(u->g, wgt_current(u->g));
        } else {
            char page[L_ID];
            lock();
            snprintf(page, sizeof(page), "%s", g_layout->pages[w.page].id);
            unlock();
            double level;
            if (w.type == WT_DIMMER && wgt_dim_end(u->g, true, now_ms(), &level)) sk_client_send_event(page, w.id, "change", true, level);
            else if (w.type == WT_DIMMER) press_button(u, &w, page, 0);   /* the arrows were not used: on or off */
            else press_button(u, &w, page, wgt_hot(u->g));
            if (w.type == WT_TABS) return;   /* another page, or the same: the frame is right */
            if (w.type == WT_SELECT || w.type == WT_DIMMER) {   /* chosen; the others stay, for the next press */
                s_edit = false;
                wgt_set_hot(u->g, -1);
            }
        }
        frame(s_focus, true);
        return;
    }
    lv_obj_t *o = focus_target(&w, u);
    lv_obj_send_event(o, LV_EVENT_PRESSED, NULL);
    lv_obj_send_event(o, LV_EVENT_RELEASED, NULL);
    lv_obj_send_event(o, LV_EVENT_CLICKED, NULL);   /* may change the page (goto) */
}

/* Up and down between the rows of buttons of an autopilot; false: its buttons are one row or column. */
static bool slide_row(kn_dir_t dir)
{
    wgt_t *g = s_w[s_focus].g;
    lock();
    bool pilot = g_layout->gen == s_gen && s_focus < g_layout->nwidgets && g_layout->wd[s_focus].type == WT_AUTOPILOT;
    unlock();
    if (!g || !pilot) return false;
    kn_rect_t r[AP_MODES + L_MAX_OPTS + 2];
    int n = wgt_buttons(g);
    for (int i = 0; i < n; i++) {
        lv_area_t a;
        wgt_button_area(g, i, &a);
        r[i] = (kn_rect_t){ a.x1, a.y1, a.x2, a.y2 };
    }
    int k = keynav_move(r, n, wgt_hot(g), dir);
    if (k >= 0) wgt_set_hot(g, k);
    return true;
}

/* up: the key says more or less, not the next button */
static void slide(int d, int more)
{
    wgt_t *g = s_w[s_focus].g;
    lock();
    bool dim = g && g_layout->gen == s_gen && s_focus < g_layout->nwidgets && g_layout->wd[s_focus].type == WT_DIMMER;
    unlock();
    if (dim) { wgt_dim_nudge(g, more); return; }
    if (g) {   /* the next button */
        int n = wgt_buttons(g), b = wgt_hot(g) + d;
        wgt_set_hot(g, b < 0 ? 0 : b >= n ? n - 1 : b);
        return;
    }
    lv_obj_t *sl = s_w[s_focus].main;
    int32_t v = lv_slider_get_value(sl) + d * SLIDER_STEP;
    lv_slider_set_value(sl, v < 0 ? 0 : v > 1000 ? 1000 : v, LV_ANIM_OFF);
    lv_obj_send_event(sl, LV_EVENT_VALUE_CHANGED, NULL);   /* the value label follows */
}

bool ui_key(uint32_t key)
{
    if (settings_ui_key(key)) return true;
    lv_display_trigger_activity(NULL);
    if (splash_is_open()) {   /* a key skips the splash screen */
        splash_close();
        return true;
    }
    if (key == HK_F2) {
        open_settings();
        return true;
    }
    if (key == HK_PGDN || key == HK_PGUP) {   /* pages, in every mode */
        if (s_edit) focus_leave();
        step_page(key == HK_PGDN ? 1 : -1);
        return true;
    }
    if (!s_focus_mode) {
        switch (key) {
        case HK_RIGHT: case HK_DOWN: step_page(1); return true;
        case HK_LEFT: case HK_UP:    step_page(-1); return true;
        case HK_ENTER: case ' ':     focus_enter(); return true;
        default:                     return false;
        }
    }
    if (s_edit) {
        switch (key) {
        /* up is more on a slider, but the button above in a column */
        case HK_RIGHT: slide(1, 1); break;
        case HK_LEFT:  slide(-1, -1); break;
        case HK_UP:    if (!slide_row(KN_UP)) slide(s_w[s_focus].g ? -1 : 1, 1); break;
        case HK_DOWN:  if (!slide_row(KN_DOWN)) slide(s_w[s_focus].g ? 1 : -1, -1); break;
        case HK_ENTER: case ' ':    focus_activate(); break;
        case HK_ESC:                /* back to the old value, still framed */
            if (s_w[s_focus].g) edit_drop(s_w[s_focus].g);
            else {
                lv_slider_set_value(s_w[s_focus].main, s_edit_v0, LV_ANIM_OFF);
                lv_obj_send_event(s_w[s_focus].main, LV_EVENT_VALUE_CHANGED, NULL);
            }
            s_edit = false;
            frame(s_focus, true);
            break;
        default: return false;
        }
        return true;
    }
    switch (key) {
    case HK_RIGHT: focus_move(KN_RIGHT); break;
    case HK_LEFT:  focus_move(KN_LEFT); break;
    case HK_UP:    focus_move(KN_UP); break;
    case HK_DOWN:  focus_move(KN_DOWN); break;
    case HK_NEXT:  focus_tab(1); break;
    case HK_PREV:  focus_tab(-1); break;
    case HK_ENTER: case ' ': focus_activate(); break;
    case HK_ESC:   focus_leave(); break;
    default:       return false;
    }
    return true;
}

void ui_create(void)
{
    s_ind = lv_label_create(lv_layer_top());
    lv_obj_set_style_text_font(s_ind, &lv_font_montserrat_20, 0);
    lv_label_set_text(s_ind, "");
    /* the page title is the way into settings: tap it (screen_event_cb). The
       padding gives a finger-sized target (about 44 px high); a swipe or tap
       that starts on it still pages, as on the page itself */
    lv_obj_set_style_pad_hor(s_ind, 24, 0);
    lv_obj_set_style_pad_ver(s_ind, 10, 0);
    lv_obj_set_clickable(s_ind, true);
    lv_obj_set_gesture_bubble(s_ind, false);
    lv_obj_add_event_cb(s_ind, screen_event_cb, LV_EVENT_ALL, NULL);
    lv_timer_create(refresh, 100, NULL);
    refresh(NULL);   /* builds the default page and turns the screen */
    splash_show();   /* over it, until the first Signal K value or the timeout */
}
