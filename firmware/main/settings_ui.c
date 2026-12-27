/*
 * On-screen settings: join a Wi-Fi network without rebuilding the firmware.
 *
 *  list view     link status, networks found by a scan, "Other network...",
 *                "Forget saved network"
 *  connect view  password (and, for "Other network", the name) typed on a
 *                large on-screen keyboard
 *  server view   the Signal K server typed by hand (host:port or ws://...),
 *                for networks where mDNS does not find it; "Automatic" goes
 *                back to mDNS. With TLS (wss://) the list view shows when the
 *                server's certificate changed, and trusts the new one
 *  id view       the display id (displays.<id>.*) typed by hand; "Firmware's"
 *                goes back to the one built in (menuconfig)
 *  address view  DHCP, or a fixed address (address, mask, gateway, DNS) for
 *                Ethernet and Wi-Fi each; not on players, whose operating
 *                system sets it
 *
 * Keyboard (no touch needed): the arrows move a frame between the buttons and
 * text fields (Left/Right move the cursor inside a text field), Enter or Space
 * presses the framed button, Esc goes back (closes from the main view), F2
 * closes. A Portrait/Landscape button turns Settings only; the pages keep
 * their own orientation, restored on close.
 *
 * The screen is built on open and deleted on close. ui.c stops refreshing the
 * pages while it is open. Everything here runs in the LVGL task; net.c does
 * the slow work (scan, connect) in its own task, so nothing here blocks.
 */
#include "settings_ui.h"
#include "hid_boot.h"
#include "keynav.h"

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
/* where a fixed server (MAST_SK_HOST) comes from; the players read it from their config */
#ifndef MAST_FIXED_SERVER_TEXT
#define MAST_FIXED_SERVER_TEXT "firmware setting"
#endif
/* the board, next to the firmware version */
#ifdef CONFIG_MAST_BOARD_NAME
#define MAST_BOARD_TEXT CONFIG_MAST_BOARD_NAME
#else
#define MAST_BOARD_TEXT "simulator"
#endif
/* as in ui.c apply_rotation(): panels whose native orientation is portrait */
#ifndef CONFIG_MAST_ROTATION_OFFSET
#define CONFIG_MAST_ROTATION_OFFSET 0
#endif

#define IDLE_CLOSE_MS 120000   /* never leave the display stuck on settings */
#define SCAN_TIMEOUT_MS 15000
#define MAX_APS 16
#define BTN_H 76               /* touch targets for wet fingers and gloves */
#define FOCUS_W 5              /* keyboard frame, drawn inside the object */
#define MAX_FOCUS 48

static settings_colors_t C;
static void (*s_on_close)(void);
static lv_obj_t *s_scr, *s_list_view, *s_conn_view;
static lv_obj_t *s_access_btn, *s_cert_lbl, *s_trust_btn;
static char s_cert_seen[SKP_HEX];   /* the refused certificate on the screen: what the button trusts */
static lv_obj_t *s_wifi_lbl, *s_eth_lbl, *s_sk_lbl, *s_list, *s_scan_btn, *s_spinner, *s_forget;
static lv_obj_t *s_nets_row;   /* "Networks" + Scan; hidden with the list when the OS manages the network */
static lv_obj_t *s_srv_btn;    /* where the frame starts when there is no Wi-Fi list */
static lv_obj_t *s_conn_title, *s_ssid_ta, *s_pass_ta, *s_show, *s_msg, *s_kb;
static lv_obj_t *s_srv_view, *s_srv_ta, *s_srv_msg, *s_srv_kb;
static lv_obj_t *s_id_view, *s_id_ta, *s_id_msg, *s_id_kb, *s_id_lbl, *s_fw_lbl;
static lv_obj_t *s_ip_view, *s_ip_btn, *s_ip_if[NET_IF_COUNT], *s_ip_dhcp, *s_ip_fixed, *s_ip_fields, *s_ip_info, *s_ip_msg, *s_ip_kb;
static lv_obj_t *s_ip_ta[4];       /* address, mask, gateway, DNS */
static net_if_t s_ip_sel;          /* the interface being set */
static bool s_ip_is_fixed;         /* Static is chosen, not yet saved */
static lv_timer_t *s_timer;
static net_ap_t s_aps[MAX_APS];
static bool s_scanning;
static uint32_t s_scan_t0;
static char s_sel[NET_SSID_MAX];   /* network being joined; "" = name typed by hand */
static lv_obj_t *s_focus;          /* keyboard frame; NULL until a key moves it */
static bool s_kbd;                 /* a key was used since Settings opened */
static lv_obj_t *s_rot_btn;
static lv_display_rotation_t s_rot0;   /* the pages' rotation, restored on close */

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

/* a column of labels that takes the free width of its row */
static lv_obj_t *mk_col(lv_obj_t *parent)
{
    lv_obj_t *col = lv_obj_create(parent);
    lv_obj_remove_style_all(col);
    lv_obj_set_height(col, LV_SIZE_CONTENT);
    lv_obj_set_flex_grow(col, 1);
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scrollable(col, false);
    return col;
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

/* ------------------------------------------------------ keyboard focus -- */

static bool shown(lv_obj_t *o)
{
    for (; o; o = lv_obj_get_parent(o)) if (lv_obj_is_hidden(o)) return false;
    return true;
}

static void focus_set(lv_obj_t *o)
{
    if (o == s_focus) return;
    if (s_focus) {
        lv_obj_set_style_outline_width(s_focus, 0, 0);
        lv_obj_set_style_outline_pad(s_focus, 0, 0);
    }
    s_focus = o;
    if (!o) return;
    lv_obj_set_style_outline_width(o, FOCUS_W, 0);
    lv_obj_set_style_outline_pad(o, -FOCUS_W, 0);   /* inside: the scrolling list does not clip it */
    lv_obj_set_style_outline_color(o, c(C.accent), 0);
    lv_obj_set_style_outline_opa(o, LV_OPA_COVER, 0);
    if (lv_obj_check_type(o, &lv_textarea_class)) {
        /* the on-screen keyboard and the typed keys go to it */
        lv_obj_t *p = lv_obj_get_parent(o);
        lv_obj_t *kb = p == s_srv_view ? s_srv_kb : p == s_id_view ? s_id_kb : !lv_obj_is_hidden(s_ip_view) ? s_ip_kb : s_kb;
        lv_obj_t *old = lv_keyboard_get_textarea(kb);
        if (old && old != o) lv_obj_remove_state(old, LV_STATE_FOCUSED);
        lv_obj_add_state(o, LV_STATE_FOCUSED);
        lv_keyboard_set_textarea(kb, o);
    }
    lv_obj_scroll_to_view(o, LV_ANIM_OFF);
}

/* Buttons, text fields and check boxes of a view, in tree order. */
static int collect(lv_obj_t *o, lv_obj_t **out, int n)
{
    uint32_t cnt = lv_obj_get_child_count(o);
    for (uint32_t i = 0; i < cnt && n < MAX_FOCUS; i++) {
        lv_obj_t *ch = lv_obj_get_child(o, i);
        if (lv_obj_is_hidden(ch)) continue;
        if (lv_obj_check_type(ch, &lv_button_class) || lv_obj_check_type(ch, &lv_textarea_class)
            || lv_obj_check_type(ch, &lv_checkbox_class)) {
            out[n++] = ch;
        } else if (!lv_obj_check_type(ch, &lv_keyboard_class)) {
            n = collect(ch, out, n);
        }
    }
    return n;
}

static lv_obj_t *cur_view(void)
{
    return !lv_obj_is_hidden(s_conn_view) ? s_conn_view : !lv_obj_is_hidden(s_srv_view) ? s_srv_view
         : !lv_obj_is_hidden(s_id_view) ? s_id_view : !lv_obj_is_hidden(s_ip_view) ? s_ip_view : s_list_view;
}

/* Where the frame starts in a view: the text field to type in, else the first
   network (never Forget, which Enter would trigger at once), else Scan, else
   Server (players whose network the operating system manages: no list). */
static lv_obj_t *focus_default(void)
{
    lv_obj_t *v = cur_view();
    if (v == s_conn_view) return !lv_obj_is_hidden(s_ssid_ta) ? s_ssid_ta : s_pass_ta;
    if (v == s_srv_view) return s_srv_ta;
    if (v == s_id_view) return s_id_ta;
    if (v == s_ip_view) return s_ip_is_fixed ? s_ip_ta[0] : s_ip_dhcp;
    for (uint32_t i = 0; !lv_obj_is_hidden(s_list) && i < lv_obj_get_child_count(s_list); i++) {
        lv_obj_t *ch = lv_obj_get_child(s_list, i);
        if (lv_obj_check_type(ch, &lv_button_class)) return ch;
    }
    return shown(s_scan_btn) ? s_scan_btn : s_srv_btn;
}

static void focus_move(kn_dir_t dir)
{
    lv_obj_t *objs[MAX_FOCUS];
    kn_rect_t r[MAX_FOCUS];
    lv_obj_update_layout(s_scr);
    int n = collect(cur_view(), objs, 0), cur = -1;
    for (int i = 0; i < n; i++) {
        lv_area_t a;
        lv_obj_get_coords(objs[i], &a);
        r[i] = (kn_rect_t){ a.x1, a.y1, a.x2, a.y2 };
        if (objs[i] == s_focus) cur = i;
    }
    if (cur < 0) { focus_set(focus_default()); return; }
    int k = keynav_move(r, n, cur, dir);
    if (k >= 0) focus_set(objs[k]);
}

static void focus_tab(int d)
{
    lv_obj_t *objs[MAX_FOCUS];
    int n = collect(cur_view(), objs, 0), cur = -1;
    if (n == 0) return;
    for (int i = 0; i < n; i++) if (objs[i] == s_focus) cur = i;
    focus_set(cur < 0 ? focus_default() : objs[((cur + d) % n + n) % n]);
}

/* A view was shown: frame its default object if the keyboard is in use. */
static void focus_view_changed(void)
{
    focus_set(NULL);
    if (s_kbd) focus_set(focus_default());
}

/* --------------------------------------------------- orientation -- */

static int rot_deg(lv_display_rotation_t r)
{
    return r == LV_DISPLAY_ROTATION_90 ? 90 : r == LV_DISPLAY_ROTATION_180 ? 180
         : r == LV_DISPLAY_ROTATION_270 ? 270 : 0;
}

static lv_display_rotation_t deg_rot(int d)
{
    return d == 90 ? LV_DISPLAY_ROTATION_90 : d == 180 ? LV_DISPLAY_ROTATION_180
         : d == 270 ? LV_DISPLAY_ROTATION_270 : LV_DISPLAY_ROTATION_0;
}

static void update_rot_btn(void)
{
    lv_display_t *d = lv_obj_get_display(s_scr);
    bool land = lv_display_get_horizontal_resolution(d) >= lv_display_get_vertical_resolution(d);
    lv_label_set_text(lv_obj_get_child(s_rot_btn, 0), land ? LV_SYMBOL_LOOP " Portrait" : LV_SYMBOL_LOOP " Landscape");
}

/* Portrait <-> landscape for Settings only, keeping the side the layout's
   rotation puts down (index.js rotOf(): landscape 0, portrait 90, flipped +180). */
static void rot_cb(lv_event_t *e)
{
    (void)e;
    lv_display_t *d = lv_obj_get_display(s_scr);
    int off = ((CONFIG_MAST_ROTATION_OFFSET % 360) + 360) % 360;
    int lr = (rot_deg(lv_display_get_rotation(d)) - off + 360) % 360;
    lr = (lr == 0 || lr == 180) ? lr + 90 : lr - 90;
    lv_display_set_rotation(d, deg_rot((lr + off) % 360));
    update_rot_btn();
    if (s_focus) lv_obj_scroll_to_view(s_focus, LV_ANIM_OFF);
}

/* --------------------------------------------------------- list view -- */

static void set_text_if(lv_obj_t *l, const char *t)
{
    if (strcmp(lv_label_get_text(l), t)) lv_label_set_text(l, t);
}

static bool is_fixed(net_if_t i)
{
    net_ip_t a;
    return net_ip_get(i, &a, NULL) && a.fixed;
}

static void update_status(void)
{
    net_wifi_status_t st;
    net_wifi_status(&st);
    char t[240];
    uint32_t col = C.fg;
    switch (st.state) {
    case NET_WIFI_ABSENT:     snprintf(t, sizeof t, "Wi-Fi: not on this board"); col = C.dim; break;
    case NET_WIFI_NO_CHIP:    snprintf(t, sizeof t, "Wi-Fi: co-processor not answering"); col = C.bad; break;
    case NET_WIFI_NOT_SET:    snprintf(t, sizeof t, "Wi-Fi: no network set"); col = C.dim; break;
    case NET_WIFI_CONNECTING: snprintf(t, sizeof t, "Wi-Fi: connecting to %s ...", st.ssid); break;
    case NET_WIFI_CONNECTED:
        snprintf(t, sizeof t, "Wi-Fi: %s   %s%s   %d dBm", st.ssid, st.ip, is_fixed(NET_IF_WIFI) ? " static" : "", st.rssi);
        col = C.good;
        break;
    case NET_WIFI_FAILED:
        snprintf(t, sizeof t, "Wi-Fi: %s - %s, retrying", st.ssid, net_wifi_reason_text(st.reason));
        col = C.bad;
        break;
    case NET_WIFI_SYSTEM:
        if (st.ip[0]) snprintf(t, sizeof t, "Network: %s%s%s (set in the operating system)", st.ssid, st.ssid[0] ? "   " : "", st.ip);
        else snprintf(t, sizeof t, "Network: not connected (set in the operating system)");
        col = st.ip[0] ? C.good : C.bad;
        break;
    }
    set_text_if(s_wifi_lbl, t);
    lv_obj_set_style_text_color(s_wifi_lbl, c(col), 0);

    snprintf(t, sizeof t, "Ethernet: %s%s", st.eth_ip[0] ? st.eth_ip : "no link", st.eth_ip[0] && is_fixed(NET_IF_ETH) ? " static" : "");
    set_text_if(s_eth_lbl, t);
    sk_auth_t auth = sk_client_auth();
    const char *at = sk_auth_text(auth);
    sk_server_t srv;
    sk_client_server(&srv);
    char addr[SKU_ADDR_MAX], where[SKU_ADDR_MAX + 40];
    sk_url_format(addr, sizeof addr, srv.host, srv.port, srv.tls);
    switch (srv.src) {
    case SK_SRC_SEARCHING:  snprintf(where, sizeof where, "searching with mDNS ..."); break;
    case SK_SRC_MDNS:       snprintf(where, sizeof where, "%s (found by mDNS)", addr); break;
    case SK_SRC_MANUAL:     snprintf(where, sizeof where, "%s (set here)", addr); break;
    case SK_SRC_MENUCONFIG: snprintf(where, sizeof where, "%s (%s)", addr, MAST_FIXED_SERVER_TEXT); break;
    }
    char id[SKU_ID_MAX];
    bool id_saved;
    sk_client_display_id(id, sizeof id, &id_saved);
    sk_cert_t cert;
    sk_client_cert(&cert);
    char ct[200] = "", was[SKP_SHORT], now[SKP_SHORT];
    if (cert.state == SK_CERT_CHANGED) {
        sk_pin_short(cert.pin, was);
        sk_pin_short(cert.seen, now);
        snprintf(ct, sizeof ct, "The server's certificate changed: not connected. Trust the new one only if you know why it changed."
                 "\nWas  %s\nNow  %s", was, now);
    } else if (cert.state == SK_CERT_PLAIN_ONLY) {
        snprintf(ct, sizeof ct, "Only a server without TLS answers. If you turned SSL off: Server, then Automatic");
    } else if (cert.state == SK_CERT_WANTS_TLS) {
        snprintf(ct, sizeof ct, "This server has SSL on: set it as wss://host:port");
    } else if (srv.tls && cert.pin[0]) {
        sk_pin_short(cert.pin, now);
        snprintf(ct, sizeof ct, "Server certificate: %s", now);
    }
    snprintf(t, sizeof t, "Signal K: %s%s%s\nServer: %s",
             sk_client_connected() ? "connected" : "not connected", at[0] ? " - " : "", at, where);
    set_text_if(s_sk_lbl, t);
    snprintf(t, sizeof t, "Display id: %s (%s)", id, id_saved ? "set here" : MAST_FIXED_SERVER_TEXT);
    set_text_if(s_id_lbl, t);
    lv_obj_set_style_text_color(s_id_lbl, lv_obj_get_style_text_color(s_sk_lbl, 0), 0);
    bool sk_bad = auth == SK_AUTH_PENDING || auth == SK_AUTH_DENIED || auth == SK_AUTH_READONLY || auth == SK_AUTH_REFUSED;
    lv_obj_set_style_text_color(s_sk_lbl, c(sk_bad ? C.bad : auth == SK_AUTH_GRANTED ? C.good : C.dim), 0);
    set_text_if(s_cert_lbl, ct);
    lv_obj_set_hidden(s_cert_lbl, !ct[0]);
    lv_obj_set_style_text_color(s_cert_lbl, c(cert.state == SK_CERT_PINNED ? C.dim : C.bad), 0);
    memcpy(s_cert_seen, cert.seen, sizeof s_cert_seen);
    lv_obj_set_hidden(s_trust_btn, cert.state != SK_CERT_CHANGED);
    lv_obj_set_hidden(s_access_btn, !(auth == SK_AUTH_DENIED || auth == SK_AUTH_READONLY));

    lv_obj_set_hidden(s_forget, !st.from_nvs);
    bool can_scan = st.state != NET_WIFI_ABSENT && st.state != NET_WIFI_NO_CHIP && st.state != NET_WIFI_SYSTEM;
    lv_obj_set_hidden(s_scan_btn, !can_scan || s_scanning);
    lv_obj_set_hidden(s_spinner, !s_scanning);
    /* no Wi-Fi list on a board without Wi-Fi, nor on a player whose network the operating system manages */
    bool no_list = st.state == NET_WIFI_ABSENT || st.state == NET_WIFI_SYSTEM;
    if (lv_obj_is_hidden(s_nets_row) != no_list) {
        lv_obj_set_hidden(s_nets_row, no_list);
        lv_obj_set_hidden(s_list, no_list);
    }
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
    bool framed = s_focus && lv_obj_get_parent(s_focus) == s_list;
    if (framed) focus_set(NULL);   /* the rows are deleted */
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
    if (framed) focus_set(focus_default());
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
    lv_obj_set_hidden(s_id_view, true);
    lv_obj_set_hidden(s_ip_view, true);
    lv_obj_set_hidden(s_list_view, false);
    lv_textarea_set_text(s_pass_ta, "");   /* do not keep the password around */
    update_status();
    focus_view_changed();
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
    focus_view_changed();
}

/* ------------------------------------------------------- server view -- */

static void open_server(void)
{
    sk_server_t srv;
    sk_client_server(&srv);
    char t[SKU_ADDR_MAX] = "";
    if (srv.src == SK_SRC_MANUAL) sk_url_format(t, sizeof t, srv.host, srv.port, srv.tls);
    lv_textarea_set_text(s_srv_ta, t);   /* empty: the placeholder shows the form */
    lv_label_set_text(s_srv_msg, "");
    lv_keyboard_set_textarea(s_srv_kb, s_srv_ta);
    lv_obj_add_state(s_srv_ta, LV_STATE_FOCUSED);
    lv_obj_set_hidden(s_list_view, true);
    lv_obj_set_hidden(s_srv_view, false);
    focus_view_changed();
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

/* ----------------------------------------------------------- id view -- */

static void open_id(void)
{
    char id[SKU_ID_MAX];
    bool saved;
    sk_client_display_id(id, sizeof id, &saved);
    lv_textarea_set_text(s_id_ta, id);   /* the one in use, to edit */
    lv_label_set_text(s_id_msg, "");
    lv_keyboard_set_textarea(s_id_kb, s_id_ta);
    lv_obj_add_state(s_id_ta, LV_STATE_FOCUSED);
    lv_obj_set_hidden(s_list_view, true);
    lv_obj_set_hidden(s_id_view, false);
    focus_view_changed();
}

/* Saves it and reconnects under the new id; empty goes back to the firmware's. */
static void save_id(const char *text)
{
    ski_err_t e = sk_client_set_display_id(text);
    if (e != SKI_OK && e != SKI_EMPTY) {
        lv_label_set_text(s_id_msg, sk_url_id_error_text(e));
        return;
    }
    show_list();
}

/* ------------------------------------------------------ address view -- */

static void choice(lv_obj_t *b, bool on)
{
    lv_obj_set_style_bg_color(b, c(on ? C.accent : C.panel), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(b, 0), c(on ? C.bg : C.fg), 0);
}

static void ip_edit(int f)
{
    for (int i = 0; i < 4; i++) if (i != f) lv_obj_remove_state(s_ip_ta[i], LV_STATE_FOCUSED);
    lv_obj_add_state(s_ip_ta[f], LV_STATE_FOCUSED);
    lv_keyboard_set_textarea(s_ip_kb, s_ip_ta[f]);
    if (s_focus) focus_set(s_ip_ta[f]);
}

/* DHCP or Static was chosen: the fields and the keyboard, or what the router gave. */
static void ip_mode(bool fixed)
{
    s_ip_is_fixed = fixed;
    choice(s_ip_dhcp, !fixed);
    choice(s_ip_fixed, fixed);
    lv_label_set_text(s_ip_msg, "");
    lv_obj_set_hidden(s_ip_fields, !fixed);
    lv_obj_set_hidden(s_ip_kb, !fixed);
    lv_obj_set_hidden(s_ip_info, fixed);
    if (fixed) {
        ip_edit(0);
        return;
    }
    lv_keyboard_set_textarea(s_ip_kb, NULL);
    net_ip_t cfg, now;
    char t[200] = "The router gives the address.";
    if (net_ip_get(s_ip_sel, &cfg, &now) && !cfg.fixed && now.ip[0])
        snprintf(t, sizeof t, "The router gives the address. Now:\nIP address  %s\nNetwork mask  %s\nGateway  %s\nDNS  %s",
                 now.ip, now.mask, now.gw[0] ? now.gw : "none", now.dns[0] ? now.dns : "none");
    lv_label_set_text(s_ip_info, t);
}

static void ip_select(net_if_t i)
{
    net_ip_t cfg, now;
    if (!net_ip_get(i, &cfg, &now)) return;
    s_ip_sel = i;
    for (int k = 0; k < NET_IF_COUNT; k++) choice(s_ip_if[k], k == (int)i);
    const net_ip_t *a = cfg.fixed ? &cfg : &now;       /* DHCP: start from what the router gave */
    const char *v[4] = { a->ip, a->mask[0] ? a->mask : "255.255.255.0", a->gw, a->dns };
    for (int f = 0; f < 4; f++) lv_textarea_set_text(s_ip_ta[f], v[f]);
    ip_mode(cfg.fixed);
}

static void open_ip(void)
{
    const bool eth = net_ip_get(NET_IF_ETH, NULL, NULL), wifi = net_ip_get(NET_IF_WIFI, NULL, NULL);
    if (!eth && !wifi) return;
    net_wifi_status_t st;
    net_wifi_status(&st);
    lv_obj_set_hidden(s_ip_if[NET_IF_ETH], !eth);
    lv_obj_set_hidden(s_ip_if[NET_IF_WIFI], !wifi);
    lv_obj_set_hidden(s_list_view, true);
    lv_obj_set_hidden(s_ip_view, false);
    focus_set(NULL);
    ip_select(eth && (st.eth_ip[0] || !wifi || !st.ip[0]) ? NET_IF_ETH : NET_IF_WIFI);   /* the one in use */
    focus_view_changed();
}

static void save_ip(void)
{
    net_ip_t a = { .fixed = s_ip_is_fixed };
    char *v[4] = { a.ip, a.mask, a.gw, a.dns };
    for (int f = 0; f < 4; f++) snprintf(v[f], NIP_MAX, "%s", lv_textarea_get_text(s_ip_ta[f]));
    const nip_err_t e = net_ip_set(s_ip_sel, &a);
    if (e != NIP_OK && e != NIP_NOT_SAVED) {
        if (nip_error_field(e) >= 0) ip_edit(nip_error_field(e));
        lv_label_set_text(s_ip_msg, nip_error_text(e));
        return;
    }
    show_list();
    if (e != NIP_OK) set_text_if(s_eth_lbl, nip_error_text(e));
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
    s_focus = NULL;
    s_kbd = false;
    lv_display_t *d = lv_obj_get_display(scr);
    if (lv_display_get_rotation(d) != s_rot0) lv_display_set_rotation(d, s_rot0);   /* the pages' own */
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

static void id_cb(lv_event_t *e) { (void)e; open_id(); }
static void id_save_cb(lv_event_t *e) { (void)e; save_id(lv_textarea_get_text(s_id_ta)); }
static void id_fw_cb(lv_event_t *e) { (void)e; save_id(""); }
static void id_ta_cb(lv_event_t *e) { (void)e; lv_label_set_text(s_id_msg, ""); }

static void id_kb_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) save_id(lv_textarea_get_text(s_id_ta));
    else if (code == LV_EVENT_CANCEL) show_list();
}

static void ip_cb(lv_event_t *e) { (void)e; open_ip(); }
static void ip_save_cb(lv_event_t *e) { (void)e; save_ip(); }
static void ip_if_cb(lv_event_t *e) { ip_select((net_if_t)(intptr_t)lv_event_get_user_data(e)); }
static void ip_mode_cb(lv_event_t *e) { ip_mode(lv_event_get_user_data(e) != NULL); }

static void ip_ta_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_VALUE_CHANGED) {
        lv_label_set_text(s_ip_msg, "");
        return;
    }
    lv_keyboard_set_textarea(s_ip_kb, lv_event_get_target(e));      /* tapped */
    if (s_focus) focus_set(lv_event_get_target(e));
}

static void ip_kb_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_CANCEL) show_list();
    if (code != LV_EVENT_READY) return;
    for (int f = 0; f < 3; f++) {                                  /* Enter: on to the next field, the last one saves */
        if (lv_keyboard_get_textarea(s_ip_kb) == s_ip_ta[f]) { ip_edit(f + 1); return; }
    }
    save_ip();
}

static void access_cb(lv_event_t *e)
{
    (void)e;
    sk_client_request_access();
    lv_obj_set_hidden(s_access_btn, true);
}

static void trust_cb(lv_event_t *e)
{
    (void)e;
    sk_client_trust_cert(s_cert_seen);   /* refused when the server shows yet another one: the text follows */
    update_status();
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
    if (s_focus) focus_set(lv_event_get_target(e));
}

static void kb_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY && lv_keyboard_get_textarea(s_kb) == s_ssid_ta) {
        /* Enter after the network name goes on to the password */
        lv_obj_remove_state(s_ssid_ta, LV_STATE_FOCUSED);
        lv_obj_add_state(s_pass_ta, LV_STATE_FOCUSED);
        lv_keyboard_set_textarea(s_kb, s_pass_ta);
        if (s_focus) focus_set(s_pass_ta);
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
    s_focus = NULL;
    s_kbd = false;
    s_rot0 = lv_display_get_rotation(lv_display_get_default());

    s_scr = lv_obj_create(NULL);
    lv_obj_remove_style_all(s_scr);
    lv_obj_set_style_bg_color(s_scr, c(C.bg), 0);
    lv_obj_set_style_bg_opa(s_scr, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_scr, false);

    /* list view */
    s_list_view = mk_view(s_scr, 24);
    lv_obj_t *r = mk_row(s_list_view);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW_WRAP);   /* portrait: the buttons go under the title */
    lv_obj_set_style_pad_row(r, 12, 0);
    lv_obj_t *title = mk_col(r);                     /* "Settings" and the firmware version under it */
    lv_obj_set_style_min_width(title, 200, 0);        /* a growing item gets no width of its own */
    mk_label(title, &lv_font_montserrat_40, C.fg, "Settings");
    s_fw_lbl = mk_label(title, &lv_font_montserrat_20, C.dim, "");
    lv_obj_set_width(s_fw_lbl, lv_pct(100));
    lv_label_set_long_mode(s_fw_lbl, LV_LABEL_LONG_MODE_WRAP);   /* portrait: under the title, on two lines */
    {
        char fw[64];
        snprintf(fw, sizeof fw, "Firmware %s - %s", sk_client_fw_version(), MAST_BOARD_TEXT);
        lv_label_set_text(s_fw_lbl, fw);
    }
    /* in the header, so that they never take height from the list */
    lv_obj_t *btns = mk_row(r);
    lv_obj_set_width(btns, LV_SIZE_CONTENT);
    s_forget = mk_btn(btns, LV_SYMBOL_TRASH " Forget", forget_cb, NULL);
    s_rot_btn = mk_btn(btns, "", rot_cb, NULL);
    mk_btn(btns, "Close", close_cb, NULL);
    r = mk_row(s_list_view);
    {   /* the networks, with the button for their addresses beside them */
        lv_obj_t *col = mk_col(r);
        lv_obj_set_style_pad_row(col, 24, 0);
        s_wifi_lbl = mk_label(col, &lv_font_montserrat_28, C.fg, "");
        lv_obj_set_width(s_wifi_lbl, lv_pct(100));
        lv_label_set_long_mode(s_wifi_lbl, LV_LABEL_LONG_MODE_WRAP);
        s_eth_lbl = mk_label(col, &lv_font_montserrat_20, C.dim, "");
    }
    s_ip_btn = mk_btn(r, LV_SYMBOL_EDIT " Address", ip_cb, NULL);
    lv_obj_set_hidden(s_ip_btn, !net_ip_get(NET_IF_ETH, NULL, NULL) && !net_ip_get(NET_IF_WIFI, NULL, NULL));
    r = mk_row(s_list_view);
    {   /* Signal K and display id lines, with their buttons beside them */
        lv_obj_t *col = mk_col(r);
        s_sk_lbl = mk_label(col, &lv_font_montserrat_20, C.dim, "");
        lv_obj_set_width(s_sk_lbl, lv_pct(100));
        lv_label_set_long_mode(s_sk_lbl, LV_LABEL_LONG_MODE_WRAP);
        s_id_lbl = mk_label(col, &lv_font_montserrat_20, C.dim, "");
        lv_obj_set_width(s_id_lbl, lv_pct(100));
        lv_label_set_long_mode(s_id_lbl, LV_LABEL_LONG_MODE_WRAP);
    }
    s_srv_btn = mk_btn(r, LV_SYMBOL_EDIT " Server", server_cb, NULL);
    mk_btn(r, LV_SYMBOL_EDIT " Display id", id_cb, NULL);
    s_access_btn = mk_btn(s_list_view, LV_SYMBOL_REFRESH " Request Signal K access again", access_cb, NULL);
    lv_obj_set_hidden(s_access_btn, true);
    s_cert_lbl = mk_label(s_list_view, &lv_font_montserrat_20, C.dim, "");
    lv_obj_set_width(s_cert_lbl, lv_pct(100));
    lv_label_set_long_mode(s_cert_lbl, LV_LABEL_LONG_MODE_WRAP);
    s_trust_btn = mk_btn(s_list_view, LV_SYMBOL_WARNING " Trust new certificate", trust_cb, NULL);
    lv_obj_set_hidden(s_trust_btn, true);
    s_nets_row = r = mk_row(s_list_view);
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
                              "With SSL on in the server: wss://host:port. Automatic finds the server with mDNS.");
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

    /* display id view */
    s_id_view = mk_view(s_scr, 16);
    r = mk_row(s_id_view);
    mk_btn(r, LV_SYMBOL_LEFT " Back", back_cb, NULL);
    st = mk_label(r, &lv_font_montserrat_28, C.fg, "Display id");
    lv_obj_set_flex_grow(st, 1);
    lv_label_set_long_mode(st, LV_LABEL_LONG_MODE_DOTS);
    mk_btn(r, LV_SYMBOL_OK " Save", id_save_cb, NULL);
    s_id_ta = mk_textarea(s_id_view, "Display id, e.g. helm", SKU_ID_MAX - 1);
    lv_obj_add_event_cb(s_id_ta, id_ta_cb, LV_EVENT_VALUE_CHANGED, NULL);
    r = mk_row(s_id_view);
    hint = mk_label(r, &lv_font_montserrat_20, C.dim,
                    "a-z, 0-9 and _, up to 15. The editor assigns layouts by this id. Firmware's: back to the " MAST_FIXED_SERVER_TEXT ".");
    lv_obj_set_flex_grow(hint, 1);
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    mk_btn(r, LV_SYMBOL_REFRESH " Firmware's", id_fw_cb, NULL);
    s_id_msg = mk_label(s_id_view, &lv_font_montserrat_20, C.bad, "");
    s_id_kb = lv_keyboard_create(s_id_view);
    lv_obj_set_width(s_id_kb, lv_pct(100));
    lv_obj_set_flex_grow(s_id_kb, 1);
    lv_obj_set_style_text_font(s_id_kb, &lv_font_montserrat_28, 0);
    lv_obj_set_style_bg_color(s_id_kb, c(C.bg), 0);
    lv_obj_set_style_bg_color(s_id_kb, c(C.panel), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_id_kb, c(C.fg), LV_PART_ITEMS);
    lv_obj_add_event_cb(s_id_kb, id_kb_cb, LV_EVENT_ALL, NULL);
    lv_obj_set_hidden(s_id_view, true);

    /* address view */
    s_ip_view = mk_view(s_scr, 16);
    r = mk_row(s_ip_view);
    mk_btn(r, LV_SYMBOL_LEFT " Back", back_cb, NULL);
    st = mk_label(r, &lv_font_montserrat_28, C.fg, "Network address");
    lv_obj_set_flex_grow(st, 1);
    lv_label_set_long_mode(st, LV_LABEL_LONG_MODE_DOTS);
    mk_btn(r, LV_SYMBOL_OK " Save", ip_save_cb, NULL);
    r = mk_row(s_ip_view);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_SPACE_BETWEEN, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    for (int k = 0; k < 2; k++) {                   /* [Ethernet][Wi-Fi]   [DHCP][Static] */
        lv_obj_t *g = mk_row(r);
        lv_obj_set_width(g, LV_SIZE_CONTENT);
        lv_obj_set_style_pad_column(g, 8, 0);
        lv_obj_t *a = mk_btn(g, k ? "DHCP" : "Ethernet", k ? ip_mode_cb : ip_if_cb, k ? NULL : (void *)(intptr_t)NET_IF_ETH);
        lv_obj_t *b = mk_btn(g, k ? "Static" : "Wi-Fi", k ? ip_mode_cb : ip_if_cb, (void *)(intptr_t)(k ? 1 : NET_IF_WIFI));
        lv_obj_set_style_min_width(a, 140, 0);
        lv_obj_set_style_min_width(b, 140, 0);
        if (k) { s_ip_dhcp = a; s_ip_fixed = b; }
        else { s_ip_if[NET_IF_ETH] = a; s_ip_if[NET_IF_WIFI] = b; }
    }
    s_ip_fields = lv_obj_create(s_ip_view);
    lv_obj_remove_style_all(s_ip_fields);
    lv_obj_set_size(s_ip_fields, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(s_ip_fields, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_column(s_ip_fields, 16, 0);
    lv_obj_set_style_pad_row(s_ip_fields, 8, 0);
    lv_obj_set_scrollable(s_ip_fields, false);
    static const char *const names[4] = { "IP address", "Network mask", "Gateway (may be empty)", "DNS (may be empty)" };
    static const char *const forms[4] = { "192.168.1.50", "255.255.255.0", "192.168.1.1", "192.168.1.1" };
    for (int f = 0; f < 4; f++) {
        lv_obj_t *col = mk_col(s_ip_fields);
        lv_obj_set_style_min_width(col, lv_pct(45), 0);        /* two in a row */
        mk_label(col, &lv_font_montserrat_20, C.dim, names[f]);
        s_ip_ta[f] = mk_textarea(col, forms[f], NIP_MAX - 1);
        lv_textarea_set_accepted_chars(s_ip_ta[f], "0123456789.");
        lv_obj_add_event_cb(s_ip_ta[f], ip_ta_cb, LV_EVENT_FOCUSED, NULL);
        lv_obj_add_event_cb(s_ip_ta[f], ip_ta_cb, LV_EVENT_VALUE_CHANGED, NULL);
    }
    s_ip_info = mk_label(s_ip_view, &lv_font_montserrat_28, C.fg, "");
    lv_obj_set_width(s_ip_info, lv_pct(100));
    lv_label_set_long_mode(s_ip_info, LV_LABEL_LONG_MODE_WRAP);
    s_ip_msg = mk_label(s_ip_view, &lv_font_montserrat_20, C.bad, "");
    lv_obj_set_width(s_ip_msg, lv_pct(100));
    lv_label_set_long_mode(s_ip_msg, LV_LABEL_LONG_MODE_WRAP);
    s_ip_kb = lv_keyboard_create(s_ip_view);
    static const char *const keys[] = { "1", "2", "3", LV_SYMBOL_BACKSPACE, "\n", "4", "5", "6", LV_SYMBOL_LEFT, "\n",
                                        "7", "8", "9", LV_SYMBOL_RIGHT, "\n", ".", "0", LV_SYMBOL_OK, "" };
    static const lv_buttonmatrix_ctrl_t wide[] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2 };
    lv_keyboard_set_map(s_ip_kb, LV_KEYBOARD_MODE_USER_1, (const char **)keys, wide);
    lv_keyboard_set_mode(s_ip_kb, LV_KEYBOARD_MODE_USER_1);
    lv_obj_set_width(s_ip_kb, lv_pct(100));
    lv_obj_set_flex_grow(s_ip_kb, 1);
    lv_obj_set_style_text_font(s_ip_kb, &lv_font_montserrat_28, 0);
    lv_obj_set_style_bg_color(s_ip_kb, c(C.bg), 0);
    lv_obj_set_style_bg_color(s_ip_kb, c(C.panel), LV_PART_ITEMS);
    lv_obj_set_style_text_color(s_ip_kb, c(C.fg), LV_PART_ITEMS);
    lv_obj_add_event_cb(s_ip_kb, ip_kb_cb, LV_EVENT_ALL, NULL);
    lv_obj_set_hidden(s_ip_view, true);

    s_timer = lv_timer_create(tick_cb, 500, NULL);
    lv_screen_load(s_scr);
    update_rot_btn();
    update_status();
    start_scan();
}

/* Enter or Space on a framed button or check box: what a tap does. */
static void press(lv_obj_t *o)
{
    if (lv_obj_check_type(o, &lv_checkbox_class)) {
        if (lv_obj_has_state(o, LV_STATE_CHECKED)) lv_obj_remove_state(o, LV_STATE_CHECKED);
        else lv_obj_add_state(o, LV_STATE_CHECKED);
        lv_obj_send_event(o, LV_EVENT_VALUE_CHANGED, NULL);
        return;
    }
    lv_obj_send_event(o, LV_EVENT_CLICKED, NULL);   /* may change the view, or close */
}

bool settings_ui_key(uint32_t key)
{
    if (!s_scr) return false;
    lv_display_trigger_activity(NULL);   /* typing counts as use: no idle close */
    s_kbd = true;
    if (key == HK_F2) {
        close_settings();
        return true;
    }
    if (s_focus && !shown(s_focus)) focus_set(NULL);   /* hidden meanwhile (Scan while scanning ...) */
    lv_obj_t *kb = !lv_obj_is_hidden(s_conn_view) ? s_kb
                 : !lv_obj_is_hidden(s_srv_view) ? s_srv_kb
                 : !lv_obj_is_hidden(s_id_view) ? s_id_kb : !lv_obj_is_hidden(s_ip_view) ? s_ip_kb : NULL;
    if (key == HK_ESC) {
        if (kb) lv_obj_send_event(kb, LV_EVENT_CANCEL, NULL);   /* back to the list */
        else close_settings();
        return true;
    }
    /* the text field typed into: the framed one, or (no frame) the keyboard's */
    lv_obj_t *ta = kb ? lv_keyboard_get_textarea(kb) : NULL;
    bool on_text = kb && (!s_focus || s_focus == ta);
    lv_obj_t *btn = s_focus && !on_text ? s_focus : NULL;

    switch (key) {
    case HK_UP:   focus_move(KN_UP); return true;
    case HK_DOWN: focus_move(KN_DOWN); return true;
    case HK_LEFT:
    case HK_RIGHT:
        if (on_text && ta) {
            if (key == HK_LEFT) lv_textarea_cursor_left(ta); else lv_textarea_cursor_right(ta);
        } else {
            focus_move(key == HK_LEFT ? KN_LEFT : KN_RIGHT);
        }
        return true;
    case HK_NEXT:
    case HK_PREV:
        if (key == HK_NEXT && on_text && ta == s_ssid_ta) lv_obj_send_event(kb, LV_EVENT_READY, NULL);   /* on to the password */
        else focus_tab(key == HK_NEXT ? 1 : -1);
        return true;
    case HK_ENTER:
        if (btn) press(btn);
        else if (on_text) lv_obj_send_event(kb, LV_EVENT_READY, NULL);
        else focus_set(focus_default());   /* list, nothing framed yet: show where we are */
        return true;
    default:
        break;
    }
    if (key == ' ' && btn) {
        press(btn);
        return true;
    }
    if (!kb) {
        if (key == ' ' && !s_focus) focus_set(focus_default());
        return true;   /* the list view types nothing */
    }
    if (btn && key >= 0x20 && key < 0x7f) {   /* typing on a button: back to the text field */
        focus_set(ta);
    }
    if (!ta) return true;
    switch (key) {
    case HK_BACKSPACE: lv_textarea_delete_char(ta); break;
    case HK_DEL:       lv_textarea_delete_char_forward(ta); break;
    case HK_HOME:      lv_textarea_set_cursor_pos(ta, 0); break;
    case HK_END:       lv_textarea_set_cursor_pos(ta, LV_TEXTAREA_CURSOR_LAST); break;
    default:
        if (key >= 0x20 && key < 0x7f) lv_textarea_add_char(ta, key);
        break;
    }
    return true;
}
