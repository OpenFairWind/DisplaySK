#pragma once
#include "lvgl.h"

/* Build the pages from g_layout and keep them updated. Call with the LVGL lock held. */
void ui_create(void);
