/* esp_http_client for the player: one plain-HTTP request per handle (the Signal K
   access request and its polling, the splash image). The whole answer is read in fetch_headers. */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_http_client.h"
#include "plat.h"
#ifdef _WIN32
#define strncasecmp _strnicmp
#else
#include <strings.h>
#endif

#define BODY_MAX (2 << 20)   /* a splash image is up to 1 MB */

struct shim_http {
    char host[256], path[512];
    int port, timeout_ms;
    esp_http_client_method_t method;
    char headers[1024];
    plat_sock_t s;
    int status;
    char *body;
    size_t blen, bpos;
};

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *cfg)
{
    if (!cfg || !cfg->url || strncmp(cfg->url, "http://", 7) != 0) return NULL;
    struct shim_http *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    const char *h = cfg->url + 7;
    const char *slash = strchr(h, '/');
    const char *end = slash ? slash : h + strlen(h);
    const char *colon = NULL;
    for (const char *p = h; p < end; p++) if (*p == ':') colon = p;
    snprintf(c->host, sizeof c->host, "%.*s", (int)((colon ? colon : end) - h), h);
    c->port = colon ? atoi(colon + 1) : 80;
    snprintf(c->path, sizeof c->path, "%s", slash ? slash : "/");
    c->timeout_ms = cfg->timeout_ms > 0 ? cfg->timeout_ms : 5000;
    c->s = PLAT_BAD_SOCK;
    return c;
}

esp_err_t esp_http_client_set_method(esp_http_client_handle_t c, esp_http_client_method_t m) { c->method = m; return ESP_OK; }

esp_err_t esp_http_client_set_header(esp_http_client_handle_t c, const char *key, const char *value)
{
    size_t l = strlen(c->headers);
    snprintf(c->headers + l, sizeof c->headers - l, "%s: %s\r\n", key, value);
    return ESP_OK;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t c, int write_len)
{
    c->s = plat_tcp_connect(c->host, c->port, c->timeout_ms);
    if (c->s == PLAT_BAD_SOCK) return ESP_FAIL;
    plat_sock_set_send_timeout(c->s, c->timeout_ms);
    char req[2048];
    int n = snprintf(req, sizeof req, "%s %s HTTP/1.1\r\nHost: %s:%d\r\nConnection: close\r\nUser-Agent: DisplaySK-player\r\n%s",
                     c->method == HTTP_METHOD_POST ? "POST" : "GET", c->path, c->host, c->port, c->headers);
    if (c->method == HTTP_METHOD_POST || write_len > 0)
        n += snprintf(req + n, sizeof req - (size_t)n, "Content-Length: %d\r\n", write_len);
    n += snprintf(req + n, sizeof req - (size_t)n, "\r\n");
    if (n >= (int)sizeof req || plat_sock_send_all(c->s, req, n) < 0) return ESP_FAIL;
    return ESP_OK;
}

int esp_http_client_write(esp_http_client_handle_t c, const char *buf, int len)
{
    if (c->s == PLAT_BAD_SOCK) return -1;
    return plat_sock_send_all(c->s, buf, len);
}

static const char *find_header(const char *hdr, const char *name)
{
    size_t nl = strlen(name);
    for (const char *p = hdr; (p = strstr(p, "\r\n")) != NULL; ) {
        p += 2;
        if (!strncasecmp(p, name, nl) && p[nl] == ':') {
            p += nl + 1;
            while (*p == ' ') p++;
            return p;
        }
    }
    return NULL;
}

/* Reads the status, the headers and the whole body (Content-Length, chunked or until close). */
int esp_http_client_fetch_headers(esp_http_client_handle_t c)
{
    if (c->s == PLAT_BAD_SOCK) return -1;
    size_t cap = 8192, len = 0;
    char *raw = malloc(cap);
    if (!raw) return -1;
    int64_t end = plat_mono_us() + (int64_t)c->timeout_ms * 1000;
    for (;;) {
        int left = (int)((end - plat_mono_us()) / 1000);
        if (left <= 0) break;
        int w = plat_sock_wait(c->s, left);
        if (w <= 0) break;
        if (len + 4097 > cap) {
            if (cap >= BODY_MAX) break;
            cap *= 2;
            char *p = realloc(raw, cap);
            if (!p) break;
            raw = p;
        }
        int r = plat_sock_recv(c->s, raw + len, 4096);
        if (r <= 0) break;
        len += (size_t)r;
        /* stop early when the body is complete */
        raw[len] = 0;
        char *he = strstr(raw, "\r\n\r\n");
        if (he) {
            const char *cl = find_header(raw, "Content-Length");
            if (cl && (size_t)(he + 4 - raw) + (size_t)atol(cl) <= len) break;
            if (!cl && strstr(he, "\r\n0\r\n\r\n")) break;
        }
    }
    raw[len] = 0;
    char *he = strstr(raw, "\r\n\r\n");
    if (!he || strncmp(raw, "HTTP/1.", 7) != 0) { free(raw); return -1; }
    c->status = atoi(raw + 9);
    *he = 0;
    char *b = he + 4;
    size_t bl = len - (size_t)(b - raw);
    const char *te = find_header(raw, "Transfer-Encoding");
    c->body = malloc(bl + 1);
    if (!c->body) { free(raw); return -1; }
    if (te && !strncasecmp(te, "chunked", 7)) {
        size_t o = 0;
        char *p = b;
        while (p < b + bl) {
            long n = strtol(p, NULL, 16);
            char *nl = strstr(p, "\r\n");
            if (!nl || n <= 0) break;
            p = nl + 2;
            if (p + n > b + bl) n = (long)(b + bl - p);
            memcpy(c->body + o, p, (size_t)n);
            o += (size_t)n;
            p += n + 2;
        }
        c->blen = o;
    } else {
        memcpy(c->body, b, bl);
        c->blen = bl;
    }
    c->body[c->blen] = 0;
    free(raw);
    return (int)c->blen;
}

int esp_http_client_get_status_code(esp_http_client_handle_t c) { return c->status; }

int esp_http_client_read(esp_http_client_handle_t c, char *buf, int len)
{
    if (!c->body) return 0;
    size_t n = c->blen - c->bpos;
    if (n > (size_t)len) n = (size_t)len;
    memcpy(buf, c->body + c->bpos, n);
    c->bpos += n;
    return (int)n;
}

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t c)
{
    if (!c) return ESP_OK;
    if (c->s != PLAT_BAD_SOCK) plat_sock_close(c->s);
    free(c->body);
    free(c);
    return ESP_OK;
}
