#pragma once
/* One TCP connection, plain or TLS (mbedTLS 3.6, as in ESP-IDF 5.5), for shim_ws.c and shim_http.c.
   One thread receives while others send; a lock inside covers the TLS state. */
#include <stdbool.h>
#include "esp_err.h"
#include "plat.h"

typedef struct shim_conn shim_conn_t;
typedef esp_err_t (*shim_attach_t)(void *ssl_config);   /* crt_bundle_attach: sets the certificate check */

/* TCP connect; NULL on failure. */
shim_conn_t *conn_open(const char *host, int port, int timeout_ms);
/* TLS handshake on an open connection; *stop (may be NULL) ends it early. Without attach every
   certificate is refused. name: sent to the server (SNI) and checked, unless attach ignores that; NULL: neither. */
bool conn_start_tls(shim_conn_t *c, shim_attach_t attach, const char *name, int timeout_ms, const volatile bool *stop);
int conn_wait(shim_conn_t *c, int timeout_ms);            /* as plat_sock_wait */
int conn_send_all(shim_conn_t *c, const void *buf, int len);   /* len, or -1 */
#define CONN_AGAIN (-2)
int conn_recv(shim_conn_t *c, void *buf, int len);        /* bytes; 0 = closed; -1 = error; CONN_AGAIN = part of a TLS record */
void conn_shutdown(shim_conn_t *c);                       /* wakes a blocked thread; the connection stays allocated */
void conn_close(shim_conn_t *c);

/* scheme://host[:port][/path]; [v6] in brackets. *tls for the scheme with an s (default port 443, else 80). */
bool conn_parse_url(const char *url, const char *plain_scheme, bool *tls, char *host, int hn, int *port, char *path, int pn);
