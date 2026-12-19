#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "layout.h"
#include "sk_access.h"

/* Shared layout + values. Lock g_layout_mtx for every read/write. */
extern layout_t *g_layout;
extern SemaphoreHandle_t g_layout_mtx;

void sk_client_init(void);    /* allocate g_layout (PSRAM) + mutex, load the default layout */
void sk_client_start(void);   /* connect to Signal K */
void sk_client_set_panel(int w, int h);   /* native panel size, sent in the announce */
bool sk_client_connected(void);

/* Page changed on the display (swipe, goto, button): tell Signal K. */
void sk_client_set_page(int index);
/* Relative page change (+1 / -1), updates the model and tells Signal K. */
void sk_client_page_step(int delta);

/* Touch event from an active widget -> PUT displays.mast.event (queued, non-blocking). */
void sk_client_send_event(const char *page_id, const char *widget_id, const char *event,
                          bool has_value, double value);

/* Access to a Signal K server with security on. Without a token from menuconfig
   the display asks for one itself (device access request), and keeps it in NVS. */

sk_auth_t sk_client_auth(void);
/* Forget the stored token and ask again (Settings button). */
void sk_client_request_access(void);
