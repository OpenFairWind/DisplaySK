#pragma once
/*
 * On-screen settings: Wi-Fi network (scan, password, connect, forget), the
 * Signal K server (found by mDNS, or typed by hand) and the status of the links
 * and of Signal K access. LVGL task only.
 */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t bg, fg, dim, accent, panel, line, bad, good;   /* 0xRRGGBB */
} settings_colors_t;

/* Show the settings screen. on_close runs when the user leaves it (or after
   2 minutes without a touch); it must load the screen to return to. */
void settings_ui_open(const settings_colors_t *c, void (*on_close)(void));
bool settings_ui_is_open(void);

/* A key from a USB keyboard (hid_boot.h HK_* codes or printable ASCII).
   Returns false when settings are closed. The arrows (and Tab) move a frame
   between the buttons and text fields; Left/Right move the cursor in a text
   field. Enter or Space presses the framed button; in a text field Enter is
   OK (after the network name: on to the password) and Space types a space.
   Esc = back, and on the main view closes settings, as F2 does.
   Settings may be turned portrait/landscape on screen; the pages' rotation is
   restored on close. */
bool settings_ui_key(uint32_t key);
