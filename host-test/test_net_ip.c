/* gcc -Wall -Wextra -I../firmware/main test_net_ip.c ../firmware/main/net_ip.c && ./a.out
   DHCP or a fixed address, typed on the Settings screen. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "net_ip.h"

static net_ip_t r;
static nip_err_t C(const char *ip, const char *mask, const char *gw, const char *dns)
{
    net_ip_t a = { .fixed = true };
    snprintf(a.ip, sizeof a.ip, "%s", ip); snprintf(a.mask, sizeof a.mask, "%s", mask);
    snprintf(a.gw, sizeof a.gw, "%s", gw); snprintf(a.dns, sizeof a.dns, "%s", dns);
    memset(&r, 0x55, sizeof r);
    return nip_check(&a, &r);
}

int main(void)
{
    uint32_t v;
    assert(nip_parse("192.168.1.50", &v) && v == 0xC0A80132u);
    assert(nip_parse("  10.0.0.1 ", &v) && v == 0x0A000001u);
    const char *bad[] = { "", " ", "1.2.3", "1.2.3.", "1.2.3.4.", "1.2.3.4.5", "256.1.1.1", "1..2.3", "a.b.c.d", "1.2.3.4x", "-1.2.3.4", "0001.2.3.4", "1 .2.3.4", "99999999999.1.1.1" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) assert(!nip_parse(bad[i], &v));

    assert(C("192.168.1.50", "255.255.255.0", "192.168.1.1", "8.8.8.8") == NIP_OK && r.fixed);
    assert(!strcmp(r.ip, "192.168.1.50") && !strcmp(r.mask, "255.255.255.0") && !strcmp(r.gw, "192.168.1.1") && !strcmp(r.dns, "8.8.8.8"));
    assert(C(" 192.168.01.050", "", "", " ") == NIP_OK);        /* tidied; the usual mask; no gateway, no DNS */
    assert(!strcmp(r.ip, "192.168.1.50") && !strcmp(r.mask, "255.255.255.0") && !r.gw[0] && !r.dns[0]);
    assert(C("10.1.2.3", "255.0.0.0", "10.200.0.1", "") == NIP_OK);
    assert(C("10.0.0.1", "255.255.255.252", "10.0.0.2", "") == NIP_OK);

    assert(C("", "", "", "") == NIP_IP);
    assert(C("0.1.2.3", "", "", "") == NIP_IP_RESERVED && C("127.0.0.1", "", "", "") == NIP_IP_RESERVED);
    assert(C("224.0.0.251", "", "", "") == NIP_IP_RESERVED && C("255.255.255.255", "", "", "") == NIP_IP_RESERVED);
    assert(C("192.168.1.0", "", "", "") == NIP_IP_EDGE && C("192.168.1.255", "", "", "") == NIP_IP_EDGE);
    assert(C("192.168.0.255", "255.255.254.0", "", "") == NIP_OK);   /* in the middle of a /23 */
    const char *masks[] = { "0.0.0.0", "255.0.255.0", "0.0.0.255", "255.255.255.255", "255.255.255.254", "255.255.255.1", "24", "/24" };
    for (size_t i = 0; i < sizeof masks / sizeof *masks; i++) assert(C("192.168.1.50", masks[i], "", "") == NIP_MASK);
    assert(C("192.168.1.50", "", "router", "") == NIP_GW && C("192.168.1.50", "", "192.168.2.1", "") == NIP_GW_OUTSIDE);
    assert(C("192.168.1.50", "", "192.168.1.255", "") == NIP_GW_OUTSIDE && C("192.168.1.50", "", "192.168.1.50", "") == NIP_GW_SELF);
    assert(C("192.168.1.50", "", "", "1.1.1") == NIP_DNS && C("192.168.1.50", "", "", "0.0.0.0") == NIP_DNS);

    net_ip_t d = { .fixed = false, .ip = "rubbish" };
    assert(nip_check(&d, &r) == NIP_OK && !r.fixed && !r.ip[0]);

    /* NVS and back */
    char s[NIP_SAVED_MAX];
    net_ip_t b;
    assert(C("192.168.100.150", "255.255.255.128", "192.168.100.129", "192.168.100.130") == NIP_OK);
    nip_save(&r, s, sizeof s);
    nip_load(s, &b);
    assert(!memcmp(&b, &r, sizeof b));
    assert(C("192.168.1.50", "", "", "") == NIP_OK);
    nip_save(&r, s, sizeof s);
    assert(!strcmp(s, "192.168.1.50/255.255.255.0//"));
    nip_load(s, &b);
    assert(!memcmp(&b, &r, sizeof b));
    nip_save(&d, s, sizeof s);
    assert(!s[0]);
    const char *junk[] = { "", "/", "///", "////", "192.168.1.50", "192.168.1.50/255.255.255.0/", "1.2.3.4/255.255.255.0///", "192.168.1.0/255.255.255.0//",
                           "192.168.1.50/255.255.255.0/9.9.9.9/", "11111111111111111111111111/255.255.255.0//" };
    for (size_t i = 0; i < sizeof junk / sizeof *junk; i++) { nip_load(junk[i], &b); assert(!b.fixed && !b.ip[0]); }

    for (int e = NIP_IP; e <= NIP_NOT_SAVED; e++) assert(nip_error_text((nip_err_t)e)[0]);
    assert(nip_error_field(NIP_IP_EDGE) == 0 && nip_error_field(NIP_MASK) == 1 && nip_error_field(NIP_GW_SELF) == 2 && nip_error_field(NIP_DNS) == 3 && nip_error_field(NIP_NOT_SAVED) == -1);
    puts("net_ip tests passed");
    return 0;
}
