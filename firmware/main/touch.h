#pragma once
#include "lvgl.h"

/* Register the touchscreen as an LVGL pointer. Call with the LVGL lock held. */
void touch_create_indev(lv_display_t *disp);
/* Start USB host + HID. */
void touch_start(void);
