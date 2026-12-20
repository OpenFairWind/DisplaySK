/*
 * esp_websocket_client for the player: ws:// only (as the firmware), one thread
 * per client that connects, reconnects after reconnect_timeout_ms, pings every
 * ping_interval_sec and drops a link with no pong for pingpong_timeout_sec.
 * Events go to the registered handler from that thread, as on the board:
 * CONNECTED, DATA (in chunks of buffer_size, with payload_offset/payload_len),
 * ERROR (with the handshake status, e.g. 401), DISCONNECTED.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_websocket_client.h"
#include "plat.h"

static const char *TAG = "websocket";

#define MSG_MAX (8 * 1024 * 1024)   /* a bigger message closes the link */

struct shim_ws {
    plat_mutex_t m;              /* uri, thread state */
    plat_cond_t c;
    char *uri;
    char *headers;
    int buffer_size, reconnect_ms, net_ms, ping_s, pong_s;
    esp_event_handler_t handler;
    void *handler_arg;

    plat_thread_t th;
    bool running;
    volatile bool stop_req;
    plat_mutex_t send_m;         /* one frame at a time; held by the thread to retire the socket */
    plat_mutex_t sock_m;         /* sock + connected */
    plat_sock_t sock;
    volatile bool connected;
};

static char *dup_str(const char *s) { if (!s) return NULL; size_t n = strlen(s) + 1; char *d = malloc(n); if (d) memcpy(d, s, n); return d; }

esp_websocket_client_handle_t esp_websocket_client_init(const esp_websocket_client_config_t *cfg)
{
    struct shim_ws *w = calloc(1, sizeof *w);
    if (!w) return NULL;
    plat_mutex_init(&w->m);
    plat_cond_init(&w->c);
    plat_mutex_init(&w->send_m);
    plat_mutex_init(&w->sock_m);
    w->uri = dup_str(cfg->uri);
    w->headers = dup_str(cfg->headers);
    w->buffer_size = cfg->buffer_size > 0 ? cfg->buffer_size : 1024;
    w->reconnect_ms = cfg->reconnect_timeout_ms > 0 ? cfg->reconnect_timeout_ms : 10000;
    w->net_ms = cfg->network_timeout_ms > 0 ? cfg->network_timeout_ms : 10000;
    w->ping_s = cfg->ping_interval_sec > 0 ? cfg->ping_interval_sec : 10;
    w->pong_s = cfg->pingpong_timeout_sec > 0 ? cfg->pingpong_timeout_sec : 120;
    w->sock = PLAT_BAD_SOCK;
    return w;
}

esp_err_t esp_websocket_register_events(esp_websocket_client_handle_t w, esp_websocket_event_id_t ev,
                                        esp_event_handler_t handler, void *arg)
{
    (void)ev;
    w->handler = handler;
    w->handler_arg = arg;
    return ESP_OK;
}

static void emit(struct shim_ws *w, int id, esp_websocket_event_data_t *d)
{
    esp_websocket_event_data_t empty;
    if (!d) { memset(&empty, 0, sizeof empty); d = &empty; }
    d->client = w;
    if (w->handler) w->handler(w->handler_arg, "WEBSOCKET_EVENTS", id, d);
}

/* ws://host[:port][/path] */
static bool parse_uri(const char *uri, char *host, int hn, int *port, char *path, int pn)
{
    if (strncmp(uri, "ws://", 5) != 0) return false;
    const char *h = uri + 5;
    const char *slash = strchr(h, '/');
    const char *end = slash ? slash : h + strlen(h);
    const char *colon = NULL;
    if (*h == '[') {
        const char *rb = memchr(h, ']', (size_t)(end - h));
        if (!rb) return false;
        snprintf(host, (size_t)hn, "%.*s", (int)(rb - h - 1), h + 1);
        colon = rb[1] == ':' ? rb + 1 : NULL;
    } else {
        for (const char *p = h; p < end; p++) if (*p == ':') colon = p;
        snprintf(host, (size_t)hn, "%.*s", (int)((colon ? colon : end) - h), h);
    }
    *port = colon ? atoi(colon + 1) : 80;
    snprintf(path, (size_t)pn, "%s", slash ? slash : "/");
    return host[0] && *port > 0 && *port < 65536;
}

static void b64(const uint8_t *in, int n, char *out)
{
    static const char t[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    int o = 0;
    for (int i = 0; i < n; i += 3) {
        uint32_t v = (uint32_t)in[i] << 16 | (i + 1 < n ? (uint32_t)in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
        out[o++] = t[(v >> 18) & 63];
        out[o++] = t[(v >> 12) & 63];
        out[o++] = i + 1 < n ? t[(v >> 6) & 63] : '=';
        out[o++] = i + 2 < n ? t[v & 63] : '=';
    }
    out[o] = 0;
}

static int send_frame(struct shim_ws *w, uint8_t op, const void *data, int len)
{
    uint8_t hdr[14];
    int h = 0;
    hdr[h++] = 0x80 | op;
    if (len < 126) hdr[h++] = 0x80 | (uint8_t)len;
    else if (len < 65536) { hdr[h++] = 0x80 | 126; hdr[h++] = (uint8_t)(len >> 8); hdr[h++] = (uint8_t)len; }
    else {
        hdr[h++] = 0x80 | 127;
        for (int i = 7; i >= 0; i--) hdr[h++] = (uint8_t)((uint64_t)len >> (8 * i));
    }
    uint8_t mask[4];
    plat_random(mask, 4);
    memcpy(hdr + h, mask, 4);
    h += 4;
    uint8_t *buf = malloc((size_t)h + (size_t)len);
    if (!buf) return -1;
    memcpy(buf, hdr, (size_t)h);
    const uint8_t *src = data;
    for (int i = 0; i < len; i++) buf[h + i] = src[i] ^ mask[i & 3];
    int r = -1;
    plat_mutex_lock(&w->send_m);
    plat_mutex_lock(&w->sock_m);
    plat_sock_t s = w->sock;
    plat_mutex_unlock(&w->sock_m);
    if (s != PLAT_BAD_SOCK) r = plat_sock_send_all(s, buf, h + len);   /* stop() may shut it down meanwhile */
    plat_mutex_unlock(&w->send_m);
    free(buf);
    return r < 0 ? -1 : len;
}

/* wait up to ms, waking early on stop */
static void nap(struct shim_ws *w, int ms)
{
    int64_t end = plat_mono_us() + (int64_t)ms * 1000;
    plat_mutex_lock(&w->m);
    while (!w->stop_req) {
        int64_t left = (end - plat_mono_us()) / 1000;
        if (left <= 0) break;
        plat_cond_wait_ms(&w->c, &w->m, (int)left);
    }
    plat_mutex_unlock(&w->m);
}

typedef struct { uint8_t *b; size_t len, cap; } buf_t;
static bool buf_add(buf_t *b, const void *d, size_t n)
{
    if (b->len + n > b->cap) {
        size_t nc = b->cap ? b->cap : 8192;
        while (nc < b->len + n) nc *= 2;
        uint8_t *p = realloc(b->b, nc);
        if (!p) return false;
        b->b = p;
        b->cap = nc;
    }
    memcpy(b->b + b->len, d, n);
    b->len += n;
    return true;
}
static void buf_drop(buf_t *b, size_t n) { memmove(b->b, b->b + n, b->len - n); b->len -= n; }

/* Handshake: true when the server switched protocols; *status = HTTP status (0 = no answer). */
static bool handshake(struct shim_ws *w, const char *host, int port, const char *path, buf_t *rx, int *status)
{
    uint8_t key[16];
    char k64[32];
    plat_random(key, sizeof key);
    b64(key, sizeof key, k64);
    char req[2048];
    int n = snprintf(req, sizeof req,
                     "GET %s HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                     "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\nUser-Agent: DisplaySK-player\r\n%s\r\n",
                     path, host, port, k64, w->headers ? w->headers : "");
    *status = 0;
    if (n <= 0 || n >= (int)sizeof req || plat_sock_send_all(w->sock, req, n) < 0) return false;
    int64_t end = plat_mono_us() + (int64_t)w->net_ms * 1000;
    char tmp[2048];
    for (;;) {
        if (rx->len >= 4) {
            for (size_t i = 0; i + 3 < rx->len; i++) {
                if (!memcmp(rx->b + i, "\r\n\r\n", 4)) {
                    int code = 0;
                    if (rx->len > 12 && !memcmp(rx->b, "HTTP/1.", 7)) code = atoi((const char *)rx->b + 9);
                    *status = code;
                    buf_drop(rx, i + 4);
                    return code == 101;
                }
            }
            if (rx->len > 16384) return false;
        }
        int left = (int)((end - plat_mono_us()) / 1000);
        if (left <= 0 || w->stop_req) return false;
        if (plat_sock_wait(w->sock, left < 200 ? left : 200) < 0) return false;
        int r = plat_sock_recv(w->sock, tmp, sizeof tmp);
        if (r == 0) return false;
        if (r > 0 && !buf_add(rx, tmp, (size_t)r)) return false;
    }
}

static void deliver(struct shim_ws *w, uint8_t op, const uint8_t *p, size_t len)
{
    int chunk = w->buffer_size;
    size_t off = 0;
    do {
        esp_websocket_event_data_t d;
        memset(&d, 0, sizeof d);
        size_t n = len - off < (size_t)chunk ? len - off : (size_t)chunk;
        d.op_code = op;
        d.data_ptr = (const char *)p + off;
        d.data_len = (int)n;
        d.payload_len = (int)len;
        d.payload_offset = (int)off;
        d.fin = off + n >= len;
        emit(w, WEBSOCKET_EVENT_DATA, &d);
        off += n;
    } while (off < len);
}

/* One connection, until it fails or stop. */
static void session(struct shim_ws *w, const char *host, int port, const char *path)
{
    buf_t rx = {0}, msg = {0};
    uint8_t msg_op = 0;
    char tmp[16384];
    esp_websocket_event_data_t ed;
    memset(&ed, 0, sizeof ed);

    plat_sock_t s = plat_tcp_connect(host, port, w->net_ms);
    if (s == PLAT_BAD_SOCK) {
        ed.error_handle.error_type = WEBSOCKET_ERROR_TYPE_TCP_TRANSPORT;
        ESP_LOGE(TAG, "connect to %s:%d failed", host, port);
        emit(w, WEBSOCKET_EVENT_ERROR, &ed);
        emit(w, WEBSOCKET_EVENT_DISCONNECTED, NULL);
        return;
    }
    plat_sock_set_send_timeout(s, w->net_ms);
    plat_mutex_lock(&w->sock_m);
    w->sock = s;
    plat_mutex_unlock(&w->sock_m);
    if (w->stop_req) plat_sock_shutdown(s);

    int status = 0;
    if (!handshake(w, host, port, path, &rx, &status)) {
        ed.error_handle.error_type = WEBSOCKET_ERROR_TYPE_HANDSHAKE;
        ed.error_handle.esp_ws_handshake_status_code = status;
        if (!w->stop_req) ESP_LOGE(TAG, "handshake with %s:%d failed (HTTP %d)", host, port, status);
        emit(w, WEBSOCKET_EVENT_ERROR, &ed);
        goto out;
    }
    plat_mutex_lock(&w->sock_m);
    w->connected = true;
    plat_mutex_unlock(&w->sock_m);
    emit(w, WEBSOCKET_EVENT_CONNECTED, NULL);

    int64_t next_ping = plat_mono_us() + (int64_t)w->ping_s * 1000000;
    int64_t ping_out = 0;   /* when the unanswered ping went out */
    while (!w->stop_req) {
        int64_t now = plat_mono_us();
        if (now >= next_ping) {
            if (send_frame(w, 0x9, "", 0) < 0) break;
            if (!ping_out) ping_out = now;
            next_ping = now + (int64_t)w->ping_s * 1000000;
        }
        if (ping_out && now - ping_out > (int64_t)w->pong_s * 1000000) {
            ESP_LOGW(TAG, "no PONG for %d s: link dead", w->pong_s);
            ed.error_handle.error_type = WEBSOCKET_ERROR_TYPE_PONG_TIMEOUT;
            emit(w, WEBSOCKET_EVENT_ERROR, &ed);
            break;
        }
        int wr = plat_sock_wait(s, 200);
        if (wr < 0) break;
        if (wr > 0) {
            int r = plat_sock_recv(s, tmp, sizeof tmp);
            if (r <= 0) break;
            if (!buf_add(&rx, tmp, (size_t)r)) break;
        }
        /* every complete frame in the buffer */
        bool bad = false, closed = false;
        while (rx.len >= 2) {
            uint8_t b0 = rx.b[0], b1 = rx.b[1];
            size_t h = 2;
            uint64_t len = b1 & 0x7F;
            if (len == 126) { if (rx.len < 4) break; len = (uint64_t)rx.b[2] << 8 | rx.b[3]; h = 4; }
            else if (len == 127) {
                if (rx.len < 10) break;
                len = 0;
                for (int i = 0; i < 8; i++) len = len << 8 | rx.b[2 + i];
                h = 10;
            }
            bool masked = b1 & 0x80;
            if (len > MSG_MAX) { bad = true; break; }
            size_t need = h + (masked ? 4 : 0) + (size_t)len;
            if (rx.len < need) break;
            uint8_t *p = rx.b + h + (masked ? 4 : 0);
            if (masked) for (uint64_t i = 0; i < len; i++) p[i] ^= rx.b[h + (i & 3)];
            uint8_t op = b0 & 0x0F;
            bool fin = b0 & 0x80;
            if (op == 0x9) send_frame(w, 0xA, p, (int)len);                 /* ping -> pong */
            else if (op == 0xA) ping_out = 0;                                 /* pong */
            else if (op == 0x8) { send_frame(w, 0x8, p, len >= 2 ? 2 : 0); closed = true; }
            else if (op == 0x1 || op == 0x2 || op == 0x0) {
                if (op != 0) { msg.len = 0; msg_op = op; }
                if (msg.len + len > MSG_MAX || !buf_add(&msg, p, (size_t)len)) { bad = true; break; }
                if (fin) { deliver(w, msg_op, msg.b, msg.len); msg.len = 0; }
            }
            buf_drop(&rx, need);
            if (closed) break;
        }
        if (bad || closed) {
            if (closed) {
                ed.error_handle.error_type = WEBSOCKET_ERROR_TYPE_SERVER_CLOSE;
                emit(w, WEBSOCKET_EVENT_CLOSED, NULL);
            }
            break;
        }
    }
out:
    plat_mutex_lock(&w->sock_m);
    w->connected = false;                  /* no new sends */
    plat_mutex_unlock(&w->sock_m);
    plat_sock_shutdown(s);                 /* ends a send in progress */
    plat_mutex_lock(&w->send_m);           /* ... and waits for it */
    plat_mutex_lock(&w->sock_m);
    bool was = w->sock != PLAT_BAD_SOCK && status == 101;
    w->sock = PLAT_BAD_SOCK;
    plat_mutex_unlock(&w->sock_m);
    plat_mutex_unlock(&w->send_m);
    plat_sock_close(s);
    if (was || !w->stop_req) emit(w, WEBSOCKET_EVENT_DISCONNECTED, NULL);
    free(rx.b);
    free(msg.b);
}

static void client_thread(void *arg)
{
    struct shim_ws *w = arg;
    while (!w->stop_req) {
        char host[256], path[512];
        int port;
        plat_mutex_lock(&w->m);
        bool ok = w->uri && parse_uri(w->uri, host, sizeof host, &port, path, sizeof path);
        plat_mutex_unlock(&w->m);
        if (!ok) ESP_LOGE(TAG, "bad URI (ws:// only)");
        else session(w, host, port, path);
        if (w->stop_req) break;
        nap(w, w->reconnect_ms);
    }
}

esp_err_t esp_websocket_client_start(esp_websocket_client_handle_t w)
{
    if (!w) return ESP_ERR_INVALID_ARG;
    plat_mutex_lock(&w->m);
    if (w->running) { plat_mutex_unlock(&w->m); return ESP_FAIL; }
    w->stop_req = false;
    w->running = plat_thread_start(&w->th, client_thread, w);
    plat_mutex_unlock(&w->m);
    return w->running ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_websocket_client_stop(esp_websocket_client_handle_t w)
{
    if (!w) return ESP_ERR_INVALID_ARG;
    plat_mutex_lock(&w->m);
    if (!w->running) { plat_mutex_unlock(&w->m); return ESP_FAIL; }
    w->stop_req = true;
    plat_cond_broadcast(&w->c);
    plat_mutex_unlock(&w->m);
    plat_mutex_lock(&w->sock_m);
    if (w->sock != PLAT_BAD_SOCK) plat_sock_shutdown(w->sock);
    plat_mutex_unlock(&w->sock_m);
    plat_thread_join(w->th);
    plat_mutex_lock(&w->m);
    w->running = false;
    plat_mutex_unlock(&w->m);
    return ESP_OK;
}

esp_err_t esp_websocket_client_destroy(esp_websocket_client_handle_t w)
{
    if (!w) return ESP_ERR_INVALID_ARG;
    esp_websocket_client_stop(w);
    free(w->uri);
    free(w->headers);
    free(w);
    return ESP_OK;
}

esp_err_t esp_websocket_client_set_uri(esp_websocket_client_handle_t w, const char *uri)
{
    if (!w) return ESP_ERR_INVALID_ARG;
    plat_mutex_lock(&w->m);
    free(w->uri);
    w->uri = dup_str(uri);
    plat_mutex_unlock(&w->m);
    return ESP_OK;
}

bool esp_websocket_client_is_connected(esp_websocket_client_handle_t w) { return w && w->connected; }

int esp_websocket_client_send_text(esp_websocket_client_handle_t w, const char *data, int len, TickType_t timeout)
{
    (void)timeout;
    if (!w || !w->connected) return -1;
    return send_frame(w, 0x1, data, len);
}
