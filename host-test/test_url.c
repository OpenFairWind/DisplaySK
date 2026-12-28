/* gcc -Wall -Wextra -I../firmware/main test_url.c ../firmware/main/sk_url.c && ./a.out
   Signal K server address typed on the Settings screen. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sk_url.h"

static char host[SKU_HOST_MAX];
static int port;
static bool tls;

static sku_err_t P(const char *s) { return sk_url_parse(s, host, sizeof host, &port, &tls); }

static void ok_tls(const char *in, const char *h, int p, bool t)
{
    sku_err_t e = P(in);
    if (e != SKU_OK || strcmp(host, h) || port != p || tls != t) {
        printf("FAIL %s -> %d %s:%d (want %s:%d)\n", in, e, host, port, h, p);
        assert(0);
    }
    /* the saved form reads back the same */
    char addr[SKU_ADDR_MAX], h2[SKU_HOST_MAX];
    int p2;
    bool t2;
    sk_url_format(addr, sizeof addr, host, port, tls);
    assert(sk_url_parse(addr, h2, sizeof h2, &p2, &t2) == SKU_OK && !strcmp(h2, h) && p2 == p && t2 == t);
}
static void ok(const char *in, const char *h, int p) { ok_tls(in, h, p, false); }

int main(void)
{
    ok("192.168.1.113", "192.168.1.113", 3000);
    ok("192.168.1.113:3000", "192.168.1.113", 3000);
    ok("  signalk.local:3443  ", "signalk.local", 3443);
    ok("ws://192.168.1.113:3000/signalk/v1/stream?subscribe=none", "192.168.1.113", 3000);
    ok("WS://Boat-Server:3000", "Boat-Server", 3000);
    ok("ws://boat.local", "boat.local", 80);           /* a scheme without a port: its default */
    ok("http://10.10.10.1:8080/", "10.10.10.1", 8080);
    ok("ws://h:1/", "h", 1);
    ok("pi:65535", "pi", 65535);
    ok("pi/signalk", "pi", 3000);

    assert(P("") == SKU_EMPTY && host[0] == 0 && port == 0);
    assert(P("   ") == SKU_EMPTY);
    assert(P(NULL) == SKU_EMPTY);
    ok_tls("wss://demo.signalk.org/signalk/v1/stream", "demo.signalk.org", 443, true);
    ok_tls("HTTPS://demo.signalk.org", "demo.signalk.org", 443, true);
    ok_tls(" wss://192.168.1.113:3443 ", "192.168.1.113", 3443, true);
    ok_tls("https://pi:3000/admin/", "pi", 3000, true);
    assert(P("wss://") == SKU_HOST && !tls);
    assert(P("wss://pi:0") == SKU_PORT && !tls);
    assert(P("wsss://pi") == SKU_SCHEME && P("httpss://pi") == SKU_SCHEME);
    assert(P("tcp://pi:10110") == SKU_SCHEME);
    assert(P("ws://") == SKU_HOST);
    assert(P(":3000") == SKU_HOST);
    assert(P("my boat:3000") == SKU_HOST);
    assert(P("[fe80::1]:3000") == SKU_HOST);           /* IPv6 not supported */
    assert(P("-pi") == SKU_HOST && P("pi..local") == SKU_HOST && P(".pi") == SKU_HOST);
    assert(P("pi:") == SKU_PORT);
    assert(P("pi:0") == SKU_PORT);
    assert(P("pi:65536") == SKU_PORT);
    assert(P("pi:99999999999999999999") == SKU_PORT);
    assert(P("pi:30x0") == SKU_PORT);
    assert(P("pi:-1") == SKU_PORT);

    char longh[100];
    memset(longh, 'a', 64); longh[64] = 0;
    assert(P(longh) == SKU_HOST);                      /* host longer than 63 */
    longh[63] = 0;
    assert(P(longh) == SKU_OK && strlen(host) == 63);
    ok_tls("wss://aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa:65535", longh, 65535, true);
    char tiny[4];
    assert(sk_url_parse("pi.local", tiny, sizeof tiny, &port, &tls) == SKU_HOST);   /* never overflows */
    memset(longh, 'a', 99); longh[99] = 0;
    assert(P(longh) == SKU_TOO_LONG);

    assert(sk_url_is_name("signalk.local") && sk_url_is_name("pi") && sk_url_is_name("10-0") && sk_url_is_name("1a.2"));
    assert(!sk_url_is_name("192.168.1.113") && !sk_url_is_name(""));

    for (int e = SKU_OK; e <= SKU_TOO_LONG; e++) assert(sk_url_error_text((sku_err_t)e));

    /* display id */
    char id[SKU_ID_MAX];
    assert(sk_url_display_id("helm", id, sizeof id) == SKI_OK && !strcmp(id, "helm"));
    assert(sk_url_display_id("  Cockpit_2 ", id, sizeof id) == SKI_OK && !strcmp(id, "cockpit_2"));
    assert(sk_url_display_id("abcdefghijklmno", id, sizeof id) == SKI_OK && strlen(id) == 15);
    assert(sk_url_display_id("abcdefghijklmnop", id, sizeof id) == SKI_TOO_LONG && id[0] == 0);
    assert(sk_url_display_id("", id, sizeof id) == SKI_EMPTY);
    assert(sk_url_display_id("   ", id, sizeof id) == SKI_EMPTY);
    assert(sk_url_display_id(NULL, id, sizeof id) == SKI_EMPTY);
    assert(sk_url_display_id("my helm", id, sizeof id) == SKI_CHARS);
    assert(sk_url_display_id("helm-2", id, sizeof id) == SKI_CHARS);
    assert(sk_url_display_id("h\xc3\xa9lm", id, sizeof id) == SKI_CHARS);   /* UTF-8 */
    assert(sk_url_display_id("displays.x", id, sizeof id) == SKI_CHARS);
    assert(sk_url_display_id("announce", id, sizeof id) == SKI_RESERVED);
    assert(sk_url_display_id("ActiveScene", id, sizeof id) == SKI_RESERVED);
    assert(sk_url_display_id("all", id, sizeof id) == SKI_RESERVED);
    assert(sk_url_display_id("alls", id, sizeof id) == SKI_OK);
    assert(sk_url_display_id("helm", tiny, sizeof tiny) == SKI_TOO_LONG);    /* never overflows */
    for (int e = SKI_OK; e <= SKI_RESERVED; e++) assert(sk_url_id_error_text((ski_err_t)e));

    printf("sk_url tests passed\n");
    return 0;
}
