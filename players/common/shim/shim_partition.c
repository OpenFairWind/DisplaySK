/* esp_partition on the player: the "splash" partition (splash_store.c) is
   <data dir>/splash.bin, 1 MB like the board's. Bytes never written read as
   0xFF (erased flash); a missing file is a blank partition. */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "esp_partition.h"
#include "player_config.h"

static const esp_partition_t s_splash = {
    .type = ESP_PARTITION_TYPE_DATA, .subtype = 0x40, .size = 1024 * 1024, .erase_size = 4096, .label = "splash",
};

static uint8_t s_ff[4096];   /* erased flash */
static const uint8_t *ff(void) { if (!s_ff[0]) memset(s_ff, 0xff, sizeof s_ff); return s_ff; }

static const char *path(char *b, int n) { return player_data_path("splash.bin", b, n); }

const esp_partition_t *esp_partition_find_first(esp_partition_type_t type, esp_partition_subtype_t subtype, const char *label)
{
    (void)subtype;
    if (type != ESP_PARTITION_TYPE_DATA || !label || strcmp(label, "splash") != 0) return NULL;
    return &s_splash;
}

static bool in_range(const esp_partition_t *p, size_t off, size_t n) { return p && off <= p->size && n <= p->size - off; }

esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n)
{
    if (!in_range(p, off, n)) return ESP_ERR_INVALID_SIZE;
    memset(dst, 0xff, n);
    char b[600];
    FILE *f = fopen(path(b, sizeof b), "rb");
    if (!f) return ESP_OK;
    if (fseek(f, (long)off, SEEK_SET) == 0) (void)fread(dst, 1, n, f);   /* past the end: stays 0xFF */
    fclose(f);
    return ESP_OK;
}

/* open for update, creating a blank (0xFF) file of the partition's size the first time */
static FILE *open_rw(void)
{
    char b[600];
    FILE *f = fopen(path(b, sizeof b), "r+b");
    if (f) return f;
    f = fopen(b, "w+b");
    if (!f) return NULL;
    for (uint32_t o = 0; o < s_splash.size; o += sizeof s_ff) fwrite(ff(), 1, sizeof s_ff, f);
    return f;
}

esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t n)
{
    if (!in_range(p, off, n)) return ESP_ERR_INVALID_SIZE;
    FILE *f = open_rw();
    if (!f) return ESP_FAIL;
    bool ok = fseek(f, (long)off, SEEK_SET) == 0 && fwrite(src, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    return ok ? ESP_OK : ESP_FAIL;
}

esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n)
{
    if (!in_range(p, off, n) || off % p->erase_size || n % p->erase_size) return ESP_ERR_INVALID_ARG;
    FILE *f = open_rw();
    if (!f) return ESP_FAIL;
    bool ok = fseek(f, (long)off, SEEK_SET) == 0;
    for (size_t o = 0; ok && o < n; o += sizeof s_ff) ok = fwrite(ff(), 1, sizeof s_ff, f) == sizeof s_ff;
    ok = fclose(f) == 0 && ok;
    return ok ? ESP_OK : ESP_FAIL;
}
