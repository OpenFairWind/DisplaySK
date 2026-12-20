/* gcc -Wall -Wextra -I../firmware/main -Isim/.build/cJSON test_splash.c ../firmware/main/splash_img.c \
       ../firmware/main/splash_logo.c sim/.build/cJSON/cJSON.c && ./a.out
   Splash screen: image formats LVGL can show, the layout's "splash" object,
   the image hash (the same as index.js splashHash) and the flash header. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "splash_img.h"

extern const uint8_t splash_logo_png[];
extern const uint32_t splash_logo_png_size;

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void le32(uint8_t *p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

/* a w x h BMP: BITMAPINFOHEADER, bpp, compression */
static size_t bmp(uint8_t *b, int w, int h, int bpp, int comp)
{
    size_t row = ((size_t)bpp * w + 31) / 32 * 4, n = 54 + row * (h < 0 ? -h : h);
    memset(b, 0, n);
    b[0] = 'B'; b[1] = 'M';
    le32(b + 2, (uint32_t)n);
    le32(b + 10, 54);
    le32(b + 14, 40);
    le32(b + 18, (uint32_t)w);
    le32(b + 22, (uint32_t)h);
    b[26] = 1;
    b[28] = (uint8_t)bpp;
    le32(b + 30, (uint32_t)comp);
    return n;
}

static splash_cfg_t parse(const char *json, bool *found)
{
    splash_cfg_t c;
    cJSON *j = cJSON_Parse(json);
    assert(j);
    *found = splash_parse(j, &c);
    cJSON_Delete(j);
    return c;
}

int main(void)
{
    static uint8_t b[64 * 1024];
    int w = 0, h = 0;

    /* the built-in logo */
    CHECK(splash_sniff(splash_logo_png, splash_logo_png_size, &w, &h) == SPL_PNG && w == 512 && h == 512);
    CHECK(splash_sniff(splash_logo_png, 20, &w, &h) == SPL_NONE);   /* cut before the size */

    /* BMP: what LVGL's decoder reads */
    CHECK(splash_sniff(b, bmp(b, 10, 4, 24, 0), &w, &h) == SPL_BMP && w == 10 && h == 4);
    CHECK(splash_sniff(b, bmp(b, 10, 4, 32, 3), &w, &h) == SPL_BMP);
    CHECK(splash_sniff(b, bmp(b, 10, 4, 16, 0), &w, &h) == SPL_BMP);
    CHECK(splash_sniff(b, bmp(b, 10, 4, 8, 0), &w, &h) == SPL_NONE);    /* palette */
    CHECK(splash_sniff(b, bmp(b, 10, 4, 24, 1), &w, &h) == SPL_NONE);   /* RLE */
    CHECK(splash_sniff(b, bmp(b, 10, -4, 24, 0), &w, &h) == SPL_NONE);  /* top-down rows */
    CHECK(splash_sniff(b, bmp(b, 10, 4, 24, 0) - 1, &w, &h) == SPL_NONE);   /* truncated */
    CHECK(splash_sniff(b, bmp(b, 1921, 1, 24, 0), &w, &h) == SPL_NONE);     /* too wide */

    /* GIF */
    memcpy(b, "GIF89a\x80\x02\xe0\x01\x00\x00\x00", 13);
    CHECK(splash_sniff(b, 13, &w, &h) == SPL_GIF && w == 640 && h == 480);
    memcpy(b, "GIF87a\x81\x07\x01\x00", 10);
    CHECK(splash_sniff(b, 13, &w, &h) == SPL_NONE);   /* 1921 wide: LV_GIF_MAX_WIDTH */
    memcpy(b, "GIF89a\x00\x00\x01\x00", 10);
    CHECK(splash_sniff(b, 13, &w, &h) == SPL_NONE);   /* 0 wide */
    CHECK(splash_sniff((const uint8_t *)"\xff\xd8\xff\xe0 JPEG", 9, &w, &h) == SPL_NONE);
    CHECK(splash_sniff(b, 0, &w, &h) == SPL_NONE);

    /* hash: FNV-1a 32 */
    char hs[SPLASH_HASH_LEN + 1];
    splash_hash((const uint8_t *)"", 0, hs);
    CHECK(!strcmp(hs, "811c9dc5"));
    splash_hash((const uint8_t *)"a", 1, hs);
    CHECK(!strcmp(hs, "e40c292c"));
    splash_hash(splash_logo_png, splash_logo_png_size, hs);
    printf("logo hash %s (test.js checks the same value)\n", hs);

    /* the layout's "splash" object */
    bool found;
    splash_cfg_t c = parse("{\"v\":2}", &found);
    CHECK(!found && c.ms == SPLASH_DEFAULT_MS && c.fmt == SPL_NONE);
    c = parse("{\"splash\":{\"ms\":2500,\"bg\":\"#0a1B2c\",\"hash\":\"\",\"fmt\":\"\",\"size\":0}}", &found);
    CHECK(found && c.ms == 2500 && c.bg == 0x0a1b2c && c.fmt == SPL_NONE && !c.hash[0]);
    c = parse("{\"splash\":{\"ms\":0,\"hash\":\"0123abcd\",\"fmt\":\"gif\",\"size\":1234}}", &found);
    CHECK(found && c.ms == 0 && c.bg == SPLASH_DEFAULT_BG && c.fmt == SPL_GIF && c.size == 1234 && !strcmp(c.hash, "0123abcd"));
    /* hostile values: each falls back to its default */
    c = parse("{\"splash\":{\"ms\":1e20,\"bg\":\"red\",\"hash\":\"../../x\",\"fmt\":\"png\",\"size\":10}}", &found);
    CHECK(found && c.ms == SPLASH_DEFAULT_MS && c.bg == SPLASH_DEFAULT_BG && c.fmt == SPL_NONE);
    c = parse("{\"splash\":{\"ms\":-1,\"hash\":\"0123abcd\",\"fmt\":\"jpg\",\"size\":10}}", &found);
    CHECK(c.ms == SPLASH_DEFAULT_MS && c.fmt == SPL_NONE);
    c = parse("{\"splash\":{\"hash\":\"0123abcd\",\"fmt\":\"png\",\"size\":2000000}}", &found);
    CHECK(c.fmt == SPL_NONE);   /* larger than the partition */
    c = parse("{\"splash\":{\"hash\":\"0123ABCD\",\"fmt\":\"png\",\"size\":10}}", &found);
    CHECK(c.fmt == SPL_NONE);   /* lowercase only */
    c = parse("{\"splash\":\"logo.png\"}", &found);
    CHECK(!found);

    /* flash header */
    uint8_t hdr[SPLASH_HDR_SIZE];
    splash_cfg_t in = { .ms = 7000, .bg = 0x123456, .fmt = SPL_BMP, .size = 4242 }, out;
    strcpy(in.hash, "deadbeef");
    splash_hdr_pack(&in, hdr);
    CHECK(splash_hdr_unpack(hdr, &out) && splash_same(&in, &out));
    hdr[13] ^= 1;   /* a flipped bit */
    CHECK(!splash_hdr_unpack(hdr, &out) && out.ms == SPLASH_DEFAULT_MS && out.fmt == SPL_NONE);
    memset(hdr, 0xff, sizeof hdr);   /* erased flash */
    CHECK(!splash_hdr_unpack(hdr, &out));
    splash_cfg_t logo = { .ms = 0, .bg = 0, .fmt = SPL_NONE, .size = 99 };
    strcpy(logo.hash, "deadbeef");
    splash_hdr_pack(&logo, hdr);
    CHECK(splash_hdr_unpack(hdr, &out) && out.fmt == SPL_NONE && out.size == 0 && !out.hash[0] && out.ms == 0);

    /* same image / same settings */
    splash_cfg_t a = in, d = in;
    d.ms = 1;
    CHECK(splash_same_image(&a, &d) && !splash_same(&a, &d));
    strcpy(d.hash, "deadbeee");
    CHECK(!splash_same_image(&a, &d));
    splash_cfg_t l1, l2;
    splash_cfg_default(&l1);
    splash_cfg_default(&l2);
    strcpy(l2.hash, "x");   /* the logo: the hash does not matter */
    CHECK(splash_same(&l1, &l2));

    printf(fails ? "test_splash: %d FAILED\n" : "test_splash: all passed\n", fails);
    return fails != 0;
}
