/* Host simulation of the firmware UI: real ui.c + layout.c + LVGL, fake touch. */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl.h"
#include "ui.h"
#include "net.h"
#include "settings_ui.h"
#include "hid_boot.h"
#include "sk_client.h"
#include "esp_timer.h"
#include "esp_partition.h"
#include "splash.h"
#include "splash_store.h"

int64_t sim_now_us = 10 * 1000 * 1000;
layout_t *g_layout;
SemaphoreHandle_t g_layout_mtx;
void (*sim_on_give)(void);
int sim_mutex_held;
static int s_conn = 1;
bool sk_client_connected(void) { return s_conn; }
static sk_auth_t sim_auth = SK_AUTH_OPEN;
static int nask;
sk_auth_t sk_client_auth(void) { return sim_auth; }
void sk_client_request_access(void) { nask++; sim_auth = SK_AUTH_PENDING; }
/* Signal K server: found by mDNS until one is set on the Settings screen. */
static sk_server_t sim_srv = { SK_SRC_MDNS, "192.168.1.113", 3000, false };
static char set_server[SKU_TEXT_MAX];
static int nserver;
void sk_client_server(sk_server_t *o) { *o = sim_srv; }
sku_err_t sk_client_set_server(const char *text)
{
    char host[SKU_HOST_MAX];
    int port;
    bool tls;
    sku_err_t e = sk_url_parse(text, host, sizeof host, &port, &tls);
    if (e != SKU_OK && e != SKU_EMPTY) return e;
    snprintf(set_server, sizeof set_server, "%s", text);
    nserver++;
    if (e == SKU_OK) { sim_srv.src = SK_SRC_MANUAL; snprintf(sim_srv.host, sizeof sim_srv.host, "%s", host); sim_srv.port = port; sim_srv.tls = tls; }
    else { sim_srv.src = SK_SRC_SEARCHING; sim_srv.host[0] = 0; sim_srv.port = 0; }
    return e;
}
/* The server's TLS certificate (sk_pin.h) */
static sk_cert_t sim_cert;
static int ntrust;
void sk_client_cert(sk_cert_t *o) { *o = sim_cert; }
bool sk_client_trust_cert(const char *seen)
{
    if (sim_cert.state != SK_CERT_CHANGED || strcmp(seen, sim_cert.seen)) return false;
    ntrust++;
    memcpy(sim_cert.pin, seen, SKP_HEX);
    sim_cert.seen[0] = 0;
    sim_cert.state = SK_CERT_PINNED;
    return true;
}
/* Display id: the firmware's ("sim") until one is saved on the Settings screen. */
static char sim_id[SKU_ID_MAX] = "sim";
static bool sim_id_saved;
static int nid;
void sk_client_display_id(char *out, size_t n, bool *saved) { snprintf(out, n, "%s", sim_id); if (saved) *saved = sim_id_saved; }
ski_err_t sk_client_set_display_id(const char *text)
{
    char id[SKU_ID_MAX];
    ski_err_t e = sk_url_display_id(text, id, sizeof id);
    if (e != SKI_OK && e != SKI_EMPTY) return e;
    nid++;
    sim_id_saved = e == SKI_OK;
    snprintf(sim_id, sizeof sim_id, "%s", sim_id_saved ? id : "sim");
    return e;
}
const char *sk_client_fw_version(void) { return SIM_FW_VERSION; }   /* FW_VERSION, from run.sh */
/* Signal K values received: the splash screen waits for the first one */
static uint32_t sim_data;
uint32_t sk_client_data_count(void) { return sim_data; }

/* The "splash" flash partition, in memory. A write only clears bits, as on
   flash, so a missing erase shows up as a corrupt image. */
static uint8_t sim_part[1 << 20];
static const esp_partition_t sim_splash = { .type = ESP_PARTITION_TYPE_DATA, .subtype = 0x40, .size = 1 << 20, .erase_size = 4096, .label = "splash" };
const esp_partition_t *esp_partition_find_first(esp_partition_type_t t, esp_partition_subtype_t st, const char *label)
{
    static bool blank;
    if (!blank) { memset(sim_part, 0xff, sizeof sim_part); blank = true; }
    return t == ESP_PARTITION_TYPE_DATA && label && !strcmp(label, "splash") ? &sim_splash : NULL;
}
esp_err_t esp_partition_read(const esp_partition_t *p, size_t o, void *d, size_t n)
{
    if (o + n > p->size) return ESP_FAIL;
    memcpy(d, sim_part + o, n);
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p, size_t o, const void *d, size_t n)
{
    if (o + n > p->size) return ESP_FAIL;
    for (size_t i = 0; i < n; i++) sim_part[o + i] &= ((const uint8_t *)d)[i];
    return ESP_OK;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t o, size_t n)
{
    if (o + n > p->size || o % 4096 || n % 4096) return ESP_FAIL;
    memset(sim_part + o, 0xff, n);
    return ESP_OK;
}
static int last_page_sent = -1;
void sk_client_set_page(int i) { g_layout->current = i; last_page_sent = i; }
void sk_client_page_step(int d) { (void)d; }
static char events[64][64];
static int nev;
void sk_client_send_event(const char *p, const char *id, const char *ev, bool hv, double v)
{
    if (hv) snprintf(events[nev++], 64, "%s/%s/%s=%.3f", p, id, ev, v);
    else snprintf(events[nev++], 64, "%s/%s/%s", p, id, ev);
    printf("  event %s\n", events[nev - 1]);
}

/* Fake network for the settings screen: a scan answers after 1.5 s; joining a
   network "connects" at once and records what the UI sent. */
static net_wifi_status_t sim_st = { .state = NET_WIFI_NOT_SET, .eth_ip = "" };
static int64_t sim_scan_at = -1;
static char set_ssid[NET_SSID_MAX], set_pass[NET_PASS_MAX];
static int nset, nforget;
void net_wifi_status(net_wifi_status_t *s) { *s = sim_st; }
const char *net_wifi_reason_text(uint8_t r) { return r ? "wrong password?" : ""; }
esp_err_t net_wifi_scan_start(void) { sim_scan_at = sim_now_us + 1500000; return ESP_OK; }
int net_wifi_scan_results(net_ap_t *out, int max)
{
    static const net_ap_t aps[] = { { "Marina Guest", -48, false }, { "Mast-Lab", -61, true }, { "Pontoon B", -80, true } };
    if (sim_scan_at < 0 || sim_now_us < sim_scan_at) return -1;
    int n = max < 3 ? max : 3;
    memcpy(out, aps, sizeof(aps[0]) * n);
    return n;
}
esp_err_t net_wifi_set(const char *ssid, const char *pass)
{
    snprintf(set_ssid, sizeof set_ssid, "%s", ssid);
    snprintf(set_pass, sizeof set_pass, "%s", pass);
    nset++;
    sim_st.state = NET_WIFI_CONNECTED;
    snprintf(sim_st.ssid, sizeof sim_st.ssid, "%s", ssid);
    snprintf(sim_st.ip, sizeof sim_st.ip, "192.168.4.23");
    sim_st.rssi = -61;
    sim_st.from_nvs = true;
    return ESP_OK;
}
esp_err_t net_wifi_forget(void)
{
    nforget++;
    sim_st.state = NET_WIFI_NOT_SET;
    sim_st.ssid[0] = 0;
    sim_st.from_nvs = false;
    return ESP_OK;
}

/* Both interfaces, on DHCP until the screen says otherwise. */
static net_ip_t sim_ip[NET_IF_COUNT];
static bool sim_no_if[NET_IF_COUNT];
static int nip;
bool net_ip_get(net_if_t i, net_ip_t *cfg, net_ip_t *now)
{
    if (sim_no_if[i]) return false;
    if (cfg) *cfg = sim_ip[i];
    if (now) {
        const char *ip = i == NET_IF_ETH ? sim_st.eth_ip : sim_st.ip;
        *now = (net_ip_t){ .fixed = sim_ip[i].fixed };
        if (ip[0]) {
            snprintf(now->ip, sizeof now->ip, "%s", ip);
            strcpy(now->mask, "255.255.255.0"); strcpy(now->gw, "192.168.1.1"); strcpy(now->dns, "192.168.1.1");
        }
    }
    return true;
}
nip_err_t net_ip_set(net_if_t i, const net_ip_t *a)
{
    nip_err_t e = nip_check(a, &sim_ip[i]);
    if (e != NIP_OK) return e;
    nip++;
    if (sim_ip[i].fixed) snprintf(i == NET_IF_ETH ? sim_st.eth_ip : sim_st.ip, 16, "%s", sim_ip[i].ip);
    return NIP_OK;
}

/* The simulated panel is the real one: 1280x720 landscape over HDMI.
   Portrait layouts make the UI rotate it (lv_display_set_rotation), exactly as on the board. */
#define PW 1280
#define PH 720
static uint8_t fb[PW * PH * 3], buf[PW * PH * 3];
static uint8_t mk_src[PW * PH * 3], mk_dst[PW * PH * 3];
static lv_display_t *disp;
static uint32_t tick;
static uint32_t tick_cb(void) { return tick; }
#define LW ((int)lv_display_get_horizontal_resolution(disp))   /* logical (rotated) size */
#define LH ((int)lv_display_get_vertical_resolution(disp))
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    int w = lv_area_get_width(a);
    for (int y = a->y1; y <= a->y2; y++) memcpy(&fb[(y * LW + a->x1) * 3], px + ((y - a->y1) * w) * 3, w * 3);
    lv_display_flush_ready(d);
}
static void save(const char *fn)
{
    FILE *f = fopen(fn, "wb");
    fprintf(f, "P6 %d %d 255\n", LW, LH);
    for (int i = 0; i < LW * LH; i++) { uint8_t p[3] = {fb[i * 3 + 2], fb[i * 3 + 1], fb[i * 3]}; fwrite(p, 1, 3, f); }
    fclose(f);
}

/* Where does a logical pixel appear on the physical panel? Rotate a one-pixel
   frame with the same calls esp_lvgl_port uses (software rotation, full screen). */
static void port_rotate_point(int lx, int ly, int *px, int *py)
{
    lv_display_rotation_t r = lv_display_get_rotation(disp);
    if (r == LV_DISPLAY_ROTATION_0) { *px = lx; *py = ly; return; }
    int ww = LW, hh = LH;
    memset(mk_src, 0, (size_t)ww * hh * 3);
    memset(&mk_src[(ly * ww + lx) * 3], 0xFF, 3);
    uint32_t w_stride = ww * 3, h_stride = hh * 3;
    if (r == LV_DISPLAY_ROTATION_180) lv_draw_sw_rotate(mk_src, mk_dst, hh, ww, h_stride, h_stride, r, LV_COLOR_FORMAT_RGB888);
    else lv_draw_sw_rotate(mk_src, mk_dst, ww, hh, w_stride, h_stride, r, LV_COLOR_FORMAT_RGB888);
    for (int i = 0; i < PW * PH; i++) {
        if (mk_dst[i * 3]) { *px = i % PW; *py = i / PW; return; }
    }
    assert(0 && "marker lost");
}

/* fake touch: tests use logical coordinates, the touch controller reports
   physical panel coordinates (affine map measured with port_rotate_point) */
static int tx, ty, tdown;
static int aff_rot = -1, ox, oy, axx, axy, ayx, ayy;
static void touch_read(lv_indev_t *i, lv_indev_data_t *d)
{
    (void)i;
    int r = lv_display_get_rotation(disp);
    if (r != aff_rot) {
        int x1, y1, x2, y2;
        port_rotate_point(0, 0, &ox, &oy);
        port_rotate_point(1, 0, &x1, &y1);
        port_rotate_point(0, 1, &x2, &y2);
        axx = x1 - ox; axy = y1 - oy; ayx = x2 - ox; ayy = y2 - oy;
        aff_rot = r;
    }
    d->point.x = ox + tx * axx + ty * ayx;
    d->point.y = oy + tx * axy + ty * ayy;
    d->state = tdown ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}
static void run(int ms) { for (int i = 0; i < ms / 10; i++) { tick += 10; sim_now_us += 10000; lv_timer_handler(); } }
static void tap(int x, int y, int hold_ms) { tx = x; ty = y; tdown = 1; run(hold_ms); tdown = 0; run(100); }
static void swipe(int x0, int y0, int x1, int y1)
{
    tx = x0; ty = y0; tdown = 1; run(40);
    for (int k = 1; k <= 8; k++) { tx = x0 + (x1 - x0) * k / 8; ty = y0 + (y1 - y0) * k / 8; run(34); }
    tdown = 0; run(400);
}
static int widget_center(const char *id, int *x, int *y)
{
    int i = layout_find_widget(g_layout, id);
    assert(i >= 0);
    *x = g_layout->wd[i].x + g_layout->wd[i].w / 2;
    *y = g_layout->wd[i].y + g_layout->wd[i].h / 2;
    return i;
}
/* Settings screen helpers: find a visible label by its text and tap it. */
static lv_obj_t *find_text(lv_obj_t *o, const char *txt)
{
    if (lv_obj_is_hidden(o)) return NULL;
    if (lv_obj_check_type(o, &lv_label_class) && strstr(lv_label_get_text(o), txt)) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        lv_obj_t *r = find_text(lv_obj_get_child(o, i), txt);
        if (r) return r;
    }
    return NULL;
}
static void tap_text(const char *txt)
{
    lv_obj_t *o = find_text(lv_screen_active(), txt);
    if (!o) { printf("FAIL: no visible \"%s\" on screen\n", txt); assert(o); }
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    tap((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, 80);
}
/* the visible text field whose placeholder contains txt */
static lv_obj_t *find_ta(lv_obj_t *o, const char *txt)
{
    if (lv_obj_is_hidden(o)) return NULL;
    if (lv_obj_check_type(o, &lv_textarea_class) && strstr(lv_textarea_get_placeholder_text(o), txt)) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        lv_obj_t *r = find_ta(lv_obj_get_child(o, i), txt);
        if (r) return r;
    }
    return NULL;
}
static lv_obj_t *find_type(lv_obj_t *o, const lv_obj_class_t *cls)
{
    if (lv_obj_check_type(o, cls)) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        lv_obj_t *r = find_type(lv_obj_get_child(o, i), cls);
        if (r) return r;
    }
    return NULL;
}
/* centre of a widget on the current page that does not react to touch */
static void passive_widget_center(int *x, int *y)
{
    const lpage_t *P = &g_layout->pages[g_layout->current];
    for (int i = P->first; i < P->first + P->count; i++) {
        const lwidget_t *w = &g_layout->wd[i];
        if (w->type == WT_VALUE && !w->events && w->goto_page == GOTO_NONE) {
            *x = w->x + w->w / 2;
            *y = w->y + w->h / 2;
            return;
        }
    }
    assert(0 && "no passive widget on this page");
}

/* tap the page title (the indicator label on the top layer): the way into settings */
static void tap_title(int ms)
{
    lv_obj_t *ind = lv_obj_get_child(lv_layer_top(), 0);
    assert(ind && !lv_obj_is_hidden(ind));
    lv_area_t a;
    lv_obj_get_coords(ind, &a);
    tap((a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2, ms);
}

/* The object with the keyboard frame (an outline), or NULL. */
static lv_obj_t *framed_in(lv_obj_t *o)
{
    if (lv_obj_is_hidden(o)) return NULL;
    if (lv_obj_get_style_outline_width(o, LV_PART_MAIN) > 0 && !lv_obj_check_type(o, &lv_keyboard_class)) return o;
    for (uint32_t i = 0; i < lv_obj_get_child_count(o); i++) {
        lv_obj_t *f = framed_in(lv_obj_get_child(o, i));
        if (f) return f;
    }
    return NULL;
}
static lv_obj_t *framed(void) { return framed_in(lv_screen_active()); }
static int framed_is_widget(int wi)   /* the frame is on layout widget wi */
{
    lv_obj_t *f = framed();
    if (!f) return 0;
    lv_area_t a;
    lv_obj_get_coords(f, &a);
    int cx = g_layout->wd[wi].x + g_layout->wd[wi].w / 2, cy = g_layout->wd[wi].y + g_layout->wd[wi].h / 2;
    return a.x1 <= cx && cx <= a.x2 && a.y1 <= cy && cy <= a.y2;
}
static int framed_has_text(const char *t) { lv_obj_t *f = framed(); return f && find_text(f, t); }
static int has_event(const char *e) { for (int i = 0; i < nev; i++) if (!strcmp(events[i], e)) return 1; return 0; }
static void setv(const char *p, double v) { layout_set_path(g_layout, p, V_NUM, v, NULL, sim_now_us / 1000); }
static void setb(const char *p, int v) { layout_set_path(g_layout, p, V_BOOL, v, NULL, sim_now_us / 1000); }
#define D2R(x) ((x) / 57.29577951308232)

static void feed(void)
{
    setv("navigation.speedThroughWater", 3.47);
    setv("environment.wind.angleTrueWater", D2R(-138));
    setv("environment.wind.speedTrue", 8.2);
    setv("performance.velocityMadeGood", 2.31);
    setv("environment.wind.angleApparent", D2R(34));
    setv("environment.wind.speedApparent", 9.6);
    setv("navigation.speedOverGround", 3.3);
    setv("navigation.courseOverGroundTrue", D2R(212));
    setv("navigation.headingMagnetic", D2R(208));
    setv("environment.depth.belowTransducer", 14.3);
    setv("electrical.batteries.house.stateOfCharge", 0.78);
    setv("electrical.switches.cabinDimmer.dimmingLevel", 0.35);
    setb("electrical.switches.navLights.state", 1);
    setb("electrical.switches.anchorLight.state", 0);
    setb("notifications.bilge.active", 0);
}

static void write_png_or_ppm(const char *base);

/* ------------------------------------------------------------ splash -- */

static uint32_t px(int x, int y) { const uint8_t *p = &fb[(y * LW + x) * 3]; return (uint32_t)p[2] << 16 | p[1] << 8 | p[0]; }
static bool near(uint32_t a, uint32_t b)
{
    for (int k = 0; k < 24; k += 8) { int d = (int)(a >> k & 255) - (int)(b >> k & 255); if (d > 8 || d < -8) return false; }
    return true;
}
/* pixels of colour c in the w x h box centred on (x, y) */
static int count_px(int x, int y, int w, int h, uint32_t c)
{
    int n = 0;
    for (int j = y - h / 2; j < y + h / 2; j++) for (int i = x - w / 2; i < x + w / 2; i++) n += near(px(i, j), c);
    return n;
}
static size_t mk_bmp(uint8_t *b, int w, int h, uint32_t rgb)   /* 24 bpp, bottom-up */
{
    size_t row = ((size_t)24 * w + 31) / 32 * 4, n = 54 + row * h;
    memset(b, 0, n);
    b[0] = 'B'; b[1] = 'M';
    uint32_t v[] = { (uint32_t)n, 0, 54, 40, (uint32_t)w, (uint32_t)h };
    for (int k = 0; k < 6; k++) memcpy(b + 2 + 4 * k, &v[k], 4);
    b[26] = 1; b[28] = 24;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint8_t *q = b + 54 + y * row + x * 3;
        q[0] = rgb; q[1] = rgb >> 8; q[2] = rgb >> 16;
    }
    return n;
}
static void store(uint32_t ms, uint32_t bg, const uint8_t *img, size_t n)
{
    splash_cfg_t c = { .ms = ms, .bg = bg };
    if (img) {
        c.fmt = splash_sniff(img, n, NULL, NULL);
        assert(c.fmt != SPL_NONE);
        c.size = n;
        splash_hash(img, n, c.hash);
    }
    assert(splash_store_write(&c, img));
}

/* At start, before any Signal K value: the splash screen covers the page. */
static void test_splash(void)
{
    static uint8_t img[1920 * 60 * 3 + 64];
    int page = g_layout->current;

    printf("splash: the built-in logo at start, white, centred\n");
    assert(splash_is_open());
    run(200);
    assert(near(px(4, 4), 0xffffff) && near(px(LW - 5, LH - 5), 0xffffff));
    assert(count_px(LW / 2, LH / 2, 512, 512, 0x003399) > 2000);   /* the logo's blue */
    assert(count_px(LW / 2, LH / 2, 512, 512, 0xffcc00) > 200);    /* and its yellow */
    write_png_or_ppm("splash");
    printf("splash: the first Signal K value closes it\n");
    sim_data = 1;
    run(200);
    assert(!splash_is_open());
    sim_data = 0;

    printf("splash: a BMP from the editor, its background, its timeout (2 s)\n");
    store(2000, 0x102030, img, mk_bmp(img, 400, 200, 0x30d158));
    splash_show();
    run(200);
    assert(splash_is_open());
    assert(near(px(4, 4), 0x102030));
    assert(count_px(LW / 2, LH / 2, 390, 190, 0x30d158) == 390 * 190);
    assert(near(px(LW / 2 - 210, LH / 2), 0x102030));   /* not stretched */
    write_png_or_ppm("splash_bmp");
    run(1500);
    assert(splash_is_open());
    run(500);
    assert(!splash_is_open());
    assert(g_layout->current == page);

    printf("splash: a tap skips it, and does nothing else\n");
    splash_show();
    run(100);
    tap(LW / 2, LH / 2, 80);
    assert(!splash_is_open() && g_layout->current == page && nev == 0);

    printf("splash: a key skips it, and does nothing else\n");
    splash_show();
    run(100);
    assert(ui_key(HK_RIGHT));
    run(100);
    assert(!splash_is_open() && g_layout->current == page);

    printf("splash: larger than the screen: shrunk to fit\n");
    store(5000, 0x000000, img, mk_bmp(img, 1920, 60, 0xff3b30));
    splash_show();
    run(200);
    int rows = 60 * LW / 1920;   /* shrunk to the screen's width (720 portrait, 1280 landscape) */
    printf("  %dx%d screen: the strip is %d x %d\n", LW, LH, LW, rows);
    assert(count_px(LW / 2, LH / 2, LW - 2, rows - 4, 0xff3b30) == (LW - 2) * (rows - 4));
    assert(near(px(LW / 2, LH / 2 - rows / 2 - 3), 0x000000) && near(px(LW / 2, LH / 2 + rows / 2 + 3), 0x000000));
    splash_close();

    printf("splash: an animated GIF\n");
    /* 2 frames of 8x8: red, then blue, 50 ms each, looping (made with Pillow) */
    static const uint8_t gif[] = {
        0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x08, 0x00, 0x08, 0x00, 0x81, 0x00, 0x00, 0xff, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0xff, 0x0b, 0x4e, 0x45, 0x54, 0x53,
        0x43, 0x41, 0x50, 0x45, 0x32, 0x2e, 0x30, 0x03, 0x01, 0x00, 0x00, 0x00, 0x21, 0xf9, 0x04, 0x04,
        0x05, 0x00, 0x00, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x08, 0x00, 0x00, 0x08, 0x0f,
        0x00, 0x01, 0x08, 0x1c, 0x48, 0xb0, 0xa0, 0xc1, 0x83, 0x08, 0x13, 0x2a, 0x4c, 0x18, 0x10, 0x00,
        0x21, 0xf9, 0x04, 0x05, 0x05, 0x00, 0x01, 0x00, 0x2c, 0x00, 0x00, 0x00, 0x00, 0x08, 0x00, 0x08,
        0x00, 0x81, 0x00, 0x00, 0xff, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x08, 0x0f,
        0x00, 0x01, 0x08, 0x1c, 0x48, 0xb0, 0xa0, 0xc1, 0x83, 0x08, 0x13, 0x2a, 0x4c, 0x18, 0x10, 0x00,
        0x3b };
    store(5000, 0xffffff, gif, sizeof gif);
    splash_show();
    int red = 0, blue = 0;
    for (int i = 0; i < 40; i++) {
        run(10);
        red += count_px(LW / 2, LH / 2, 6, 6, 0xff0000) == 36;
        blue += count_px(LW / 2, LH / 2, 6, 6, 0x0000ff) == 36;
    }
    printf("  gif frames seen: red %d, blue %d\n", red, blue);
    assert(red > 0 && blue > 0);
    splash_close();

    printf("splash: a corrupt image in flash: the built-in logo instead\n");
    store(3000, 0xffffff, img, mk_bmp(img, 40, 20, 0x30d158));
    sim_part[SPLASH_DATA_OFS + 100] ^= 0x55;
    splash_show();
    run(200);
    assert(splash_is_open() && count_px(LW / 2, LH / 2, 512, 512, 0x003399) > 2000);
    splash_close();

    printf("splash: timeout 0 = no splash screen\n");
    store(0, 0xffffff, NULL, 0);
    splash_show();
    assert(!splash_is_open());

    memset(sim_part, 0xff, sizeof sim_part);
    sim_data = 1;   /* the rest of the tests: Signal K is sending */
    run(100);
}

static void write_png_or_ppm(const char *base)
{
    char fn[256];
    snprintf(fn, sizeof fn, "%s.ppm", base);
    save(fn);
}

/* Demo values: middle of each widget's range, switches on. */
static void sets(const char *p, const char *v) { layout_set_path(g_layout, p, V_STR, 0, v, sim_now_us / 1000); }
/* a value of the drawn widgets by the end of its path, SI */
static void demo_drawn(const char *path)
{
    static const struct { const char *end; double v; const char *s; } t[] = {
        { "fuel.0.currentLevel", 0.62, NULL }, { "blackWater.0.currentLevel", 0.35, NULL },
        { "fuel.0.capacity", 0.079, NULL }, { "freshWater.0.capacity", 0.136, NULL }, { "blackWater.0.capacity", 0.050, NULL },
        { "shore.phase.single.lineNeutralVoltage", 231, NULL }, { "shore.phase.single.current", 6.2, NULL }, { "phase.single.frequency", 50, NULL },
        { "phase.single.realPower", 840, NULL }, { "phase.single.current", 3.7, NULL }, { "shore.currentLimit", 10, NULL },
        { "loads.power", 96, NULL }, { "loads.current", 7.4, NULL }, { "inverters.main.mode", 0, "on" }, { "saloon.color", 0, "white" },
        { "stay.targetPressure", 120, NULL }, { "vang.targetPressure", 80, NULL }, { "hydraulics.temperature", 311.15, NULL },
        { "hydraulicPump.state", 0, "off" }, { "saloon.state", 1, NULL }, { "saloon.dimmingLevel", 0.8, NULL }, { "forecabin.state", 0, NULL }, { "forecabin.dimmingLevel", 0.4, NULL },
        { "galley.state", 1, NULL }, { "galley.dimmingLevel", 0.55, NULL }, { "cockpit.state", 0, NULL }, { "cockpit.dimmingLevel", 0.25, NULL },
        { "navigation.state", 1, NULL }, { "steaming.state", 1, NULL }, { "waterPump.state", 1, NULL }, { "switches.anchor.state", 0, NULL },
        { "autopilot.state", 0, "auto" }, { "autopilot.target.headingMagnetic", 215 / 57.29577951308232, NULL },
        { "autopilot.target.windAngleApparent", -35 / 57.29577951308232, NULL }, { "autopilot.target", 215 / 57.29577951308232, NULL },
        { "angleApparent", -34 / 57.29577951308232, NULL }, { "angleTrueWater", -52 / 57.29577951308232, NULL },
        { "wind.speedApparent", 9.4, NULL }, { "wind.speedTrue", 7.6, NULL },
        { "headingMagnetic", 212 / 57.29577951308232, NULL }, { "headingTrue", 212 / 57.29577951308232, NULL },
        { "courseOverGroundTrue", 221 / 57.29577951308232, NULL }, { "nextPoint.bearingTrue", 254 / 57.29577951308232, NULL },
        { ".latitude", 40.853333, NULL }, { ".longitude", 14.268120, NULL },
        { ".roll", 14 / 57.29577951308232, NULL }, { ".pitch", 4 / 57.29577951308232, NULL },
        { "house.capacity.stateOfCharge", 0.84, NULL }, { "capacity.stateOfCharge", 0.52, NULL },
        { "start.voltage", 12.4, NULL }, { ".voltage", 13.2, NULL }, { "house.current", -6.4, NULL }, { ".current", 3.1, NULL },
        { ".temperature", 295.15, NULL }, { ".timeRemaining", 51000, NULL },
        { "navigation.datetime", 0, "2026-07-14T10:42:07.000Z" }, { "charger.mode", 0, "on" }, { "main.mode", 0, "on" },
        { "anchor.state", 0, "normal" }, { "bilge.state", 0, "alarm" }, { "bilge.message", 0, "Water in the bilge" },
        { "freshWater.0.currentLevel", 0.26, NULL }, { ".state", 0, NULL },
    };
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        size_t n = strlen(path), m = strlen(t[i].end);
        if (n < m || strcmp(path + n - m, t[i].end)) continue;
        if (t[i].s) sets(path, t[i].s); else setv(path, t[i].v);
        return;
    }
}
/* graphs full of a slow swell around the current value */
static void demo_history(void)
{
    for (int k = 0; k < g_layout->nhist; k++) {
        lhist_t *h = &g_layout->hist[k];
        lwidget_t *w = &g_layout->wd[h->widget];
        double si, v = layout_widget_num(g_layout, w, sim_now_us / 1000, &si) ? unit_to_display(w->unit, si) : 10;
        double amp = w->unit == U_BEARING || w->unit == U_ANGLE ? 9 : fabs(v) * 0.16;
        for (int i = 0; i < L_HIST_N; i++) h->v[i] = (float)(v + amp * (0.7 * sin((i - L_HIST_N) / 9.0) + 0.3 * sin((i - L_HIST_N) / 2.3)));
        h->n = L_HIST_N;
        h->head = 0;
        if (w->minmax) { w->has_mm = true; w->vmin = (float)(v - amp); w->vmax = (float)(v + amp); }
    }
}

static void demo_values(void)
{
    for (int i = 0; i < g_layout->nwidgets; i++) {
        const lwidget_t *w = &g_layout->wd[i];
        if (w->state >= 0) layout_set_path(g_layout, g_layout->paths[w->state].path, V_BOOL, 1, NULL, sim_now_us / 1000);
        if (w->path < 0) continue;
        if (w->type >= WT_POSITION && w->type != WT_GRAPH) continue;   /* below */
        double disp = w->type == WT_BAR || w->type == WT_SLIDER || w->type == WT_DIAL
                    ? w->min + (w->max - w->min) * 0.62 : 6.4;
        if (w->unit == U_ANGLE && w->type != WT_DIAL) disp = -42;
        if (w->unit == U_BEARING) disp = 212;
        if (w->unit == U_PCT && w->type == WT_VALUE) disp = 78;
        if (w->type == WT_LED) { layout_set_path(g_layout, g_layout->paths[w->path].path, V_BOOL, 1, NULL, sim_now_us / 1000); continue; }
        layout_set_path(g_layout, g_layout->paths[w->path].path, V_NUM, unit_to_si(w->unit, disp), NULL, sim_now_us / 1000);
    }
    for (int i = 0; i < g_layout->nwidgets; i++) {
        const lwidget_t *w = &g_layout->wd[i];
        if (w->type < WT_POSITION || w->type == WT_GRAPH) continue;
        if (w->path >= 0) demo_drawn(g_layout->paths[w->path].path);
        for (int k = 0; k < L_MAX_EXTRA; k++) if (w->extra[k] >= 0) demo_drawn(g_layout->paths[w->extra[k]].path);
    }
    for (int i = 0; i < g_layout->nwidgets; i++) {   /* a tank in its warning zone */
        if (g_layout->wd[i].vert && g_layout->wd[i].path >= 0) demo_drawn(g_layout->paths[g_layout->wd[i].path].path);
    }
    for (int i = 0; i < g_layout->nshapes; i++) {   /* the lights of the drawings */
        if (g_layout->shapes[i].state >= 0) demo_drawn(g_layout->paths[g_layout->shapes[i].state].path);
    }
    for (int i = 0; i < g_layout->nwidgets; i++) {   /* some use since the start */
        lwidget_t *w = &g_layout->wd[i];
        if (w->since) { w->has_start = true; w->start = w->type == WT_BATTERY ? 0.96f : 0.81f; }
    }
    demo_history();
}

static void load_layout(const char *fn, int rot)
{
    FILE *f = fopen(fn, "rb");
    assert(f);
    static char json[65536];
    size_t n = fread(json, 1, sizeof(json) - 1, f);
    json[n] = 0;
    fclose(f);
    char err[80];
    cJSON *j = cJSON_Parse(json);
    uint32_t gen = g_layout->gen;
    assert(layout_parse(g_layout, j, err, sizeof err));
    cJSON_Delete(j);
    if (rot >= 0) g_layout->screen_rot = rot;
    g_layout->gen = gen + 1;
}

/* A new layout arriving from Signal K while ui.c has released the mutex,
   swapped in exactly as sk_client.c apply_layout() does. Page 1 holds a dial
   at widget index 60: no earlier layout built anything at that index. */
static layout_t s_swap;
static void swap_in_new_layout(void)
{
    static char json[8192];
    int n = snprintf(json, sizeof json, "{\"v\":2,\"w\":1280,\"h\":720,\"pages\":[{\"id\":\"many\",\"widgets\":[");
    for (int i = 0; i < 60; i++) {
        n += snprintf(json + n, sizeof json - n, "%s{\"id\":\"t%d\",\"t\":\"text\",\"x\":0,\"y\":%d,\"w\":100,\"h\":10}",
                      i ? "," : "", i, i * 10);
    }
    snprintf(json + n, sizeof json - n, "]},{\"id\":\"dial\",\"widgets\":[{\"id\":\"d\",\"t\":\"dial\",\"x\":0,\"y\":0,\"w\":400,\"h\":400}]}]}");
    char err[80];
    cJSON *j = cJSON_Parse(json);
    assert(layout_parse(&s_swap, j, err, sizeof err));
    cJSON_Delete(j);
    assert(s_swap.wd[60].type == WT_DIAL && s_swap.pages[1].first == 60);
    s_swap.current = g_layout->current < s_swap.npages ? g_layout->current : 0;
    s_swap.gen = g_layout->gen + 1;
    g_layout = &s_swap;
}

/* A page with one dial, the whole frame kept in out[] */
static layout_t s_dial;
static void render_dial(int min, int max, int sweep, int rot, int ticks, uint8_t *out)
{
    char json[512], err[80];
    snprintf(json, sizeof json, "{\"v\":2,\"w\":1280,\"h\":720,\"indicator\":\"off\",\"pages\":[{\"id\":\"d\",\"widgets\":"
             "[{\"id\":\"d\",\"t\":\"dial\",\"x\":340,\"y\":60,\"w\":600,\"h\":600,\"min\":%d,\"max\":%d,"
             "\"sweep\":%d,\"rot\":%d,\"ticks\":%d,\"major\":9}]}]}", min, max, sweep, rot, ticks);
    uint32_t gen = g_layout->gen;            /* layout_parse() clears it when g_layout is s_dial */
    cJSON *j = cJSON_Parse(json);
    assert(layout_parse(&s_dial, j, err, sizeof err));
    cJSON_Delete(j);
    s_dial.gen = gen + 1;
    g_layout = &s_dial;
    run(300);
    memcpy(out, fb, sizeof fb);
}
/* pixels that differ between two frames in the w x h box centred on (x, y) */
static int frame_diff(const uint8_t *a, const uint8_t *b, int x, int y, int w, int h)
{
    int n = 0;
    for (int j = y - h / 2; j < y + h / 2; j++)
        for (int i = x - w / 2; i < x + w / 2; i++)
            for (int k = 0; k < 3; k++) {
                int d = a[(j * PW + i) * 3 + k] - b[(j * PW + i) * 3 + k];
                if (d > 8 || d < -8) { n++; break; }
            }
    return n;
}

#include <signal.h>
#include <unistd.h>
static void hung(int sig)
{
    (void)sig;
    static const char m[] = "FAIL: UI hung or crashed (LVGL assert / bad pointer)\n";
    write(2, m, sizeof m - 1);
    _exit(1);
}

/* ---------------------------------------- drawn widgets (widgets.c) -- */

/* the middle of button b of n side by side at the bottom of a widget, bh px tall */
static void side_button(int wi, int b, int n, int bh, int *x, int *y)
{
    const lwidget_t *w = &g_layout->wd[wi];
    *x = w->x + w->w * (2 * b + 1) / (2 * n);
    *y = w->y + w->h - 14 - bh / 2;
}
static int box_px(int wi, uint32_t c)   /* pixels of a color in a widget */
{
    const lwidget_t *w = &g_layout->wd[wi];
    return count_px(w->x + w->w / 2, w->y + w->h / 2, w->w, w->h, c);
}

/* the middle of button b of the autopilot (widgets.h: AP_*, the modes, the two tacks) */
static void pilot_button(int wi, int b, int *x, int *y)
{
    const lwidget_t *w = &g_layout->wd[wi];
    int modes = g_layout->sel[w->sel].n, cols = b < AP_STANDBY ? 4 : b < AP_MODES + modes ? modes + 1 : 2;
    int col = b < AP_STANDBY ? b : b < AP_MODES + modes ? b - AP_STANDBY : b - AP_MODES - modes;
    int up = b < AP_STANDBY ? 2 : b < AP_MODES + modes ? 0 : 1;            /* rows from the bottom */
    *x = w->x + 14 + (w->w - 28) * (2 * col + 1) / (2 * cols);
    *y = w->y + w->h - 14 - 48 - up * 107;                                  /* rows of 97, 10 between */
}

static void test_pilot_widget(void)
{
    enum { AUTO = AP_MODES, WIND, ROUTE, TACK_P, TACK_S };
    int x, y;
    g_layout->current = 5;
    run(400);
    int wi = widget_center("ap", &x, &y);
#define PRESS(b) (pilot_button(wi, b, &x, &y), tap(x, y, 80))
#define LAST(e) (nev == 1 && !strcmp(events[0], "pilot/ap/" e))
    printf("autopilot: nothing known yet: STANDBY goes out at the first tap, corrections and tacks do nothing\n");
    nev = 0;
    PRESS(AP_P10); PRESS(AP_M1); PRESS(TACK_P); PRESS(TACK_P);
    assert(nev == 0);
    PRESS(AP_STANDBY);
    assert(LAST("standby"));
    printf("autopilot: a mode needs a second tap, on the same button and within 4 s\n");
    sets("steering.autopilot.state", "standby");
    setv("navigation.headingMagnetic", 3.7);
    run(200);
    nev = 0;
    PRESS(AUTO);
    assert(nev == 0 && box_px(wi, L_WARN_RGB) > 2000);        /* CONFIRM, amber */
    save("pilot_confirm.ppm");
    run(4200);
    assert(box_px(wi, L_WARN_RGB) == 0);
    PRESS(AUTO);                                                /* too late: this is a first tap again */
    assert(nev == 0);
    PRESS(WIND);                                                /* another button: neither */
    assert(nev == 0);
    PRESS(AUTO);
    assert(nev == 0);
    PRESS(AUTO);
    assert(LAST("mode=0.000"));
    nev = 0;
    PRESS(AUTO);
    assert(nev == 0);                                           /* sent once */
    PRESS(AP_STANDBY);
    assert(LAST("standby"));                                    /* and STANDBY takes the question away */
    nev = 0;
    PRESS(AUTO);
    assert(nev == 0);
    run(4200);
    printf("autopilot: engaged: the mode is lit, each correction is one tap, a tack needs two\n");
    uint32_t acc = layout_slot(g_layout, C_ACCENT);
    pilot_button(wi, AUTO, &x, &y);
    assert(!near(px(x, y + 40), acc));
    sets("steering.autopilot.state", "auto");
    setv("steering.autopilot.target.headingMagnetic", 3.7);
    run(200);
    assert(near(px(x, y + 40), acc));
    static const struct { int b; const char *e; } step[] = { { AP_M10, "-10.000" }, { AP_M1, "-1.000" }, { AP_P1, "1.000" }, { AP_P10, "10.000" } };
    for (int i = 0; i < 4; i++) {
        char want[48];
        nev = 0;
        PRESS(step[i].b);
        snprintf(want, sizeof want, "pilot/ap/adjust=%s", step[i].e);
        assert(nev == 1 && !strcmp(events[0], want));
    }
    nev = 0;
    PRESS(TACK_P); PRESS(TACK_S);
    assert(nev == 0);
    PRESS(TACK_S);
    assert(LAST("tack=1.000"));
    nev = 0;
    PRESS(TACK_P);
    sets("steering.autopilot.state", "standby");               /* let go meanwhile, by the wheel */
    run(200);
    PRESS(TACK_P);
    assert(nev == 0);
    printf("autopilot: a swipe that starts on a button presses nothing; a refusal is shown and goes\n");
    sets("steering.autopilot.state", "wind");
    setv("steering.autopilot.target.windAngleApparent", -0.6);
    pilot_button(wi, AP_P10, &x, &y);
    swipe(x, y, x + 500, y);
    assert(nev == 0 && g_layout->current == 4);
    g_layout->current = 5;
    run(400);
    assert(box_px(wi, L_WARN_RGB) == 0);
    cJSON *t = cJSON_CreateString("The autopilot did not answer");
    layout_command(g_layout, "ap", "text", t);
    cJSON_Delete(t);
    run(200);
    assert(box_px(wi, L_WARN_RGB) > 200);
    save("pilot_refused.ppm");
    t = cJSON_CreateString("");
    layout_command(g_layout, "ap", "text", t);
    cJSON_Delete(t);
    run(200);
    assert(box_px(wi, L_WARN_RGB) == 0);
    printf("autopilot: by keys: starts on STANDBY, arrows go by rows, a mode needs Enter twice\n");
    nev = 0;
    assert(ui_key(HK_ENTER) && framed_is_widget(wi));
    ui_key(HK_ENTER); ui_key(HK_ENTER);
    assert(LAST("standby"));
    nev = 0;
    ui_key(HK_RIGHT); ui_key(HK_ENTER);
    assert(nev == 0);
    ui_key(HK_ENTER);
    assert(LAST("mode=0.000"));
    nev = 0;
    ui_key(HK_UP); ui_key(HK_UP); ui_key(HK_ENTER);            /* over the tacks, to -1 */
    assert(LAST("adjust=-1.000"));
    ui_key(HK_ESC); ui_key(HK_ESC);
    assert(!framed());
#undef PRESS
#undef LAST
}

/* the switch panel widgets (0.6.0), on the X-362 example */
static void to(int page) { g_layout->current = page; run(400); nev = 0; }
static void test_panel(const char *fn)
{
    int x, y, wi;
    char want[64];
    load_layout(fn, 0);
    demo_values();
    to(0);
#define W(id) (wi = widget_center(id, &x, &y), &g_layout->wd[wi])
    printf("panel: a tab opens its page, a swipe over the tabs still pages\n");
    W("tabs1");
    last_page_sent = -1;
    tap(1280 * 5 / 8, 33, 80);
    run(400);
    assert(g_layout->current == 2 && last_page_sent == 2 && nev == 0);
    tap(1280 / 8, 33, 80);
    run(400);
    assert(g_layout->current == 0);
    swipe(900, 33, 300, 33);
    assert(g_layout->current == 1);

    printf("panel: a switch sends what it wants, and moves when Signal K says so\n");
    to(1);
    setb("electrical.switches.anchor.state", 0);
    run(300);
    W("l_anch");
    int before = box_px(wi, 0x0A84FF);
    tap(x, y, 80);
    assert(nev == 1 && !strcmp(events[0], "lights/l_anch/change=1.000"));
    assert(box_px(wi, 0x0A84FF) == before);                    /* not on until Signal K says it */
    setb("electrical.switches.anchor.state", 1);
    run(300);
    assert(box_px(wi, 0x0A84FF) > before + 2000);
    nev = 0;
    tap(x, y, 80);
    assert(nev == 1 && !strcmp(events[0], "lights/l_anch/change=0.000"));
    nev = 0;
    W("l_tint");                                               /* two colors: white now, asks for red */
    tap(x, y, 80);
    assert(nev == 1 && !strcmp(events[0], "lights/l_tint/change=1.000"));

    printf("panel: a dimmer follows the finger without turning the page, sends once; its button switches\n");
    nev = 0;
    const lwidget_t *w = W("d_fore");
    int top = w->y + 80, low = w->y + w->h - 14 - 72 - 30;
    swipe(x, low, x, top);
    assert(nev == 1 && !strncmp(events[0], "lights/d_fore/change=0.9", 24) && g_layout->current == 1);
    nev = 0;
    swipe(x, low - 100, x - 600, low - 100);                   /* sideways: still the dimmer */
    assert(nev == 1 && !strncmp(events[0], "lights/d_fore/change=0.", 23) && g_layout->current == 1);
    nev = 0;
    tap(x, w->y + w->h - 14 - 36, 80);
    assert(nev == 1 && !strcmp(events[0], "lights/d_fore/switch=1.000"));

    printf("panel: the drawing is painted again when a light goes on\n");
    W("top2");
    int warm = box_px(wi, 0xFFE9A8);
    assert(warm > 5000);
    setb("electrical.switches.forecabin.state", 1);
    run(300);
    int warm2 = box_px(wi, 0xFFE9A8);
    assert(warm2 > warm + 5000);
    setb("electrical.switches.forecabin.state", 0);
    run(300);
    assert(box_px(wi, 0xFFE9A8) == warm);
    g_layout->night_mode = true;                               /* no white light at night */
    g_layout->gen++;
    run(300);
    assert(box_px(wi, 0xFFE9A8) == 0 && box_px(wi, 0xFFFFFF) == 0);
    g_layout->night_mode = false;
    g_layout->gen++;
    run(300);

    printf("panel: the stepper adds up quick taps, goes back when nothing answers, keeps its limits\n");
    to(2);
    const char *lim = "electrical.ac.shore.currentLimit";
    setv(lim, 10);
    run(300);
    w = W("limit");
    int minus = w->x + 14 + 30, plus = w->x + w->w - 14 - 30;
    tap(plus, y + 14, 60); tap(plus, y + 14, 60);
    assert(nev == 2 && !strcmp(events[0], "power/limit/change=11.000") && !strcmp(events[1], "power/limit/change=12.000"));
    run(3000);
    setv(lim, 10);
    run(300);
    nev = 0;
    tap(minus, y + 14, 60);
    assert(nev == 1 && !strcmp(events[0], "power/limit/change=9.000"));
    run(3000);
    setv(lim, 16);
    run(300);
    nev = 0;
    tap(plus, y + 14, 60);
    assert(nev == 0 || !strcmp(events[0], "power/limit/change=16.000"));

    printf("panel: a long swipe on the background goes on after the page changed: one page\n");
    to(1);
    run(300);
    wi = widget_center("top2", &x, &y);
    tx = x + 200; ty = y; tdown = 1; run(40);
    for (int k = 0; k < 3; k++) { tx -= 46; run(34); }
    assert(g_layout->current == 2);
    for (int k = 0; k < 2; k++) { tx -= 150; run(270); }
    tdown = 0; run(400);
    assert(g_layout->current == 2 && last_page_sent == 2 && nev == 0);
    to(2);

    printf("panel: arrows run while current flows, and turn round with it\n");
    setv("electrical.batteries.house.current", 20);
    run(300);
    W("f_batt");
    static uint8_t a[PW * PH * 3];
    int moved = 0;      /* over the whole run of the arrows: at some steps one is about to appear */
    for (int k = 0; k < 5; k++) {
        memcpy(a, fb, sizeof a);
        run(200);
        moved += frame_diff(a, fb, g_layout->wd[wi].x, g_layout->wd[wi].y, 50, 72);
    }
    assert(moved > 250);
    assert(box_px(wi, 0x0A84FF) > 100);
    setv("electrical.batteries.house.current", 0);
    run(300);
    assert(box_px(wi, 0x0A84FF) == 0);

    printf("panel: by keys: a tab, a switch, a dimmer with the arrows, a stepper\n");
    to(1);
    demo_values();
    run(300);
    assert(ui_key(HK_ENTER) && framed_is_widget(layout_find_widget(g_layout, "tabs2")));
    int di = layout_find_widget(g_layout, "d_fore");
    for (int k = 0; k < 30 && !framed_is_widget(di); k++) ui_key(HK_NEXT);
    assert(framed_is_widget(di));
    nev = 0;
    ui_key(HK_ENTER); ui_key(HK_UP); ui_key(HK_UP);
    assert(nev == 0);
    ui_key(HK_ENTER);
    assert(nev == 1 && !strcmp(events[0], "lights/d_fore/change=0.500"));
    nev = 0;
    ui_key(HK_ENTER); ui_key(HK_DOWN); ui_key(HK_ESC);          /* never mind */
    assert(nev == 0);
    int si = layout_find_widget(g_layout, "l_deck");
    for (int k = 0; k < 30 && !framed_is_widget(si); k++) ui_key(HK_NEXT);
    assert(framed_is_widget(si));
    ui_key(' ');
    assert(nev == 1 && !strcmp(events[0], "lights/l_deck/change=1.000"));
    for (int k = 0; k < 4 && framed(); k++) ui_key(HK_ESC);
    assert(!framed());

    printf("a slider's number follows the finger, before Signal K answers\n");
    to(3);
    setv("rigging.vang.speed", 0.2);
    run(300);
    w = W("tilt");
    assert(find_text(lv_screen_active(), "20"));
    tx = w->x + w->w / 5; ty = w->y + w->h - 45; tdown = 1; run(80);
    for (int k = 0; k < 10; k++) { tx += 25; run(30); }
    assert(!find_text(lv_screen_active(), "20"));
    tdown = 0; run(200);
    snprintf(want, sizeof want, "hydraulics/tilt/change=");
    assert(nev == 1 && !strncmp(events[0], want, strlen(want)) && g_layout->current == 3);

    printf("panel: absurd values and sizes: nothing breaks\n");
    for (int i = 0; i < g_layout->npaths; i++) layout_set_path(g_layout, g_layout->paths[i].path, V_NUM, i % 3 == 0 ? NAN : i % 3 == 1 ? 1e30 : -1e30, NULL, sim_now_us / 1000);
    for (int p = 0; p < 4; p++) to(p);
    for (int i = 0; i < g_layout->nwidgets; i++) { g_layout->wd[i].w = 12 + i % 5 * 20; g_layout->wd[i].h = 9 + i % 7 * 9; }
    g_layout->gen++;
    for (int p = 0; p < 4; p++) { to(p); tap(20, 20, 60); }
#undef W
}

static void test_instruments(const char *fn)
{
    int x, y, wi;
    char want[64];
    load_layout(fn, 0);
    g_layout->night_mode = false;
    g_layout->current = 0;
    run(400);

    printf("instruments: no data yet: every page draws\n");
    for (int p = 0; p < g_layout->npages; p++) { g_layout->current = p; run(400); }

    printf("instruments: a value in its alarm zone fills the box, and empties it again\n");
    g_layout->current = 1;
    run(400);
    wi = widget_center("depth", &x, &y);
    setv("environment.depth.belowTransducer", 12);
    run(300);
    uint32_t red = layout_slot(g_layout, C_PORT);
    assert(box_px(wi, red) == 0);
    setv("environment.depth.belowTransducer", 2.1);
    run(300);
    assert(box_px(wi, red) > g_layout->wd[wi].w * g_layout->wd[wi].h / 2);
    setv("environment.depth.belowTransducer", 4.2);   /* warning: amber text, no fill */
    run(300);
    assert(box_px(wi, red) == 0 && box_px(wi, L_WARN_RGB) > 200);
    run(6000);                                          /* stale: -- and no zone */
    assert(box_px(wi, red) == 0 && box_px(wi, L_WARN_RGB) == 0);

    printf("instruments: a select sends the index of the option tapped, and shows what Signal K says\n");
    g_layout->current = 3;
    run(400);
    wi = widget_center("mode", &x, &y);
    sets("electrical.chargers.main.mode", "on");
    run(200);
    uint32_t acc = layout_slot(g_layout, C_ACCENT);
    side_button(wi, 1, 3, 120, &x, &y);
    assert(near(px(x - 60, y), acc));
    nev = 0;
    side_button(wi, 2, 3, 120, &x, &y);
    tap(x, y, 80);
    assert(nev == 1 && !strcmp(events[0], "power/mode/change=2.000"));
    assert(!near(px(x - 60, y), acc));                  /* not before the server confirms */
    sets("electrical.chargers.main.mode", "eco");
    run(200);
    assert(near(px(x - 60, y), acc));
    nev = 0;
    tap(g_layout->wd[wi].x + 20, g_layout->wd[wi].y + 14, 80);   /* its label: no option there */
    assert(nev == 0);

    printf("instruments: a swipe that starts on a select changes the page, not the option\n");
    side_button(wi, 1, 3, 120, &x, &y);
    swipe(x, y, x - 500, y);
    assert(nev == 0 && g_layout->current == 4);

    printf("instruments: the timer: start, sync, pause, reset by touch; it goes on under Settings\n");
    wi = widget_center("race", &x, &y);
    lwidget_t *t = &g_layout->wd[wi];
    int64_t left;
#define LEFT (left = layout_timer_ms(t, sim_now_us / 1000))
    side_button(wi, 0, 3, 90, &x, &y);
    tap(x, y, 80);
    run(10000);
    assert(t->tm_run && LEFT > 288000 && left < 291000);
    assert(nev == 0);                                   /* it runs on the display */
    side_button(wi, 1, 3, 90, &x, &y);
    tap(x, y, 80);
    assert(LEFT > 299000);                              /* back to the whole minute */
    assert(ui_key(HK_F2) && settings_ui_is_open());
    run(20000);
    assert(ui_key(HK_ESC));
    run(400);
    assert(t->tm_run && LEFT < 281000);
    side_button(wi, 0, 3, 90, &x, &y);
    tap(x, y, 80);
    int64_t held = LEFT;
    run(2000);
    assert(!t->tm_run && LEFT == held);
    side_button(wi, 2, 3, 90, &x, &y);
    tap(x, y, 80);
    assert(LEFT == 300000);

    printf("instruments: the same with keys: Enter, arrows to a button, Enter, Esc\n");
    assert(ui_key(HK_ENTER) && framed_is_widget(wi));
    assert(ui_key(HK_ENTER));                           /* into the timer: START is marked */
    assert(ui_key(HK_ENTER) && t->tm_run);
    run(3000);
    save("keys_timer.ppm");
    assert(ui_key(HK_RIGHT) && ui_key(HK_ENTER) && t->tm_run && LEFT > 299000);   /* SYNC */
    ui_key(HK_RIGHT); ui_key(HK_RIGHT); ui_key(HK_RIGHT);
    assert(ui_key(HK_ENTER) && !t->tm_run && LEFT == 300000);                       /* RESET */
    assert(ui_key(HK_ESC) && framed_is_widget(wi));
    assert(ui_key(HK_ESC) && !framed());
    assert(ui_key(HK_LEFT) && g_layout->current == 3);
    run(400);
    wi = widget_center("mode", &x, &y);
    nev = 0;
    assert(ui_key(HK_ENTER) && framed_is_widget(wi));
    ui_key(HK_ENTER); ui_key(HK_LEFT); ui_key(HK_LEFT); ui_key(HK_LEFT); ui_key(HK_ESC);
    assert(nev == 0);                                   /* abandoned */
    ui_key(HK_ENTER); ui_key(HK_LEFT);                  /* starts at the option chosen, eco */
    assert(ui_key(HK_ENTER));
    snprintf(want, sizeof want, "power/mode/change=%.3f", 1.0);
    assert(nev == 1 && !strcmp(events[0], want));
    assert(ui_key(HK_ESC) && !framed());

    printf("instruments: an alert fills its box while the alarm lasts\n");
    g_layout->current = 4;
    run(400);
    wi = widget_center("bilge", &x, &y);
    cJSON *n = cJSON_Parse("{\"state\":\"alarm\",\"message\":\"A very long message that does not fit on one line at all\"}");
    layout_set_json(g_layout, "notifications.environment.inside.bilge", n, sim_now_us / 1000);
    cJSON_Delete(n);
    run(300);
    assert(box_px(wi, red) > g_layout->wd[wi].w * g_layout->wd[wi].h / 2);
    n = cJSON_CreateNull();
    layout_set_json(g_layout, "notifications.environment.inside.bilge", n, sim_now_us / 1000);
    cJSON_Delete(n);
    run(300);
    assert(box_px(wi, red) == 0);

    test_pilot_widget();

    printf("instruments: absurd values and sizes: nothing breaks\n");
    static const double odd[] = { NAN, INFINITY, -INFINITY, 1e20, -1e20, 1e-30, 0, 12345678 };
    for (size_t k = 0; k < sizeof odd / sizeof odd[0]; k++) {
        for (int i = 0; i < g_layout->npaths; i++) layout_set_path(g_layout, g_layout->paths[i].path, V_NUM, odd[k], NULL, sim_now_us / 1000);
        for (int p = 0; p < g_layout->npages; p++) { g_layout->current = p; run(400); }
    }
    for (int i = 0; i < g_layout->npaths; i++) sets(g_layout->paths[i].path, "a string where a number was expected, longer than the buffer it is copied into");
    for (int p = 0; p < g_layout->npages; p++) { g_layout->current = p; run(400); }
    static const char *const types[] = { "position", "clock", "compass", "wind", "heel", "horizon", "graph", "select", "timer", "battery", "alert", "autopilot", "value", "bar", "dial" };
    static const int sizes[][2] = { { 1, 1 }, { 30, 700 }, { 700, 30 }, { 60, 60 }, { 120, 90 }, { 1280, 720 } };
    for (size_t k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
        static char json[16384];
        int o = snprintf(json, sizeof json, "{\"v\":2,\"w\":1280,\"h\":720,\"pages\":[{\"id\":\"odd\",\"widgets\":[");
        for (size_t i = 0; i < sizeof types / sizeof types[0]; i++) {
            o += snprintf(json + o, sizeof json - o, "%s{\"id\":\"o%d\",\"t\":\"%s\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"label\":\"LABEL\",\"path\":\"p.a\",\"p\":[\"p.b\",\"p.a\",\"p.b\",\"p.a\"],"
                          "\"unit\":\"angle\",\"minmax\":true,\"vert\":true,\"mins\":1,\"tack\":40,\"tacks\":true,\"text\":\"A message on the widget\",\"min\":0,\"max\":1e-9,\"opts\":[\"One\",\"Two\",\"Three\",\"Four\",\"Five\",\"Six\"],\"vals\":[\"1\",\"2\",\"3\",\"4\",\"5\",\"6\"],"
                          "\"zones\":[[null,-1,\"alarm\"],[1,null,\"alarm\"],[5,2,\"warn\"]]}", i ? "," : "", (int)i, types[i], (int)(i * 90), (int)(i * 30), sizes[k][0], sizes[k][1]);
        }
        snprintf(json + o, sizeof json - o, "]}]}");
        char err[80];
        cJSON *j = cJSON_Parse(json);
        uint32_t gen = g_layout->gen;
        assert(j && layout_parse(g_layout, j, err, sizeof err));
        cJSON_Delete(j);
        g_layout->gen = gen + 1;
        g_layout->current = 0;
        for (int r = 0; r < 4; r++) { setv("p.a", r - 2); setv("p.b", r); run(1000); }
    }
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);   /* keep the step names when hung() exits */
    signal(SIGALRM, hung);
    signal(SIGSEGV, hung);
    signal(SIGBUS, hung);
    lv_init();
    lv_tick_set_cb(tick_cb);
    lv_display_t *d = disp = lv_display_create(PW, PH);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB888);
    lv_display_set_buffers(d, buf, NULL, sizeof(buf), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d, flush);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, touch_read);

    static layout_t lay;
    g_layout = &lay;
    FILE *f = fopen(argv[1], "rb");
    static char json[65536];
    size_t n = fread(json, 1, sizeof(json) - 1, f);
    json[n] = 0;
    fclose(f);
    char err[80];
    cJSON *j = cJSON_Parse(json);
    assert(layout_parse(g_layout, j, err, sizeof err));
    cJSON_Delete(j);
    g_layout->gen = 1;

    ui_create();
    if (argc > 2 && !strcmp(argv[2], "preview")) {
        splash_close();
        /* preview mode: one image per page, day and night */
        for (int night = 0; night < 2; night++) {
            g_layout->night_mode = night;
            for (int p = 0; p < g_layout->npages; p++) {
                g_layout->current = p;
                demo_values();
                run(400);
                char base[128];
                snprintf(base, sizeof base, "page%d_%s%s", p + 1, g_layout->pages[p].id, night ? "_night" : "");
                write_png_or_ppm(base);
                printf("%s\n", base);
            }
        }
        return 0;
    }

    /* test mode: scripted swipes and touches against the example layout */
    test_splash();
    feed();
    run(300);
    save("p0.ppm");

    printf("swipe left -> page 1\n");
    swipe(600, 640, 120, 640);
    assert(g_layout->current == 1 && last_page_sent == 1);
    feed(); run(300); save("p1.ppm");

    printf("swipe left x2 -> page 3 (boat)\n");
    swipe(600, 1100, 120, 1100);
    swipe(600, 640, 120, 640);
    assert(g_layout->current == 3);
    feed(); run(300); save("p3.ppm");

    int x, y;
    printf("tap NAV button\n");
    widget_center("navl", &x, &y);
    tap(x, y, 80);
    assert(has_event("boat/navl/click"));
    assert(g_layout->current == 3);   /* a tap is not a swipe */

    printf("press/release HORN\n");
    widget_center("horn", &x, &y);
    tap(x, y, 300);
    assert(has_event("boat/horn/press") && has_event("boat/horn/release"));

    printf("swipe that starts on a button: no click, page changes\n");
    nev = 0;
    widget_center("deck", &x, &y);
    swipe(x + 100, y, x - 300, y);
    assert(!has_event("boat/deck/click"));
    assert(g_layout->current == 0);
    swipe(120, 640, 600, 640);   /* back to boat */
    assert(g_layout->current == 3);

    printf("drag slider to ~80%%\n");
    int si = widget_center("dim", &x, &y);
    int sx0 = g_layout->wd[si].x + 40, sx1 = g_layout->wd[si].x + g_layout->wd[si].w * 80 / 100;
    int sy = g_layout->wd[si].y + g_layout->wd[si].h - 50;
    tx = sx0; ty = sy; tdown = 1; run(60);
    for (int k = 1; k <= 10; k++) { tx = sx0 + (sx1 - sx0) * k / 10; run(34); }
    tdown = 0; run(200);
    assert(g_layout->current == 3);   /* slider drag did not swipe */
    int found = 0;
    for (int i = 0; i < nev; i++) {
        double v;
        if (sscanf(events[i], "boat/dim/change=%lf", &v) == 1) { found = 1; assert(v > 0.7 && v < 0.9); }
    }
    assert(found);
    feed(); setv("electrical.switches.cabinDimmer.dimmingLevel", 0.8);
    setb("notifications.bilge.active", 1);
    run(300); save("p3b.ppm");

    printf("command: text + hide, night mode\n");
    cJSON *v = cJSON_CreateString("ANCHOR!");
    layout_command(g_layout, "anch", "text", v);
    cJSON_Delete(v);
    g_layout->night_mode = true;
    feed(); run(300); save("p3n.ppm");
    {   /* the rebuild for night mode must refresh the page indicator at once */
        lv_obj_t *top = lv_layer_top();
        const char *ind = lv_label_get_text(lv_obj_get_child(top, 0));
        assert(strstr(ind, g_layout->pages[g_layout->current].title));
        g_layout->current = 0;   /* page change and palette change in the same tick */
        g_layout->night_mode = false;
        run(100);
        ind = lv_label_get_text(lv_obj_get_child(top, 0));
        assert(strstr(ind, g_layout->pages[0].title) && strstr(ind, "1/4"));
        g_layout->current = 3;
        g_layout->night_mode = true;
        run(300);
    }

    printf("tap SAIL button -> goto sail\n");
    widget_center("back", &x, &y);
    tap(x, y, 80);
    assert(g_layout->current == 0);
    g_layout->night_mode = false;

    printf("page change from Signal K -> wind\n");
    g_layout->current = 1;
    feed(); run(500); save("p1b.ppm");

    printf("stale values -> --\n");
    run(6000); save("stale.ppm");

    printf("settings: holding the page does nothing, a swipe on the title pages, a tap on the title opens them\n");
    g_layout->current = 0;
    feed(); run(300);
    nev = 0;
    passive_widget_center(&x, &y);
    tap(x, y, 3300);
    assert(!settings_ui_is_open() && g_layout->current == 0);
    {   /* a swipe that starts on the title still pages */
        lv_area_t a;
        lv_obj_get_coords(lv_obj_get_child(lv_layer_top(), 0), &a);
        int cy = (a.y1 + a.y2) / 2;
        swipe(a.x2 - 10, cy, a.x2 - 10 - 480, cy);
        assert(g_layout->current == 1 && !settings_ui_is_open());
        swipe(120, 640, 600, 640);
        assert(g_layout->current == 0);
        nev = 0;
    }
    tap_title(80);
    assert(settings_ui_is_open());
    assert(nev == 0 && g_layout->current == 0);   /* the hold was neither a click nor a swipe */
    run(1800);                                    /* the scan answers after 1.5 s */
    assert(find_text(lv_screen_active(), "Marina Guest") && find_text(lv_screen_active(), "Mast-Lab"));
    assert(find_text(lv_screen_active(), "Wi-Fi: no network set"));
    assert(!find_text(lv_screen_active(), "Forget"));   /* nothing saved yet */
    save("settings.ppm");

    printf("settings: join a secured network, short password refused\n");
    tap_text("Mast-Lab");
    assert(find_text(lv_screen_active(), "Join Mast-Lab"));
    lv_obj_t *kb = find_type(lv_screen_active(), &lv_keyboard_class);
    assert(kb && lv_keyboard_get_textarea(kb));
    lv_obj_t *pw = lv_keyboard_get_textarea(kb);   /* the keyboard types into the password */
    assert(lv_textarea_get_password_mode(pw));
    lv_textarea_add_text(pw, "short");
    tap_text("Connect");
    assert(nset == 0 && find_text(lv_screen_active(), "8 to 64"));
    lv_textarea_set_text(pw, "fair-winds-2026");
    run(100);
    assert(!find_text(lv_screen_active(), "8 to 64"));   /* typing clears the message */
    save("settings_join.ppm");
    tap_text("Connect");
    assert(nset == 1 && !strcmp(set_ssid, "Mast-Lab") && !strcmp(set_pass, "fair-winds-2026"));
    run(600);
    assert(find_text(lv_screen_active(), "Wi-Fi: Mast-Lab") && find_text(lv_screen_active(), "192.168.4.23"));
    assert(find_text(lv_screen_active(), "Forget"));
    save("settings_joined.ppm");

    printf("settings: Signal K server by hand: bad ones refused, host:port and wss:// saved, Automatic\n");
    assert(find_text(lv_screen_active(), "Server: 192.168.1.113:3000 (found by mDNS)"));
    tap_text(LV_SYMBOL_EDIT " Server");
    assert(find_text(lv_screen_active(), "Signal K server"));
    {
        lv_obj_t *skb = NULL;   /* the keyboard of the visible view */
        lv_obj_t *scr = lv_screen_active();
        for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++) {
            lv_obj_t *v = lv_obj_get_child(scr, i);
            if (!lv_obj_is_hidden(v)) skb = find_type(v, &lv_keyboard_class);
        }
        assert(skb && lv_keyboard_get_textarea(skb));
        lv_obj_t *sta = lv_keyboard_get_textarea(skb);
        assert(!strcmp(lv_textarea_get_text(sta), ""));        /* found by mDNS: nothing typed yet */
        lv_textarea_add_text(sta, "tcp://192.168.1.113:10110");
        tap_text("Save");
        assert(nserver == 0 && find_text(lv_screen_active(), "Use host:port"));
        lv_textarea_set_text(sta, "192.168.1.113:3000x");
        run(100);
        assert(!find_text(lv_screen_active(), "Use host:port"));   /* typing clears the message */
        lv_obj_send_event(skb, LV_EVENT_READY, NULL);              /* Enter saves */
        assert(nserver == 0 && find_text(lv_screen_active(), "1 to 65535"));
        run(100); save("settings_server.ppm");
        lv_textarea_set_text(sta, "ws://192.168.1.113:3000/signalk/v1/stream");
        tap_text("Save");
        assert(nserver == 1 && sim_srv.src == SK_SRC_MANUAL && sim_srv.port == 3000);
        run(600);
        assert(find_text(lv_screen_active(), "Server: 192.168.1.113:3000 (set here)"));
        tap_text(LV_SYMBOL_EDIT " Server");
        assert(!strcmp(lv_textarea_get_text(sta), "192.168.1.113:3000"));   /* the saved one, to edit */
        lv_textarea_set_text(sta, "wss://192.168.1.113:3443/signalk/v1/stream");
        tap_text("Save");
        assert(nserver == 2 && sim_srv.tls && sim_srv.port == 3443);
        run(600);
        assert(find_text(lv_screen_active(), "Server: wss://192.168.1.113:3443 (set here)"));
        tap_text(LV_SYMBOL_EDIT " Server");
        assert(!strcmp(lv_textarea_get_text(sta), "wss://192.168.1.113:3443"));
        tap_text(LV_SYMBOL_REFRESH " Automatic");
        assert(nserver == 3 && set_server[0] == 0 && sim_srv.src == SK_SRC_SEARCHING);
        run(600);
        assert(find_text(lv_screen_active(), "Server: searching with mDNS"));
        sim_srv = (sk_server_t){ SK_SRC_MDNS, "192.168.1.113", 3000, false };
        run(600);
        assert(!find_text(lv_screen_active(), "ertificate"));   /* no TLS: nothing about it */
    }

    printf("settings: display id on its own row: bad and reserved ids refused, one saved, then the firmware's again\n");
    assert(find_text(lv_screen_active(), "Display id: sim (firmware setting)"));
    assert(find_text(lv_screen_active(), "Firmware " SIM_FW_VERSION " - simulator"));
    assert(!find_text(lv_screen_active(), "Server: 192.168.1.113:3000 (found by mDNS)\nDisplay"));   /* not in the Signal K lines */
    tap_text(LV_SYMBOL_EDIT " Server");
    assert(!find_ta(lv_screen_active(), "Display id"));   /* the server view has no id field */
    tap_text(LV_SYMBOL_LEFT " Back");
    tap_text(LV_SYMBOL_EDIT " Display id");
    {
        lv_obj_t *ita = find_ta(lv_screen_active(), "Display id");
        lv_obj_t *skb = NULL;
        lv_obj_t *scr = lv_screen_active();
        for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++) {
            lv_obj_t *v = lv_obj_get_child(scr, i);
            if (!lv_obj_is_hidden(v)) skb = find_type(v, &lv_keyboard_class);
        }
        assert(ita && skb && lv_keyboard_get_textarea(skb) == ita);
        assert(!strcmp(lv_textarea_get_text(ita), "sim"));   /* the id in use, to edit */
        int i0 = nid, n0 = nserver;
        lv_textarea_set_text(ita, "my helm");
        tap_text("Save");
        assert(nid == i0 && find_text(lv_screen_active(), "Use only a-z"));
        lv_textarea_set_text(ita, "announce");
        run(100);
        assert(!find_text(lv_screen_active(), "Use only a-z"));   /* typing clears the message */
        lv_obj_send_event(skb, LV_EVENT_READY, NULL);             /* Enter saves */
        assert(nid == i0 && find_text(lv_screen_active(), "Reserved id"));
        lv_textarea_set_text(ita, "Helm_2");
        tap_text("Save");
        assert(nid == i0 + 1 && sim_id_saved && !strcmp(sim_id, "helm_2") && nserver == n0);
        run(600);
        assert(find_text(lv_screen_active(), "Display id: helm_2 (set here)"));
        tap_text(LV_SYMBOL_EDIT " Display id");
        assert(!strcmp(lv_textarea_get_text(ita), "helm_2"));
        run(100); save("settings_display_id.ppm");
        tap_text(LV_SYMBOL_REFRESH " Firmware's");
        assert(nid == i0 + 2 && !sim_id_saved && !strcmp(sim_id, "sim"));
        run(600);
        assert(find_text(lv_screen_active(), "Display id: sim (firmware setting)"));
    }

    printf("settings: DHCP or a fixed address\n");
    {
        net_wifi_status_t keep = sim_st;
        strcpy(sim_st.eth_ip, "192.168.1.75");
        run(600);
        tap_text(LV_SYMBOL_EDIT " Address");
        assert(find_text(lv_screen_active(), "Network address"));
        assert(find_text(lv_screen_active(), "The router gives the address. Now:\nIP address  192.168.1.75"));
        assert(!find_text(lv_screen_active(), "Gateway (may be empty)"));   /* no fields */
        run(100); save("settings_dhcp.ppm");
        tap_text("Static");
        lv_obj_t *f = find_ta(lv_screen_active(), "192.168.1.50"), *m = find_ta(lv_screen_active(), "255.255.255.0");
        assert(f && m && !strcmp(lv_textarea_get_text(f), "192.168.1.75") && !strcmp(lv_textarea_get_text(m), "255.255.255.0"));   /* the router's, to start from */
        lv_textarea_set_text(f, "192.168.1.300");
        tap_text("Save");
        assert(nip == 0 && find_text(lv_screen_active(), "four numbers from 0 to 255"));
        lv_textarea_set_text(f, "");
        lv_textarea_add_text(f, "192.168.x1.-50");          /* only digits and dots go in */
        assert(!strcmp(lv_textarea_get_text(f), "192.168.1.50") && !find_text(lv_screen_active(), "four numbers"));
        lv_obj_t *kb = NULL, *scr = lv_screen_active();
        for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++)
            if (!lv_obj_is_hidden(lv_obj_get_child(scr, i))) kb = find_type(lv_obj_get_child(scr, i), &lv_keyboard_class);
        assert(kb && lv_keyboard_get_textarea(kb) == f);
        lv_obj_send_event(kb, LV_EVENT_READY, NULL);        /* Enter: mask, gateway, DNS, then it saves */
        assert(lv_keyboard_get_textarea(kb) == m);
        lv_obj_send_event(kb, LV_EVENT_READY, NULL);
        lv_obj_t *g = lv_keyboard_get_textarea(kb);
        lv_textarea_set_text(g, "10.0.0.1");
        lv_obj_send_event(kb, LV_EVENT_READY, NULL);
        assert(nip == 0);
        lv_obj_send_event(kb, LV_EVENT_READY, NULL);
        assert(nip == 0 && find_text(lv_screen_active(), "gateway is not in the display's network") && lv_keyboard_get_textarea(kb) == g);
        run(100); save("settings_static.ppm");
        lv_textarea_set_text(g, "192.168.1.1");
        tap_text("Save");
        assert(nip == 1 && sim_ip[NET_IF_ETH].fixed && !sim_ip[NET_IF_WIFI].fixed && !strcmp(sim_ip[NET_IF_ETH].ip, "192.168.1.50")
               && !strcmp(sim_ip[NET_IF_ETH].gw, "192.168.1.1") && !strcmp(sim_ip[NET_IF_ETH].dns, "192.168.1.1"));
        run(600);
        assert(find_text(lv_screen_active(), "Ethernet: 192.168.1.50 static"));
        tap_text(LV_SYMBOL_EDIT " Address");
        assert(!strcmp(lv_textarea_get_text(f), "192.168.1.50"));                /* the saved one, to edit */
        tap_text("Wi-Fi");
        assert(find_text(lv_screen_active(), "The router gives the address"));   /* each interface its own */
        tap_text("Ethernet");
        assert(!find_text(lv_screen_active(), "The router gives the address"));
        tap_text("DHCP");
        tap_text("Save");
        assert(nip == 2 && !sim_ip[NET_IF_ETH].fixed);
        run(600);
        assert(!find_text(lv_screen_active(), " static"));
        sim_st = keep;
        run(600);
    }

    printf("settings: a new layout arrives while they are open, then Close\n");
    g_layout->gen++;
    run(300);
    assert(settings_ui_is_open());                 /* the pages wait */
    tap_text("Close");
    run(300);
    assert(!settings_ui_is_open() && g_layout->current == 0);
    assert(nev == 0);
    {
        const char *ind = lv_label_get_text(lv_obj_get_child(lv_layer_top(), 0));
        assert(strstr(ind, g_layout->pages[0].title));
    }
    swipe(600, 640, 120, 640);                     /* pages work again */
    assert(g_layout->current == 1);

    printf("settings: open network joins at once; Forget; idle closes them\n");
    tap_title(80);
    assert(settings_ui_is_open());
    run(1800);
    tap_text("Marina Guest");
    assert(nset == 2 && !strcmp(set_ssid, "Marina Guest") && set_pass[0] == 0);
    run(600);
    tap_text("Forget");
    assert(nforget == 1);
    run(600);
    assert(find_text(lv_screen_active(), "no network set"));
    run(121000);
    assert(!settings_ui_is_open() && g_layout->current == 1);

    printf("settings with no page title (indicator=off): holding the page opens them\n");
    {
        int keep = g_layout->indicator;
        g_layout->indicator = 0;
        run(1100);
        assert(lv_obj_is_hidden(lv_obj_get_child(lv_layer_top(), 0)));
        passive_widget_center(&x, &y);
        tap(x, y, 3300);
        assert(settings_ui_is_open());
        tap_text("Close");
        run(300);
        assert(!settings_ui_is_open());
        g_layout->indicator = keep;
        run(1100);
    }

    printf("Signal K security: the banner asks for approval; denied -> ask again from Settings\n");
    {
        lv_obj_t *il = lv_obj_get_child(lv_layer_top(), 0);
        sim_auth = SK_AUTH_PENDING;
        run(1100);
        assert(!strcmp(lv_label_get_text(il), "APPROVE THIS DISPLAY IN SIGNAL K ADMIN"));
        save("access_pending.ppm");
        tap_title(80);   /* the banner is the title now */
        assert(settings_ui_is_open());
        run(300);
        assert(find_text(lv_screen_active(), "Security > Access Requests"));
        assert(!find_text(lv_screen_active(), "Request Signal K access again"));   /* pending: nothing to press */
        sim_auth = SK_AUTH_DENIED;
        run(600);
        save("settings_denied.ppm");
        tap_text("Request Signal K access again");
        assert(nask == 1 && sim_auth == SK_AUTH_PENDING);
        run(600);
        assert(!find_text(lv_screen_active(), "Request Signal K access again"));
        tap_text("Close");
        run(300);
        sim_auth = SK_AUTH_GRANTED;
        run(1100);
        assert(strstr(lv_label_get_text(il), g_layout->pages[g_layout->current].title));   /* back to the page title */
    }

    printf("TLS: a changed certificate on the banner and in Settings, trusted by a tap; no way back to plain text\n");
    {
        lv_obj_t *il = lv_obj_get_child(lv_layer_top(), 0);
        const char *old = "1f2e3d4c5b6a79880011223344556677889900aabbccddeeff00112233445566";
        const char *new = "a1b2c3d4e5f60718293a4b5c6d7e8f900112233445566778899aabbccddeeff0";
        sim_srv = (sk_server_t){ SK_SRC_MDNS, "192.168.1.113", 3443, true };
        sim_cert.state = SK_CERT_PINNED;
        strcpy(sim_cert.pin, old);
        run(1100);
        assert(strstr(lv_label_get_text(il), g_layout->pages[g_layout->current].title));   /* trusted: no banner */
        tap_title(80);
        run(300);
        assert(find_text(lv_screen_active(), "Server: wss://192.168.1.113:3443 (found by mDNS)"));
        assert(find_text(lv_screen_active(), "Server certificate: 1F:2E:3D:4C:5B:6A:79:88"));
        assert(!find_text(lv_screen_active(), "Trust new certificate"));
        tap_text("Close");
        run(300);
        s_conn = 0;
        sim_cert.state = SK_CERT_CHANGED;
        strcpy(sim_cert.seen, new);
        run(1100);
        assert(!strcmp(lv_label_get_text(il), "SERVER CERTIFICATE CHANGED  -  tap here"));   /* rather than NO SIGNAL K */
        save("cert_banner.ppm");
        tap_title(80);
        run(300);
        assert(settings_ui_is_open());
        assert(find_text(lv_screen_active(), "Was  1F:2E:3D:4C:5B:6A:79:88\nNow  A1:B2:C3:D4:E5:F6:07:18"));
        save("settings_cert.ppm");
        sim_cert.seen[0] = 'b';                        /* yet another one before the screen follows */
        tap_text("Trust new certificate");
        assert(ntrust == 0 && !strcmp(sim_cert.pin, old));
        run(600);
        tap_text("Trust new certificate");             /* now the one on the screen */
        assert(ntrust == 1 && sim_cert.pin[0] == 'b');
        s_conn = 1;
        run(600);
        assert(!find_text(lv_screen_active(), "Trust new certificate"));
        s_conn = 0;
        sim_srv.src = SK_SRC_SEARCHING;
        sim_cert.state = SK_CERT_PLAIN_ONLY;
        run(600);
        assert(find_text(lv_screen_active(), "Only a server without TLS answers"));
        sim_srv = (sk_server_t){ SK_SRC_MANUAL, "192.168.1.113", 3000, false };
        memset(&sim_cert, 0, sizeof sim_cert);
        sim_cert.state = SK_CERT_WANTS_TLS;
        run(600);
        assert(find_text(lv_screen_active(), "set it as wss://host:port"));
        tap_text("Close");
        run(300);
        s_conn = 1;
        memset(&sim_cert, 0, sizeof sim_cert);
        sim_srv = (sk_server_t){ SK_SRC_MDNS, "192.168.1.113", 3000, false };
        run(1100);
        assert(strstr(lv_label_get_text(il), g_layout->pages[g_layout->current].title));
    }

    printf("keyboard only: arrows page, Enter frames the active widgets, a slider by keys\n");
    {
        g_layout->current = 0;
        run(300);
        assert(!ui_key('x'));                          /* a key nobody uses */
        assert(ui_key(HK_RIGHT) && g_layout->current == 1 && last_page_sent == 1);
        assert(ui_key(HK_DOWN) && g_layout->current == 2);
        assert(ui_key(HK_LEFT) && g_layout->current == 1);
        assert(ui_key(HK_PGUP) && g_layout->current == 0);
        assert(ui_key(HK_UP) && g_layout->current == 3);   /* wraps, as a swipe does */
        run(300);
        assert(ui_key(HK_ENTER) && g_layout->current == 3);   /* frames, does not page */
        int ni = widget_center("navl", &x, &y);
        assert(framed_is_widget(ni));                  /* the top-left active widget */
        save("keys_focus.ppm");
        nev = 0;
        assert(ui_key(' '));
        assert(has_event("boat/navl/click") && g_layout->current == 3);
        lv_obj_t *f0 = framed();
        assert(ui_key(HK_RIGHT));
        assert(framed() && framed() != f0);            /* moved to a neighbour */
        assert(ui_key(HK_LEFT) && framed() == f0);
        int di = widget_center("dim", &x, &y);
        for (int k = 0; k < 8 && !framed_is_widget(di); k++) ui_key(HK_DOWN);
        assert(framed_is_widget(di));
        assert(g_layout->current == 3);                /* arrows move the frame, not the page */
        lv_obj_t *sl = find_type(framed(), &lv_slider_class);
        assert(sl);
        int32_t v0 = lv_slider_get_value(sl);
        if (v0 > 800) { ui_key(HK_ENTER); for (int k = 0; k < 10; k++) ui_key(HK_LEFT); ui_key(HK_ESC); }
        v0 = lv_slider_get_value(sl);                 /* Esc put it back */
        nev = 0;
        assert(ui_key(HK_ENTER));                      /* start sliding */
        ui_key(HK_RIGHT); ui_key(HK_UP);
        assert(lv_slider_get_value(sl) == v0 + 100 && nev == 0);
        run(300);                                      /* Signal K values do not move it meanwhile */
        assert(lv_slider_get_value(sl) == v0 + 100);
        save("keys_slide.ppm");
        assert(ui_key(HK_ESC));                        /* abandon: back to where it was, no event */
        assert(lv_slider_get_value(sl) == v0 && nev == 0 && framed_is_widget(di));
        ui_key(HK_ENTER);
        ui_key(HK_RIGHT); ui_key(HK_RIGHT); ui_key(HK_RIGHT);
        assert(ui_key(' '));                           /* keep it: press, release, change */
        int found = 0;
        for (int i = 0; i < nev; i++) {
            double v;
            if (sscanf(events[i], "boat/dim/change=%lf", &v) == 1) { found = 1; assert(fabs(v - (v0 + 150) / 1000.0) < 0.01); }
        }
        assert(found);
        int bi = widget_center("back", &x, &y);
        for (int k = 0; k < 8 && !framed_is_widget(bi); k++) ui_key(HK_DOWN);
        for (int k = 0; k < 8 && !framed_is_widget(bi); k++) ui_key(HK_NEXT);
        assert(framed_is_widget(bi));
        assert(ui_key(HK_ENTER) && g_layout->current == 0);   /* goto=sail; Sail has nothing active */
        run(300);
        assert(!framed());
        assert(ui_key(HK_RIGHT) && g_layout->current == 1);   /* out of focus mode: pages again */
        assert(ui_key(HK_PGUP) && g_layout->current == 0);
        ui_key(HK_PGUP);
        assert(g_layout->current == 3);
        run(300);                                      /* the page slides in */
        assert(ui_key(HK_ENTER) && framed());
        assert(ui_key(HK_ESC) && !framed());           /* Esc leaves focus mode */
        assert(ui_key(HK_LEFT) && g_layout->current == 2);
        ui_key(HK_RIGHT);                              /* in the same batch: back during the slide */
        run(400);
        assert(g_layout->current == 3 && find_text(lv_screen_active(), "NAV"));   /* the page shown is page 3 */
        assert(ui_key(HK_ENTER) && framed());
        g_layout->current = 0;                         /* page change from Signal K: the frame follows */
        run(300);
        assert(!framed());
        assert(ui_key(HK_RIGHT) && g_layout->current == 1);
    }

    printf("keyboard only: F2 opens Settings, arrows/Enter/Esc, Settings turn landscape and back\n");
    {
        int keep_set = nset;
        assert(ui_key(HK_F2) && settings_ui_is_open());
        run(1800);
        assert(!framed());                             /* no frame until a key moves it */
        assert(ui_key(HK_DOWN) && framed_has_text("Marina Guest"));   /* the first network */
        assert(ui_key(HK_DOWN) && framed_has_text("Mast-Lab"));
        assert(ui_key(HK_UP) && framed_has_text("Marina Guest"));
        ui_key(HK_DOWN);
        assert(ui_key(HK_ENTER) && find_text(lv_screen_active(), "Join Mast-Lab"));
        lv_obj_t *pw = framed();                       /* the password field */
        assert(pw && lv_obj_check_type(pw, &lv_textarea_class) && lv_textarea_get_password_mode(pw));
        for (const char *c = "fair winds"; *c; c++) ui_key((uint32_t)*c);   /* Space types */
        assert(!strcmp(lv_textarea_get_text(pw), "fair winds"));
        assert(ui_key(HK_LEFT) && framed() == pw);     /* Left/Right: the cursor */
        assert(ui_key(HK_UP) && framed() != pw && lv_obj_check_type(framed(), &lv_button_class));
        assert(ui_key('!') && framed() == pw);         /* typing goes back to the field */
        assert(!strcmp(lv_textarea_get_text(pw), "fair windr!s") || !strcmp(lv_textarea_get_text(pw), "fair wind!s"));
        assert(ui_key(HK_ESC) && !find_text(lv_screen_active(), "Join Mast-Lab") && nset == keep_set);   /* back */
        assert(settings_ui_is_open() && framed_has_text("Marina Guest"));
        assert(ui_key(HK_DOWN) && ui_key(' ') && find_text(lv_screen_active(), "Join Mast-Lab"));
        lv_textarea_set_text(framed(), "");
        for (const char *c = "fair-winds-2026"; *c; c++) ui_key((uint32_t)*c);
        assert(ui_key(HK_ENTER) && nset == keep_set + 1 && !strcmp(set_pass, "fair-winds-2026"));
        run(600);
        nset = keep_set;                               /* the scenarios below count joins from here */

        assert(LW == 720 && LH == 1280);               /* the pages are portrait */
        lv_obj_t *rb = NULL;
        for (int k = 0; k < 40 && !(rb = framed_has_text(LV_SYMBOL_LOOP " Landscape") ? framed() : NULL); k++) ui_key(HK_NEXT);
        assert(rb);
        assert(ui_key(HK_ENTER) && LW == 1280 && LH == 720 && settings_ui_is_open());
        assert(framed_has_text(LV_SYMBOL_LOOP " Portrait"));
        run(300);
        {   /* the whole view fits in landscape */
            lv_area_t a;
            lv_obj_get_coords(find_text(lv_screen_active(), "Other network"), &a);
            save("settings_turned.ppm");
            assert(a.y2 < LH && a.x2 < LW);
        }
        assert(ui_key(' ') && LW == 720 && LH == 1280); /* and back */
        assert(ui_key(' ') && LW == 1280);
        assert(lv_display_get_rotation(disp) == LV_DISPLAY_ROTATION_0);
        assert(ui_key(HK_ESC) && !settings_ui_is_open());
        run(300);
        assert(lv_display_get_rotation(disp) == LV_DISPLAY_ROTATION_90 && LW == 720);   /* the pages' own */
        assert(g_layout->current == 1);
        assert(ui_key(HK_F2) && settings_ui_is_open());
        assert(ui_key(HK_F2) && !settings_ui_is_open());   /* F2 closes too */
        run(300);
        tap_title(80);                                  /* a turned Settings is not remembered */
        assert(settings_ui_is_open() && LW == 720);
        assert(ui_key(HK_ESC) && !settings_ui_is_open());
        run(300);
    }

    printf("settings on a player whose network the operating system manages: no Wi-Fi list, frame on Server\n");
    {
        net_wifi_status_t keep = sim_st;
        sim_st.state = NET_WIFI_SYSTEM;
        sim_no_if[NET_IF_ETH] = sim_no_if[NET_IF_WIFI] = true;
        snprintf(sim_st.ip, sizeof sim_st.ip, "192.168.1.50");
        assert(ui_key(HK_F2) && settings_ui_is_open());
        run(1200);
        assert(find_text(lv_screen_active(), "set in the operating system"));
        assert(!find_text(lv_screen_active(), "Marina Guest"));   /* the list is hidden */
        assert(!find_text(lv_screen_active(), "Networks"));
        assert(!find_text(lv_screen_active(), "Address"));       /* nor the address */
        assert(ui_key(HK_DOWN) && framed_has_text("Server"));
        assert(ui_key(HK_ESC) && !settings_ui_is_open());
        sim_st = keep;
        sim_no_if[NET_IF_ETH] = sim_no_if[NET_IF_WIFI] = false;
        run(300);
    }

    printf("settings on a board without Wi-Fi: no Wi-Fi list either\n");
    {
        net_wifi_status_t keep = sim_st;
        sim_st.state = NET_WIFI_ABSENT;
        assert(ui_key(HK_F2) && settings_ui_is_open());
        run(1200);
        assert(find_text(lv_screen_active(), "Wi-Fi: not on this board"));
        assert(!find_text(lv_screen_active(), "Networks"));
        assert(!find_text(lv_screen_active(), "Other network"));
        assert(ui_key(HK_DOWN) && framed_has_text("Server"));
        assert(ui_key(HK_ESC) && !settings_ui_is_open());
        sim_st = keep;
        run(300);
    }

    printf("portrait, mounted upside down (rot 270): touch still lands on the right widget\n");
    g_layout->screen_rot = 270;
    g_layout->current = 3;
    g_layout->gen++;
    run(300);
    assert(lv_display_get_rotation(disp) == LV_DISPLAY_ROTATION_270 && LW == 720 && LH == 1280);
    nev = 0;
    widget_center("navl", &x, &y);
    tap(x, y, 80);
    assert(has_event("boat/navl/click"));
    swipe(600, 640, 120, 640);
    assert(g_layout->current == 0);

    if (argc > 2) {
        printf("landscape layout (rot 0)\n");
        load_layout(argv[2], -1);
        run(300);
        assert(g_layout->screen_rot == 0);
        assert(lv_display_get_rotation(disp) == LV_DISPLAY_ROTATION_0 && LW == 1280 && LH == 720);
        demo_values(); run(300); save("land0.ppm");
        swipe(1100, 360, 300, 360);
        assert(g_layout->current == 1);
        demo_values(); run(300); save("land1.ppm");
        printf("landscape, mounted upside down (rot 180)\n");
        g_layout->screen_rot = 180;
        g_layout->gen++;
        run(300);
        assert(lv_display_get_rotation(disp) == LV_DISPLAY_ROTATION_180 && LW == 1280);
        swipe(1100, 360, 300, 360);
        assert(g_layout->current == 2);
        nev = 0;
        int bi = -1;
        for (int i = g_layout->pages[2].first; i < g_layout->pages[2].first + g_layout->pages[2].count; i++) {
            if (g_layout->wd[i].type == WT_BUTTON) { bi = i; break; }
        }
        assert(bi >= 0);
        tap(g_layout->wd[bi].x + g_layout->wd[bi].w / 2, g_layout->wd[bi].y + g_layout->wd[bi].h / 2, 80);
        char want[64];
        snprintf(want, sizeof want, "%s/%s/click", g_layout->pages[2].id, g_layout->wd[bi].id);
        assert(has_event(want));
        demo_values(); run(300); save("land2.ppm");

        printf("settings in landscape\n");
        g_layout->current = 0;   /* page change from Signal K: its first page has passive values */
        demo_values(); run(500);
        tap_title(80);
        assert(settings_ui_is_open());
        run(1800); save("settings_land.ppm");
        tap_text(LV_SYMBOL_EDIT " Display id");   /* the id view fits above the keyboard */
        {
            lv_obj_t *ita = find_ta(lv_screen_active(), "Display id");
            lv_obj_t *kb = NULL;
            lv_obj_t *scr = lv_screen_active();
            for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++)
                if (!lv_obj_is_hidden(lv_obj_get_child(scr, i))) kb = find_type(lv_obj_get_child(scr, i), &lv_keyboard_class);
            assert(ita && kb);
            lv_obj_update_layout(scr);
            lv_area_t a, k;
            lv_obj_get_coords(ita, &a);
            lv_obj_get_coords(kb, &k);
            assert(a.y2 < k.y1 && k.y2 <= LH && k.y2 - k.y1 > 250);
            run(100); save("settings_land_id.ppm");
            tap_text(LV_SYMBOL_LEFT " Back");
        }
        tap_text(LV_SYMBOL_EDIT " Address");     /* four fields and the number keys fit */
        tap_text("Static");
        {
            lv_obj_t *kb = NULL, *scr = lv_screen_active();
            for (uint32_t i = 0; i < lv_obj_get_child_count(scr); i++)
                if (!lv_obj_is_hidden(lv_obj_get_child(scr, i))) kb = find_type(lv_obj_get_child(scr, i), &lv_keyboard_class);
            lv_obj_update_layout(scr);
            lv_area_t a, k;
            lv_obj_get_coords(find_ta(scr, "192.168.1.1"), &a);
            lv_obj_get_coords(kb, &k);
            run(100); save("settings_land_static.ppm");
            assert(a.y2 < k.y1 && k.y2 <= LH && k.y2 - k.y1 > 230);
            tap_text(LV_SYMBOL_LEFT " Back");
        }
        tap_text("Other network");
        assert(find_text(lv_screen_active(), "Other network"));
        lv_obj_t *kb2 = find_type(lv_screen_active(), &lv_keyboard_class);
        assert(kb2 && lv_keyboard_get_textarea(kb2));   /* the keyboard starts on the network name */
        assert(!strcmp(lv_textarea_get_placeholder_text(lv_keyboard_get_textarea(kb2)), "Network name"));
        lv_textarea_add_text(lv_keyboard_get_textarea(kb2), "Hidden-Net");
        lv_obj_send_event(kb2, LV_EVENT_READY, NULL);   /* Enter on the name: on to the password, no connect */
        assert(nset == 2 && lv_textarea_get_password_mode(lv_keyboard_get_textarea(kb2)));
        lv_textarea_add_text(lv_keyboard_get_textarea(kb2), "harbour-master");
        lv_obj_send_event(kb2, LV_EVENT_READY, NULL);   /* Enter on the password: connect */
        assert(nset == 3 && !strcmp(set_ssid, "Hidden-Net") && !strcmp(set_pass, "harbour-master"));
        run(100);
        assert(find_text(lv_screen_active(), "Forget"));
        {   /* with a saved network the whole list, "Other network" included, still fits */
            lv_area_t a, v;
            lv_obj_get_coords(find_text(lv_screen_active(), "Other network"), &a);
            lv_obj_get_coords(lv_obj_get_parent(lv_obj_get_parent(find_text(lv_screen_active(), "Other network"))), &v);
            assert(a.y2 <= v.y2 && a.y2 < LH);
        }
        tap_text("Other network");   /* back on the list after connecting: open it again for the picture */
        run(100); save("settings_land_other.ppm");
        tap_text("Back");
        tap_text("Close");
        run(300);
        assert(!settings_ui_is_open() && g_layout->current == 0);

        printf("settings: a USB keyboard types, Tab goes to the password, Enter joins, Esc closes\n");
        assert(!settings_ui_key('x'));                 /* closed: the key is not theirs */
        tap_title(80);
        assert(settings_ui_is_open());
        run(1800);
        tap_text("Other network");
        {
            lv_obj_t *kb3 = find_type(lv_screen_active(), &lv_keyboard_class);
            assert(kb3);
            const uint32_t name[] = { 'X', 'y', 'z', HK_BACKSPACE, '!', HK_LEFT, '-', HK_END };
            for (size_t i = 0; i < sizeof name / sizeof name[0]; i++) assert(settings_ui_key(name[i]));
            assert(!strcmp(lv_textarea_get_text(lv_keyboard_get_textarea(kb3)), "Xy-!"));
            assert(settings_ui_key(HK_NEXT));               /* Tab: on to the password */
            assert(lv_textarea_get_password_mode(lv_keyboard_get_textarea(kb3)) && nset == 3);
            for (const char *c = "keyboard-1"; *c; c++) settings_ui_key((uint32_t)*c);
            assert(settings_ui_key(HK_ENTER));
            assert(nset == 4 && !strcmp(set_ssid, "Xy-!") && !strcmp(set_pass, "keyboard-1"));
        }
        run(100);
        assert(settings_ui_is_open() && find_text(lv_screen_active(), "Forget"));   /* back on the list */
        assert(settings_ui_key(HK_ESC));
        run(300);
        assert(!settings_ui_is_open() && g_layout->current == 0);

        printf("new layout arrives while a page change from Signal K is being shown\n");
        g_layout->current = 1;          /* page change from Signal K ... */
        sim_on_give = swap_in_new_layout;   /* ... and a new layout during ui.c's unlock */
        alarm(5);
        run(100);
        assert(sim_on_give == NULL && g_layout == &s_swap);
        run(300);
        alarm(0);
        assert(g_layout->current == 1);
    }
    if (argc > 3) test_instruments(argv[3]);
    if (argc > 4) test_panel(argv[4]);
    printf("full-circle dial: the last label is not printed over the first\n");
    {
        /* the same dial stopped one tick short of 360 has the same ticks and the first label
           only; compare the box around that label (the arc differs: it has a gap) */
        static uint8_t full[PW * PH * 3], open[PW * PH * 3];
        uint32_t gen0 = g_layout->gen;
        render_dial(0, 360, 360, 270, 37, full);        /* compass: 360 would cover 0 */
        render_dial(0, 350, 350, 270, 36, open);
        int dc = frame_diff(full, open, 640, 127, 100, 40);     /* "0" at the top */
        render_dial(-180, 180, 360, 90, 37, full);      /* wind angle: 180 would cover -180 */
        render_dial(-180, 170, 350, 90, 36, open);
        int dw = frame_diff(full, open, 640, 593, 100, 40);     /* "-180" at the bottom */
        assert(g_layout->gen == gen0 + 4);
        printf("  pixels that differ: compass %d, wind angle %d\n", dc, dw);
        assert(dc == 0 && dw == 0);
    }
    printf("UI simulation passed (%d events)\n", nev);
    return 0;
}
