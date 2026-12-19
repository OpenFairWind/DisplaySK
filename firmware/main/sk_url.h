#pragma once
/* Signal K server address typed by the user (pure logic, host-tested).

   Accepted forms, spaces around them ignored:
     host                      port 3000 (the Signal K default)
     host:port
     ws://host[:port][/path]   http:// too; port 80 when none is given; the path is ignored
   host is a name or an IPv4 address. wss:// and https:// are refused: the
   firmware has no TLS. */
#include <stddef.h>

#define SKU_HOST_MAX 64    /* 63 + NUL */
#define SKU_TEXT_MAX 96    /* longest text accepted from the user, NUL included */
#define SKU_DEFAULT_PORT 3000

typedef enum {
    SKU_OK,
    SKU_EMPTY,     /* nothing typed: means "find the server by mDNS" */
    SKU_TLS,       /* wss:// or https:// */
    SKU_SCHEME,    /* another scheme (ftp://, tcp://...) */
    SKU_HOST,      /* missing, too long or with characters a host name cannot have */
    SKU_PORT,      /* not a number from 1 to 65535 */
    SKU_TOO_LONG,
} sku_err_t;

/* Read a server address. On SKU_OK host holds the host and *port the port. */
sku_err_t sk_url_parse(const char *in, char *host, size_t hn, int *port);

/* One short line for the Settings screen. */
const char *sk_url_error_text(sku_err_t e);
