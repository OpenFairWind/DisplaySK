#pragma once
/*
 * The splash image and its settings in the "splash" flash partition
 * (partitions.csv; a file on the players). Header in the first 4 KB sector
 * (splash_img.h), the image from SPLASH_DATA_OFS.
 */
#include <stdbool.h>
#include <stdint.h>

#include "splash_img.h"

/* The stored settings; the defaults (built-in logo, 5 s) when the partition is
   blank, corrupt or missing. */
void splash_store_read(splash_cfg_t *c);

/* The stored image in a new PSRAM buffer (free with heap_caps_free), checked
   against the header's size, hash and format; NULL if it does not match. */
uint8_t *splash_store_load(const splash_cfg_t *c);

/* Store new settings; data = the image (c->size bytes) when it changed, NULL to
   keep the stored image (only the header is rewritten). The header is written
   last, so a power cut leaves the built-in logo, never a half image. */
bool splash_store_write(const splash_cfg_t *c, const uint8_t *data);
