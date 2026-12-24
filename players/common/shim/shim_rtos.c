/* FreeRTOS, log, timer, MAC and restart for the firmware sources on the player. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_err.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "plat.h"

#if defined(__ANDROID__)
#include <android/log.h>
#endif
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
#define NO_REAL_MAC 1    /* phones hide it: every iPhone answers 02:00:00:00:00:00 */
#endif

#ifdef _WIN32
#include <iphlpapi.h>
#else
#include <ifaddrs.h>
#include <net/if.h>
#include <unistd.h>
#if defined(__APPLE__)
#include <net/if_dl.h>
#elif defined(__linux__)
#include <netpacket/packet.h>
#endif
#endif

/* ------------------------------------------------------------------ time -- */

static int64_t s_t0;
int64_t esp_timer_get_time(void)
{
    int64_t t = plat_mono_us();
    if (!s_t0) s_t0 = t - 1;
    return t - s_t0;
}

/* ------------------------------------------------------------------- log -- */

static plat_mutex_t s_log_mtx;
static plat_mutex_t s_crit;
static bool s_inited;

static void shim_init_once(void)
{
    if (s_inited) return;
    s_inited = true;
    plat_mutex_init(&s_log_mtx);
    plat_mutex_init(&s_crit);
    esp_timer_get_time();
}

/* Called first thing by main() (single-threaded then). */
void shim_init(void) { shim_init_once(); plat_init(); }

int shim_log_verbose;

void shim_log(char level, const char *tag, const char *fmt, ...)
{
    if ((level == 'D' || level == 'V') && !shim_log_verbose) return;
#if defined(__ANDROID__)   /* adb logcat -s displaysk */
    char line[1024];
    int n = snprintf(line, sizeof line, "%c (%lld) %s: ", level, (long long)(esp_timer_get_time() / 1000), tag);
    va_list aa;
    va_start(aa, fmt);
    if (n > 0 && n < (int)sizeof line) vsnprintf(line + n, sizeof line - (size_t)n, fmt, aa);
    va_end(aa);
    __android_log_write(level == 'E' ? ANDROID_LOG_ERROR : level == 'W' ? ANDROID_LOG_WARN : ANDROID_LOG_INFO, "displaysk", line);
    return;
#endif
    shim_init_once();
    plat_mutex_lock(&s_log_mtx);
    fprintf(stderr, "%c (%lld) %s: ", level, (long long)(esp_timer_get_time() / 1000), tag);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    fflush(stderr);
    plat_mutex_unlock(&s_log_mtx);
}

const char *esp_err_to_name(esp_err_t e)
{
    switch (e) {
    case ESP_OK: return "ESP_OK";
    case ESP_FAIL: return "ESP_FAIL";
    case ESP_ERR_NO_MEM: return "ESP_ERR_NO_MEM";
    case ESP_ERR_INVALID_ARG: return "ESP_ERR_INVALID_ARG";
    case ESP_ERR_INVALID_STATE: return "ESP_ERR_INVALID_STATE";
    case ESP_ERR_NOT_FOUND: return "ESP_ERR_NOT_FOUND";
    case ESP_ERR_NOT_SUPPORTED: return "ESP_ERR_NOT_SUPPORTED";
    case ESP_ERR_TIMEOUT: return "ESP_ERR_TIMEOUT";
    default: return "ESP_ERR";
    }
}

void esp_restart(void)
{
    ESP_LOGE("shim", "restart requested: exiting (the service manager starts the player again)");
    exit(3);
}

/* -------------------------------------------------------------- critical -- */

void shim_critical_enter(void) { shim_init_once(); plat_mutex_lock(&s_crit); }
void shim_critical_exit(void) { plat_mutex_unlock(&s_crit); }

/* ------------------------------------------------------------- semaphore -- */

struct shim_sem {
    plat_mutex_t m;
    plat_cond_t c;
    bool taken;
};

SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
    struct shim_sem *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    plat_mutex_init(&s->m);
    plat_cond_init(&s->c);
    return s;
}

BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t wait)
{
    plat_mutex_lock(&s->m);
    int64_t end = plat_mono_us() + (int64_t)wait * 1000;
    while (s->taken) {
        if (wait == portMAX_DELAY) { plat_cond_wait_ms(&s->c, &s->m, -1); continue; }
        int64_t left = (end - plat_mono_us()) / 1000;
        if (left <= 0) { plat_mutex_unlock(&s->m); return pdFALSE; }
        plat_cond_wait_ms(&s->c, &s->m, (int)left);
    }
    s->taken = true;
    plat_mutex_unlock(&s->m);
    return pdTRUE;
}

BaseType_t xSemaphoreGive(SemaphoreHandle_t s)
{
    plat_mutex_lock(&s->m);
    s->taken = false;
    plat_cond_broadcast(&s->c);
    plat_mutex_unlock(&s->m);
    return pdTRUE;
}

/* ----------------------------------------------------------------- queue -- */

struct shim_queue {
    plat_mutex_t m;
    plat_cond_t c;
    unsigned len, size, head, count;
    uint8_t *buf;
};

QueueHandle_t xQueueCreate(UBaseType_t len, UBaseType_t item_size)
{
    struct shim_queue *q = calloc(1, sizeof *q);
    if (!q) return NULL;
    q->buf = calloc(len, item_size);
    if (!q->buf) { free(q); return NULL; }
    q->len = len;
    q->size = item_size;
    plat_mutex_init(&q->m);
    plat_cond_init(&q->c);
    return q;
}

static bool q_wait(struct shim_queue *q, bool for_space, TickType_t wait)
{
    int64_t end = plat_mono_us() + (int64_t)wait * 1000;
    while (for_space ? q->count == q->len : q->count == 0) {
        if (wait == 0) return false;
        if (wait == portMAX_DELAY) { plat_cond_wait_ms(&q->c, &q->m, -1); continue; }
        int64_t left = (end - plat_mono_us()) / 1000;
        if (left <= 0) return false;
        plat_cond_wait_ms(&q->c, &q->m, (int)left);
    }
    return true;
}

BaseType_t xQueueSend(QueueHandle_t q, const void *item, TickType_t wait)
{
    plat_mutex_lock(&q->m);
    if (!q_wait(q, true, wait)) { plat_mutex_unlock(&q->m); return pdFALSE; }
    memcpy(q->buf + ((q->head + q->count) % q->len) * q->size, item, q->size);
    q->count++;
    plat_cond_broadcast(&q->c);
    plat_mutex_unlock(&q->m);
    return pdTRUE;
}

BaseType_t xQueueReceive(QueueHandle_t q, void *item, TickType_t wait)
{
    plat_mutex_lock(&q->m);
    if (!q_wait(q, false, wait)) { plat_mutex_unlock(&q->m); return pdFALSE; }
    memcpy(item, q->buf + q->head * q->size, q->size);
    q->head = (q->head + 1) % q->len;
    q->count--;
    plat_cond_broadcast(&q->c);
    plat_mutex_unlock(&q->m);
    return pdTRUE;
}

/* ------------------------------------------------------------------ task -- */

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                       UBaseType_t prio, TaskHandle_t *handle)
{
    (void)name; (void)stack; (void)prio;
    plat_thread_t t;
    if (!plat_thread_start(&t, fn, arg)) return pdFALSE;
    if (handle) *handle = NULL;
    return pdPASS;
}

void vTaskDelay(TickType_t ticks) { plat_sleep_ms((int)ticks); }

/* ------------------------------------------------------------------- MAC -- */

esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type)
{
    (void)type;
    memset(mac, 0, 6);
#if defined(NO_REAL_MAC)
    /* It names this device in the Signal K access request, so it must be its own and stay the
       same: random the first time, then kept with the player's data. */
    nvs_handle_t h;
    char hex[13] = "";
    size_t len = sizeof hex;
    if (nvs_open("player", NVS_READWRITE, &h) != ESP_OK) return ESP_FAIL;
    if (nvs_get_str(h, "mac", hex, &len) != ESP_OK || strlen(hex) != 12) {
        uint8_t r[6];
        arc4random_buf(r, sizeof r);
        r[0] = (uint8_t)((r[0] & 0xFC) | 0x02);   /* locally administered, unicast */
        for (int i = 0; i < 6; i++) snprintf(hex + 2 * i, 3, "%02x", r[i]);
        nvs_set_str(h, "mac", hex);
        nvs_commit(h);
    }
    nvs_close(h);
    for (int i = 0; i < 6; i++) {
        char b[3] = { hex[2 * i], hex[2 * i + 1], 0 };
        mac[i] = (uint8_t)strtoul(b, NULL, 16);
    }
    return ESP_OK;
#else
#ifdef _WIN32
    ULONG len = 16 * 1024;
    IP_ADAPTER_ADDRESSES *aa = malloc(len);
    if (aa && GetAdaptersAddresses(AF_UNSPEC, 0, NULL, aa, &len) == NO_ERROR) {
        for (IP_ADAPTER_ADDRESSES *a = aa; a; a = a->Next) {
            if (a->PhysicalAddressLength == 6 && a->IfType != IF_TYPE_SOFTWARE_LOOPBACK) {
                memcpy(mac, a->PhysicalAddress, 6);
                free(aa);
                return ESP_OK;
            }
        }
    }
    free(aa);
#else
    struct ifaddrs *ifs = NULL;
    if (getifaddrs(&ifs) == 0) {
        for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
            if (!i->ifa_addr || (i->ifa_flags & IFF_LOOPBACK)) continue;
#if defined(__APPLE__)
            if (i->ifa_addr->sa_family == AF_LINK) {
                struct sockaddr_dl *d = (struct sockaddr_dl *)i->ifa_addr;
                if (d->sdl_alen == 6) {
                    memcpy(mac, LLADDR(d), 6);
                    if (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) { freeifaddrs(ifs); return ESP_OK; }
                }
            }
#elif defined(__linux__)
            if (i->ifa_addr->sa_family == AF_PACKET) {
                struct sockaddr_ll *l = (struct sockaddr_ll *)i->ifa_addr;
                if (l->sll_halen == 6) {
                    memcpy(mac, l->sll_addr, 6);
                    if (mac[0] | mac[1] | mac[2] | mac[3] | mac[4] | mac[5]) { freeifaddrs(ifs); return ESP_OK; }
                }
            }
#endif
        }
        freeifaddrs(ifs);
    }
#endif
    /* no MAC: a hash of the host name, stable across restarts */
    char host[256] = "displaysk";
    gethostname(host, sizeof host);
    uint32_t h = 2166136261u;
    for (const char *p = host; *p; p++) h = (h ^ (uint8_t)*p) * 16777619u;
    mac[0] = 0x02;
    mac[3] = (uint8_t)(h >> 16); mac[4] = (uint8_t)(h >> 8); mac[5] = (uint8_t)h;
    return ESP_OK;
#endif
}
