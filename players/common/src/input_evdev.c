/*
 * Linux input (drm/fbdev back-ends): touchscreens, mice and keyboards from
 * /dev/input/event*, plugged in at any time, as touch.c does with USB on the board.
 *
 *  - touchscreens (absolute X/Y): an LVGL pointer in the panel's own frame
 *    (LVGL applies the rotation); --touch-swap-xy / -invert-x / -invert-y as
 *    the board's menuconfig options
 *  - mice (relative X/Y): a second pointer with the board's round cursor,
 *    shown only while the mouse is in use
 *  - keyboards: boot-protocol style reports through the firmware's own
 *    hid_kbd_new_keys() (US layout, Shift, Caps Lock), then ui_key()
 * Devices are grabbed so the keys do not also reach the text console.
 * --input / --input-exclude pick devices by a part of their name or path.
 */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "hid_boot.h"
#include "player.h"
#include "player_config.h"
#include "hid_touch_desc.h"
#include "player_pure.h"

static const char *TAG = "input";

#define MAXDEV 16
#define CURSOR_IDLE_MS 5000

enum { K_TOUCH = 1, K_MOUSE = 2, K_KBD = 4 };

typedef struct {
    int fd;
    char path[64], name[128];
    int kinds;
    struct input_absinfo ax, ay;   /* touch ranges */
    bool mt_only;                  /* no ABS_X: slot 0 of ABS_MT_* */
    bool btn_left_is_touch;        /* absolute pointer without BTN_TOUCH */
    int slot;
    int32_t rx, ry;                /* raw */
    bool down;
    int mt_id0;                    /* tracking id of slot 0, -1 = up */
    uint8_t keys[8], prev[8];      /* boot report: [mods, 0, k1..k6] */
} dev_t_;

static dev_t_ s_dev[MAXDEV];
static int s_ndev;
static lv_display_t *s_disp;
static int64_t s_next_scan;

/* pointer state for LVGL */
static touch_queue_t s_touch;
static int s_view[6];          /* input_evdev_view(); [0] = 0: the panel fills the screen */
static int32_t s_mdx, s_mdy;
static bool s_mbtn, s_mouse_seen;
static int64_t s_mouse_ms;
static lv_obj_t *s_cursor;
static bool s_caps;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

#define BITS(n) (((n) + 8 * sizeof(long) - 1) / (8 * sizeof(long)))
static bool test_bit(const unsigned long *b, int n) { return (b[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long)))) & 1; }

static bool listed(const char *list, const dev_t_ *d)
{
    char buf[128];
    snprintf(buf, sizeof buf, "%s", list);
    for (char *t = strtok(buf, ","); t; t = strtok(NULL, ",")) {
        while (*t == ' ') t++;
        if (*t && (strstr(d->name, t) || strstr(d->path, t))) return true;
    }
    return false;
}

static void open_dev(const char *path)
{
    if (s_ndev == MAXDEV) return;
    for (int i = 0; i < s_ndev; i++) if (!strcmp(s_dev[i].path, path)) return;
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return;
    dev_t_ d;
    memset(&d, 0, sizeof d);
    d.fd = fd;
    d.mt_id0 = -1;
    snprintf(d.path, sizeof d.path, "%s", path);
    ioctl(fd, EVIOCGNAME(sizeof d.name), d.name);
    unsigned long ev[BITS(EV_MAX + 1)] = {0}, abs[BITS(ABS_MAX + 1)] = {0}, rel[BITS(REL_MAX + 1)] = {0}, key[BITS(KEY_MAX + 1)] = {0};
    ioctl(fd, EVIOCGBIT(0, sizeof ev), ev);
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
    ioctl(fd, EVIOCGBIT(EV_REL, sizeof rel), rel);
    ioctl(fd, EVIOCGBIT(EV_KEY, sizeof key), key);
    bool has_abs = test_bit(ev, EV_ABS) && ((test_bit(abs, ABS_X) && test_bit(abs, ABS_Y)) ||
                                            (test_bit(abs, ABS_MT_POSITION_X) && test_bit(abs, ABS_MT_POSITION_Y)));
    if (has_abs && (test_bit(key, BTN_TOUCH) || test_bit(key, BTN_LEFT) || test_bit(abs, ABS_MT_TRACKING_ID))) {
        d.kinds |= K_TOUCH;
        d.mt_only = !test_bit(abs, ABS_X);
        ioctl(fd, EVIOCGABS(d.mt_only ? ABS_MT_POSITION_X : ABS_X), &d.ax);
        ioctl(fd, EVIOCGABS(d.mt_only ? ABS_MT_POSITION_Y : ABS_Y), &d.ay);
        d.btn_left_is_touch = !test_bit(key, BTN_TOUCH) && test_bit(key, BTN_LEFT);
    }
    if (test_bit(ev, EV_REL) && test_bit(rel, REL_X) && test_bit(rel, REL_Y) && test_bit(key, BTN_LEFT)) d.kinds |= K_MOUSE;
    if (test_bit(ev, EV_KEY) && test_bit(key, KEY_A) && test_bit(key, KEY_Z) && test_bit(key, KEY_ENTER)) d.kinds |= K_KBD;

    bool use = d.kinds != 0;
    if (use && g_cfg.input[0]) use = listed(g_cfg.input, &d);
    if (use && g_cfg.input_exclude[0]) use = !listed(g_cfg.input_exclude, &d);
    if (!use || ioctl(fd, EVIOCGRAB, 1) < 0) {
        /* say it once per device: it is looked at again every 2 s */
        static char warned[MAXDEV][64];
        bool seen = false;
        for (int i = 0; i < MAXDEV && warned[i][0]; i++) if (!strcmp(warned[i], d.path)) seen = true;
        if (use && !seen) {
            ESP_LOGW(TAG, "%s (%s) is used by another program (the other display?)", d.path, d.name);
            for (int i = 0; i < MAXDEV; i++) if (!warned[i][0]) { snprintf(warned[i], sizeof warned[i], "%s", d.path); break; }
        }
        close(fd);
        return;
    }
    ESP_LOGI(TAG, "%s: %s%s%s%s", d.path, d.name, d.kinds & K_TOUCH ? " [touch]" : "",
             d.kinds & K_MOUSE ? " [mouse]" : "", d.kinds & K_KBD ? " [keyboard]" : "");
    s_dev[s_ndev++] = d;
}

static void scan(void)
{
    DIR *dir = opendir("/dev/input");
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir)) != NULL) {
        if (strncmp(e->d_name, "event", 5) != 0) continue;
        char p[64];
        snprintf(p, sizeof p, "/dev/input/%.40s", e->d_name);
        open_dev(p);
    }
    closedir(dir);
}

static int32_t scale(int32_t v, const struct input_absinfo *a, int32_t size)
{
    int64_t span = (int64_t)a->maximum - a->minimum;
    if (span <= 0) return 0;
    int64_t r = ((int64_t)v - a->minimum) * (size - 1) / span;
    return (int32_t)(r < 0 ? 0 : r >= size ? size - 1 : r);
}

void input_evdev_view(int sw, int sh, int x, int y, int w, int h)
{
    const int v[6] = { sw, sh, x, y, w, h };
    memcpy(s_view, v, sizeof v);
}

/* 0..65535 of the screen -> a panel pixel; the black borders count as the edge */
static uint16_t to_panel(int32_t n, int screen, int at, int size, int32_t panel)
{
    int64_t p = s_view[0] ? ((int64_t)n * (screen - 1) / 65535 - at) * panel / (size ? size : 1) : (int64_t)n * (panel - 1) / 65535;
    return (uint16_t)(p < 0 ? 0 : p >= panel ? panel - 1 : p);
}

static void touch_point(dev_t_ *d, uint16_t *x, uint16_t *y)
{
    int32_t w = lv_display_get_original_horizontal_resolution(s_disp);
    int32_t h = lv_display_get_original_vertical_resolution(s_disp);
    /* normalise to 0..65535 first, as touch.c does with HID values */
    int32_t nx = scale(d->rx, &d->ax, 65536), ny = scale(d->ry, &d->ay, 65536);
    if (g_cfg.touch_swap_xy) { int32_t t = nx; nx = ny; ny = t; }
    if (g_cfg.touch_invert_x) nx = 65535 - nx;
    if (g_cfg.touch_invert_y) ny = 65535 - ny;
    *x = to_panel(nx, s_view[0], s_view[2], s_view[4], w);
    *y = to_panel(ny, s_view[1], s_view[3], s_view[5], h);
}

static void kbd_event(dev_t_ *d, int code, int value)
{
    uint8_t m = evdev_mod_bit(code);
    if (m) {
        if (value) d->keys[0] |= m; else d->keys[0] &= (uint8_t)~m;
        return;
    }
    uint8_t u = evdev_hid_usage(code);
    if (!u || value == 2) return;   /* unknown, or auto-repeat (the board has none) */
    if (value) {
        for (int i = 2; i < 8; i++) if (d->keys[i] == u) return;
        for (int i = 2; i < 8; i++) if (!d->keys[i]) { d->keys[i] = u; return; }
    } else {
        for (int i = 2; i < 8; i++) if (d->keys[i] == u) d->keys[i] = 0;
    }
}

static void read_dev(dev_t_ *d)
{
    struct input_event ev[64];
    for (;;) {
        ssize_t n = read(d->fd, ev, sizeof ev);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) return;
            ESP_LOGI(TAG, "%s (%s) removed", d->path, d->name);
            close(d->fd);
            d->fd = -1;
            if (d->kinds & K_TOUCH) touch_queue_feed(&s_touch, false, 0, 0, s_touch.t_down + TOUCH_BLIP_MS);
            return;
        }
        for (ssize_t i = 0; i < n / (ssize_t)sizeof ev[0]; i++) {
            const struct input_event *e = &ev[i];
            if (e->type == EV_ABS) {
                if (e->code == ABS_MT_SLOT) d->slot = e->value;
                else if (!d->mt_only && e->code == ABS_X) d->rx = e->value;
                else if (!d->mt_only && e->code == ABS_Y) d->ry = e->value;
                else if (d->mt_only && d->slot == 0 && e->code == ABS_MT_POSITION_X) d->rx = e->value;
                else if (d->mt_only && d->slot == 0 && e->code == ABS_MT_POSITION_Y) d->ry = e->value;
                else if (d->slot == 0 && e->code == ABS_MT_TRACKING_ID) d->mt_id0 = e->value;
            } else if (e->type == EV_REL && (d->kinds & K_MOUSE)) {
                if (e->code == REL_X) s_mdx += e->value;
                else if (e->code == REL_Y) s_mdy += e->value;
                s_mouse_seen = true;
                s_mouse_ms = now_ms();
            } else if (e->type == EV_KEY) {
                if (e->code == BTN_TOUCH || (e->code == BTN_LEFT && d->btn_left_is_touch)) d->down = e->value != 0;
                else if (e->code == BTN_LEFT && (d->kinds & K_MOUSE)) { s_mbtn = e->value != 0; s_mouse_seen = true; s_mouse_ms = now_ms(); }
                else if (d->kinds & K_KBD) kbd_event(d, e->code, e->value);
            } else if (e->type == EV_SYN && e->code == SYN_REPORT) {
                if (d->kinds & K_TOUCH) {
                    bool down = d->mt_only ? (d->mt_id0 >= 0 || d->down) : d->down;
                    uint16_t x = 0, y = 0;
                    if (down) touch_point(d, &x, &y);
                    /* the event's own time: a whole tap may be read at once */
                    touch_queue_feed(&s_touch, down, x, y, (int64_t)e->input_event_sec * 1000 + e->input_event_usec / 1000);
                }
                if (d->kinds & K_KBD) {
                    uint32_t keys[8];
                    int nk = hid_kbd_new_keys(d->prev, d->keys, &s_caps, keys, 8);
                    memcpy(d->prev, d->keys, 8);
                    for (int k = 0; k < nk; k++) player_key(keys[k]);
                }
            }
        }
    }
}

void input_evdev_poll(void)
{
    if (now_ms() >= s_next_scan) {
        /* forget devices that went away, look for new ones */
        int k = 0;
        for (int i = 0; i < s_ndev; i++) if (s_dev[i].fd >= 0) s_dev[k++] = s_dev[i];
        s_ndev = k;
        scan();
        s_next_scan = now_ms() + 2000;
    }
    for (int i = 0; i < s_ndev; i++) if (s_dev[i].fd >= 0) read_dev(&s_dev[i]);
}

static void touch_read(lv_indev_t *i, lv_indev_data_t *data)
{
    (void)i;
    uint16_t tx, ty;
    bool more, down = touch_queue_read(&s_touch, 0, &tx, &ty, &more);
    int32_t x = tx, y = ty;
    data->continue_reading = more;
    test_pointer(&x, &y, &down);
    data->point.x = x;
    data->point.y = y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* as touch.c mouse_read(): the cursor moves in screen coordinates and is handed
   to LVGL in the panel's frame */
static void mouse_read(lv_indev_t *i, lv_indev_data_t *data)
{
    (void)i;
    static int32_t sx = -1, sy = -1;
    int32_t w = lv_display_get_horizontal_resolution(s_disp);
    int32_t h = lv_display_get_vertical_resolution(s_disp);
    if (sx < 0) { sx = w / 2; sy = h / 2; }
    hid_cursor_move(&sx, &sy, s_mdx, s_mdy, w, h);
    s_mdx = s_mdy = 0;
    int rot = 0;
    switch (lv_display_get_rotation(s_disp)) {
    case LV_DISPLAY_ROTATION_90: rot = 90; break;
    case LV_DISPLAY_ROTATION_180: rot = 180; break;
    case LV_DISPLAY_ROTATION_270: rot = 270; break;
    default: break;
    }
    int32_t px, py;
    hid_screen_to_panel(rot, lv_display_get_original_horizontal_resolution(s_disp),
                        lv_display_get_original_vertical_resolution(s_disp), sx, sy, &px, &py);
    data->point.x = px;
    data->point.y = py;
    data->state = s_mbtn ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    bool show = !g_cfg.hide_cursor && s_mouse_seen && now_ms() - s_mouse_ms < CURSOR_IDLE_MS;
    if (s_cursor && show == lv_obj_is_hidden(s_cursor)) lv_obj_set_hidden(s_cursor, !show);
}

void input_evdev_create(lv_display_t *disp)
{
    s_disp = disp;
    touch_queue_init(&s_touch, 0);
    lv_indev_t *t = lv_indev_create();
    lv_indev_set_type(t, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(t, touch_read);
    lv_indev_set_display(t, disp);
    lv_indev_set_gesture_min_distance(t, g_cfg.swipe_min_px);
    lv_indev_set_long_press_time(t, (uint16_t)g_cfg.long_ms);

    /* the board's cursor: a white ring on the system layer */
    s_cursor = lv_obj_create(lv_display_get_layer_sys(disp));
    lv_obj_remove_style_all(s_cursor);
    lv_obj_set_size(s_cursor, 22, 22);
    lv_obj_set_style_radius(s_cursor, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_cursor, LV_OPA_70, 0);
    lv_obj_set_style_bg_color(s_cursor, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_border_width(s_cursor, 3, 0);
    lv_obj_set_style_border_color(s_cursor, lv_color_hex(0x000000), 0);
    lv_obj_set_hidden(s_cursor, true);
    lv_obj_set_clickable(s_cursor, false);
    lv_indev_t *m = lv_indev_create();
    lv_indev_set_type(m, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(m, mouse_read);
    lv_indev_set_display(m, disp);
    lv_indev_set_gesture_min_distance(m, g_cfg.swipe_min_px);
    lv_indev_set_long_press_time(m, (uint16_t)g_cfg.long_ms);
    lv_indev_set_cursor(m, s_cursor);
    scan();
    s_next_scan = now_ms() + 2000;
    if (!s_ndev) ESP_LOGW(TAG, "no touchscreen, mouse or keyboard yet (looking every 2 s)");
}
