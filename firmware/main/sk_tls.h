#pragma once
/* TLS for the Signal K connections: the certificate check (sk_pin.h) as the
   crt_bundle_attach function of esp_websocket_client and esp_http_client. */
#include <stdbool.h>
#include "esp_err.h"

/* May the connection go on with this certificate (SHA-256, 64 hex digits)?
   Called from the connecting task, during the handshake. */
typedef bool (*sk_tls_check_t)(const char *hex);
void sk_tls_init(sk_tls_check_t check);

esp_err_t sk_tls_attach(void *ssl_config);   /* mbedtls_ssl_config * */
