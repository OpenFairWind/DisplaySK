#pragma once
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "layout.h"
#include "sk_access.h"
#include "sk_pin.h"
#include "sk_url.h"

/* Shared layout + values. Lock g_layout_mtx for every read/write. */
extern layout_t *g_layout;
extern SemaphoreHandle_t g_layout_mtx;

void sk_client_init(void);    /* allocate g_layout (PSRAM) + mutex, load the default layout */
void sk_client_start(void);   /* connect to Signal K */
void sk_client_set_panel(int w, int h);   /* native panel size, sent in the announce */
bool sk_client_connected(void);
/* Signal K values received for the layout's paths since start (0 = none yet: the splash screen waits for one). */
uint32_t sk_client_data_count(void);
const char *sk_client_fw_version(void);   /* the version sent in the announce */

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

/* Which Signal K server the display uses, and how it got it. In order of
   priority: a server set on the Settings screen (NVS), the menuconfig
   MAST_SK_HOST, then mDNS (_signalk-wss._tcp or _signalk-ws._tcp). */
typedef enum {
    SK_SRC_SEARCHING,   /* no server yet: looking for one with mDNS */
    SK_SRC_MDNS,        /* found by mDNS */
    SK_SRC_MANUAL,      /* set on the Settings screen, kept in NVS */
    SK_SRC_MENUCONFIG,  /* MAST_SK_HOST */
} sk_src_t;

typedef struct {
    sk_src_t src;
    char host[SKU_HOST_MAX];   /* "" while searching */
    int port;
    bool tls;                  /* wss:// and https:// */
} sk_server_t;

void sk_client_server(sk_server_t *out);
/* Set the server by hand ("host", "host:port", "ws://host:port/...",
   "wss://host:port/..."); an empty
   text goes back to mDNS (or the menuconfig host). Checks the text, saves it and
   reconnects in the background: safe from the LVGL task. SKU_EMPTY is a success
   here; any other error leaves everything as it was. */
sku_err_t sk_client_set_server(const char *text);

/* The server's TLS certificate (sk_pin.h): the first one is trusted and kept in
   NVS. Choosing another server, or Automatic, forgets it. */
typedef enum {
    SK_CERT_NONE,        /* no TLS, or no certificate yet */
    SK_CERT_PINNED,      /* the trusted one */
    SK_CERT_CHANGED,     /* the server shows another one: not connected until the owner decides */
    SK_CERT_PLAIN_ONLY,  /* a certificate is pinned, but mDNS finds only servers without TLS: not used */
    SK_CERT_WANTS_TLS,   /* the ws:// address answers with a redirect: SSL is on, wss:// is needed */
} sk_cert_state_t;

typedef struct {
    sk_cert_state_t state;
    char pin[SKP_HEX];    /* trusted, "" = none */
    char seen[SKP_HEX];   /* SK_CERT_CHANGED: the one the server shows now */
} sk_cert_t;

void sk_client_cert(sk_cert_t *out);
/* Trust the certificate the screen shows (sk_cert_t.seen). False when the server
   shows another one by now. Safe from the LVGL task. */
bool sk_client_trust_cert(const char *seen);

/* The display id: one saved on the display (NVS "disp_id", set on the Settings
   screen or by a rename from the editor) overrides the menuconfig
   MAST_DISPLAY_ID. *saved tells which one is in use. */
void sk_client_display_id(char *out, size_t n, bool *saved);
/* Set the id (checked as sk_url_display_id); an empty text goes back to the
   firmware's id. Saved, then the client reconnects under the new
   displays.<id>.* paths in the background: safe from any task. The stored
   Signal K token is kept: it is not tied to the id. SKI_EMPTY is a success
   here; any other error leaves everything as it was. */
ski_err_t sk_client_set_display_id(const char *text);
