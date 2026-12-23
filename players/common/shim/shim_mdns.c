/*
 * mDNS browse for the player (mdns_query_async_* as the firmware calls it, a thread per search):
 * a PTR question for <service>.<proto>.local sent from two sockets, one bound
 * to 5353 in the mDNS group (answers sent to the group) and one on a random
 * port (legacy unicast answers, RFC 6762 6.7). PTR -> SRV -> A from every
 * section; a missing A is asked for. IPv4 only, as the firmware.
 * macOS and iOS ask the system's own mDNS service instead (shim_mdns_apple.c): iOS does not
 * let an app send multicast itself.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "mdns.h"
#include "plat.h"

#ifndef _WIN32
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#endif



esp_err_t mdns_init(void) { plat_init(); return ESP_OK; }

/* One search, blocking for timeout_ms at most. */
esp_err_t shim_mdns_browse(const char *service, const char *proto, uint32_t timeout_ms, size_t max, mdns_result_t **results);

#ifndef __APPLE__
static const char *TAG = "mdns";

#define MAXN 256
#define MAXI 16

typedef struct {
    char inst[MAXN];
    char target[MAXN];
    uint16_t port;
    bool has_srv;
} inst_t;
typedef struct { char host[MAXN]; uint32_t ip; } arec_t;

static void lower(char *s) { for (; *s; s++) if (*s >= 'A' && *s <= 'Z') *s += 32; }

/* Read a (possibly compressed) name at *off; advances *off past it. */
static bool read_name(const uint8_t *m, int len, int *off, char *out, int on)
{
    int o = *off, n = 0, jumps = 0;
    bool jumped = false;
    out[0] = 0;
    for (;;) {
        if (o >= len) return false;
        uint8_t l = m[o];
        if (l == 0) { o++; break; }
        if ((l & 0xC0) == 0xC0) {
            if (o + 1 >= len || ++jumps > 32) return false;
            int p = ((l & 0x3F) << 8) | m[o + 1];
            if (!jumped) *off = o + 2;
            jumped = true;
            o = p;
            continue;
        }
        if (o + 1 + l > len || n + l + 2 >= on) return false;
        if (n) out[n++] = '.';
        memcpy(out + n, m + o + 1, l);
        n += l;
        out[n] = 0;
        o += 1 + l;
    }
    if (!jumped) *off = o;
    lower(out);
    return true;
}

static int put_name(uint8_t *b, const char *name)
{
    int n = 0;
    while (*name) {
        const char *dot = strchr(name, '.');
        int l = dot ? (int)(dot - name) : (int)strlen(name);
        b[n++] = (uint8_t)l;
        memcpy(b + n, name, (size_t)l);
        n += l;
        name += l + (dot ? 1 : 0);
    }
    b[n++] = 0;
    return n;
}

static int build_query(uint8_t *b, const char *name, uint16_t type)
{
    memset(b, 0, 12);
    b[5] = 1;   /* one question */
    int n = 12 + put_name(b + 12, name);
    b[n++] = 0; b[n++] = (uint8_t)type;
    b[n++] = 0; b[n++] = 1;   /* IN */
    return n;
}

static void parse(const uint8_t *m, int len, const char *svc, inst_t *in, int *ni, arec_t *ar, int *na)
{
    if (len < 12 || !(m[2] & 0x80)) return;   /* answers only */
    int qd = m[4] << 8 | m[5];
    int rr = (m[6] << 8 | m[7]) + (m[8] << 8 | m[9]) + (m[10] << 8 | m[11]);
    int o = 12;
    char name[MAXN], rd[MAXN];
    for (int i = 0; i < qd; i++) {
        if (!read_name(m, len, &o, name, sizeof name)) return;
        o += 4;
    }
    for (int i = 0; i < rr; i++) {
        if (!read_name(m, len, &o, name, sizeof name) || o + 10 > len) return;
        uint16_t type = (uint16_t)(m[o] << 8 | m[o + 1]);
        uint16_t rdlen = (uint16_t)(m[o + 8] << 8 | m[o + 9]);
        o += 10;
        if (o + rdlen > len) return;
        int ro = o;
        if (type == 12 && !strcmp(name, svc)) {                          /* PTR */
            if (read_name(m, len, &ro, rd, sizeof rd)) {
                int k;
                for (k = 0; k < *ni && strcmp(in[k].inst, rd); k++) { }
                if (k == *ni && *ni < MAXI) { memset(&in[k], 0, sizeof in[k]); snprintf(in[k].inst, MAXN, "%s", rd); (*ni)++; }
            }
        } else if (type == 33 && rdlen > 6) {                            /* SRV */
            int k;
            for (k = 0; k < *ni && strcmp(in[k].inst, name); k++) { }
            if (k == *ni && *ni < MAXI && strstr(name, svc)) { memset(&in[k], 0, sizeof in[k]); snprintf(in[k].inst, MAXN, "%s", name); (*ni)++; }
            if (k < *ni) {
                in[k].port = (uint16_t)(m[ro + 4] << 8 | m[ro + 5]);
                ro += 6;
                if (read_name(m, len, &ro, in[k].target, MAXN)) in[k].has_srv = true;
            }
        } else if (type == 1 && rdlen == 4 && *na < MAXI) {              /* A */
            snprintf(ar[*na].host, MAXN, "%s", name);
            memcpy(&ar[*na].ip, m + ro, 4);
            (*na)++;
        }
        o += rdlen;
    }
}

static plat_sock_t udp(int port, bool group)
{
    plat_sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == PLAT_BAD_SOCK) return s;
    int one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof one);
#ifdef SO_REUSEPORT
    setsockopt(s, SOL_SOCKET, SO_REUSEPORT, (const char *)&one, sizeof one);
#endif
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) { plat_sock_close(s); return PLAT_BAD_SOCK; }
    if (group) {
        struct ip_mreq mr;
        mr.imr_multiaddr.s_addr = inet_addr("224.0.0.251");
        mr.imr_interface.s_addr = htonl(INADDR_ANY);
        setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, (const char *)&mr, sizeof mr);
    }
    unsigned char ttl = 255;
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, (const char *)&ttl, sizeof ttl);
    return s;
}

/* Send on every IPv4 interface that can multicast (the default one on Windows). */
static void send_all_ifs(plat_sock_t s, const uint8_t *q, int n)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof to);
    to.sin_family = AF_INET;
    to.sin_port = htons(5353);
    to.sin_addr.s_addr = inet_addr("224.0.0.251");
#ifndef _WIN32
    struct ifaddrs *ifs = NULL;
    int sent = 0;
    if (getifaddrs(&ifs) == 0) {
        for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
            if ((i->ifa_flags & IFF_LOOPBACK) || !(i->ifa_flags & IFF_UP) || !(i->ifa_flags & IFF_MULTICAST)) continue;
            struct in_addr ia = ((struct sockaddr_in *)i->ifa_addr)->sin_addr;
            setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, (const char *)&ia, sizeof ia);
            if (sendto(s, (const char *)q, n, 0, (struct sockaddr *)&to, sizeof to) > 0) sent++;
        }
        freeifaddrs(ifs);
    }
    if (sent) return;
#endif
    sendto(s, (const char *)q, n, 0, (struct sockaddr *)&to, sizeof to);
}

esp_err_t shim_mdns_browse(const char *service, const char *proto, uint32_t timeout_ms, size_t max,
                           mdns_result_t **results)
{
    *results = NULL;
    char svc[MAXN];
    snprintf(svc, sizeof svc, "%s.%s.local", service, proto);
    lower(svc);
    plat_sock_t sg = udp(5353, true), su = udp(0, false);
    if (sg == PLAT_BAD_SOCK && su == PLAT_BAD_SOCK) return ESP_FAIL;
    uint8_t q[512], m[9000];
    int qn = build_query(q, svc, 12);
    if (sg != PLAT_BAD_SOCK) send_all_ifs(sg, q, qn);
    if (su != PLAT_BAD_SOCK) send_all_ifs(su, q, qn);

    inst_t in[MAXI];   /* on the stack (about 13 KB): two searches run at once */
    arec_t ar[MAXI];
    int ni = 0, na = 0;
    int64_t start = plat_mono_us(), end = start + (int64_t)timeout_ms * 1000, asked_a = 0;
    for (;;) {
        int64_t now = plat_mono_us();
        if (now >= end) break;
        /* complete? (an instance with SRV and A) - wait a little for more, then stop */
        int complete = 0;
        for (int k = 0; k < ni; k++) {
            if (!in[k].has_srv) continue;
            for (int a = 0; a < na; a++) if (!strcmp(ar[a].host, in[k].target)) { complete++; break; }
        }
        if (complete >= (int)max || (complete && now - start > 700000)) break;
        /* an SRV whose address did not come along: ask for it once */
        if (!asked_a && ni && now - start > 400000) {
            for (int k = 0; k < ni; k++) {
                if (!in[k].has_srv) continue;
                int qa = build_query(q, in[k].target, 1);
                if (sg != PLAT_BAD_SOCK) send_all_ifs(sg, q, qa);
                if (su != PLAT_BAD_SOCK) send_all_ifs(su, q, qa);
            }
            asked_a = now;
        }
        plat_sock_t ss[2] = { sg, su };
        for (int k = 0; k < 2; k++) {
            if (ss[k] == PLAT_BAD_SOCK) continue;
            if (plat_sock_wait(ss[k], 50) != 1) continue;
            int r = (int)recv(ss[k], (char *)m, sizeof m, 0);
            if (r > 0) parse(m, r, svc, in, &ni, ar, &na);
        }
    }
    if (sg != PLAT_BAD_SOCK) plat_sock_close(sg);
    if (su != PLAT_BAD_SOCK) plat_sock_close(su);

    mdns_result_t *head = NULL, **tail = &head;
    for (int k = 0; k < ni && max; k++) {
        if (!in[k].has_srv) continue;
        mdns_result_t *r = calloc(1, sizeof *r);
        if (!r) break;
        r->port = in[k].port;
        r->instance_name = strdup(in[k].inst);
        r->hostname = strdup(in[k].target);
        mdns_ip_addr_t **at = &r->addr;
        for (int a = 0; a < na; a++) {
            if (strcmp(ar[a].host, in[k].target)) continue;
            mdns_ip_addr_t *ip = calloc(1, sizeof *ip);
            if (!ip) break;
            ip->addr.type = ESP_IPADDR_TYPE_V4;
            ip->addr.u_addr.ip4.addr = ar[a].ip;
            *at = ip;
            at = &ip->next;
        }
        *tail = r;
        tail = &r->next;
        max--;
    }
    *results = head;
    ESP_LOGD(TAG, "%s: %d instance(s), %d address record(s)", svc, ni, na);
    return head ? ESP_OK : ESP_ERR_NOT_FOUND;
}

#endif   /* !__APPLE__ */

struct mdns_search_once_s {
    char service[64], proto[16];
    uint32_t timeout_ms;
    size_t max;
    plat_thread_t th;
    bool joined;
    mdns_result_t *results;
};

static void search_thread(void *arg)
{
    mdns_search_once_t *q = arg;
    shim_mdns_browse(q->service, q->proto, q->timeout_ms, q->max, &q->results);
}

mdns_search_once_t *mdns_query_async_new(const char *name, const char *service, const char *proto, uint16_t type,
                                         uint32_t timeout_ms, size_t max, void *notifier)
{
    (void)name; (void)notifier;
    mdns_search_once_t *q = type == MDNS_TYPE_PTR ? calloc(1, sizeof *q) : NULL;
    if (!q) return NULL;
    snprintf(q->service, sizeof q->service, "%s", service);
    snprintf(q->proto, sizeof q->proto, "%s", proto);
    q->timeout_ms = timeout_ms;
    q->max = max;
    if (!plat_thread_start(&q->th, search_thread, q)) { free(q); return NULL; }
    return q;
}

/* shim_mdns_browse() ends by itself after its own timeout: join instead of a timed wait. */
bool mdns_query_async_get_results(mdns_search_once_t *q, uint32_t timeout_ms, mdns_result_t **results, uint8_t *num)
{
    (void)timeout_ms;
    if (!q->joined) plat_thread_join(q->th);
    q->joined = true;
    *results = q->results;
    q->results = NULL;
    if (num) for (mdns_result_t *r = (*num = 0, *results); r; r = r->next) (*num)++;
    return true;
}

esp_err_t mdns_query_async_delete(mdns_search_once_t *q)
{
    if (!q->joined) plat_thread_join(q->th);
    mdns_query_results_free(q->results);
    free(q);
    return ESP_OK;
}

void mdns_query_results_free(mdns_result_t *r)
{
    while (r) {
        mdns_result_t *n = r->next;
        for (mdns_ip_addr_t *a = r->addr; a; ) { mdns_ip_addr_t *an = a->next; free(a); a = an; }
        free(r->instance_name);
        free(r->hostname);
        free(r);
        r = n;
    }
}
