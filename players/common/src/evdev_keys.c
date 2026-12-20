/* Linux input key codes -> USB HID keyboard usages (pure, host-tested in players/common/test). */
#include <linux/input.h>
#include <stdint.h>

#include "player_pure.h"

/* Linux key code -> HID usage (keyboard page), for hid_kbd_new_keys() */
uint8_t evdev_hid_usage(int code)
{
    static const uint8_t t[KEY_DELETE + 1] = {
        [KEY_A] = 0x04, [KEY_B] = 0x05, [KEY_C] = 0x06, [KEY_D] = 0x07, [KEY_E] = 0x08, [KEY_F] = 0x09,
        [KEY_G] = 0x0a, [KEY_H] = 0x0b, [KEY_I] = 0x0c, [KEY_J] = 0x0d, [KEY_K] = 0x0e, [KEY_L] = 0x0f,
        [KEY_M] = 0x10, [KEY_N] = 0x11, [KEY_O] = 0x12, [KEY_P] = 0x13, [KEY_Q] = 0x14, [KEY_R] = 0x15,
        [KEY_S] = 0x16, [KEY_T] = 0x17, [KEY_U] = 0x18, [KEY_V] = 0x19, [KEY_W] = 0x1a, [KEY_X] = 0x1b,
        [KEY_Y] = 0x1c, [KEY_Z] = 0x1d,
        [KEY_1] = 0x1e, [KEY_2] = 0x1f, [KEY_3] = 0x20, [KEY_4] = 0x21, [KEY_5] = 0x22, [KEY_6] = 0x23,
        [KEY_7] = 0x24, [KEY_8] = 0x25, [KEY_9] = 0x26, [KEY_0] = 0x27,
        [KEY_ENTER] = 0x28, [KEY_ESC] = 0x29, [KEY_BACKSPACE] = 0x2a, [KEY_TAB] = 0x2b, [KEY_SPACE] = 0x2c,
        [KEY_MINUS] = 0x2d, [KEY_EQUAL] = 0x2e, [KEY_LEFTBRACE] = 0x2f, [KEY_RIGHTBRACE] = 0x30,
        [KEY_BACKSLASH] = 0x31, [KEY_SEMICOLON] = 0x33, [KEY_APOSTROPHE] = 0x34, [KEY_GRAVE] = 0x35,
        [KEY_COMMA] = 0x36, [KEY_DOT] = 0x37, [KEY_SLASH] = 0x38, [KEY_CAPSLOCK] = 0x39,
        [KEY_F1] = 0x3a, [KEY_F2] = 0x3b,
        [KEY_HOME] = 0x4a, [KEY_PAGEUP] = 0x4b, [KEY_DELETE] = 0x4c, [KEY_END] = 0x4d, [KEY_PAGEDOWN] = 0x4e,
        [KEY_RIGHT] = 0x4f, [KEY_LEFT] = 0x50, [KEY_DOWN] = 0x51, [KEY_UP] = 0x52, [KEY_KPENTER] = 0x58,
    };
    return code >= 0 && code <= KEY_DELETE ? t[code] : 0;
}

uint8_t evdev_mod_bit(int code)
{
    switch (code) {
    case KEY_LEFTCTRL: return 0x01;
    case KEY_LEFTSHIFT: return 0x02;
    case KEY_LEFTALT: return 0x04;
    case KEY_LEFTMETA: return 0x08;
    case KEY_RIGHTCTRL: return 0x10;
    case KEY_RIGHTSHIFT: return 0x20;
    case KEY_RIGHTALT: return 0x40;
    case KEY_RIGHTMETA: return 0x80;
    default: return 0;
    }
}

