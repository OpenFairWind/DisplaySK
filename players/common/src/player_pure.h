#pragma once
/* Pure helpers of the players, tested on the host (players/common/test/test_player.c). */
#include <stdint.h>

/* Split one terse nmcli line (-t: ':' separates fields, '\\:' and '\\\\' are escapes)
   in place into at most max fields; returns how many. */
int nm_split(char *line, char **f, int max);

/* Linux key code (linux/input.h KEY_*) -> USB HID usage on the keyboard page, 0 if unused. */
uint8_t evdev_hid_usage(int code);
/* Linux modifier key -> bit of the HID boot report's modifier byte, 0 if not a modifier. */
uint8_t evdev_mod_bit(int code);
