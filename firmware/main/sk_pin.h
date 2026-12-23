#pragma once
/* Which TLS certificate the display trusts (pure logic, host-tested).

   Trust on first use: a Signal K server makes its own self-signed certificate
   (CN=localhost), so no authority can vouch for it. The first one a connection
   completes with is remembered (SHA-256 of the certificate); from then on only
   that one is accepted, until the owner trusts another in Settings or chooses
   a server again. docs/tls.md has the whole design. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SKP_HEX   65   /* 64 hex digits + NUL */
#define SKP_SHORT 24   /* "AB:CD:EF:01:23:45:67:89" + NUL */

typedef struct {
    char pin[SKP_HEX];    /* the trusted certificate, "" = none yet */
    char cand[SKP_HEX];   /* first use: seen in a handshake that has not completed yet */
    char seen[SKP_HEX];   /* the refused certificate, while changed */
    bool changed;         /* the server showed another certificate than the pin */
} sk_pin_t;

/* 32 bytes -> 64 lower-case hex digits. */
void sk_pin_hex(const uint8_t sha[32], char out[SKP_HEX]);
bool sk_pin_valid(const char *hex);
/* First 8 bytes as "AB:CD:...": how `openssl x509 -fingerprint -sha256` starts. "" for a bad value. */
void sk_pin_short(const char *hex, char out[SKP_SHORT]);

/* saved: the stored pin; anything but 64 hex digits means none. */
void sk_pin_init(sk_pin_t *p, const char *saved);
/* During a handshake: may the connection go on with this certificate? */
bool sk_pin_check(sk_pin_t *p, const char *hex);
/* A TLS connection completed: the server has the certificate's key. True when
   this set the pin (first use): save it. */
bool sk_pin_established(sk_pin_t *p);
/* A TLS connection failed: forget a certificate seen on first use. */
void sk_pin_failed(sk_pin_t *p);
/* The owner trusts the new certificate, the one shown on the screen. False
   (nothing done) when it is no longer the one the server presents. */
bool sk_pin_trust(sk_pin_t *p, const char *shown);
