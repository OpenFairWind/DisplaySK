#pragma once
/*
 * Splash screen shown at start: the image set in the DisplaySK Visual Editor
 * (PNG, BMP or GIF, kept in flash by splash_store.c) or the built-in DisplaySK
 * logo, centred on its background colour. It goes away with the first Signal K
 * data value, at the timeout set in the editor (5 s by default), or at a tap or
 * a key. LVGL task only.
 */
#include <stdbool.h>
#include <stdint.h>

void splash_show(void);                    /* at start, after the UI is created */
void splash_poll(bool data, int64_t now_ms); /* every UI refresh: data = a Signal K value arrived */
bool splash_is_open(void);
void splash_close(void);
