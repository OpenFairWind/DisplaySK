#pragma once
/* USB keyboards (HID boot protocol) and relative mice (report descriptor,
   boot protocol as a fallback). Pure logic, host-tested
   (host-test/test_hid_boot.c). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Key codes: printable ASCII as is, the rest with the same values as LVGL's
   LV_KEY_* (lv_group.h), so they can be handed to LVGL unchanged. */
enum {
    HK_HOME = 2, HK_END = 3, HK_BACKSPACE = 8, HK_NEXT = 9 /* Tab */, HK_ENTER = 10,
    HK_PREV = 11, HK_UP = 17, HK_DOWN = 18, HK_RIGHT = 19, HK_LEFT = 20,
    HK_ESC = 27, HK_DEL = 127,
    HK_PGUP = 0x100, HK_PGDN = 0x101,   /* not LVGL keys: page changes */
    HK_F2 = 0x102,                      /* not an LVGL key: Settings */
};

/* Boot keyboard report: [modifiers, reserved, key1..key6]. Writes the keys
   pressed in cur but not in prev (new presses only, US layout, Shift and Caps
   Lock aware) to out and returns how many. caps toggles on Caps Lock. */
int hid_kbd_new_keys(const uint8_t prev[8], const uint8_t cur[8], bool *caps,
                     uint32_t *out, int max);

typedef struct {
    bool ok;
    uint8_t buttons;     /* bit 0 = button 1 */
    int32_t dx, dy;
} hid_mouse_report_t;

/* Boot mouse report: [buttons, dx, dy, (wheel)], dx/dy signed bytes. */
hid_mouse_report_t hid_mouse_parse(const uint8_t *rep, int len);

/* Where a relative mouse puts its buttons and X/Y, from its report
   descriptor. Many mice ignore SET_PROTOCOL(boot) and keep sending their own
   layout (a Rapoo 24ae:1006 receiver: buttons, 16-bit X, 16-bit Y, wheel,
   pan), so the descriptor is the reliable source. */
typedef struct {
    bool ok;                     /* relative X and Y found */
    bool ids;                    /* reports start with a report-ID byte */
    uint8_t id;                  /* the report carrying X/Y */
    uint16_t btn_bit; uint8_t btn_n;     /* buttons 1..btn_n, 1 bit each */
    uint16_t x_bit, y_bit;       /* after the ID byte */
    uint8_t x_size, y_size;      /* bits, signed */
} hid_mouse_layout_t;

typedef struct {
    hid_mouse_layout_t mouse;
    bool keyboard;               /* has an Input on the Keyboard/Keypad page */
} hid_desc_info_t;

void hid_desc_scan(const uint8_t *desc, size_t len, hid_desc_info_t *out);

/* Read a report with a layout from hid_desc_scan; ok = false for other reports. */
hid_mouse_report_t hid_mouse_read(const hid_mouse_layout_t *l, const uint8_t *rep, int len);

/* Cursor in screen coordinates (as the user sees the screen, w x h after
   rotation): add a movement and keep it on screen. */
void hid_cursor_move(int32_t *x, int32_t *y, int32_t dx, int32_t dy, int32_t w, int32_t h);

/* Screen point -> panel point (the panel's own, unrotated frame of hor x ver
   pixels): the inverse of LVGL's lv_display_rotate_point(), which LVGL applies
   to every pointer point. rot in degrees: 0, 90, 180, 270. */
void hid_screen_to_panel(int rot, int32_t hor, int32_t ver, int32_t sx, int32_t sy,
                         int32_t *px, int32_t *py);
