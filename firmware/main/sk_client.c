/*
 * Signal K WebSocket client.
 *
 * Connects to ws://HOST:PORT/signalk/v1/stream?subscribe=none (wss:// when the
 * server has SSL on: sk_tls.c checks its certificate), announces the
 * display (PUT displays.announce {id, fw, w, h, touch}), subscribes to
 * displays.<id>.* (layout, page, night, command from the displaysk-editor
 * plugin) and to every path the layout uses. Touch events and page changes go
 * back as PUT requests over the same socket. Several displays with different
 * ids can share one Signal K server. The id comes from menuconfig, unless one
 * was saved on the display (Settings screen, or displays.<id>.rename from the
 * editor): then the client reconnects under the new id.
 */
#include "sk_client.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_mac.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_websocket_client.h"
#include "mdns.h"
#include "net.h"
#include "nvs.h"
#include "sk_access.h"
#include "sk_tls.h"
#include "sk_url.h"
#include "splash_store.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "sk";

#ifndef CONFIG_MAST_SK_TLS   /* a bool: not defined when off */
#define CONFIG_MAST_SK_TLS 0
#endif

#define RX_MAX        (96 * 1024)
#define FW_VERSION    "0.6.3"
#define ANNOUNCE_MS   60000
#define EVQ_LEN       16

layout_t *g_layout;
SemaphoreHandle_t g_layout_mtx;

static layout_t *s_tmp;            /* parse target for new layouts */
static esp_websocket_client_handle_t s_ws;
static char *s_rx;
static size_t s_rx_len;
static volatile bool s_connected;
static volatile bool s_resubscribe;
static uint32_t s_req_id;

/* A page chosen here stays until the server has caught up. The plugin answers every
   announce with the page it knows, and that answer can cross a change on its way: without
   this it brought the old page back, under the user's next tap. All under g_layout_mtx. */
#define PERIOD_MS     200          /* measured values: the newest of each period */
#define PAGE_WAIT_MS  5000         /* no answer that long after sending: believe the server again */
static struct {
    int to_send;                   /* -1 none; kept while there is no link */
    int want;                      /* -1 not waiting */
    int seen;                      /* the last page the server gave meanwhile */
    uint32_t req;                  /* the PUT that carried it; 0 not sent yet */
    bool answered;
    int64_t sent_at;
} s_page = { .to_send = -1, .want = -1, .seen = -1 };
static QueueHandle_t s_evq;
static volatile uint32_t s_data_count;   /* values received for layout paths (the splash screen waits for one) */

/* splash screen: what the last layout asks for, written by the websocket task
   under s_srv_mux, taken by the splash task (download + flash) */
static splash_cfg_t s_splash_want;
static volatile bool s_splash_changed;

typedef struct {
    char page[L_ID], id[L_ID], event[10];
    bool has_value;
    double value;
} ev_msg_t;

/* access (security on): written only by the client task, flags from the others */
static char s_token[SKA_TOKEN_MAX];
static char s_href[SKA_HREF_MAX];
static char s_host[SKU_HOST_MAX];  /* written by the client task under s_srv_mux */
static int s_port;
static bool s_tls;
static volatile sk_src_t s_src = SK_SRC_SEARCHING;
static portMUX_TYPE s_srv_mux = portMUX_INITIALIZER_UNLOCKED;
static char s_manual[SKU_ADDR_MAX];      /* "[wss://]host:port" set on the screen (NVS), "" = none; client task */
static char s_new_server[SKU_ADDR_MAX];  /* from the Settings screen, under s_srv_mux */
static volatile bool s_server_changed;
static sk_pin_t s_pin;                       /* the trusted certificate, under s_srv_mux */
static volatile bool s_pin_save;             /* write it to NVS (client task) */
static volatile bool s_plain_only;           /* pinned, but mDNS finds only ws:// servers */
static volatile bool s_wants_tls;            /* the ws:// address only redirects (client task) */
static volatile bool s_odd_answer;           /* ws:// reached something that is no Signal K stream (websocket task) */
static volatile sk_auth_t s_auth = SK_AUTH_UNKNOWN;
static volatile bool s_bad_token;      /* handshake answered 401 (websocket task) */
static volatile bool s_write_refused;  /* a PUT came back 401/403 (websocket task) */
static volatile bool s_ask_again;      /* Settings button (LVGL task) */

/* display id: written by the client task (websocket stopped) under s_srv_mux */
static char s_id[SKU_ID_MAX];
static bool s_id_saved;                  /* from NVS, not menuconfig */
static char s_new_id[SKU_ID_MAX];        /* from Settings or a rename, under s_srv_mux; "" = firmware's */
static volatile bool s_id_changed;

static int s_panel_w = 1280, s_panel_h = 720;
static char s_base[40];           /* "displays.<id>." */
static char s_path[64];

static const char *P(const char *suffix)
{
    snprintf(s_path, sizeof(s_path), "%s%s", s_base, suffix);
    return s_path;
}

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }
static void lock(void) { xSemaphoreTake(g_layout_mtx, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(g_layout_mtx); }

bool sk_client_connected(void) { return s_connected; }
uint32_t sk_client_data_count(void) { return s_data_count; }
const char *sk_client_fw_version(void) { return FW_VERSION; }
sk_auth_t sk_client_auth(void) { return s_auth; }
void sk_client_request_access(void) { s_ask_again = true; }

void sk_client_server(sk_server_t *out)
{
    taskENTER_CRITICAL(&s_srv_mux);
    out->src = s_src;
    snprintf(out->host, sizeof(out->host), "%s", s_src == SK_SRC_SEARCHING ? "" : s_host);
    out->port = s_src == SK_SRC_SEARCHING ? 0 : s_port;
    out->tls = s_src != SK_SRC_SEARCHING && s_tls;
    taskEXIT_CRITICAL(&s_srv_mux);
}

sku_err_t sk_client_set_server(const char *text)
{
    char host[SKU_HOST_MAX];
    int port;
    bool tls;
    sku_err_t e = sk_url_parse(text, host, sizeof(host), &port, &tls);
    if (e != SKU_OK && e != SKU_EMPTY) return e;
    char addr[SKU_ADDR_MAX] = "";
    if (e == SKU_OK) sk_url_format(addr, sizeof(addr), host, port, tls);
    taskENTER_CRITICAL(&s_srv_mux);
    memcpy(s_new_server, addr, sizeof(s_new_server));
    s_server_changed = true;
    taskEXIT_CRITICAL(&s_srv_mux);
    return e;
}

/* ------------------------------------------------- server certificate -- */

/* During a TLS handshake, in whichever task connects (sk_tls.c). */
static bool cert_check(const char *hex)
{
    taskENTER_CRITICAL(&s_srv_mux);
    bool was = s_pin.changed;
    bool ok = sk_pin_check(&s_pin, hex);
    bool now = s_pin.changed;
    taskEXIT_CRITICAL(&s_srv_mux);
    if (now && !was) ESP_LOGW(TAG, "the server's certificate changed: not connecting (now %.16s...)", hex);
    return ok;
}

/* A connection to the server completed (its key matches its certificate) or failed. */
static void cert_result(bool completed)
{
    taskENTER_CRITICAL(&s_srv_mux);
    if (!completed) sk_pin_failed(&s_pin);
    else if (sk_pin_established(&s_pin)) s_pin_save = true;
    taskEXIT_CRITICAL(&s_srv_mux);
}

static bool cert_pinned(void)
{
    taskENTER_CRITICAL(&s_srv_mux);
    bool p = s_pin.pin[0] != 0;
    taskEXIT_CRITICAL(&s_srv_mux);
    return p;
}

void sk_client_cert(sk_cert_t *out)
{
    taskENTER_CRITICAL(&s_srv_mux);
    memcpy(out->pin, s_pin.pin, sizeof(out->pin));
    memcpy(out->seen, s_pin.seen, sizeof(out->seen));
    out->state = s_pin.changed ? SK_CERT_CHANGED : s_plain_only ? SK_CERT_PLAIN_ONLY
               : s_wants_tls ? SK_CERT_WANTS_TLS : s_pin.pin[0] ? SK_CERT_PINNED : SK_CERT_NONE;
    taskEXIT_CRITICAL(&s_srv_mux);
}

bool sk_client_trust_cert(const char *seen)
{
    taskENTER_CRITICAL(&s_srv_mux);
    bool ok = sk_pin_trust(&s_pin, seen);
    if (ok) s_pin_save = true;   /* the websocket retries within 3 s by itself */
    taskEXIT_CRITICAL(&s_srv_mux);
    return ok;
}

void sk_client_display_id(char *out, size_t n, bool *saved)
{
    taskENTER_CRITICAL(&s_srv_mux);
    snprintf(out, n, "%s", s_id);
    if (saved) *saved = s_id_saved;
    taskEXIT_CRITICAL(&s_srv_mux);
}

ski_err_t sk_client_set_display_id(const char *text)
{
    char id[SKU_ID_MAX];
    ski_err_t e = sk_url_display_id(text, id, sizeof(id));
    if (e != SKI_OK && e != SKI_EMPTY) return e;
    taskENTER_CRITICAL(&s_srv_mux);
    snprintf(s_new_id, sizeof(s_new_id), "%s", id);
    s_id_changed = true;
    taskEXIT_CRITICAL(&s_srv_mux);
    return e;
}

void sk_client_set_panel(int w, int h)
{
    s_panel_w = w;
    s_panel_h = h;
}

static void nvs_get(const char *key, char *out, size_t n);
static void nvs_put(const char *key, const char *val);
#define KEY_ID "disp_id"   /* display id saved on the display (NVS key, max 15 chars) */

/* The id in use: saved > menuconfig. A bad saved value (hand-edited NVS) is ignored. */
static void set_id(const char *saved)
{
    char id[SKU_ID_MAX];
    bool ok = saved[0] && sk_url_display_id(saved, id, sizeof(id)) == SKI_OK;
    taskENTER_CRITICAL(&s_srv_mux);
    snprintf(s_id, sizeof(s_id), "%s", ok ? id : CONFIG_MAST_DISPLAY_ID);
    s_id_saved = ok;
    taskEXIT_CRITICAL(&s_srv_mux);
    snprintf(s_base, sizeof(s_base), "displays.%s.", s_id);
}

void sk_client_init(void)
{
    char saved[SKU_ID_MAX + 8];
    nvs_get(KEY_ID, saved, sizeof(saved));
    set_id(saved);
    if (s_id_saved) ESP_LOGI(TAG, "display id \"%s\" (saved on this display)", s_id);
    g_layout_mtx = xSemaphoreCreateMutex();
    g_layout = heap_caps_calloc(1, sizeof(layout_t), MALLOC_CAP_SPIRAM);
    s_tmp = heap_caps_calloc(1, sizeof(layout_t), MALLOC_CAP_SPIRAM);
    s_rx = heap_caps_malloc(RX_MAX, MALLOC_CAP_SPIRAM);
    s_evq = xQueueCreate(EVQ_LEN, sizeof(ev_msg_t));
    assert(g_layout && s_tmp && s_rx && s_evq && g_layout_mtx);
    layout_default(g_layout);
}

/* ---------------------------------------------------------------- layout -- */

static void apply_layout(const cJSON *val)
{
    char *txt = cJSON_PrintUnformatted(val);
    if (!txt) return;
    uint32_t h = layout_hash(txt);
    cJSON_free(txt);

    lock();
    bool same = h == g_layout->hash;
    unlock();
    if (same) return;   /* periodic republish / cached value after resubscribe */

    char err[80];
    if (!layout_parse(s_tmp, val, err, sizeof(err))) {
        ESP_LOGW(TAG, "layout rejected: %s", err);
        return;
    }
    lock();
    s_tmp->hash = h;
    s_tmp->night_mode = g_layout->night_mode;
    s_tmp->current = g_layout->current < s_tmp->npages ? g_layout->current : 0;
    s_tmp->gen = g_layout->gen + 1;
    s_tmp->cmd_seq = g_layout->cmd_seq;
    layout_carry(s_tmp, g_layout);   /* graphs, extremes, a running race timer */
    layout_t *swap = g_layout;
    g_layout = s_tmp;
    s_tmp = swap;
    unlock();
    ESP_LOGI(TAG, "new layout: %d pages, %d widgets, %d paths",
             g_layout->npages, g_layout->nwidgets, g_layout->npaths);
    s_resubscribe = true;

    splash_cfg_t sp;
    if (splash_parse(val, &sp)) {   /* an older plugin sends none: keep the stored one */
        taskENTER_CRITICAL(&s_srv_mux);
        s_splash_want = sp;
        s_splash_changed = true;
        taskEXIT_CRITICAL(&s_srv_mux);
    }
}

static void apply_commands(const cJSON *val)
{
    const cJSON *seq = cJSON_GetObjectItem(val, "seq");
    if (!cJSON_IsNumber(seq)) return;
    lock();
    if (seq->valuedouble <= g_layout->cmd_seq) { unlock(); return; }   /* already applied */
    g_layout->cmd_seq = seq->valuedouble;
    const cJSON *c;
    cJSON_ArrayForEach(c, cJSON_GetObjectItem(val, "cmds")) {
        const cJSON *id = cJSON_GetObjectItem(c, "id");
        const cJSON *prop = cJSON_GetObjectItem(c, "prop");
        if (cJSON_IsString(id) && cJSON_IsString(prop)) {
            layout_command(g_layout, id->valuestring, prop->valuestring, cJSON_GetObjectItem(c, "value"));
        }
    }
    unlock();
}

/* ------------------------------------------------------------ outgoing -- */

static void send_json(cJSON *root)
{
    char *txt = cJSON_PrintUnformatted(root);
    if (txt && s_ws && esp_websocket_client_is_connected(s_ws)) {
        esp_websocket_client_send_text(s_ws, txt, strlen(txt), pdMS_TO_TICKS(2000));
    }
    cJSON_free(txt);
}

static cJSON *put_msg(const char *path, cJSON **value_parent)
{
    cJSON *root = cJSON_CreateObject();
    char id[24];
    snprintf(id, sizeof(id), "mast-%lu", (unsigned long)++s_req_id);
    cJSON_AddStringToObject(root, "context", "vessels.self");
    cJSON_AddStringToObject(root, "requestId", id);
    cJSON *put = cJSON_AddObjectToObject(root, "put");
    cJSON_AddStringToObject(put, "path", path);
    *value_parent = put;
    return root;
}

/* every: each change at once. Otherwise the newest value of each PERIOD_MS, nothing while none comes, so a
   dead sensor still shows "--" after the stale time. Never "minPeriod": signalk-server throws away what
   comes sooner, so the last change of a switch could be lost for good. "period" alone will not do for a
   switch either: of two sources in one period it sends the newer one first. */
static void add_sub(cJSON *arr, const char *path, bool every)
{
    cJSON *s = cJSON_CreateObject();
    cJSON_AddStringToObject(s, "path", path);
    cJSON_AddStringToObject(s, "policy", every ? "instant" : "fixed");
    if (!every) cJSON_AddNumberToObject(s, "period", PERIOD_MS);
    cJSON_AddItemToArray(arr, s);
}

static void send_subscriptions(void)
{
    cJSON *un = cJSON_CreateObject();
    cJSON_AddStringToObject(un, "context", "*");
    cJSON *all = cJSON_CreateObject();
    cJSON_AddStringToObject(all, "path", "*");
    cJSON_AddItemToArray(cJSON_AddArrayToObject(un, "unsubscribe"), all);
    send_json(un);
    cJSON_Delete(un);

    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "context", "vessels.self");
    cJSON *arr = cJSON_AddArrayToObject(root, "subscribe");
    add_sub(arr, P("*"), true);
    lock();
    int n = g_layout->npaths;
    for (int i = 0; i < n; i++) add_sub(arr, g_layout->paths[i].path, layout_path_every(g_layout, i));
    /* positions, the attitude and notifications come as objects: subscribe to those too, once each */
    for (int i = 0; i < n; i++) {
        char obj[L_PATH], prev[L_PATH];
        if (!layout_object_path(g_layout->paths[i].path, obj, sizeof(obj))) continue;
        bool dup = false, every = false;
        for (int j = 0; j < n && !dup; j++) {
            if (!layout_object_path(g_layout->paths[j].path, prev, sizeof(prev)) || strcmp(prev, obj)) continue;
            dup = j < i;
            every = every || layout_path_every(g_layout, j);
        }
        if (!dup) add_sub(arr, obj, every);
    }
    unlock();
    send_json(root);
    cJSON_Delete(root);
    ESP_LOGI(TAG, "subscribed to %d paths", n);
}

void sk_client_set_page(int index)
{
    lock();
    if (index >= 0 && index < g_layout->npages && g_layout->npages > 1) {   /* one page: no choice to keep */
        g_layout->current = index;
        s_page.to_send = s_page.want = index;
        s_page.seen = -1;
        s_page.req = 0;
        s_page.answered = false;
    }
    unlock();
}

/* The page chosen here is known on the server: it has answered the last PUT, and the
   last page it gave is that one (after 1, 2, 1 the first 1 is not the end). */
static void page_settle(void)
{
    if (s_page.answered && s_page.seen == s_page.want) s_page.want = -1;
}

/* A page from the server: the remote's, a scene's, or the echo of our own. */
static void page_from_server(int page)
{
    lock();
    if (s_page.want >= 0 && s_page.req && now_ms() - s_page.sent_at > PAGE_WAIT_MS) s_page.want = -1;
    if (s_page.want >= 0) {
        s_page.seen = page;
        page_settle();
    } else if (page >= 0 && page < g_layout->npages) {
        g_layout->current = page;
    }
    unlock();
}

void sk_client_page_step(int delta)
{
    lock();
    int n = g_layout->npages > 0 ? g_layout->npages : 1;
    int idx = ((g_layout->current + delta) % n + n) % n;
    unlock();
    sk_client_set_page(idx);
}

void sk_client_send_event(const char *page_id, const char *widget_id, const char *event,
                          bool has_value, double value)
{
    ev_msg_t m = { .has_value = has_value, .value = value };
    snprintf(m.page, sizeof(m.page), "%s", page_id);
    snprintf(m.id, sizeof(m.id), "%s", widget_id);
    snprintf(m.event, sizeof(m.event), "%s", event);
    if (xQueueSend(s_evq, &m, 0) != pdTRUE) ESP_LOGW(TAG, "event queue full, dropped %s.%s", widget_id, event);
}

static void send_event(const ev_msg_t *m)
{
    cJSON *put;
    cJSON *root = put_msg(P("event"), &put);
    cJSON *v = cJSON_AddObjectToObject(put, "value");
    cJSON_AddStringToObject(v, "page", m->page);
    cJSON_AddStringToObject(v, "id", m->id);
    cJSON_AddStringToObject(v, "event", m->event);
    if (m->has_value) cJSON_AddNumberToObject(v, "value", m->value);
    send_json(root);
    cJSON_Delete(root);
}

/* -------------------------------------------------------------- deltas -- */

static void handle_value(const char *path, const cJSON *val)
{
    size_t bl = strlen(s_base);
    if (strncmp(path, s_base, bl) == 0) {
        const char *k = path + bl;
        if (!strcmp(k, "config") && cJSON_IsObject(val)) apply_layout(val);
        else if (!strcmp(k, "command") && cJSON_IsObject(val)) apply_commands(val);
        else if (!strcmp(k, "rename") && cJSON_IsObject(val)) {
            /* the editor renamed this display; the plugin clears the value (null)
               once the display announces itself under the new id */
            const cJSON *to = cJSON_GetObjectItem(val, "to");
            if (cJSON_IsString(to) && strcmp(to->valuestring, s_id) != 0) {
                ski_err_t e = sk_client_set_display_id(to->valuestring);
                if (e != SKI_OK) ESP_LOGW(TAG, "rename to \"%.20s\" refused: %s", to->valuestring, sk_url_id_error_text(e));
            }
        }
        else if (!strcmp(k, "page") && cJSON_IsNumber(val)) {
            page_from_server(val->valueint);
        } else if (!strcmp(k, "night")) {
            lock();
            g_layout->night_mode = cJSON_IsTrue(val);
            unlock();
        }
        return;
    }
    int64_t t = now_ms();
    lock();
    int k = layout_set_json(g_layout, path, val, t);
    unlock();
    if (k > 0) s_data_count++;
}

static void handle_message(const char *txt, size_t len)
{
    cJSON *root = cJSON_ParseWithLength(txt, len);
    if (!root) return;
    const cJSON *u;
    cJSON_ArrayForEach(u, cJSON_GetObjectItem(root, "updates")) {
        const cJSON *v;
        cJSON_ArrayForEach(v, cJSON_GetObjectItem(u, "values")) {
            const cJSON *path = cJSON_GetObjectItem(v, "path");
            if (cJSON_IsString(path)) handle_value(path->valuestring, cJSON_GetObjectItem(v, "value"));
        }
    }
    const cJSON *state = cJSON_GetObjectItem(root, "state");   /* PUT reply */
    const cJSON *code = cJSON_GetObjectItem(root, "statusCode");
    const cJSON *req = cJSON_GetObjectItem(root, "requestId");
    if (cJSON_IsString(state) && strcmp(state->valuestring, "PENDING") != 0 && cJSON_IsString(req) &&
        strncmp(req->valuestring, "mast-", 5) == 0) {
        lock();
        if (s_page.req && strtoul(req->valuestring + 5, NULL, 10) == s_page.req) {
            s_page.answered = true;
            page_settle();
        }
        unlock();
    }
    if (cJSON_IsString(state) && cJSON_IsNumber(code) && code->valueint >= 400) {
        const cJSON *msg = cJSON_GetObjectItem(root, "message");
        if (code->valueint == 401 || code->valueint == 403) s_write_refused = true;
        ESP_LOGW(TAG, "PUT refused (%d) %s - plugin enabled? write access for the display token?",
                 code->valueint, cJSON_IsString(msg) ? msg->valuestring : "");
    }
    cJSON_Delete(root);
}

static void ws_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    esp_websocket_event_data_t *d = data;
    switch (id) {
    case WEBSOCKET_EVENT_CONNECTED:
        ESP_LOGI(TAG, "connected");
        if (s_tls) cert_result(true);
        s_wants_tls = false;
        s_connected = true;
        s_resubscribe = true;
        break;
    case WEBSOCKET_EVENT_ERROR:
        /* The server refuses a token it does not know, or one that expired. Only the status
           tells: esp_websocket_client 1.9 never sets WEBSOCKET_ERROR_TYPE_HANDSHAKE, and in
           this event error_type is still the one of the failure before. The status is the
           last answer since esp_websocket_client_start(), so it can be an old one when the
           server cannot be reached: a 401 always ends in restart_ws(), which clears it. */
        if (d && d->error_handle.esp_ws_handshake_status_code == 401) s_bad_token = true;
        if (d) {
            /* An HTTP answer, whatever it says, came through a completed TLS connection.
               (error_type does not tell: esp_websocket_client 1.9 leaves HANDSHAKE unused.) */
            int st = d->error_handle.esp_ws_handshake_status_code;
            if (s_tls) cert_result(st > 0);
            else if (st < 0 || (st >= 301 && st <= 308)) s_odd_answer = true;
        }
        break;
    case WEBSOCKET_EVENT_DISCONNECTED:
    case WEBSOCKET_EVENT_CLOSED:
        ESP_LOGW(TAG, "disconnected");
        s_connected = false;
        break;
    case WEBSOCKET_EVENT_DATA:
        if (d->op_code != 0x01 && d->op_code != 0x00) break;
        if (d->payload_offset == 0) s_rx_len = 0;
        if (d->payload_len >= RX_MAX || d->payload_offset + d->data_len >= RX_MAX) {
            ESP_LOGW(TAG, "message too large (%d), dropped", d->payload_len);
            s_rx_len = 0;
            break;
        }
        memcpy(s_rx + d->payload_offset, d->data_ptr, d->data_len);
        s_rx_len = d->payload_offset + d->data_len;
        if (s_rx_len >= (size_t)d->payload_len) {
            handle_message(s_rx, s_rx_len);
            s_rx_len = 0;
        }
        break;
    default:
        break;
    }
}

static void send_announce(void)
{
    cJSON *put;
    cJSON *root = put_msg("displays.announce", &put);
    cJSON *v = cJSON_AddObjectToObject(put, "value");
    cJSON_AddStringToObject(v, "id", s_id);
    cJSON_AddStringToObject(v, "fw", FW_VERSION);
    cJSON_AddNumberToObject(v, "w", s_panel_w);   /* native (unrotated) panel size */
    cJSON_AddNumberToObject(v, "h", s_panel_h);
    cJSON_AddStringToObject(v, "board", CONFIG_MAST_BOARD_NAME);
    cJSON_AddStringToObject(v, "net", net_active());
    if (net_wifi_rssi()) cJSON_AddNumberToObject(v, "rssi", net_wifi_rssi());
#ifdef CONFIG_MAST_TOUCH
    cJSON_AddBoolToObject(v, "touch", true);
#else
    cJSON_AddBoolToObject(v, "touch", false);
#endif
    cJSON_AddBoolToObject(v, "rename", true);   /* follows displays.<id>.rename */
    send_json(root);
    cJSON_Delete(root);
}

static char s_uri[160];
static void resolve_uri(void);
static void start_ws(void);

/* ------------------------------------------------------------- access -- */

#define NVS_NS     "mast"
#define KEY_TOKEN  "sk_token"
#define KEY_HREF   "sk_href"
#define KEY_SERVER "sk_server"   /* "[wss://]host:port" set on the Settings screen */
#define KEY_PIN    "sk_pin"      /* SHA-256 of the server's certificate, hex */

static void nvs_put(const char *key, const char *val)
{
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READWRITE, &h) != ESP_OK) return;
    if (val && val[0]) nvs_set_str(h, key, val);
    else nvs_erase_key(h, key);
    nvs_commit(h);
    nvs_close(h);
}

static void nvs_get(const char *key, char *out, size_t n)
{
    out[0] = 0;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) != ESP_OK) return;
    size_t len = n;
    if (nvs_get_str(h, key, out, &len) != ESP_OK) out[0] = 0;
    nvs_close(h);
}

static void forget_token(void)
{
    s_token[0] = 0;
    s_href[0] = 0;
    nvs_put(KEY_TOKEN, NULL);
    nvs_put(KEY_HREF, NULL);
}

/* One HTTP request to the Signal K server: POST with a body, GET without. Returns the status (0 = no answer). */
static int sk_http(const char *path, const char *body, char *resp, size_t rn, size_t *rlen)
{
    char url[200];
    snprintf(url, sizeof(url), "%s://%s:%d%s", s_tls ? "https" : "http", s_host, s_port, path);
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 5000, .disable_auto_redirect = true };
    if (s_tls) {
        cfg.crt_bundle_attach = sk_tls_attach;
        cfg.skip_cert_common_name_check = !sk_url_is_name(s_host);   /* see start_ws() */
    }
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return 0;
    int status = 0;
    *rlen = 0;
    size_t blen = body ? strlen(body) : 0;
    esp_http_client_set_method(c, body ? HTTP_METHOD_POST : HTTP_METHOD_GET);
    if (body) esp_http_client_set_header(c, "Content-Type", "application/json");
    if (esp_http_client_open(c, (int)blen) == ESP_OK) {
        if (!blen || esp_http_client_write(c, body, (int)blen) == (int)blen) {
            esp_http_client_fetch_headers(c);
            status = esp_http_client_get_status_code(c);
            int r;
            while (*rlen + 1 < rn && (r = esp_http_client_read(c, resp + *rlen, (int)(rn - 1 - *rlen))) > 0) *rlen += r;
        }
    }
    resp[*rlen] = 0;
    esp_http_client_cleanup(c);
    if (s_tls) cert_result(status > 0);
    return status;
}

/* ------------------------------------------------------- splash image -- */

/* GET the image the layout names from the plugin (a device token may read it:
   signalk-server >= 2.31; with security off any server). Checked against the
   size, hash and format the layout gave before it is kept. NULL on failure. */
static uint8_t *splash_fetch(const splash_cfg_t *w)
{
    char host[SKU_HOST_MAX], url[SKU_HOST_MAX + 80];
    taskENTER_CRITICAL(&s_srv_mux);
    snprintf(host, sizeof(host), "%s", s_host);
    int port = s_port;
    bool tls = s_tls;
    taskEXIT_CRITICAL(&s_srv_mux);
    if (!host[0]) return NULL;
    snprintf(url, sizeof(url), "%s://%s:%d/plugins/displaysk-editor/splash/%s", tls ? "https" : "http", host, port, w->hash);
    esp_http_client_config_t cfg = { .url = url, .timeout_ms = 20000, .disable_auto_redirect = true };
    if (tls) {
        cfg.crt_bundle_attach = sk_tls_attach;
        cfg.skip_cert_common_name_check = !sk_url_is_name(host);
    }
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) return NULL;
    static char auth[SKA_TOKEN_MAX + 8];
    if (s_token[0]) {
        snprintf(auth, sizeof(auth), "Bearer %s", s_token);
        esp_http_client_set_header(c, "Authorization", auth);
    }
    uint8_t *buf = heap_caps_malloc(w->size + 1, MALLOC_CAP_SPIRAM);
    int status = 0;
    size_t n = 0;
    if (buf && esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        status = esp_http_client_get_status_code(c);
        int r;
        while (n <= w->size && (r = esp_http_client_read(c, (char *)buf + n, (int)(w->size + 1 - n))) > 0) n += r;
    }
    esp_http_client_cleanup(c);
    char hash[SPLASH_HASH_LEN + 1] = "";
    if (buf && n == w->size) splash_hash(buf, n, hash);
    if (status != 200 || n != w->size || strcmp(hash, w->hash) || splash_sniff(buf, n, NULL, NULL) != w->fmt) {
        ESP_LOGW(TAG, "splash image %s: download failed (HTTP %d, %u of %lu bytes)", w->hash, status, (unsigned)n,
                 (unsigned long)w->size);
        heap_caps_free(buf);
        return NULL;
    }
    return buf;
}

/* Keeps the "splash" partition equal to what the layout asks for, for the
   next start. Its own task: erasing up to 1 MB of flash takes seconds, and the
   client task must keep sending touch events meanwhile. */
static void splash_task(void *arg)
{
    splash_cfg_t have;
    splash_store_read(&have);
    int64_t retry_at = 0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(500));
        if (!s_splash_changed && !(retry_at && now_ms() >= retry_at)) continue;
        splash_cfg_t want;
        taskENTER_CRITICAL(&s_srv_mux);
        want = s_splash_want;
        s_splash_changed = false;
        taskEXIT_CRITICAL(&s_srv_mux);
        retry_at = 0;
        if (splash_same(&have, &want)) continue;
        uint8_t *img = NULL;
        if (!splash_same_image(&have, &want) && want.fmt != SPL_NONE) {
            if (!s_connected || !(img = splash_fetch(&want))) {
                retry_at = now_ms() + 60000;   /* try again in a minute; the stored one stays */
                continue;
            }
        }
        if (splash_store_write(&want, img)) {
            have = want;
            ESP_LOGI(TAG, "splash screen saved for the next start: %s, %lu ms",
                     want.fmt == SPL_NONE ? "built-in logo" : splash_fmt_name(want.fmt), (unsigned long)want.ms);
        } else {
            ESP_LOGW(TAG, "splash screen: cannot write the flash partition");
        }
        heap_caps_free(img);
    }
}

/* Ask for a token, or poll the request already made. Returns ms until the next step. */
static int access_step(void)
{
    static char resp[2048];
    static ska_reply_t r;
    size_t n = 0;
    int status;
    if (s_href[0]) {
        status = sk_http(s_href, NULL, resp, sizeof(resp), &n);
        ska_parse(true, status, resp, n, &r);
    } else {
        uint8_t mac[6] = { 0 };
        esp_read_mac(mac, ESP_MAC_BASE);
        char id[48], desc[80], body[200];
        snprintf(id, sizeof(id), "mast-display-%s-%02x%02x%02x", s_id, mac[3], mac[4], mac[5]);
        snprintf(desc, sizeof(desc), "Mast display \"%s\" (%s)", s_id, CONFIG_MAST_BOARD_NAME);
        if (ska_request_body(body, sizeof(body), id, desc) < 0) return 60000;
        status = sk_http("/signalk/v1/access/requests", body, resp, sizeof(resp), &n);
        ska_parse(false, status, resp, n, &r);
        if (r.result == SKA_PENDING) ESP_LOGI(TAG, "access requested as %s", id);
    }
    switch (r.result) {
    case SKA_NOT_NEEDED:
        ESP_LOGI(TAG, "server security is off: no token needed");
        s_auth = SK_AUTH_OPEN;
        return 0;
    case SKA_PENDING:
        if (strcmp(s_href, r.href) != 0) {
            snprintf(s_href, sizeof(s_href), "%s", r.href);
            nvs_put(KEY_HREF, s_href);   /* a reboot keeps polling the same request */
        }
        if (s_auth != SK_AUTH_PENDING) ESP_LOGW(TAG, "%s", sk_auth_text(SK_AUTH_PENDING));
        s_auth = SK_AUTH_PENDING;
        return 3000;
    case SKA_APPROVED:
        snprintf(s_token, sizeof(s_token), "%s", r.token);
        s_href[0] = 0;
        nvs_put(KEY_TOKEN, s_token);
        nvs_put(KEY_HREF, NULL);
        ESP_LOGI(TAG, "access approved: token stored");
        s_auth = SK_AUTH_GRANTED;
        return 0;
    case SKA_DENIED:
        s_href[0] = 0;
        nvs_put(KEY_HREF, NULL);
        ESP_LOGW(TAG, "access denied");
        s_auth = SK_AUTH_DENIED;
        return 0;
    case SKA_DUPLICATE:
        /* asked before a reboot that lost the link: wait until the server forgets it */
        s_auth = SK_AUTH_PENDING;
        return 60000;
    case SKA_GONE:
        ESP_LOGW(TAG, "access request expired: asking again");
        s_href[0] = 0;
        nvs_put(KEY_HREF, NULL);
        return 1000;
    case SKA_REFUSED:
        ESP_LOGW(TAG, "%s", sk_auth_text(SK_AUTH_REFUSED));
        s_auth = SK_AUTH_REFUSED;
        return 0;
    default:
        ESP_LOGW(TAG, "access request: no usable answer (HTTP %d), retrying", r.status);
        return 15000;
    }
}

/* Reconnect with the current token. */
static void restart_ws(void)
{
    esp_websocket_client_stop(s_ws);
    esp_websocket_client_destroy(s_ws);
    s_ws = NULL;
    s_connected = false;
    s_bad_token = false;   /* about the token of the connection that is gone */
    start_ws();
}

/* Choosing a server is also the owner's word about its certificate: trust the next one. */
static void forget_cert(void)
{
    taskENTER_CRITICAL(&s_srv_mux);
    sk_pin_init(&s_pin, NULL);
    s_pin_save = false;
    taskEXIT_CRITICAL(&s_srv_mux);
    nvs_put(KEY_PIN, NULL);
}

static void save_cert(void)
{
    char pin[SKP_HEX];
    taskENTER_CRITICAL(&s_srv_mux);
    memcpy(pin, s_pin.pin, sizeof(pin));
    s_pin_save = false;
    taskEXIT_CRITICAL(&s_srv_mux);
    nvs_put(KEY_PIN, pin);
    ESP_LOGI(TAG, "server certificate trusted and saved: %.16s...", pin);
}

/* Why does a ws:// address not work? With SSL on the server's http port only
   redirects. esp_websocket_client follows that by itself, in plain text to the
   TLS port, and stays there: ask over HTTP, and put the address back. */
static void check_redirect(void)
{
    static char resp[256];
    size_t n;
    int st = sk_http("/signalk", NULL, resp, sizeof(resp), &n);
    bool redirect = st >= 301 && st <= 308;
    if (redirect && !s_wants_tls) ESP_LOGW(TAG, "the server redirects (HTTP %d): SSL is on, use wss://host:port", st);
    s_wants_tls = redirect;
    esp_websocket_client_stop(s_ws);
    s_connected = false;
    esp_websocket_client_set_uri(s_ws, s_uri);
    esp_websocket_client_start(s_ws);
}

/* A server set on the Settings screen: save it (the client task owns s_manual).
   True when it differs from the one in use, or when Automatic forgets a certificate. */
static bool take_server_change(void)
{
    if (!s_server_changed) return false;
    char v[sizeof(s_new_server)];
    taskENTER_CRITICAL(&s_srv_mux);
    memcpy(v, s_new_server, sizeof(v));
    s_server_changed = false;
    taskEXIT_CRITICAL(&s_srv_mux);
    if (strcmp(v, s_manual) == 0 && (v[0] || !cert_pinned())) return false;
    forget_cert();
    lock();
    s_page.to_send = s_page.want = -1;   /* a choice made with the old server's layout */
    unlock();
    s_wants_tls = s_plain_only = s_odd_answer = false;
    snprintf(s_manual, sizeof(s_manual), "%s", v);
    nvs_put(KEY_SERVER, s_manual);
    if (s_manual[0]) ESP_LOGI(TAG, "Signal K server set on the screen: %s", s_manual);
    else ESP_LOGI(TAG, "Signal K server: back to automatic (mDNS)");
    return true;
}

/* A display id from the Settings screen or a rename. Returns false (and forgets
   it) when nothing changes, e.g. Save pressed for the server only. */
static bool id_change_pending(char *v)
{
    if (!s_id_changed) return false;
    taskENTER_CRITICAL(&s_srv_mux);
    memcpy(v, s_new_id, SKU_ID_MAX);
    s_id_changed = false;
    taskEXIT_CRITICAL(&s_srv_mux);
    return v[0] ? !(s_id_saved && !strcmp(v, s_id)) : s_id_saved;
}

/* Save the new id and use it. The websocket must be stopped (its task reads s_base). */
static void take_id_change(const char *v)
{
    nvs_put(KEY_ID, v);
    char old[SKU_ID_MAX];
    snprintf(old, sizeof(old), "%s", s_id);
    set_id(v);
    lock();
    g_layout->cmd_seq = 0;   /* the new id's commands have their own sequence */
    unlock();
    ESP_LOGI(TAG, "display id: %s -> %s (%s)", old, s_id, s_id_saved ? "saved on this display" : "firmware's own");
}

static void client_task(void *arg)
{
    nvs_get(KEY_SERVER, s_manual, sizeof(s_manual));
    char pin[SKP_HEX];
    nvs_get(KEY_PIN, pin, sizeof(pin));
    taskENTER_CRITICAL(&s_srv_mux);
    sk_pin_init(&s_pin, pin);
    taskEXIT_CRITICAL(&s_srv_mux);
    sk_tls_init(cert_check);
    if (strlen(CONFIG_MAST_SK_TOKEN) > 0) {
        snprintf(s_token, sizeof(s_token), "%s", CONFIG_MAST_SK_TOKEN);
        s_auth = SK_AUTH_MANUAL;
    } else {
        nvs_get(KEY_TOKEN, s_token, sizeof(s_token));
        nvs_get(KEY_HREF, s_href, sizeof(s_href));
        if (s_token[0]) {
            s_auth = SK_AUTH_GRANTED;
            ESP_LOGI(TAG, "using the Signal K token stored on this display");
        } else if (s_href[0]) {
            ESP_LOGI(TAG, "an access request is pending: checking it");
        }
    }
    resolve_uri();
    start_ws();
    int64_t next_access = 0;   /* 0 = no access step planned */
    if (s_auth == SK_AUTH_UNKNOWN) next_access = 1;
    int64_t last_announce = 0;
    int64_t down_since = 0;
    int64_t last_check = -30000;
    unsigned routes = net_route_changes();
    for (;;) {
        if (s_pin_save) save_cert();
        /* a new display id: reconnect, so that the server forgets the old subscriptions;
           the layout stays on screen until the plugin sends the new id's */
        char new_id[SKU_ID_MAX];
        if (id_change_pending(new_id)) {
            esp_websocket_client_stop(s_ws);
            s_connected = false;
            take_id_change(new_id);
            esp_websocket_client_start(s_ws);
        }
        /* a new server from the Settings screen: drop the old connection and go there */
        if (take_server_change()) {
            esp_websocket_client_stop(s_ws);
            s_connected = false;
            s_bad_token = false;   /* the old server's answer */
            if (s_auth != SK_AUTH_MANUAL && s_auth != SK_AUTH_GRANTED) {
                /* a request still pending, or an answer, belongs to the old server; a stored
                   token is kept: if the new server refuses it, it is dropped (s_bad_token) */
                s_href[0] = 0;
                nvs_put(KEY_HREF, NULL);
                s_auth = SK_AUTH_UNKNOWN;
            }
            resolve_uri();
            restart_ws();
            down_since = 0;
            if (s_auth == SK_AUTH_UNKNOWN) next_access = 1;
        }
        /* the interface under the socket went away (cable pulled, Wi-Fi dropped) or the
           cable came back: don't wait for the pong timeout, reconnect now over the
           preferred link (Ethernet when it is up) */
        unsigned r = net_route_changes();
        if (r != routes) {
            routes = r;
            if (s_connected && net_up()) {
                ESP_LOGW(TAG, "network route changed (now %s): reconnecting", net_active());
                esp_websocket_client_stop(s_ws);
                s_connected = false;
                esp_websocket_client_start(s_ws);
            }
        }
        if (s_odd_answer && !s_connected && !s_tls && now_ms() - last_check > 30000) {
            s_odd_answer = false;
            last_check = now_ms();
            check_redirect();
        }
        /* found by mDNS and gone for a minute (server moved to another address?): look again */
        if (!s_connected && s_src == SK_SRC_MDNS) {
            if (!down_since) down_since = now_ms();
            if (now_ms() - down_since > 60000) {
                esp_websocket_client_stop(s_ws);
                resolve_uri();
                restart_ws();
                down_since = 0;
            }
        } else {
            down_since = 0;
        }
        /* access: never with a token from menuconfig */
        if (s_auth != SK_AUTH_MANUAL) {
            if (s_ask_again) {
                s_ask_again = false;
                s_write_refused = false;
                bool had = s_token[0];
                forget_token();
                s_auth = SK_AUTH_UNKNOWN;
                if (had) restart_ws();
                next_access = 1;
            }
            if (s_bad_token && s_token[0]) {   /* removed in the admin, or expired */
                ESP_LOGW(TAG, "the server refused the stored token: asking for a new one");
                forget_token();
                s_auth = SK_AUTH_UNKNOWN;
                restart_ws();
                next_access = 1;
            }
            if (s_write_refused) {
                s_write_refused = false;
                if (s_auth == SK_AUTH_GRANTED) {
                    s_auth = SK_AUTH_READONLY;
                    ESP_LOGW(TAG, "%s", sk_auth_text(SK_AUTH_READONLY));
                } else if (s_auth == SK_AUTH_OPEN && !next_access) {
                    next_access = 1;   /* security was turned on since */
                }
            }
            if (next_access && now_ms() >= next_access && s_host[0]) {
                int wait = access_step();
                next_access = wait ? now_ms() + wait : 0;
                if (s_auth == SK_AUTH_GRANTED) restart_ws();
            }
        }
        if (s_connected && s_resubscribe) {
            s_resubscribe = false;
            send_subscriptions();
            send_announce();   /* the plugin answers with this display's layout */
            last_announce = now_ms();
        }
        if (s_connected && now_ms() - last_announce > ANNOUNCE_MS) {
            send_announce();
            last_announce = now_ms();
        }
        if (s_connected) {
            cJSON *put, *root = NULL;
            lock();
            if (s_page.to_send >= 0) {
                root = put_msg(P("page"), &put);
                cJSON_AddNumberToObject(put, "value", s_page.to_send);
                s_page.to_send = -1;
                s_page.req = s_req_id;
                s_page.sent_at = now_ms();
            }
            unlock();
            if (root) {
                send_json(root);
                cJSON_Delete(root);
            }
        }
        ev_msg_t m;
        while (xQueueReceive(s_evq, &m, 0) == pdTRUE) {
            if (s_connected) send_event(&m);
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/* ---------------------------------------------------- server address -- */

/* The first IPv4 answer of a search; ends the search. */
static bool take_answer(mdns_search_once_t *q, char *host, size_t n, int *port)
{
    if (!q) return false;
    mdns_result_t *res = NULL;
    mdns_query_async_get_results(q, 3500, &res, NULL);
    mdns_query_async_delete(q);
    bool found = false;
    for (mdns_result_t *r = res; r && !found; r = r->next) {
        for (mdns_ip_addr_t *a = r->addr; a && !found; a = a->next) {
            if (a->addr.type == ESP_IPADDR_TYPE_V4) {
                snprintf(host, n, IPSTR, IP2STR(&a->addr.u_addr.ip4));
                *port = r->port ? r->port : 3000;
                found = true;
            }
        }
    }
    if (res) mdns_query_results_free(res);
    return found;
}

/* Signal K announces itself as _signalk-ws._tcp, or _signalk-wss._tcp when SSL
   is on. Both are asked for at once (no longer wait than for one); TLS wins. */
static bool discover(char *host, size_t n, int *port, bool *tls)
{
    mdns_search_once_t *qs = mdns_query_async_new(NULL, "_signalk-wss", "_tcp", MDNS_TYPE_PTR, 3000, 4, NULL);
    mdns_search_once_t *qp = mdns_query_async_new(NULL, "_signalk-ws", "_tcp", MDNS_TYPE_PTR, 3000, 4, NULL);
    char h2[SKU_HOST_MAX];
    int p2 = 0;
    bool secure = take_answer(qs, host, n, port);
    bool plain = take_answer(qp, h2, sizeof(h2), &p2);
    *tls = secure;
    /* never from TLS back to plain text without the owner: an impostor could ask for it */
    s_plain_only = plain && !secure && cert_pinned();
    if (secure) return true;
    if (!plain || s_plain_only) return false;
    snprintf(host, n, "%s", h2);
    *port = p2;
    return true;
}

static void use_server(const char *host, int port, bool tls, sk_src_t src)
{
    taskENTER_CRITICAL(&s_srv_mux);
    snprintf(s_host, sizeof(s_host), "%s", host);
    s_port = port;
    s_tls = tls;
    s_src = src;
    taskEXIT_CRITICAL(&s_srv_mux);
    if (src != SK_SRC_SEARCHING) snprintf(s_uri, sizeof(s_uri), "%s://%s:%d/signalk/v1/stream?subscribe=none", s_tls ? "wss" : "ws", s_host, s_port);
}

/* The server set on the screen, else the menuconfig host, else wait for the network
   and find one with mDNS. A server set on the screen meanwhile ends the search. */
static void resolve_uri(void)
{
    static bool mdns_ready;
    for (;;) {
        take_server_change();
        char host[SKU_HOST_MAX];
        int port;
        bool tls;
        if (s_manual[0] && sk_url_parse(s_manual, host, sizeof(host), &port, &tls) == SKU_OK) {
            use_server(host, port, tls, SK_SRC_MANUAL);
            return;
        }
        if (strlen(CONFIG_MAST_SK_HOST) > 0) {
            use_server(CONFIG_MAST_SK_HOST, CONFIG_MAST_SK_PORT, CONFIG_MAST_SK_TLS, SK_SRC_MENUCONFIG);
            return;
        }
        use_server("", 0, false, SK_SRC_SEARCHING);
        if (net_up()) {
            if (!mdns_ready) mdns_ready = mdns_init() == ESP_OK;
            if (mdns_ready && discover(host, sizeof(host), &port, &tls)) {
                use_server(host, port, tls, SK_SRC_MDNS);
                ESP_LOGI(TAG, "found Signal K server by mDNS: %s%s:%d", tls ? "wss://" : "", host, port);
                return;
            }
            if (s_plain_only) ESP_LOGW(TAG, "mDNS finds only a server without TLS, and this display had one with TLS: not used");
            else ESP_LOGW(TAG, "no Signal K server found by mDNS yet (set one in Settings: tap the page title)");
        }
        for (int i = 0; i < 30 && !s_server_changed; i++) vTaskDelay(pdMS_TO_TICKS(100));
    }
}

static void start_ws(void)
{
    static char headers[SKA_TOKEN_MAX + 32];
    headers[0] = 0;
    if (s_token[0]) snprintf(headers, sizeof(headers), "Authorization: Bearer %s\r\n", s_token);
    esp_websocket_client_config_t cfg = {
        .uri = s_uri,
        .headers = headers[0] ? headers : NULL,
        .buffer_size = 4096,
        .task_stack = 8192,
        .reconnect_timeout_ms = 3000,
        .network_timeout_ms = 10000,
        .ping_interval_sec = 10,
        /* no pong for 20 s = dead link (the component default is much longer, so a pulled
           cable or a dropped AP would freeze the values for minutes before reconnecting) */
        .pingpong_timeout_sec = 20,
        /* a server or a proxy that closes the connection properly: by default the component
           then stops for good, and the display would stay on NO SIGNAL K */
        .enable_close_reconnect = true,
        /* used for wss:// only; set always, as set_uri may change the scheme */
        .crt_bundle_attach = sk_tls_attach,
        /* false also sends the server its name (SNI): a proxy with several names (Caddy) refuses a
           connection without it. sk_tls.c ignores what the check says of the name. Not for an
           address. Fixed for the life of the client: another server needs a new one, restart_ws() */
        .skip_cert_common_name_check = !sk_url_is_name(s_host),
    };
    ESP_LOGI(TAG, "Signal K at %s", s_uri);
    s_ws = esp_websocket_client_init(&cfg);
    esp_websocket_register_events(s_ws, WEBSOCKET_EVENT_ANY, ws_event, NULL);
    esp_websocket_client_start(s_ws);
}

void sk_client_start(void)
{
    /* both do HTTPS requests: a TLS handshake needs several KB of stack */
    xTaskCreate(client_task, "sk_tx", 10240, NULL, 5, NULL);
    xTaskCreate(splash_task, "splash", 8192, NULL, 2, NULL);
}
