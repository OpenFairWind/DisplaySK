/* Announces one Signal K server by mDNS from inside an Android emulator, whose network is its
 * own: nothing reaches the computer's one (mdns-android.sh).
 *   mdns-responder <service, for example _signalk-ws> <address> <port>
 */
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

static int name(unsigned char *b, const char *n)
{
    int k = 0;
    while (*n) {
        int l = (int)strcspn(n, ".");
        b[k++] = (unsigned char)l;
        memcpy(b + k, n, (size_t)l);
        k += l;
        n += l + (n[l] == '.');
    }
    b[k++] = 0;
    return k;
}

static int rr(unsigned char *b, const char *n, int type, const unsigned char *d, int len)
{
    int k = name(b, n);
    const unsigned char h[10] = { 0, (unsigned char)type, 0, 1, 0, 0, 0, 120, 0, (unsigned char)len };
    memcpy(b + k, h, 10);
    memcpy(b + k + 10, d, (size_t)len);
    return k + 10 + len;
}

int main(int c, char **v)
{
    if (c != 4) return 2;
    char svc[80], inst[90];
    snprintf(svc, sizeof svc, "%s._tcp.local", v[1]);
    snprintf(inst, sizeof inst, "boat.%s", svc);
    unsigned char key[90], a[600] = { 0, 0, 0x84, 0, 0, 0, 0, 3 }, d[120], q[2000];
    int kn = name(key, svc), n = 12, port = atoi(v[3]);
    n += rr(a + n, svc, 12, d, name(d, inst));
    memset(d, 0, 6);
    d[4] = (unsigned char)(port >> 8); d[5] = (unsigned char)port;
    n += rr(a + n, inst, 33, d, 6 + name(d + 6, "boat.local"));
    struct in_addr ip;
    if (!inet_aton(v[2], &ip)) return 2;
    n += rr(a + n, "boat.local", 1, (unsigned char *)&ip, 4);

    int s = socket(AF_INET, SOCK_DGRAM, 0), one = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one);
    struct sockaddr_in at = { .sin_family = AF_INET, .sin_port = htons(5353) }, who, group = at;
    group.sin_addr.s_addr = inet_addr("224.0.0.251");
    if (bind(s, (struct sockaddr *)&at, sizeof at)) { perror("bind"); return 1; }
    struct ip_mreq m = { .imr_multiaddr = group.sin_addr };
    if (setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP, &m, sizeof m)) { perror("group"); return 1; }
    puts("ready"); fflush(stdout);
    for (;;) {
        socklen_t l = sizeof who;
        long r = recvfrom(s, q, sizeof q, 0, (struct sockaddr *)&who, &l);
        if (r < 12 || q[2] & 0x80 || !memmem(q, (size_t)r, key, (size_t)kn)) continue;
        printf("asked by port %d\n", ntohs(who.sin_port)); fflush(stdout);
        sendto(s, a, (size_t)n, 0, (struct sockaddr *)(ntohs(who.sin_port) == 5353 ? &group : &who), sizeof who);
    }
}
