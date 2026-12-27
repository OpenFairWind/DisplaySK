#pragma once
/* The address of a network interface: from the router (DHCP), or fixed and typed on the
   Settings screen. Pure text and checks, host-tested (host-test/test_net_ip.c). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define NIP_MAX 16                  /* "255.255.255.255" + NUL */
#define NIP_SAVED_MAX (4 * NIP_MAX) /* nip_save() */

typedef struct {
    bool fixed;                     /* false: DHCP, the rest is unused */
    char ip[NIP_MAX], mask[NIP_MAX];
    char gw[NIP_MAX], dns[NIP_MAX]; /* "" = none */
} net_ip_t;

typedef enum {
    NIP_OK,
    NIP_IP,            /* not an address */
    NIP_IP_RESERVED,   /* 0.x, 127.x, 224.x and up */
    NIP_IP_EDGE,       /* the first or last of its network: nobody's address */
    NIP_IP_TAKEN,      /* fixed on the display's other interface too */
    NIP_MASK,
    NIP_GW,
    NIP_GW_OUTSIDE,    /* not in the display's network */
    NIP_GW_SELF,
    NIP_DNS,
    NIP_UNAVAILABLE,   /* no such interface, or the operating system manages it (players) */
    NIP_NOT_SAVED,     /* in use now, but lost at the next restart */
} nip_err_t;

/* "192.168.1.50" (four numbers, spaces around allowed) -> host byte order. */
bool nip_parse(const char *text, uint32_t *out);

/* Checks a fixed address and writes it tidied up to out (DHCP: only fixed = false).
   An empty mask is 255.255.255.0; the gateway and the DNS may be empty. */
nip_err_t nip_check(const net_ip_t *in, net_ip_t *out);

/* As kept in NVS: "ip/mask/gw/dns". Reading back anything that is not right gives DHCP. */
void nip_save(const net_ip_t *a, char *out, size_t n);
void nip_load(const char *saved, net_ip_t *out);

const char *nip_error_text(nip_err_t e);
/* The field an error is about: 0 address, 1 mask, 2 gateway, 3 DNS, -1 none. */
int nip_error_field(nip_err_t e);
