#pragma once
/*
 * Splash screen: pure parts (no ESP-IDF, no LVGL; host-tested in
 * host-test/test_splash.c).
 *
 * The displaysk-editor plugin adds to each display's layout JSON
 *   "splash": {"ms": 15000, "bg": "#ffffff", "hash": "1a2b3c4d", "fmt": "png", "size": 30271}
 * ("hash" "" = the built-in DisplaySK logo). The display downloads a new image
 * from /plugins/displaysk-editor/splash/<hash>, checks it and keeps it in the
 * "splash" flash partition with the settings, for the next boot.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cJSON.h"

#define SPLASH_DEFAULT_MS  15000
#define SPLASH_MAX_MS      60000
#define SPLASH_DEFAULT_BG  0xFFFFFFu
#define SPLASH_MAX_SIZE    (1024 * 1024 - 4096)   /* partition minus the header sector */
#define SPLASH_MAX_PX      1920                   /* width and height; also LV_GIF_MAX_WIDTH */
#define SPLASH_HASH_LEN    8                      /* hex digits of splash_hash() */

typedef enum { SPL_NONE = 0, SPL_PNG = 1, SPL_BMP = 2, SPL_GIF = 3 } splash_fmt_t;

/* What the layout asks for (splash_parse) and what the partition holds. */
typedef struct {
    uint32_t ms;                       /* 0 = no splash */
    uint32_t bg;                       /* 0xRRGGBB behind the image */
    uint8_t fmt;                       /* SPL_NONE = the built-in logo */
    uint32_t size;
    char hash[SPLASH_HASH_LEN + 1];    /* "" with SPL_NONE */
} splash_cfg_t;

void splash_cfg_default(splash_cfg_t *c);

/* Read "splash" from a layout's JSON. False when the layout has none (an older
   plugin): keep what is stored. A bad field falls back to its default. */
bool splash_parse(const cJSON *layout, splash_cfg_t *out);

/* FNV-1a 32 of the image bytes, as 8 lowercase hex digits (index.js splashHash). */
void splash_hash(const uint8_t *data, size_t len, char out[SPLASH_HASH_LEN + 1]);

/* Format and size from the first bytes; SPL_NONE when LVGL could not show it:
   PNG, GIF87a/89a, BMP (BITMAPINFOHEADER or later, 16/24/32 bpp, no RLE),
   at most SPLASH_MAX_PX on each side. */
splash_fmt_t splash_sniff(const uint8_t *data, size_t len, int *w, int *h);
const char *splash_fmt_name(splash_fmt_t f);   /* "png", "bmp", "gif", "" */

/* The partition header (first 4 KB sector; the image starts at SPLASH_DATA_OFS). */
#define SPLASH_DATA_OFS 4096
#define SPLASH_HDR_SIZE 32
void splash_hdr_pack(const splash_cfg_t *c, uint8_t out[SPLASH_HDR_SIZE]);
bool splash_hdr_unpack(const uint8_t in[SPLASH_HDR_SIZE], splash_cfg_t *c);   /* false: blank or corrupt */

/* Same image and settings? (decides whether to download / rewrite the header) */
bool splash_same_image(const splash_cfg_t *a, const splash_cfg_t *b);
bool splash_same(const splash_cfg_t *a, const splash_cfg_t *b);
