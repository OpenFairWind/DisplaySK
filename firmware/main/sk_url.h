#pragma once
/* Signal K server address and display id typed by the user (pure logic, host-tested).

   Accepted forms, spaces around them ignored:
     host                      port 3000 (the Signal K default)
     host:port
     ws://host[:port][/path]   http:// too; port 80 when none is given; the path is ignored
     wss://host[:port][/path]  https:// too: TLS; port 443 when none is given
   host is a name or an IPv4 address. */
#include <stdbool.h>
#include <stddef.h>

#define SKU_HOST_MAX 64    /* 63 + NUL */
#define SKU_TEXT_MAX 96    /* longest text accepted from the user, NUL included */
#define SKU_DEFAULT_PORT 3000
#define SKU_ADDR_MAX (SKU_HOST_MAX + 14)   /* "wss://" host ":65535" + NUL */

typedef enum {
    SKU_OK,
    SKU_EMPTY,     /* nothing typed: means "find the server by mDNS" */
    SKU_SCHEME,    /* another scheme (ftp://, tcp://...) */
    SKU_HOST,      /* missing, too long or with characters a host name cannot have */
    SKU_PORT,      /* not a number from 1 to 65535 */
    SKU_TOO_LONG,
} sku_err_t;

/* Read a server address. On SKU_OK host holds the host, *port the port and *tls
   whether the connection uses TLS. */
sku_err_t sk_url_parse(const char *in, char *host, size_t hn, int *port, bool *tls);
/* The short form sk_url_parse() reads back: "host:port", or "wss://host:port" with TLS. */
void sk_url_format(char *out, size_t n, const char *host, int port, bool tls);
/* A name, not an IPv4 address: TLS sends the server its name (SNI), which may not be an address. */
bool sk_url_is_name(const char *host);

/* One short line for the Settings screen. */
const char *sk_url_error_text(sku_err_t e);

/* Display id typed on the Settings screen or sent by the editor (rename):
   ^[a-z0-9_]{1,15}$ and not a reserved id (announce, list, scene, scenes,
   activescene, all: they would clash with the plugin's displays.* paths).
   Spaces around it are ignored and A-Z become a-z. Same rule as index.js,
   app.js and remote.js (CLAUDE.md 4.4). */
#define SKU_ID_MAX 16      /* 15 + NUL */

typedef enum {
    SKI_OK,
    SKI_EMPTY,     /* nothing typed: means "the firmware's own id" */
    SKI_CHARS,     /* a character other than a-z, 0-9 and _ */
    SKI_TOO_LONG,  /* more than 15 characters */
    SKI_RESERVED,
} ski_err_t;

/* On SKI_OK out (at least SKU_ID_MAX bytes) holds the id. */
ski_err_t sk_url_display_id(const char *in, char *out, size_t n);
const char *sk_url_id_error_text(ski_err_t e);
