/* Plain and TLS connections of the player: see shim_conn.h. */
#include "shim_conn.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/error.h"
#include "mbedtls/net_sockets.h"   /* MBEDTLS_ERR_NET_*: the sockets are plat.c's */
#include "mbedtls/ssl.h"

static const char *TAG = "tls";

typedef struct {
    mbedtls_ssl_context ssl;
    mbedtls_ssl_config conf;
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context drbg;
} tls_t;

struct shim_conn {
    plat_sock_t s;
    plat_mutex_t m;   /* tls */
    tls_t *tls;       /* NULL: plain */
};

bool conn_parse_url(const char *url, const char *plain, bool *tls, char *host, int hn, int *port, char *path, int pn)
{
    size_t sl = strlen(plain);
    if (strncmp(url, plain, sl) != 0) return false;
    *tls = url[sl] == 's';
    const char *h = url + sl + (*tls ? 1 : 0);
    if (strncmp(h, "://", 3) != 0) return false;
    h += 3;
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
    *port = colon ? atoi(colon + 1) : *tls ? 443 : 80;
    snprintf(path, (size_t)pn, "%s", slash ? slash : "/");
    return host[0] && *port > 0 && *port < 65536;
}

shim_conn_t *conn_open(const char *host, int port, int timeout_ms)
{
    shim_conn_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->s = plat_tcp_connect(host, port, timeout_ms);
    if (c->s == PLAT_BAD_SOCK) { free(c); return NULL; }
    plat_sock_set_send_timeout(c->s, timeout_ms);
    plat_mutex_init(&c->m);
    return c;
}

static int bio_send(void *ctx, const unsigned char *b, size_t n)
{
    return plat_sock_send_all(((shim_conn_t *)ctx)->s, b, (int)n) < 0 ? MBEDTLS_ERR_NET_SEND_FAILED : (int)n;
}

/* Never blocks: the lock is held, and a sender may be waiting for it. */
static int bio_recv(void *ctx, unsigned char *b, size_t n)
{
    shim_conn_t *c = ctx;
    int w = plat_sock_wait(c->s, 0);
    if (w == 0) return MBEDTLS_ERR_SSL_WANT_READ;
    int r = w < 0 ? -1 : plat_sock_recv(c->s, b, (int)n);
    return r < 0 ? MBEDTLS_ERR_NET_RECV_FAILED : r;   /* 0 = closed */
}

static void tls_free(tls_t *t)
{
    if (!t) return;
    mbedtls_ssl_free(&t->ssl);
    mbedtls_ssl_config_free(&t->conf);
    mbedtls_ctr_drbg_free(&t->drbg);
    mbedtls_entropy_free(&t->entropy);
    free(t);
}

bool conn_start_tls(shim_conn_t *c, shim_attach_t attach, int timeout_ms, const volatile bool *stop)
{
    tls_t *t = calloc(1, sizeof *t);
    if (!t) return false;
    mbedtls_ssl_init(&t->ssl);
    mbedtls_ssl_config_init(&t->conf);
    mbedtls_ctr_drbg_init(&t->drbg);
    mbedtls_entropy_init(&t->entropy);
    int r = mbedtls_ctr_drbg_seed(&t->drbg, mbedtls_entropy_func, &t->entropy, NULL, 0);
    if (!r) r = mbedtls_ssl_config_defaults(&t->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
    if (!r) {
        mbedtls_ssl_conf_rng(&t->conf, mbedtls_ctr_drbg_random, &t->drbg);
        mbedtls_ssl_conf_authmode(&t->conf, MBEDTLS_SSL_VERIFY_REQUIRED);
        if (attach) attach(&t->conf);
        r = mbedtls_ssl_setup(&t->ssl, &t->conf);
    }
    if (!r) r = mbedtls_ssl_set_hostname(&t->ssl, NULL);   /* no name check: as skip_cert_common_name_check */
    if (!r) {
        mbedtls_ssl_set_bio(&t->ssl, c, bio_send, bio_recv, NULL);
        int64_t end = plat_mono_us() + (int64_t)timeout_ms * 1000;
        while ((r = mbedtls_ssl_handshake(&t->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
            if ((stop && *stop) || plat_mono_us() >= end) { r = MBEDTLS_ERR_SSL_TIMEOUT; break; }
            if (plat_sock_wait(c->s, 200) < 0) { r = MBEDTLS_ERR_NET_RECV_FAILED; break; }
        }
    }
    if (r) {
        char e[120];
        mbedtls_strerror(r, e, sizeof e);
        if (!stop || !*stop) ESP_LOGE(TAG, "TLS handshake failed: -0x%04X %s", (unsigned)-r, e);
        tls_free(t);
        return false;
    }
    ESP_LOGD(TAG, "%s, %s", mbedtls_ssl_get_version(&t->ssl), mbedtls_ssl_get_ciphersuite(&t->ssl));
    c->tls = t;
    return true;
}

int conn_wait(shim_conn_t *c, int timeout_ms)
{
    if (c->tls) {
        plat_mutex_lock(&c->m);
        bool have = mbedtls_ssl_get_bytes_avail(&c->tls->ssl) > 0 || mbedtls_ssl_check_pending(&c->tls->ssl);
        plat_mutex_unlock(&c->m);
        if (have) return 1;   /* decrypted already: the socket may stay silent */
    }
    return plat_sock_wait(c->s, timeout_ms);
}

int conn_send_all(shim_conn_t *c, const void *buf, int len)
{
    if (!c->tls) return plat_sock_send_all(c->s, buf, len);
    const unsigned char *p = buf;
    int left = len;
    plat_mutex_lock(&c->m);
    while (left > 0) {
        int r = mbedtls_ssl_write(&c->tls->ssl, p, (size_t)left);
        if (r <= 0) break;   /* bio_send never asks to try again */
        p += r;
        left -= r;
    }
    plat_mutex_unlock(&c->m);
    return left ? -1 : len;
}

int conn_recv(shim_conn_t *c, void *buf, int len)
{
    if (!c->tls) return plat_sock_recv(c->s, buf, len);
    plat_mutex_lock(&c->m);
    int r = mbedtls_ssl_read(&c->tls->ssl, buf, (size_t)len);
    plat_mutex_unlock(&c->m);
    if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return CONN_AGAIN;
    if (r == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY) return 0;
    return r < 0 ? -1 : r;
}

void conn_shutdown(shim_conn_t *c) { plat_sock_shutdown(c->s); }

void conn_close(shim_conn_t *c)
{
    if (!c) return;
    tls_free(c->tls);
    plat_sock_close(c->s);
    plat_mutex_destroy(&c->m);
    free(c);
}
