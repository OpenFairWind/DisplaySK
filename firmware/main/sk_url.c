/* Signal K server address typed by the user: see sk_url.h. */
#include "sk_url.h"

#include <ctype.h>
#include <stdbool.h>
#include <string.h>

/* case-insensitive "does s start with p" */
static bool starts_with(const char *s, size_t n, const char *p)
{
    size_t pl = strlen(p);
    if (n < pl) return false;
    for (size_t i = 0; i < pl; i++) {
        if (tolower((unsigned char)s[i]) != p[i]) return false;
    }
    return true;
}

sku_err_t sk_url_parse(const char *in, char *host, size_t hn, int *port)
{
    if (hn) host[0] = 0;
    *port = 0;
    if (!in) return SKU_EMPTY;
    while (isspace((unsigned char)*in)) in++;
    size_t n = strlen(in);
    while (n && isspace((unsigned char)in[n - 1])) n--;
    if (n == 0) return SKU_EMPTY;
    if (n >= SKU_TEXT_MAX) return SKU_TOO_LONG;

    const char *s = in, *end = in + n;
    int def_port = SKU_DEFAULT_PORT;
    const char *sep = NULL;
    for (const char *p = s; p + 2 < end; p++) {
        if (p[0] == ':' && p[1] == '/' && p[2] == '/') { sep = p; break; }
        if (p[0] == '/') break;
    }
    if (sep) {
        size_t sl = (size_t)(sep - s);
        if ((sl == 3 && starts_with(s, sl, "wss")) || (sl == 5 && starts_with(s, sl, "https"))) return SKU_TLS;
        if (!((sl == 2 && starts_with(s, sl, "ws")) || (sl == 4 && starts_with(s, sl, "http")))) return SKU_SCHEME;
        s = sep + 3;
        def_port = 80;
    }

    /* host: up to ':' or the path */
    const char *h = s;
    while (s < end && *s != ':' && *s != '/' && *s != '?') s++;
    size_t hl = (size_t)(s - h);
    if (hl == 0 || hl >= SKU_HOST_MAX || hl >= hn) return SKU_HOST;
    if (h[0] == '-' || h[0] == '.' || h[hl - 1] == '-') return SKU_HOST;
    for (size_t i = 0; i < hl; i++) {
        unsigned char ch = (unsigned char)h[i];
        if (!isalnum(ch) && ch != '-' && ch != '.') return SKU_HOST;
        if (ch == '.' && i + 1 < hl && h[i + 1] == '.') return SKU_HOST;
    }

    long p = def_port;
    if (s < end && *s == ':') {
        s++;
        if (s >= end || !isdigit((unsigned char)*s)) return SKU_PORT;
        p = 0;
        while (s < end && isdigit((unsigned char)*s)) {
            p = p * 10 + (*s - '0');
            if (p > 65535) return SKU_PORT;
            s++;
        }
        if (p < 1) return SKU_PORT;
    }
    if (s < end && *s != '/' && *s != '?') return SKU_PORT;   /* "host:3000x" */

    memcpy(host, h, hl);
    host[hl] = 0;
    *port = (int)p;
    return SKU_OK;
}

const char *sk_url_error_text(sku_err_t e)
{
    switch (e) {
    case SKU_OK:       return "";
    case SKU_EMPTY:    return "No server: it is found by mDNS";
    case SKU_TLS:      return "wss:// and https:// are not supported: use ws:// (no TLS)";
    case SKU_SCHEME:   return "Use host:port or ws://host:port";
    case SKU_HOST:     return "Not a valid host name or IP address";
    case SKU_PORT:     return "The port is a number from 1 to 65535";
    case SKU_TOO_LONG: return "Too long";
    }
    return "";
}
