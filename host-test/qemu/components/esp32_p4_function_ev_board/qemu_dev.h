#pragma once
#include <stdint.h>
#include "esp_err.h"

/* bsp_qemu.c: the panel, RGB888 in LVGL's order (B, G, R), not rotated */
extern uint8_t *g_fb;
#define FB_W 1280
#define FB_H 720

/* usb_qemu.c: reports from the pretend USB devices */
void usb_qemu_touch(int down, int x, int y);          /* panel pixels */
void usb_qemu_key(uint8_t mod, uint8_t usage);        /* press and release */
void usb_qemu_mouse(int dx, int dy, int button);
void usb_qemu_unplug(int dev);                        /* 0 touch, 1 mouse, 2 keyboard; again = plug in */

void console_start(void);
