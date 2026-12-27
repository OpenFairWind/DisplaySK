#pragma once
/* What firmware/main uses of the Olimex BSP, for QEMU: the HDMI panel is a picture in memory. */
#include "esp_lvgl_port.h"
#include "lvgl.h"

lv_display_t *bsp_display_start(void);
bool bsp_display_lock(uint32_t timeout_ms);
void bsp_display_unlock(void);
