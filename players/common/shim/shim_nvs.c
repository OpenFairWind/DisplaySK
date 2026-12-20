/* NVS on the player: { "namespace": { "key": "value" } } in <data dir>/nvs.json,
   rewritten atomically (temp file + rename) on every commit. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "nvs.h"
#include "plat.h"
#include "player_config.h"

#define MAX_NS 8
static char s_ns[MAX_NS][16];
static plat_mutex_t s_mtx;
static cJSON *s_root;
static bool s_inited;

static void init(void)
{
    if (s_inited) return;
    s_inited = true;
    plat_mutex_init(&s_mtx);
}

static const char *path(char *b, int n) { return player_data_path("nvs.json", b, n); }

static void load(void)
{
    if (s_root) return;
    char p[600];
    FILE *f = fopen(path(p, sizeof p), "rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long n = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (n > 0 && n < 1 << 20) {
            char *txt = malloc((size_t)n + 1);
            if (txt && fread(txt, 1, (size_t)n, f) == (size_t)n) {
                txt[n] = 0;
                s_root = cJSON_Parse(txt);
            }
            free(txt);
        }
        fclose(f);
    }
    if (!cJSON_IsObject(s_root)) {
        cJSON_Delete(s_root);
        s_root = cJSON_CreateObject();
    }
}

static esp_err_t save(void)
{
    char p[600], tmp[620];
    path(p, sizeof p);
    snprintf(tmp, sizeof tmp, "%s.tmp", p);
    char *txt = cJSON_Print(s_root);
    if (!txt) return ESP_ERR_NO_MEM;
    FILE *f = fopen(tmp, "wb");
    if (!f) { cJSON_free(txt); return ESP_FAIL; }
    bool ok = fwrite(txt, 1, strlen(txt), f) == strlen(txt);
    ok = fclose(f) == 0 && ok;
    cJSON_free(txt);
    if (!ok) return ESP_FAIL;
#ifdef _WIN32
    if (!MoveFileExA(tmp, p, MOVEFILE_REPLACE_EXISTING)) return ESP_FAIL;
#else
    if (rename(tmp, p) != 0) return ESP_FAIL;
#endif
    return ESP_OK;
}

esp_err_t nvs_open(const char *ns, nvs_open_mode_t mode, nvs_handle_t *h)
{
    (void)mode;
    init();
    plat_mutex_lock(&s_mtx);
    int i;
    for (i = 0; i < MAX_NS && s_ns[i][0]; i++) {
        if (!strcmp(s_ns[i], ns)) break;
    }
    if (i == MAX_NS) { plat_mutex_unlock(&s_mtx); return ESP_ERR_NO_MEM; }
    if (!s_ns[i][0]) snprintf(s_ns[i], sizeof s_ns[i], "%s", ns);
    plat_mutex_unlock(&s_mtx);
    *h = (nvs_handle_t)i + 1;
    return ESP_OK;
}

static cJSON *ns_obj(nvs_handle_t h, bool create)
{
    load();
    const char *ns = s_ns[h - 1];
    cJSON *o = cJSON_GetObjectItemCaseSensitive(s_root, ns);
    if (!cJSON_IsObject(o)) {
        if (!create) return NULL;
        cJSON_DeleteItemFromObjectCaseSensitive(s_root, ns);
        o = cJSON_AddObjectToObject(s_root, ns);
    }
    return o;
}

esp_err_t nvs_set_str(nvs_handle_t h, const char *key, const char *val)
{
    plat_mutex_lock(&s_mtx);
    cJSON *o = ns_obj(h, true);
    cJSON_DeleteItemFromObjectCaseSensitive(o, key);
    cJSON_AddStringToObject(o, key, val);
    plat_mutex_unlock(&s_mtx);
    return ESP_OK;
}

esp_err_t nvs_get_str(nvs_handle_t h, const char *key, char *out, size_t *len)
{
    plat_mutex_lock(&s_mtx);
    cJSON *o = ns_obj(h, false);
    cJSON *v = o ? cJSON_GetObjectItemCaseSensitive(o, key) : NULL;
    esp_err_t r = ESP_OK;
    if (!cJSON_IsString(v)) r = ESP_ERR_NVS_NOT_FOUND;
    else {
        size_t need = strlen(v->valuestring) + 1;
        if (!out) *len = need;
        else if (*len < need) r = ESP_ERR_NVS_INVALID_LENGTH;
        else { memcpy(out, v->valuestring, need); *len = need; }
    }
    plat_mutex_unlock(&s_mtx);
    return r;
}

esp_err_t nvs_erase_key(nvs_handle_t h, const char *key)
{
    plat_mutex_lock(&s_mtx);
    cJSON *o = ns_obj(h, false);
    esp_err_t r = ESP_ERR_NVS_NOT_FOUND;
    if (o && cJSON_GetObjectItemCaseSensitive(o, key)) {
        cJSON_DeleteItemFromObjectCaseSensitive(o, key);
        r = ESP_OK;
    }
    plat_mutex_unlock(&s_mtx);
    return r;
}

esp_err_t nvs_commit(nvs_handle_t h)
{
    (void)h;
    plat_mutex_lock(&s_mtx);
    load();
    esp_err_t r = save();
    plat_mutex_unlock(&s_mtx);
    return r;
}

void nvs_close(nvs_handle_t h) { (void)h; }
