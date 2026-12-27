#include "net_ip.h"

#include <stdio.h>
#include <string.h>

bool nip_parse(const char *s, uint32_t *out)
{
    uint32_t v = 0;
    while (*s == ' ') s++;
    for (int i = 0; i < 4; i++) {
        unsigned n = 0;
        int digits = 0;
        while (*s >= '0' && *s <= '9') {
            n = n * 10 + (unsigned)(*s++ - '0');
            if (++digits > 3) return false;
        }
        if (!digits || n > 255) return false;
        v = v << 8 | n;
        if (i < 3 && *s++ != '.') return false;
    }
    while (*s == ' ') s++;
    if (*s) return false;
    *out = v;
    return true;
}

static void put(uint32_t v, char out[NIP_MAX])
{
    snprintf(out, NIP_MAX, "%u.%u.%u.%u", (unsigned)(v >> 24), (unsigned)(v >> 16 & 255), (unsigned)(v >> 8 & 255), (unsigned)(v & 255));
}

static bool empty(const char *s) { return s[strspn(s, " ")] == 0; }
static bool reserved(uint32_t v) { return v >> 24 == 0 || v >> 24 == 127 || v >> 24 >= 224; }

nip_err_t nip_check(const net_ip_t *in, net_ip_t *out)
{
    net_ip_t r;
    memset(&r, 0, sizeof r);
    if (in->fixed) {
        uint32_t ip, mask = 0xffffff00u, gw, dns;
        if (!nip_parse(in->ip, &ip)) return NIP_IP;
        if (reserved(ip)) return NIP_IP_RESERVED;
        if (!empty(in->mask) && !nip_parse(in->mask, &mask)) return NIP_MASK;
        const uint32_t host = ~mask;
        if ((host & (host + 1)) || mask == 0 || host < 3) return NIP_MASK;   /* ones, then zeros; at least two hosts */
        if ((ip & host) == 0 || (ip & host) == host) return NIP_IP_EDGE;
        r.fixed = true;
        put(ip, r.ip);
        put(mask, r.mask);
        if (!empty(in->gw)) {
            if (!nip_parse(in->gw, &gw) || reserved(gw)) return NIP_GW;
            if ((gw & mask) != (ip & mask) || (gw & host) == 0 || (gw & host) == host) return NIP_GW_OUTSIDE;
            if (gw == ip) return NIP_GW_SELF;
            put(gw, r.gw);
        }
        if (!empty(in->dns)) {
            if (!nip_parse(in->dns, &dns) || reserved(dns)) return NIP_DNS;
            put(dns, r.dns);
        }
    }
    *out = r;
    return NIP_OK;
}

void nip_save(const net_ip_t *a, char *out, size_t n)
{
    if (a->fixed) snprintf(out, n, "%s/%s/%s/%s", a->ip, a->mask, a->gw, a->dns);
    else if (n) out[0] = 0;
}

void nip_load(const char *saved, net_ip_t *out)
{
    net_ip_t t;
    memset(&t, 0, sizeof t);
    t.fixed = true;
    char *f[4] = { t.ip, t.mask, t.gw, t.dns };
    for (int i = 0; i < 4; i++) {
        const size_t len = strcspn(saved, "/");
        const bool last = i == 3;
        if (len >= NIP_MAX || (saved[len] == 0) != last) goto dhcp;
        memcpy(f[i], saved, len);
        saved += len + !last;
    }
    if (nip_check(&t, out) == NIP_OK) return;
dhcp:
    memset(out, 0, sizeof *out);
}

const char *nip_error_text(nip_err_t e)
{
    switch (e) {
    case NIP_OK:          return "";
    case NIP_IP:          return "IP address: four numbers from 0 to 255, e.g. 192.168.1.50";
    case NIP_IP_RESERVED: return "This IP address cannot be used by a display";
    case NIP_IP_EDGE:     return "This is the first or last address of the network: choose one in between";
    case NIP_IP_TAKEN:    return "The display's other interface has this IP address: each needs its own";
    case NIP_MASK:        return "Network mask: e.g. 255.255.255.0";
    case NIP_GW:          return "Gateway: an address like 192.168.1.1, or empty";
    case NIP_GW_OUTSIDE:  return "The gateway is not in the display's network (IP address and mask)";
    case NIP_GW_SELF:     return "The gateway is the router's address, not the display's own";
    case NIP_DNS:         return "DNS: an address like 192.168.1.1, or empty";
    case NIP_UNAVAILABLE: return "The address cannot be set here";
    case NIP_NOT_SAVED:   return "Not saved: the address is lost at the next restart";
    }
    return "";
}

int nip_error_field(nip_err_t e)
{
    switch (e) {
    case NIP_IP: case NIP_IP_RESERVED: case NIP_IP_EDGE: case NIP_IP_TAKEN: return 0;
    case NIP_MASK: return 1;
    case NIP_GW: case NIP_GW_OUTSIDE: case NIP_GW_SELF: return 2;
    case NIP_DNS: return 3;
    default: return -1;
    }
}
