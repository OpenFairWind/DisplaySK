/* The certificate check of the Signal K TLS connections: see sk_tls.h. */
#include "sk_tls.h"

#include "mbedtls/sha256.h"
#include "mbedtls/ssl.h"
#include "sk_pin.h"

static sk_tls_check_t s_check;

void sk_tls_init(sk_tls_check_t check) { s_check = check; }

/* Replaces the authority, name and date checks, which a self-signed
   certificate for "localhost" can never pass, by the comparison with the
   pinned one. mbedTLS still checks that the server owns its private key. */
static int verify(void *ctx, mbedtls_x509_crt *crt, int depth, uint32_t *flags)
{
    (void)ctx;
    *flags = 0;
    if (depth != 0) return 0;   /* the rest of a chain: the server's own certificate decides */
    unsigned char sha[32];
    char hex[SKP_HEX];
    bool ok = mbedtls_sha256(crt->raw.p, crt->raw.len, sha, 0) == 0;
    if (ok) {
        sk_pin_hex(sha, hex);
        ok = s_check && s_check(hex);
    }
    if (!ok) *flags = MBEDTLS_X509_BADCERT_NOT_TRUSTED;
    return 0;
}

esp_err_t sk_tls_attach(void *ssl_config)
{
    /* without a CA list mbedTLS stops before it calls verify(): give it an empty one */
    static mbedtls_x509_crt none;
    mbedtls_ssl_config *conf = ssl_config;
    mbedtls_ssl_conf_authmode(conf, MBEDTLS_SSL_VERIFY_REQUIRED);
    mbedtls_ssl_conf_ca_chain(conf, &none, NULL);
    mbedtls_ssl_conf_verify(conf, verify, NULL);
    return ESP_OK;
}
