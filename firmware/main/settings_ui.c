/*
 * On-screen settings: join a Wi-Fi network without rebuilding the firmware.
 *
 *  list view     link status, networks found by a scan, "Other network...",
 *                "Forget saved network"
 *  connect view  password (and, for "Other network", the name) typed on a
 *                large on-screen keyboard
 *  server view   the Signal K server typed by hand (host:port or ws://...),
 *                for networks where mDNS does not find it; "Automatic" goes
 *                back to mDNS
 *
 * The screen is built on open and deleted on close. ui.c stops refreshing the
 * pages while it is open. Everything here runs in the LVGL task; net.c does
 * the slow work (scan, connect) in its own task, so nothing here blocks.
 */
#include "settings_ui.h"
#include "hid_boot.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "lvgl.h"
#include "net.h"
#include "sk_client.h"

#if defined(__has_include)
#if __has_include("sdkconfig.h")
#include "sdkconfig.h"
#endif
#endif
#ifndef CONFIG_MAST_DISPLAY_ID
#define CONFIG_MAST_DISPLAY_ID "sim"
#endif

#define IDLE_CLOSE_MS 120000   /* never leave the display stuck on settings */
#define SCAN_TIMEOUT_MS 15000
#define MAX_APS 16
#define BTN_H 76               /* touch targets for wet fingers and gloves */

static settings_colors_t C;
static void (*s_on_close)(void);
static lv_obj_t *s_scr, *s_list_view, *s_conn_view;
static lv_obj_t *s_access_btn;
static lv_obj_t *s_wifi_lbl, *s_eth_lbl, *s_sk_lbl, *s_list, *s_scan_btn, *s_spinner, *s_forget;
static lv_obj_t *s_conn_title, *s_ssid_ta, *s_pass_ta, *s_show, *s_msg, *s_kb;
static lv_obj_t *s_srv_view, *s_srv_ta, *s_srv_msg, *s_srv_kb;
static lv_timer_t *s_timer;
static net_ap_t s_aps[MAX_APS];
static bool s_scanning;
static uint32_t s_scan_t0;
static char s_sel[NET_SSID_MAX];   /* network being joined; "" = name typed by hand */

static lv_color_t c(uint32_t rgb) { return lv_color_hex(rgb); }

bool settings_ui_is_open(void) { return s_scr != NULL; }

/* ------------------------------------------------------------ helpers -- */

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *f, uint32_t color, const char *txt)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, c(color), 0);
    lv_label_set_text(l, txt);
    return l;
}

static lv_obj_t *mk_btn(lv_obj_t *parent, const char *txt, lv_event_cb_t cb, void *ud)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_height(b, BTN_H);
    lv_obj_set_style_min_width(b, 180, 0);
    lv_obj_set_style_radius(b, 14, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, c(C.panel), 0);
    lv_obj_set_style_bg_color(b, c(C.line), LV_STATE_PRESSED);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_border_color(b, c(C.line), 0);
    lv_obj_set_style_pad_hor(b, 24, 0);
    lv_obj_t *l = mk_label(b, &lv_font_montserrat_28, C.fg, txt);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, ud);
    return b;
}

static lv_obj_t *mk_row(lv_obj_t *parent)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(r, 16, 0);
    lv_obj_set_scrollable(r, false);
    return r;
}

static lv_obj_t *mk_view(lv_obj_t *parent, int pad)
{
    lv_obj_t *v = lv_obj_create(parent);
    lv_obj_remove_style_all(v);
    lv_obj_set_size(v, lv_pct(100), lv_pct(100));
    lv_obj_set_flex_flow(v, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(v, pad, 0);
    lv_obj_set_style_pad_row(v, pad / 2 + 4, 0);
    lv_obj_set_scrollable(v, false);
    return v;
}

static lv_obj_t *mk_textarea(lv_obj_t *parent, const char *placeholder, int max)
{
    lv_obj_t *t = lv_textarea_create(parent);
    lv_textarea_set_one_line(t, true);
    lv_textarea_set_placeholder_text(t, placeholder);
    lv_textarea_set_max_length(t, max);
    lv_obj_set_style_text_font(t, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(t, c(C.fg), 0);
    lv_obj_set_style_bg_color(t, c(C.panel), 0);
    lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(t, c(C.line), 0);
    lv_obj_set_style_border_color(t, c(C.accent), LV_STATE_FOCUSED);
    lv_obj_set_style_border_width(t, 3, 0);
    lv_obj_set_width(t, lv_pct(100));
    return t;
}

/* --------------------------------------------------------- list view -- */

static void set_text_if(lv_obj_t *l, const char *t)
{
    if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t);
}

static void update_status(void)
{
    net_wifi_status_t st;
    net_wifi_status(&st);
    char t[200];
    uint32_t col = C.fg;
    switch (st.state) {
    case NET_WIFI_ABSENT:     snprintf(t, sizeof t, "Wi-Fi: not on this board"); col = C.dim; break;
    case NET_WIFI_NO_CHIP:    snprintf(t, sizeof t, "Wi-Fi: co-processor not answering"); col = C.bad; break;
    case NET_WIFI_NOT_SET:    snprintf(t, sizeof t, "Wi-Fi: no network set"); col = C.dim; break;
    case NET_WIFI_CONNECTING: snprintf(t, sizeof t, "Wi-Fi: connecting to %s ...", st.ssid); break;
    case NET_WIFI_CONNECTED:
        snprintf(t, sizeof t, "Wi-Fi: %s   %s   %d dBm", st.ssid, st.ip, st.rssi);
        col = C.good;
        break;
    case NET_WIFI_FAILED:
        snprintf(t, sizeof t, "Wi-Fi: %s - %s, retrying", st.ssid, net_wifi_reason_text(st.reason));
        col = C.bad;
        break;
    }
    set_text_if(s_wifi_lbl, t);
    lv_obj_set_style_text_color(s_wifi_lbl, c(col), 0);

    snprintf(t, sizeof t, "Ethernet: %s", st.eth_ip[0] ? st.eth_ip : "no link");
    set_text_if(s_eth_lbl, t);
    sk_auth_t auth = sk_client_auth();
    const char *at = sk_auth_text(auth);
    sk_server_t srv;
    sk_client_server(&srv);
    char where[SKU_HOST_MAX + 40];
    switch (srv.src) {
    case SK_SRC_SEARCHING:  snprintf(where, sizeof where, "searching with mDNS ..."); break;
    case SK_SRC_MDNS:       snprintf(where, sizeof where, "%s:%d (found by mDNS)", srv.host, srv.port); break;
    case SK_SRC_MANUAL:     snprintf(where, sizeof where, "%s:%d (set here)", srv.host, srv.port); break;
    case SK_SRC_MENUCONFIG: snprintf(where, sizeof where, "%s:%d (firmware setting)", srv.host, srv.port); break;
    }
    snprintf(t, sizeof t, "Signal K: %s%s%s\nServer: %s\nDisplay id: %s",
             sk_client_connected() ? "connected" : "not connected", at[0] ? " - " : "", at, where,
             CONFIG_MAST_DISPLAY_ID);
    set_text_if(s_sk_lbl, t);
    bool sk_bad = auth == SK_AUTH_PENDING || auth == SK_AUTH_DENIED || auth == SK_AUTH_READONLY || auth == SK_AUTH_REFUSED;
    lv_obj_set_style_text_color(s_sk_lbl, c(sk_bad ? C.bad : auth == SK_AUTH_GRANTED ? C.good : C.dim), 0);
    lv_obj_set_hidden(s_access_btn, !(auth == SK_AUTH_DENIED || auth == SK_AUTH_READONLY));

    lv_obj_set_hidden(s_forget, !st.from_nvs);
    bool can_scan = st.state != NET_WIFI_ABSENT && st.state != NET_WIFI_NO_CHIP;
    lv_obj_set_hidden(s_scan_btn, !can_scan || s_scanning);
    lv_obj_set_hidden(s_spinner, !s_scanning);
}

static void open_connect(const char *ssid);
static void ap_click_cb(lv_event_t *e);

/* One row of the network list: icon, name (takes the free space), signal. */
static lv_obj_t *list_button(const char *icon, const char *txt, const char *info, intptr_t idx)
{
    lv_obj_t *b = lv_button_create(s_list);
    lv_obj_set_size(b, lv_pct(100), BTN_H);
    lv_obj_set_flex_flow(b, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(b, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_hor(b, 20, 0);
    lv_obj_set_style_pad_column(b, 18, 0);
    lv_obj_set_style_radius(b, 10, 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, c(C.panel), 0);
    lv_obj_set_style_bg_color(b, c(C.line), LV_STATE_PRESSED);
    mk_label(b, &lv_font_montserrat_28, C.fg, icon);
    lv_obj_t *name = mk_label(b, &lv_font_montserrat_28, C.fg, txt);
    lv_obj_set_flex_grow(name, 1);
    lv_label_set_long_mode(name, LV_LABEL_LONG_MODE_DOTS);
    if (info) mk_label(b, &lv_font_montserrat_20, C.dim, info);
    lv_obj_add_event_cb(b, ap_click_cb, LV_EVENT_CLICKED, (void *)idx);
    return b;
}

static void list_text(const lv_font_t *f, const char *txt)
{
    lv_obj_t *t = mk_label(s_list, f, C.dim, txt);
    lv_obj_set_style_pad_all(t, 12, 0);
}

static void fill_list(int n)
{
    lv_obj_clean(s_list);
    if (n < 0) {
        list_text(&lv_font_montserrat_28, "Scanning ...");
        return;
    }
    for (int i = 0; i < n; i++) {
        char info[32];
        snprintf(info, sizeof info, "%d dBm   %s", s_aps[i].rssi, s_aps[i].secure ? "secured" : "open");
        list_button(LV_SYMBOL_WIFI, s_aps[i].ssid, info, i);
    }
    if (n == 0) list_text(&lv_font_montserrat_20, "No networks found (2.4 GHz only)");
    list_button(LV_SYMBOL_EDIT, "Other network ...", NULL, -1);
}

static void start_scan(void)
{
    if (net_wifi_scan_start() != ESP_OK) {
        s_scanning = false;
        fill_list(0);
        return;
    }
    s_scanning = true;
    s_scan_t0 = lv_tick_get();
    fill_list(-1);
}

static void show_list(void)
{
    lv_obj_set_hidden(s_conn_view, true);
    lv_obj_set_hidden(s_srv_view, true);
    lv_obj_set_hidden(s_list_view, false);
    lv_textarea_set_text(s_pass_ta, "");   /* do not keep the password around */
    update_status();
}

/* ------------------------------------------------------ connect view -- */

static void do_connect(void)
{
    const char *ssid = s_sel[0] ? s_sel : lv_textarea_get_text(s_ssid_ta);
    const char *pw = lv_textarea_get_text(s_pass_ta);
    size_t pl = strlen(pw);
    if (!ssid[0]) {
        lv_label_set_text(s_msg, "Type the network name");
        return;
    }
    if (pl > 0 && (pl < 8 || pl > 64)) {
        lv_label_set_text(s_msg, "The password has 8 to 64 characters");
        return;
    }
    esp_err_t err = net_wifi_set(ssid, pw);
    if (err == ESP_ERR_INVALID_STATE || err == ESP_ERR_NOT_SUPPORTED) {
        lv_label_set_text(s_msg, "Wi-Fi is not available");
        return;
    }
    if (err == ESP_ERR_INVALID_ARG) {
        lv_label_set_text(s_msg, "Name or password too long");
        return;
    }
    /* other errors: connecting, but the settings could not be saved */
    show_list();
    if (err != ESP_OK) set_text_if(s_eth_lbl, "Settings not saved: they are lost at the next restart");
}

static void open_connect(const char *ssid)
{
    snprintf(s_sel, sizeof s_sel, "%s", ssid ? ssid : "");
    char t[64];
    if (s_sel[0]) snprintf(t, sizeof t, "Join %s", s_sel);
    else snprintf(t, sizeof t, "Other network");
    lv_label_set_text(s_conn_title, t);
    lv_label_set_text(s_msg, "");
    lv_textarea_set_text(s_ssid_ta, "");
    lv_textarea_set_text(s_pass_ta, "");
    lv_obj_set_hidden(s_ssid_ta, s_sel[0] != 0);
    lv_obj_t *first = s_sel[0] ? s_pass_ta : s_ssid_ta;
    lv_keyboard_set_textarea(s_kb, first);
    lv_obj_add_state(first, LV_STATE_FOCUSED);
    lv_obj_remove_state(s_sel[0] ? s_ssid_ta : s_pass_ta, LV_STATE_FOCUSED);
    lv_obj_set_hidden(s_list_view, true);
    lv_obj_set_hidden(s_conn_view, false);
}

/* ------------------------------------------------------- server view -- */

static void open_server(void)
{
    sk_server_t srv;
    sk_client_server(&srv);
    char t[SKU_HOST_MAX + 8] = "";
    if (srv.src == SK_SRC_MANUAL) snprintf(t, sizeof t, "%s:%d", srv.host, srv.port);
    lv_textarea_set_text(s_srv_ta, t);   /* empty: the placeholder shows the form */
    lv_label_set_text(s_srv_msg, "");
    lv_keyboard_set_textarea(s_srv_kb, s_srv_ta);
    lv_obj_add_state(s_srv_ta, LV_STATE_FOCUSED);
    lv_obj_set_hidden(s_list_view, true);
    lv_obj_set_hidden(s_srv_view, false);
}

static void save_server(const char *text)
{
    sku_err_t e = sk_client_set_server(text);
    if (e != SKU_OK && e != SKU_EMPTY) {
        lv_label_set_text(s_srv_msg, sk_url_error_text(e));
        return;
    }
    show_list();
}

/* ------------------------------------------------------------- events -- */

static void close_settings(void)
{
    if (!s_scr) return;
    lv_timer_delete(s_timer);
    s_timer = NULL;
    lv_obj_t *scr = s_scr;
    s_scr = NULL;
    s_scanning = false;
    if (s_on_close) s_on_close();   /* loads the page screen */
    lv_obj_delete_async(scr);
}

static void close_cb(lv_event_t *e) { (void)e; close_settings(); }
static void scan_cb(lv_event_t *e) { (void)e; start_scan(); }
static void back_cb(lv_event_t *e) { (void)e; show_list(); }
static void connect_cb(lv_event_t *e) { (void)e; do_connect(); }
static void server_cb(lv_event_t *e) { (void)e; open_server(); }
static void srv_save_cb(lv_event_t *e) { (void)e; save_server(lv_textarea_get_text(s_srv_ta)); }
static void srv_auto_cb(lv_event_t *e) { (void)e; save_server(""); }

static void srv_ta_cb(lv_event_t *e)
{
    (void)e;
    lv_label_set_text(s_srv_msg, "");   /* the user is correcting it */
}

static void srv_kb_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) save_server(lv_textarea_get_text(s_srv_ta));
    else if (code == LV_EVENT_CANCEL) show_list();
}

static void access_cb(lv_event_t *e)
{
    (void)e;
    sk_client_request_access();
    lv_obj_set_hidden(s_access_btn, true);
}

static void forget_cb(lv_event_t *e)
{
    (void)e;
    net_wifi_forget();
    update_status();
}

static void ap_click_cb(lv_event_t *e)
{
    intptr_t i = (intptr_t)lv_event_get_user_data(e);
    if (i < 0 || i >= MAX_APS) {
        open_connect(NULL);
    } else if (!s_aps[i].secure) {
        net_wifi_set(s_aps[i].ssid, "");   /* open network: nothing to type */
        update_status();
    } else {
        open_connect(s_aps[i].ssid);
    }
}

static void ta_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_label_set_text(s_msg, "");   /* the user is correcting it */
        return;
    }
    lv_keyboard_set_textarea(s_kb, lv_event_get_target(e));
}

static void kb_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY && lv_keyboard_get_textarea(s_kb) == s_ssid_ta) {
        /* Enter after the network name goes on to the password */
        lv_obj_remove_state(s_ssid_ta, LV_STATE_FOCUSED);
        lv_obj_add_state(s_pass_ta, LV_STATE_FOCUSED);
        lv_keyboard_set_textarea(s_kb, s_pass_ta);
    } else if (code == LV_EVENT_READY) {
        do_connect();
    }
    else if (code == LV_EVENT_CANCEL) show_list();
}

static void show_cb(lv_event_t *e)
{
    bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
    lv_textarea_set_password_mode(s_pass_ta, !on);
}

static void tick_cb(lv_timer_t *t)
{
    (void)t;
    if (!s_scr) return;
    if (lv_display_get_inactive_time(NULL) > IDLE_CLOSE_MS) {
        close_settings();
        return;
    }
    if (s_scanning) {
        int n = net_wifi_scan_results(s_aps, MAX_APS);
        if (n >= 0) {
            s_scanning = false;
            fill_list(n);
        } else if (lv_tick_elaps(s_scan_t0) > SCAN_TIMEOUT_MS) {
            s_scanning = false;
            fill_list(0);
        }
    }
    update_status();
}

/* -------------------------------------------------------------- build -- */

void settings_ui_open(const settings_colors_t *colors, void (*on_close)(void))
{
    if (s_scr) return;
    C = *colors;
    s_on_close = on_close;
    s_scanning = false;

    s_scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(s_scr);
    lv_obj_set_style_bg_color(s_scr, c(C.bg), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_scr, false);

    /* list view */
    s_list_view = mk_view(s_scr, 24);
    lv_obj_t *r = mk_row(s_list_view);
    lv_obj_t *title = mk_label(r, &lv_font_montserrat_40, C.fg, "Settings");
    lv_obj_set_flex_grow(title, 1);
    /* in the header, so that it never takes height from the list */
    s_forget = mk_btn(r, LV_SYMBOL_TRASH " Forget", forget_cb, NULL);
    mk_btn(r, "Close", close_cb, NULL);
    s_wifi_lbl = mk_label(s_list_view, &lv_font_montserrat_28, C.fg, "");
    lv_obj_set_width(s_wifi_lbl, lv_pct(100));
    lv_label_set_long_mode(s_wifi_lbl, LV_LABEL_LONG_MODE_WRAP);
    s_eth_lbl = mk_label(s_list_view, &lv_font_montserrat_20, C.dim, "");
    r = mk_row(s_list_view);
    s_sk_lbl = mk_label(r, &lv_font_montserrat_20, C.dim, "");
    lv_obj_set_flex_grow(s_sk_lbl, 1);
    lv_label_set_long_mode(s_sk_lbl, LV_LABEL_LONG_MODE_WRAP);
    mk_btn(r, LV_SYMBOL_EDIT " Server", server_cb, NULL);
    s_access_btn = mk_btn(s_list_view, LV_SYMBOL_REFRESH " Request Signal K access again", access_cb, NULL);
    lv_obj_set_hidden(s_access_btn, true);
    r = mk_row(s_list_view);
    lv_obj_t *nets = mk_label(r, &lv_font_montserrat_28, C.dim, "Networks");
    lv_obj_set_flex_grow(nets, 1);
    s_spinner = lv_spinner_create(r);
    lv_obj_set_size(s_spinner, 56, 56);
    lv_obj_set_style_arc_color(s_spinner, c(C.accent), LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(s_spinner, c(C.line), 0);
    s_scan_btn = mk_btn(r, LV_SYMBOL_REFRESH " Scan", scan_cb, NULL);
    s_list = lv_obj_create(s_list_view);   /* scrolls when there are many networks */
    lv_obj_remove_style_all(s_list);
    lv_obj_set_width(s_list, lv_pct(100));
    lv_obj_set_flex_grow(s_list, 1);
    lv_obj_set_flex_flow(s_list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(s_list, 8, 0);
    lv_obj_set_scroll_dir(s_list, LV_DIR_VER);

    /* connect view */
    s_conn_view = mk_view(s_scr, 16);
    r = mk_row(s_conn_view);
    mk_btn(r, LV_SYMBOL_LEFT " Back", back_cb, NULL);
    s_conn_title = mk_label(r, &lv_font_montserrat_28, C.fg, "");
    lv_obj_set_flex_grow(s_conn_title, 1);
    lv_label_set_long_mode(s_conn_title, LV_LABEL_LONG_MODE_DOTS);
    mk_btn(r, LV_SYMBOL_OK " Connect", connect_cb, NULL);
    s_ssid_ta = mk_textarea(s_conn_view, "Network name", NET_SSID_MAX - 1);
    lv_obj_add_event_cb(s_ssid_ta, ta_cb, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(s_ssid_ta, ta_cb, LV_EVENT_VALUE_CHANGED, NULL);
    r = mk_row(s_conn_view);
    s_pass_ta = mk_textarea(r, "Password (empty for an open network)", NET_PASS_MAX - 1);
    lv_textarea_set_password_mode(s_pass_ta, true);
    lv_obj_set_width(s_pass_ta, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(s_pass_ta, 1);
    lv_obj_add_event_cb(s_pass_ta, ta_cb, LV_EVENT_FOCUSED, NULL);
    lv_obj_add_event_cb(s_pass_ta, ta_cb, LV_EVENT_VALUE_CHANGED, NULL);
    s_show = lv_checkbox_create(r);
    lv_checkbox_set_text(s_show, "Show");
    lv_obj_set_style_text_font(s_show, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(s_show, c(C.fg), 0);
    lv_obj_add_event_cb(s_show, show_cb, LV_EVENT_VALUE_CHANGED, NULL);
    s_msg = mk_label(s_conn_view, &lv_font_montserrat_20, C.bad, "");
    s_kb = lv_keyboard_create(s_conn_view);
    lv_obj_set_width(s_kb, lv_pct(100));
    lv_obj_set_flex_grow(s_kb, 1);
    lv_obj_set_style_text_font(s_kb, &lv_font_montserrat_28, 0);
    lv_obj_set_style_bg_color(s_kb, c(C.bg), 0);
    lv_obj_set_style_bg_color(s_kb, c(C.panel), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_kb, c(C.fg), LV_PART_ITEMS);
    lv_obj_add_event_cb(s_kb, kb_cb, LV_EVENT_ALL, NULL);
    lv_obj_set_hidden(s_conn_view, true);

    /* server view */
    s_srv_view = mk_view(s_scr, 16);
    r = mk_row(s_srv_view);
    mk_btn(r, LV_SYMBOL_LEFT " Back", back_cb, NULL);
    lv_obj_t *st = mk_label(r, &lv_font_montserrat_28, C.fg, "Signal K server");
    lv_obj_set_flex_grow(st, 1);
    lv_label_set_long_mode(st, LV_LABEL_LONG_MODE_DOTS);
    mk_btn(r, LV_SYMBOL_OK " Save", srv_save_cb, NULL);
    s_srv_ta = mk_textarea(s_srv_view, "host:port, e.g. 192.168.1.20:3000", SKU_TEXT_MAX - 1);
    lv_obj_add_event_cb(s_srv_ta, srv_ta_cb, LV_EVENT_VALUE_CHANGED, NULL);
    r = mk_row(s_srv_view);
    lv_obj_t *hint = mk_label(r, &lv_font_montserrat_20, C.dim,
                              "Also ws://host:port. No wss:// (TLS). Automatic finds the server with mDNS.");
    lv_obj_set_flex_grow(hint, 1);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    mk_btn(r, LV_SYMBOL_REFRESH " Automatic", srv_auto_cb, NULL);
    s_srv_msg = mk_label(s_srv_view, &lv_font_montserrat_20, C.bad, "");
    s_srv_kb = lv_keyboard_create(s_srv_view);
    lv_obj_set_width(s_srv_kb, lv_pct(100));
    lv_obj_set_flex_grow(s_srv_kb, 1);
    lv_obj_set_style_text_font(s_srv_kb, &lv_font_montserrat_28, 0);
    lv_obj_set_style_bg_color(s_srv_kb, c(C.bg), 0);
    lv_obj_set_style_bg_color(s_srv_kb, c(C.panel), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_srv_kb, c(C.fg), LV_PART_ITEMS);
    lv_obj_add_event_cb(s_srv_kb, srv_kb_cb, LV_EVENT_ALL, NULL);
    lv_obj_set_hidden(s_srv_view, true);

    s_timer = lv_timer_create(tick_cb, 500, NULL);
    lv_screen_load(s_scr);
    update_status();
    start_scan();
}

bool settings_ui_key(uint32_t key)
{
    if (!s_scr) return false;
    lv_display_trigger_activity(NULL);   /* typing counts as use: no idle close */
    lv_obj_t *kb = !lv_obj_is_hidden(s_conn_view) ? s_kb
                 : !lv_obj_is_hidden(s_srv_view) ? s_srv_kb : NULL;
    if (!kb) {
        if (key == HK_ESC) close_settings();
        return true;
    }
    lv_obj_t *ta = lv_keyboard_get_textarea(kb);
    switch (key) {
    case HK_ENTER: lv_obj_send_event(kb, LV_EVENT_READY, NULL); break;
    case HK_NEXT:
        if (ta == s_ssid_ta) lv_obj_send_event(kb, LV_EVENT_READY, NULL);   /* on to the password */
        break;
    case HK_ESC: lv_obj_send_event(kb, LV_EVENT_CANCEL, NULL); break;
    default:
        if (!ta) break;
        switch (key) {
        case HK_BACKSPACE: lv_textarea_delete_char(ta); break;
        case HK_DEL:       lv_textarea_delete_char_forward(ta); break;
        case HK_LEFT:      lv_textarea_cursor_left(ta); break;
        case HK_RIGHT:     lv_textarea_cursor_right(ta); break;
        case HK_HOME:      lv_textarea_set_cursor_pos(ta, 0); break;
        case HK_END:       lv_textarea_set_cursor_pos(ta, LV_TEXTAREA_CURSOR_LAST); break;
        default:
            if (key >= 0x20 && key < 0x7f) lv_textarea_add_char(ta, key);
            break;
        }
    }
    return true;
}
