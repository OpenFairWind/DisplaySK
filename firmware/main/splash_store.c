/* The splash image in the "splash" flash partition (see splash_store.h). */
#include "splash_store.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_partition.h"

static const char *TAG = "splash";

static const esp_partition_t *part(void)
{
    static const esp_partition_t *p;
    static bool looked;
    if (!looked) {
        looked = true;
        p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "splash");
        if (!p) ESP_LOGW(TAG, "no \"splash\" partition: the built-in logo only");
    }
    return p;
}

void splash_store_read(splash_cfg_t *c)
{
    uint8_t h[SPLASH_HDR_SIZE];
    const esp_partition_t *p = part();
    if (!p || esp_partition_read(p, 0, h, sizeof(h)) != ESP_OK || !splash_hdr_unpack(h, c)) {
        splash_cfg_default(c);
        return;
    }
    if (c->fmt != SPL_NONE && SPLASH_DATA_OFS + c->size > p->size) {   /* a bigger image than this partition */
        c->fmt = SPL_NONE;
        c->size = 0;
        c->hash[0] = 0;
    }
}

uint8_t *splash_store_load(const splash_cfg_t *c)
{
    const esp_partition_t *p = part();
    if (!p || c->fmt == SPL_NONE || c->size == 0 || SPLASH_DATA_OFS + c->size > p->size) return NULL;
    uint8_t *buf = heap_caps_malloc(c->size, MALLOC_CAP_SPIRAM);
    if (!buf) return NULL;
    char hash[SPLASH_HASH_LEN + 1];
    if (esp_partition_read(p, SPLASH_DATA_OFS, buf, c->size) == ESP_OK) {
        splash_hash(buf, c->size, hash);
        if (!strcmp(hash, c->hash) && splash_sniff(buf, c->size, NULL, NULL) == c->fmt) return buf;
    }
    ESP_LOGW(TAG, "stored image does not match its header: the built-in logo instead");
    heap_caps_free(buf);
    return NULL;
}

bool splash_store_write(const splash_cfg_t *c, const uint8_t *data)
{
    const esp_partition_t *p = part();
    if (!p) return false;
    bool image = data && c->fmt != SPL_NONE;
    if (image && SPLASH_DATA_OFS + c->size > p->size) return false;
    uint32_t sector = p->erase_size ? p->erase_size : 4096;
    uint32_t end = image ? (SPLASH_DATA_OFS + c->size + sector - 1) / sector * sector : SPLASH_DATA_OFS;
    if (esp_partition_erase_range(p, 0, end) != ESP_OK) return false;   /* header first: blank = built-in logo */
    if (image && esp_partition_write(p, SPLASH_DATA_OFS, data, c->size) != ESP_OK) return false;
    uint8_t h[SPLASH_HDR_SIZE];
    splash_hdr_pack(c, h);
    return esp_partition_write(p, 0, h, sizeof(h)) == ESP_OK;
}
