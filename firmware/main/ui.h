#pragma once
#include "lvgl.h"

/* Build the pages from g_layout and keep them updated. Call with the LVGL lock held. */
void ui_create(void);

/* A key from a USB keyboard (hid_boot.h HK_* codes or printable ASCII), in the
   LVGL task. Settings take it first when open. On the pages: F2 opens
   Settings, the arrows and Page Up/Down change page, Enter or Space frames the
   page's first active widget (focus mode: arrows or Tab move the frame,
   Enter/Space click it or start/end sliding a slider, Esc leaves).
   Returns false for a key nobody uses. */
bool ui_key(uint32_t key);
