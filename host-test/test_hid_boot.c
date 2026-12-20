/* gcc -Wall -Wextra -I../firmware/main test_hid_boot.c ../firmware/main/hid_boot.c && ./a.out
   USB keyboards and mice in HID boot protocol (hid_boot.c). */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "hid_boot.h"

static uint32_t out[8];

static int keys(const uint8_t prev[8], const uint8_t cur[8], bool *caps)
{
    memset(out, 0, sizeof out);
    return hid_kbd_new_keys(prev, cur, caps, out, 8);
}

/* LVGL's lv_display_rotate_point(), copied: hid_screen_to_panel must invert it. */
static void lvgl_rotate(int rot, int hor, int ver, int px, int py, int *sx, int *sy)
{
    switch (rot) {
    case 90:  *sx = ver - py - 1; *sy = px; break;
    case 180: *sx = hor - px - 1; *sy = ver - py - 1; break;
    case 270: *sx = py; *sy = hor - px - 1; break;
    default:  *sx = px; *sy = py; break;
    }
}

int main(void)
{
    const uint8_t none[8] = { 0 };
    bool caps = false;

    /* letters, digits, Shift */
    uint8_t a[8] = { 0, 0, 0x04 };                       /* a */
    assert(keys(none, a, &caps) == 1 && out[0] == 'a');
    assert(keys(a, a, &caps) == 0);                        /* held: no repeat */
    uint8_t A[8] = { 0x02, 0, 0x04 };                    /* left Shift + a */
    assert(keys(none, A, &caps) == 1 && out[0] == 'A');
    uint8_t excl[8] = { 0x20, 0, 0x1e };                 /* right Shift + 1 */
    assert(keys(none, excl, &caps) == 1 && out[0] == '!');
    uint8_t zero[8] = { 0, 0, 0x27 };
    assert(keys(none, zero, &caps) == 1 && out[0] == '0');

    /* two keys at once, one already held */
    uint8_t ab[8] = { 0, 0, 0x04, 0x05 };
    assert(keys(a, ab, &caps) == 1 && out[0] == 'b');
    assert(keys(none, ab, &caps) == 2 && out[0] == 'a' && out[1] == 'b');

    /* Caps Lock: letters only, Shift inverts it */
    uint8_t cl[8] = { 0, 0, 0x39 };
    assert(keys(none, cl, &caps) == 0 && caps);
    assert(keys(none, a, &caps) == 1 && out[0] == 'A');
    assert(keys(none, A, &caps) == 1 && out[0] == 'a');
    uint8_t one[8] = { 0, 0, 0x1e };
    assert(keys(none, one, &caps) == 1 && out[0] == '1');
    assert(keys(none, cl, &caps) == 0 && !caps);

    /* special keys */
    struct { uint8_t code; uint32_t want; } sp[] = {
        { 0x28, HK_ENTER }, { 0x58, HK_ENTER }, { 0x29, HK_ESC }, { 0x2a, HK_BACKSPACE },
        { 0x2b, HK_NEXT }, { 0x2c, ' ' }, { 0x4f, HK_RIGHT }, { 0x50, HK_LEFT },
        { 0x51, HK_DOWN }, { 0x52, HK_UP }, { 0x4b, HK_PGUP }, { 0x4e, HK_PGDN }, { 0x3b, HK_F2 },
        { 0x4c, HK_DEL }, { 0x4a, HK_HOME }, { 0x4d, HK_END }, { 0x38, '/' }, { 0x2d, '-' },
    };
    for (size_t i = 0; i < sizeof sp / sizeof sp[0]; i++) {
        uint8_t r[8] = { 0, 0, sp[i].code };
        if (keys(none, r, &caps) != 1 || out[0] != sp[i].want) {
            printf("FAIL key 0x%02x -> %u (want %u)\n", sp[i].code, (unsigned)out[0], (unsigned)sp[i].want);
            assert(0);
        }
    }
    uint8_t stab[8] = { 0x02, 0, 0x2b };                 /* Shift+Tab */
    assert(keys(none, stab, &caps) == 1 && out[0] == HK_PREV);
    uint8_t q[8] = { 0x02, 0, 0x38 };                    /* Shift + / */
    assert(keys(none, q, &caps) == 1 && out[0] == '?');

    /* rollover error, unknown keys (F1, Print Screen), modifier-only reports */
    uint8_t roll[8] = { 0, 0, 1, 1, 1, 1, 1, 1 };
    assert(keys(none, roll, &caps) == 0);
    uint8_t f1[8] = { 0, 0, 0x3a, 0x46 };
    assert(keys(none, f1, &caps) == 0);
    uint8_t ctrl[8] = { 0x01 };
    assert(keys(none, ctrl, &caps) == 0);
    /* never more than max */
    uint8_t six[8] = { 0, 0, 4, 5, 6, 7, 8, 9 };
    assert(hid_kbd_new_keys(none, six, &caps, out, 3) == 3);

    /* Rapoo 24ae:1006 receiver (2026-12-20), captured on the board. It ignores
       SET_PROTOCOL(boot) and sends buttons, 16-bit X, 16-bit Y, wheel, pan. */
    static const uint8_t rapoo_mouse[] = {
        0x05,0x01,0x09,0x02,0xa1,0x01,0x09,0x01,0xa1,0x00,0x05,0x09,0x19,0x01,0x29,0x05,
        0x15,0x00,0x25,0x01,0x95,0x05,0x75,0x01,0x81,0x02,0x95,0x01,0x75,0x03,0x81,0x03,
        0x05,0x01,0x09,0x30,0x09,0x31,0x16,0x01,0x80,0x26,0xff,0x7f,0x75,0x10,0x95,0x02,
        0x81,0x06,0x09,0x38,0x15,0x81,0x25,0x7f,0x75,0x08,0x95,0x01,0x81,0x06,0x05,0x0c,
        0x0a,0x38,0x02,0x95,0x01,0x81,0x06,0xc0,0xc0 };
    /* its interface 1: vendor, system control and consumer keys, report IDs */
    static const uint8_t rapoo_if1[] = {
        0x06,0x00,0xff,0x09,0x0e,0xa1,0x01,0x85,0xba,0x95,0x1f,0x75,0x08,0x26,0xff,0x00,
        0x15,0x00,0x09,0x01,0x91,0x02,0x85,0xba,0x95,0x1f,0x75,0x08,0x26,0xff,0x00,0x15,
        0x00,0x09,0x01,0x81,0x02,0xc0,0x05,0x01,0x09,0x80,0xa1,0x01,0x85,0x02,0x05,0x01,
        0x19,0x81,0x29,0x83,0x15,0x00,0x25,0x01,0x95,0x03,0x75,0x01,0x81,0x06,0x95,0x01,
        0x75,0x05,0x81,0x01,0xc0,0x05,0x0c,0x09,0x01,0xa1,0x01,0x85,0x03,0x15,0x00,0x26,
        0x80,0x03,0x19,0x00,0x2a,0x80,0x03,0x75,0x10,0x95,0x01,0x81,0x00,0xc0 };
    /* its interface 2: a standard boot keyboard */
    static const uint8_t rapoo_kbd[] = {
        0x05,0x01,0x09,0x06,0xa1,0x01,0x05,0x07,0x19,0xe0,0x29,0xe7,0x15,0x00,0x25,0x01,
        0x75,0x01,0x95,0x08,0x81,0x02,0x95,0x01,0x75,0x08,0x81,0x03,0x95,0x05,0x75,0x01,
        0x05,0x08,0x19,0x01,0x29,0x05,0x91,0x02,0x95,0x01,0x75,0x03,0x91,0x03,0x95,0x06,
        0x75,0x08,0x15,0x00,0x26,0xff,0x00,0x05,0x07,0x19,0x00,0x29,0xff,0x81,0x00,0xc0 };

    hid_desc_info_t di;
    hid_desc_scan(rapoo_mouse, sizeof rapoo_mouse, &di);
    assert(di.mouse.ok && !di.mouse.ids && !di.keyboard);
    assert(di.mouse.btn_bit == 0 && di.mouse.btn_n == 5);
    assert(di.mouse.x_bit == 8 && di.mouse.x_size == 16);
    assert(di.mouse.y_bit == 24 && di.mouse.y_size == 16);
    const uint8_t r1[] = { 0x00, 0xfe, 0xff, 0xfa, 0xff, 0x00, 0x00 };   /* captured */
    hid_mouse_report_t mr = hid_mouse_read(&di.mouse, r1, sizeof r1);
    assert(mr.ok && mr.dx == -2 && mr.dy == -6 && mr.buttons == 0);
    const uint8_t r2[] = { 0x01, 0x2c, 0x01, 0x05, 0x00, 0x00, 0x00 };   /* button 1, +300, +5 */
    mr = hid_mouse_read(&di.mouse, r2, sizeof r2);
    assert(mr.ok && mr.dx == 300 && mr.dy == 5 && (mr.buttons & 1));
    assert(!hid_mouse_read(&di.mouse, r2, 4).ok);                         /* too short */
    /* the old bug: the boot layout reads byte 2 (X's high byte) as dY */
    assert(hid_mouse_parse(r1, sizeof r1).dy == -1);

    hid_desc_scan(rapoo_if1, sizeof rapoo_if1, &di);
    assert(!di.mouse.ok && !di.keyboard);   /* not a keyboard, despite protocol 1 */
    hid_desc_scan(rapoo_kbd, sizeof rapoo_kbd, &di);
    assert(!di.mouse.ok && di.keyboard);

    /* a mouse with report IDs and 12-bit X/Y packed into 3 bytes */
    static const uint8_t id12[] = {
        0x05,0x01,0x09,0x02,0xa1,0x01,0x85,0x02,0x09,0x01,0xa1,0x00,
        0x05,0x09,0x19,0x01,0x29,0x03,0x15,0x00,0x25,0x01,0x95,0x03,0x75,0x01,0x81,0x02,
        0x95,0x05,0x81,0x03,
        0x05,0x01,0x09,0x30,0x09,0x31,0x16,0x01,0xf8,0x26,0xff,0x07,0x75,0x0c,0x95,0x02,0x81,0x06,
        0xc0,0xc0 };
    hid_desc_scan(id12, sizeof id12, &di);
    assert(di.mouse.ok && di.mouse.ids && di.mouse.id == 2);
    assert(di.mouse.x_bit == 8 && di.mouse.x_size == 12 && di.mouse.y_bit == 20);
    /* id 2, button 2, X = -3 (0xffd), Y = +7 (0x007): bytes fd 7f 00 */
    const uint8_t r3[] = { 0x02, 0x02, 0xfd, 0x7f, 0x00 };
    mr = hid_mouse_read(&di.mouse, r3, sizeof r3);
    assert(mr.ok && mr.dx == -3 && mr.dy == 7 && mr.buttons == 2);
    const uint8_t r4[] = { 0x01, 0x02, 0xfd, 0x7f, 0x00 };                /* other report ID */
    assert(!hid_mouse_read(&di.mouse, r4, sizeof r4).ok);

    /* a touchscreen's absolute X/Y is not a relative mouse; junk never crashes */
    static const uint8_t absxy[] = { 0x05,0x01,0x09,0x02,0xa1,0x01,0x05,0x01,0x09,0x30,0x09,0x31,
                                     0x75,0x10,0x95,0x02,0x81,0x02,0xc0 };
    hid_desc_scan(absxy, sizeof absxy, &di);
    assert(!di.mouse.ok);
    static const uint8_t junk[] = { 0x03, 0xff, 0xfe, 0x20, 0x81, 0x96, 0xff, 0xff, 0x0b };
    for (size_t n = 0; n <= sizeof junk; n++) hid_desc_scan(junk, n, &di);
    hid_desc_scan(NULL, 0, &di);
    assert(!di.mouse.ok);

    /* boot mouse fallback */
    const uint8_t m1[] = { 0x01, 0x05, 0xfb, 0x00 };
    hid_mouse_report_t m = hid_mouse_parse(m1, 4);
    assert(m.ok && m.buttons == 1 && m.dx == 5 && m.dy == -5);
    assert(!hid_mouse_parse(m1, 2).ok);
    const uint8_t m2[] = { 0x00, 0x80, 0x7f };
    m = hid_mouse_parse(m2, 3);
    assert(m.ok && m.dx == -128 && m.dy == 127);

    int32_t x = 10, y = 10;
    hid_cursor_move(&x, &y, -50, 5, 720, 1280);
    assert(x == 0 && y == 15);
    hid_cursor_move(&x, &y, 5000, 5000, 720, 1280);
    assert(x == 719 && y == 1279);

    /* screen -> panel is the exact inverse of LVGL's rotation */
    const int hor = 1280, ver = 720;
    const int rots[] = { 0, 90, 180, 270 };
    const int pts[][2] = { { 0, 0 }, { 1279, 719 }, { 100, 7 }, { 640, 360 }, { 3, 700 } };
    for (int r = 0; r < 4; r++) {
        for (int i = 0; i < 5; i++) {
            int sx, sy;
            lvgl_rotate(rots[r], hor, ver, pts[i][0], pts[i][1], &sx, &sy);
            int32_t px, py;
            hid_screen_to_panel(rots[r], hor, ver, sx, sy, &px, &py);
            if (px != pts[i][0] || py != pts[i][1]) {
                printf("FAIL rot %d: panel (%d,%d) -> screen (%d,%d) -> panel (%d,%d)\n",
                       rots[r], pts[i][0], pts[i][1], sx, sy, (int)px, (int)py);
                assert(0);
            }
        }
    }

    printf("test_hid_boot: all passed\n");
    return 0;
}
