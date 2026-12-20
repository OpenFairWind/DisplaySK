/* Splash screen: pure parts (see splash_img.h). */
#include "splash_img.h"

#include <stdio.h>
#include <string.h>

void splash_cfg_default(splash_cfg_t *c)
{
    memset(c, 0, sizeof(*c));
    c->ms = SPLASH_DEFAULT_MS;
    c->bg = SPLASH_DEFAULT_BG;
}

static bool hex_color(const char *s, uint32_t *out)
{
    if (!s || s[0] != '#' || strlen(s) != 7) return false;
    uint32_t v = 0;
    for (int i = 1; i < 7; i++) {
        char ch = s[i];
        int d = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10
              : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
        if (d < 0) return false;
        v = v << 4 | (uint32_t)d;
    }
    *out = v;
    return true;
}

static bool hex_hash(const char *s)
{
    if (!s || strlen(s) != SPLASH_HASH_LEN) return false;
    for (; *s; s++) if (!((*s >= '0' && *s <= '9') || (*s >= 'a' && *s <= 'f'))) return false;
    return true;
}

bool splash_parse(const cJSON *layout, splash_cfg_t *out)
{
    splash_cfg_default(out);
    const cJSON *s = cJSON_GetObjectItem(layout, "splash");
    if (!cJSON_IsObject(s)) return false;
    const cJSON *ms = cJSON_GetObjectItem(s, "ms");
    if (cJSON_IsNumber(ms) && ms->valuedouble >= 0 && ms->valuedouble <= SPLASH_MAX_MS) out->ms = (uint32_t)ms->valuedouble;
    const cJSON *bg = cJSON_GetObjectItem(s, "bg");
    if (cJSON_IsString(bg)) hex_color(bg->valuestring, &out->bg);
    const cJSON *hash = cJSON_GetObjectItem(s, "hash");
    const cJSON *fmt = cJSON_GetObjectItem(s, "fmt");
    const cJSON *size = cJSON_GetObjectItem(s, "size");
    if (cJSON_IsString(hash) && hex_hash(hash->valuestring) && cJSON_IsString(fmt) && cJSON_IsNumber(size)
        && size->valuedouble > 0 && size->valuedouble <= SPLASH_MAX_SIZE) {
        splash_fmt_t f = !strcmp(fmt->valuestring, "png") ? SPL_PNG : !strcmp(fmt->valuestring, "bmp") ? SPL_BMP
                       : !strcmp(fmt->valuestring, "gif") ? SPL_GIF : SPL_NONE;
        if (f != SPL_NONE) {
            out->fmt = f;
            out->size = (uint32_t)size->valuedouble;
            memcpy(out->hash, hash->valuestring, SPLASH_HASH_LEN + 1);
        }
    }
    return true;
}

void splash_hash(const uint8_t *data, size_t len, char out[SPLASH_HASH_LEN + 1])
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) { h ^= data[i]; h *= 16777619u; }
    snprintf(out, SPLASH_HASH_LEN + 1, "%08lx", (unsigned long)h);
}

static uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

splash_fmt_t splash_sniff(const uint8_t *d, size_t len, int *w, int *h)
{
    long W = 0, H = 0;
    splash_fmt_t f = SPL_NONE;
    static const uint8_t png[8] = { 0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a };
    if (len >= 24 && !memcmp(d, png, 8) && !memcmp(d + 12, "IHDR", 4)) {
        W = (long)be32(d + 16);
        H = (long)be32(d + 20);
        f = SPL_PNG;
    } else if (len >= 13 && (!memcmp(d, "GIF87a", 6) || !memcmp(d, "GIF89a", 6))) {
        W = d[6] | d[7] << 8;
        H = d[8] | d[9] << 8;
        f = SPL_GIF;
    } else if (len >= 54 && d[0] == 'B' && d[1] == 'M') {
        uint32_t off = le32(d + 10), hdr = le32(d + 14);
        int32_t bw = (int32_t)le32(d + 18), bh = (int32_t)le32(d + 22);
        unsigned bpp = d[28] | d[29] << 8, comp = le32(d + 30);
        /* LVGL's decoder reads rows bottom-up at bpp/8 bytes a pixel, with no
           palette and no compression (BI_RGB, or BI_BITFIELDS for 16/32 bpp) */
        if (hdr >= 40 && off >= 14 + hdr && off < len && bw > 0 && bh > 0
            && (bpp == 16 || bpp == 24 || bpp == 32) && (comp == 0 || (comp == 3 && bpp != 24))) {
            uint64_t row = ((uint64_t)bpp * (uint32_t)bw + 31) / 32 * 4;
            if (off + row * (uint32_t)bh <= len) {
                W = bw;
                H = bh;
                f = SPL_BMP;
            }
        }
    }
    if (f == SPL_NONE || W < 1 || H < 1 || W > SPLASH_MAX_PX || H > SPLASH_MAX_PX) return SPL_NONE;
    if (w) *w = (int)W;
    if (h) *h = (int)H;
    return f;
}

const char *splash_fmt_name(splash_fmt_t f)
{
    return f == SPL_PNG ? "png" : f == SPL_BMP ? "bmp" : f == SPL_GIF ? "gif" : "";
}

/* "DSKS", version 1, fmt, 2 spare, ms, bg, size (LE), hash (8), FNV-1a of bytes 0..27 */
static void put32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static uint32_t hdr_check(const uint8_t *p)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < SPLASH_HDR_SIZE - 4; i++) { h ^= p[i]; h *= 16777619u; }
    return h;
}

void splash_hdr_pack(const splash_cfg_t *c, uint8_t out[SPLASH_HDR_SIZE])
{
    memset(out, 0, SPLASH_HDR_SIZE);
    memcpy(out, "DSKS", 4);
    out[4] = 1;
    out[5] = c->fmt;
    put32(out + 8, c->ms);
    put32(out + 12, c->bg);
    put32(out + 16, c->fmt == SPL_NONE ? 0 : c->size);
    if (c->fmt != SPL_NONE) memcpy(out + 20, c->hash, SPLASH_HASH_LEN);
    put32(out + 28, hdr_check(out));
}

bool splash_hdr_unpack(const uint8_t in[SPLASH_HDR_SIZE], splash_cfg_t *c)
{
    splash_cfg_default(c);
    if (memcmp(in, "DSKS", 4) || in[4] != 1 || le32(in + 28) != hdr_check(in)) return false;
    splash_cfg_t v = { 0 };
    v.fmt = in[5];
    v.ms = le32(in + 8);
    v.bg = le32(in + 12) & 0xFFFFFFu;
    v.size = le32(in + 16);
    if (v.ms > SPLASH_MAX_MS || v.fmt > SPL_GIF) return false;
    if (v.fmt != SPL_NONE) {
        memcpy(v.hash, in + 20, SPLASH_HASH_LEN);
        v.hash[SPLASH_HASH_LEN] = 0;
        if (!hex_hash(v.hash) || v.size == 0 || v.size > SPLASH_MAX_SIZE) return false;
    } else {
        v.size = 0;
    }
    *c = v;
    return true;
}

bool splash_same_image(const splash_cfg_t *a, const splash_cfg_t *b)
{
    if (a->fmt != b->fmt) return false;
    return a->fmt == SPL_NONE || (a->size == b->size && !strcmp(a->hash, b->hash));
}

bool splash_same(const splash_cfg_t *a, const splash_cfg_t *b)
{
    return splash_same_image(a, b) && a->ms == b->ms && a->bg == b->bg;
}
