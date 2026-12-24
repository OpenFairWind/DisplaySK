/*
 * mDNS browse on macOS and iOS through the system's DNS-SD service (dns_sd.h): browse, then
 * resolve each instance, then its IPv4 address. On iOS an app may not send multicast without a
 * special entitlement, but may use this for the services its Info.plist lists (NSBonjourServices).
 */
#include <dns_sd.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "mdns.h"
#include "plat.h"

static const char *TAG = "mdns";

#define MAXI 16

typedef struct {
    DNSServiceRef ref;            /* the resolve, then the address query, of this instance */
    char name[256];
    char *host;                   /* target host, from the resolve */
    uint16_t port;                /* host order */
    uint32_t ifindex, ip[4];      /* network order */
    int nip;
    bool ask_ip, done;
} inst_t;
typedef struct { inst_t in[MAXI]; int n; } search_t;

esp_err_t shim_mdns_browse(const char *service, const char *proto, uint32_t timeout_ms, size_t max, mdns_result_t **results);

static void on_addr(DNSServiceRef r, DNSServiceFlags f, uint32_t ifi, DNSServiceErrorType e, const char *host,
                    const struct sockaddr *a, uint32_t ttl, void *ctx)
{
    (void)r; (void)f; (void)ifi; (void)host; (void)ttl;
    inst_t *i = ctx;
    if (e != kDNSServiceErr_NoError || !(f & kDNSServiceFlagsAdd) || !a || a->sa_family != AF_INET || i->nip == 4) return;
    i->ip[i->nip++] = ((const struct sockaddr_in *)a)->sin_addr.s_addr;
    if (!(f & kDNSServiceFlagsMoreComing)) i->done = true;
}

static void on_resolve(DNSServiceRef r, DNSServiceFlags f, uint32_t ifi, DNSServiceErrorType e, const char *full,
                       const char *host, uint16_t port, uint16_t tl, const unsigned char *txt, void *ctx)
{
    (void)r; (void)f; (void)full; (void)tl; (void)txt;
    inst_t *i = ctx;
    if (e != kDNSServiceErr_NoError || i->host) return;
    i->host = strdup(host);
    i->port = ntohs(port);
    i->ifindex = ifi;
    i->ask_ip = i->host != NULL;  /* asked in the loop: this reference is still in use here */
}

static void on_browse(DNSServiceRef r, DNSServiceFlags f, uint32_t ifi, DNSServiceErrorType e, const char *name,
                      const char *type, const char *domain, void *ctx)
{
    (void)r;
    search_t *s = ctx;
    if (e != kDNSServiceErr_NoError || !(f & kDNSServiceFlagsAdd) || s->n == MAXI) return;
    for (int k = 0; k < s->n; k++) if (!strcmp(s->in[k].name, name)) return;   /* the same one on another interface */
    inst_t *i = &s->in[s->n];
    snprintf(i->name, sizeof i->name, "%s", name);
    if (DNSServiceResolve(&i->ref, 0, ifi, name, type, domain, on_resolve, i) == kDNSServiceErr_NoError) s->n++;
}

static void poll_ref(DNSServiceRef ref, int ms)
{
    if (ref && plat_sock_wait(DNSServiceRefSockFD(ref), ms) == 1) DNSServiceProcessResult(ref);
}

esp_err_t shim_mdns_browse(const char *service, const char *proto, uint32_t timeout_ms, size_t max, mdns_result_t **results)
{
    *results = NULL;
    char type[96];
    snprintf(type, sizeof type, "%s.%s", service, proto);
    search_t *s = calloc(1, sizeof *s);
    if (!s) return ESP_ERR_NO_MEM;
    DNSServiceRef br = NULL;
    DNSServiceErrorType e = DNSServiceBrowse(&br, 0, kDNSServiceInterfaceIndexAny, type, NULL, on_browse, s);
    if (e != kDNSServiceErr_NoError) {   /* iOS: -65555 = the service is not in NSBonjourServices, or access was denied */
        ESP_LOGW(TAG, "%s: browse failed (%d)", type, (int)e);
        free(s);
        return ESP_FAIL;
    }
    int64_t start = plat_mono_us(), end = start + (int64_t)timeout_ms * 1000;
    for (int64_t now = start; now < end; now = plat_mono_us()) {
        int complete = 0;
        for (int k = 0; k < s->n; k++) complete += s->in[k].done;
        /* enough, or all that answered in the first 0.7 s */
        if (complete >= (int)max || (complete && now - start > 700000)) break;
        poll_ref(br, 50);
        for (int k = 0; k < s->n; k++) {
            inst_t *i = &s->in[k];
            if (i->done) continue;
            if (i->ask_ip) {
                i->ask_ip = false;
                DNSServiceRefDeallocate(i->ref);
                i->ref = NULL;
                if (DNSServiceGetAddrInfo(&i->ref, 0, i->ifindex, kDNSServiceProtocol_IPv4, i->host, on_addr, i) != kDNSServiceErr_NoError) i->ref = NULL;
            }
            poll_ref(i->ref, 20);
        }
    }
    DNSServiceRefDeallocate(br);

    mdns_result_t *head = NULL, **tail = &head;
    for (int k = 0; k < s->n; k++) {
        inst_t *i = &s->in[k];
        if (i->ref) DNSServiceRefDeallocate(i->ref);
        mdns_result_t *r = i->host && i->nip && max ? calloc(1, sizeof *r) : NULL;
        if (r) {
            r->port = i->port;
            r->instance_name = strdup(i->name);
            r->hostname = i->host;
            i->host = NULL;
            mdns_ip_addr_t **at = &r->addr;
            for (int a = 0; a < i->nip; a++) {
                mdns_ip_addr_t *ip = calloc(1, sizeof *ip);
                if (!ip) break;
                ip->addr.type = ESP_IPADDR_TYPE_V4;
                ip->addr.u_addr.ip4.addr = i->ip[a];
                *at = ip;
                at = &ip->next;
            }
            *tail = r;
            tail = &r->next;
            max--;
        }
        free(i->host);
    }
    ESP_LOGD(TAG, "%s: %d instance(s)", type, s->n);
    free(s);
    *results = head;
    return head ? ESP_OK : ESP_ERR_NOT_FOUND;
}
