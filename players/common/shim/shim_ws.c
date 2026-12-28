/*
 * esp_websocket_client for the player: ws:// and wss:// (shim_conn.c), one thread
 * per client that connects, reconnects after reconnect_timeout_ms, pings every
 * ping_interval_sec and drops a link with no pong for pingpong_timeout_sec.
 * Events go to the registered handler from that thread, as on the board:
 * CONNECTED, DATA (in chunks of buffer_size, with payload_offset/payload_len),
 * ERROR, DISCONNECTED. Errors are reported as esp_websocket_client 1.9 does, so that
 * the firmware code meets here what it meets on a board:
 *  - ERROR is sent before error_type is set: it carries the type of the failure before
 *    (NONE after a connection); a refused handshake is TCP_TRANSPORT, never HANDSHAKE;
 *  - esp_ws_handshake_status_code is the last HTTP answer since start(), kept when a
 *    later attempt gets none (0 = none yet, -1 = an answer that is not HTTP).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_websocket_client.h"
#include "plat.h"
#include "shim_conn.h"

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
    esp_websocket_error_codes_t err;   /* thread only: goes out with every event */
    plat_mutex_t send_m;         /* one frame at a time; held by the thread to retire the socket */
    plat_mutex_t sock_m;         /* conn + connected */
    shim_conn_t *conn;           /* NULL: none */
    shim_attach_t attach;        /* the certificate check, for wss:// */
    bool no_name;                /* skip_cert_common_name_check */
    volatile bool connected;
    bool close_reconnect;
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
    w->attach = cfg->crt_bundle_attach;
    w->no_name = cfg->skip_cert_common_name_check;
    w->close_reconnect = cfg->enable_close_reconnect;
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
    d->error_handle = w->err;
    if (w->handler) w->handler(w->handler_arg, "WEBSOCKET_EVENTS", id, d);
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
    shim_conn_t *s = w->conn;
    plat_mutex_unlock(&w->sock_m);
    if (s) r = conn_send_all(s, buf, h + len);   /* stop() may shut it down meanwhile */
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

/* ERROR, then the type for the events that follow */
static void fail(struct shim_ws *w, esp_websocket_error_type_t type)
{
    emit(w, WEBSOCKET_EVENT_ERROR, NULL);
    w->err.error_type = type;
}

/* Handshake: true when the server switched protocols. An answer sets the status in w->err. */
static bool handshake(struct shim_ws *w, const char *host, int port, const char *path, buf_t *rx)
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
    if (n <= 0 || n >= (int)sizeof req || conn_send_all(w->conn, req, n) < 0) return false;
    int64_t end = plat_mono_us() + (int64_t)w->net_ms * 1000;
    char tmp[2048];
    for (;;) {
        if (rx->len >= 4) {
            for (size_t i = 0; i + 3 < rx->len; i++) {
                if (!memcmp(rx->b + i, "\r\n\r\n", 4)) {
                    int code = 0;   /* as the transport: -1 when there is no status */
                    if (rx->len > 12 && !memcmp(rx->b, "HTTP/1.", 7)) code = atoi((const char *)rx->b + 9);
                    w->err.esp_ws_handshake_status_code = code ? code : -1;
                    buf_drop(rx, i + 4);
                    return code == 101;
                }
            }
            if (rx->len > 16384) return false;
        }
        int left = (int)((end - plat_mono_us()) / 1000);
        if (left <= 0 || w->stop_req) return false;
        if (conn_wait(w->conn, left < 200 ? left : 200) < 0) return false;
        int r = conn_recv(w->conn, tmp, sizeof tmp);
        if (r == 0 || r == -1) return false;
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
static void session(struct shim_ws *w, const char *host, int port, bool tls, const char *path)
{
    buf_t rx = {0}, msg = {0};
    uint8_t msg_op = 0;
    char tmp[16384];
    bool up = false;

    shim_conn_t *s = conn_open(host, port, w->net_ms);
    if (!s) {
        ESP_LOGE(TAG, "connect to %s:%d failed", host, port);
        fail(w, WEBSOCKET_ERROR_TYPE_TCP_TRANSPORT);
        emit(w, WEBSOCKET_EVENT_DISCONNECTED, NULL);
        return;
    }
    plat_mutex_lock(&w->sock_m);
    w->conn = s;   /* stop() can end the handshakes too */
    plat_mutex_unlock(&w->sock_m);
    if (w->stop_req) conn_shutdown(s);

    if (tls && !conn_start_tls(s, w->attach, w->no_name ? NULL : host, w->net_ms, &w->stop_req)) {
        fail(w, WEBSOCKET_ERROR_TYPE_TCP_TRANSPORT);
        goto out;
    }
    if (!handshake(w, host, port, path, &rx)) {
        if (!w->stop_req) ESP_LOGE(TAG, "handshake with %s:%d failed (last HTTP status %d)", host, port, w->err.esp_ws_handshake_status_code);
        fail(w, WEBSOCKET_ERROR_TYPE_TCP_TRANSPORT);
        goto out;
    }
    plat_mutex_lock(&w->sock_m);
    w->connected = true;
    plat_mutex_unlock(&w->sock_m);
    up = true;
    w->err.error_type = WEBSOCKET_ERROR_TYPE_NONE;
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
            fail(w, WEBSOCKET_ERROR_TYPE_PONG_TIMEOUT);
            break;
        }
        int wr = conn_wait(s, 200);
        if (wr < 0) break;
        if (wr > 0) {
            int r = conn_recv(s, tmp, sizeof tmp);
            if (r == CONN_AGAIN) continue;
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
                w->err.error_type = WEBSOCKET_ERROR_TYPE_SERVER_CLOSE;
                emit(w, WEBSOCKET_EVENT_CLOSED, NULL);
            }
            break;
        }
    }
out:
    plat_mutex_lock(&w->sock_m);
    w->connected = false;                  /* no new sends */
    plat_mutex_unlock(&w->sock_m);
    conn_shutdown(s);                      /* ends a send in progress */
    plat_mutex_lock(&w->send_m);           /* ... and waits for it */
    plat_mutex_lock(&w->sock_m);
    bool was = w->conn && up;
    w->conn = NULL;
    plat_mutex_unlock(&w->sock_m);
    plat_mutex_unlock(&w->send_m);
    conn_close(s);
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
        bool tls;
        plat_mutex_lock(&w->m);
        bool ok = w->uri && conn_parse_url(w->uri, "ws", &tls, host, sizeof host, &port, path, sizeof path);
        plat_mutex_unlock(&w->m);
        if (!ok) ESP_LOGE(TAG, "bad URI %s", w->uri ? w->uri : "");
        else session(w, host, port, tls, path);
        if (w->stop_req || (w->err.error_type == WEBSOCKET_ERROR_TYPE_SERVER_CLOSE && !w->close_reconnect)) break;
        nap(w, w->reconnect_ms);
    }
}

esp_err_t esp_websocket_client_start(esp_websocket_client_handle_t w)
{
    if (!w) return ESP_ERR_INVALID_ARG;
    plat_mutex_lock(&w->m);
    if (w->running) { plat_mutex_unlock(&w->m); return ESP_FAIL; }
    w->stop_req = false;
    w->err.esp_ws_handshake_status_code = 0;   /* a new transport, as the component makes */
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
    if (w->conn) conn_shutdown(w->conn);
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
