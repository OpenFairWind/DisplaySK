/* Trust on first use for the Signal K server's certificate: see sk_pin.h. */
#include "sk_pin.h"

#include <string.h>

void sk_pin_hex(const uint8_t sha[32], char out[SKP_HEX])
{
    static const char d[] = "0123456789abcdef";
    for (int i = 0; i < 32; i++) {
        out[i * 2] = d[sha[i] >> 4];
        out[i * 2 + 1] = d[sha[i] & 15];
    }
    out[64] = 0;
}

bool sk_pin_valid(const char *hex)
{
    size_t n = 0;
    for (; hex && hex[n]; n++) {
        if (n >= SKP_HEX - 1 || !strchr("0123456789abcdef", hex[n])) return false;
    }
    return n == SKP_HEX - 1;
}

void sk_pin_short(const char *hex, char out[SKP_SHORT])
{
    out[0] = 0;
    if (!sk_pin_valid(hex)) return;
    char *o = out;
    for (int i = 0; i < 16; i++) {
        if (i && i % 2 == 0) *o++ = ':';
        *o++ = hex[i] >= 'a' ? (char)(hex[i] - 'a' + 'A') : hex[i];
    }
    *o = 0;
}

void sk_pin_init(sk_pin_t *p, const char *saved)
{
    memset(p, 0, sizeof *p);
    if (sk_pin_valid(saved)) memcpy(p->pin, saved, SKP_HEX);
}

bool sk_pin_check(sk_pin_t *p, const char *hex)
{
    if (!sk_pin_valid(hex)) return false;
    if (!p->pin[0]) {
        /* first use: two connections may be starting at once; both must see the same one */
        if (p->cand[0]) return strcmp(p->cand, hex) == 0;
        memcpy(p->cand, hex, SKP_HEX);
        return true;
    }
    p->changed = strcmp(p->pin, hex) != 0;
    if (p->changed) memcpy(p->seen, hex, SKP_HEX);
    else p->seen[0] = 0;
    return !p->changed;
}

bool sk_pin_established(sk_pin_t *p)
{
    if (p->pin[0] || !p->cand[0]) return false;
    memcpy(p->pin, p->cand, SKP_HEX);
    p->cand[0] = 0;
    return true;
}

void sk_pin_failed(sk_pin_t *p) { p->cand[0] = 0; }

bool sk_pin_trust(sk_pin_t *p, const char *shown)
{
    if (!p->changed || !shown || strcmp(p->seen, shown) != 0) return false;
    memcpy(p->pin, p->seen, SKP_HEX);
    p->seen[0] = 0;
    p->changed = false;
    return true;
}
