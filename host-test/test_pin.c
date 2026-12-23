/* gcc -Wall -Wextra -I../firmware/main test_pin.c ../firmware/main/sk_pin.c && ./a.out
   Trust on first use of the Signal K server's certificate. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "sk_pin.h"

int main(void)
{
    char a[SKP_HEX], b[SKP_HEX], c[SKP_HEX], s[SKP_SHORT];
    uint8_t sha[32];
    for (int i = 0; i < 32; i++) sha[i] = (uint8_t)(0xAB + i);
    sk_pin_hex(sha, a);
    assert(strlen(a) == 64 && !strncmp(a, "abacadaeafb0b1b2", 16));
    sk_pin_short(a, s);
    assert(!strcmp(s, "AB:AC:AD:AE:AF:B0:B1:B2"));
    memset(b, 'b', 64); b[64] = 0;
    memset(c, 'c', 64); c[64] = 0;
    assert(sk_pin_valid(a) && !sk_pin_valid("") && !sk_pin_valid(NULL) && !sk_pin_valid("abcd"));
    char bad[80];
    memset(bad, 'a', 79); bad[79] = 0;
    assert(!sk_pin_valid(bad));                       /* too long */
    memcpy(bad, a, 65); bad[10] = 'G';
    assert(!sk_pin_valid(bad));
    sk_pin_short(bad, s);
    assert(!s[0]);

    /* first use: pinned only when a connection completes */
    sk_pin_t p;
    sk_pin_init(&p, "");
    assert(!sk_pin_established(&p));
    assert(sk_pin_check(&p, a) && !p.pin[0] && !p.changed);
    assert(!sk_pin_check(&p, b));                     /* a second connection at the same time, another server */
    sk_pin_failed(&p);                                /* the handshake did not complete: nothing trusted */
    assert(!sk_pin_established(&p) && !p.pin[0]);
    assert(sk_pin_check(&p, b) && sk_pin_established(&p) && !strcmp(p.pin, b));
    assert(!sk_pin_established(&p));                  /* saved once */

    /* then only that one */
    assert(sk_pin_check(&p, b) && !p.changed);
    assert(!sk_pin_check(&p, a) && p.changed && !strcmp(p.seen, a) && !strcmp(p.pin, b));
    assert(!sk_pin_established(&p));                  /* a refused one never becomes the pin */
    sk_pin_failed(&p);
    assert(p.changed && !strcmp(p.pin, b));
    assert(sk_pin_check(&p, b) && !p.changed && !p.seen[0]);   /* the old certificate is back */

    /* the owner trusts what the screen showed, nothing else */
    assert(!sk_pin_trust(&p, a));                     /* nothing refused now */
    assert(!sk_pin_check(&p, a));
    assert(!sk_pin_check(&p, c));                     /* yet another one since the screen was drawn */
    assert(!sk_pin_trust(&p, a) && !strcmp(p.pin, b));
    assert(!sk_pin_trust(&p, NULL));
    assert(sk_pin_trust(&p, c) && !strcmp(p.pin, c) && !p.changed);
    assert(sk_pin_check(&p, c) && !sk_pin_check(&p, b));

    /* saved values */
    sk_pin_init(&p, a);
    assert(!strcmp(p.pin, a) && !sk_pin_check(&p, b) && sk_pin_check(&p, a));
    sk_pin_init(&p, "not a fingerprint");
    assert(!p.pin[0]);
    assert(!sk_pin_check(&p, "junk"));
    printf("sk_pin tests passed\n");
    return 0;
}
