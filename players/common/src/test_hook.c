/* --test-stdin, --test-file: scripted input and snapshots for tests of a real build (see player.h). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "hid_boot.h"
#include "plat.h"
#include "player.h"
#include "player_config.h"

static const char *TAG = "test";

typedef struct { char line[256]; } cmd_t;
static QueueHandle_t s_q;
static volatile bool s_quit;
static bool s_active, s_down;
static int32_t s_x, s_y;                 /* panel frame */
static int64_t s_release_at, s_resume_at;
static fb_target_t s_snap;

void snapshot_set_target(const fb_target_t *t) { s_snap = *t; }

bool snapshot_write(const char *path)
{
    if (!s_snap.px) return false;
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    fprintf(f, "P6 %d %d 255\n", s_snap.w, s_snap.h);
    for (int y = 0; y < s_snap.h; y++) {
        const uint8_t *row = s_snap.px + (size_t)y * (size_t)s_snap.stride;
        for (int x = 0; x < s_snap.w; x++) {
            uint8_t p[3] = { row[x * 4 + 2], row[x * 4 + 1], row[x * 4] };
            fwrite(p, 1, 3, f);
        }
    }
    fclose(f);
    return true;
}

static void reader(void *arg)
{
    FILE *f = arg;
    cmd_t c;
    while (fgets(c.line, sizeof c.line, f)) {
        c.line[strcspn(c.line, "\r\n")] = 0;
        if (c.line[0]) xQueueSend(s_q, &c, portMAX_DELAY);
    }
}

void test_start(void)
{
    FILE *f = stdin;
    if (g_cfg.test_file[0] && !(f = fopen(g_cfg.test_file, "r"))) { ESP_LOGE(TAG, "cannot open %s", g_cfg.test_file); return; }
    s_q = xQueueCreate(64, sizeof(cmd_t));
    plat_thread_t t;
    plat_thread_start(&t, reader, f);
}

bool test_quit(void) { return s_quit; }

bool test_pointer(int32_t *x, int32_t *y, bool *down)
{
    if (!s_active) return false;
    *x = s_x; *y = s_y; *down = s_down;
    return true;
}

static void to_panel(lv_display_t *d, int sx, int sy)
{
    int rot = 0;
    switch (lv_display_get_rotation(d)) {
    case LV_DISPLAY_ROTATION_90: rot = 90; break;
    case LV_DISPLAY_ROTATION_180: rot = 180; break;
    case LV_DISPLAY_ROTATION_270: rot = 270; break;
    default: break;
    }
    hid_screen_to_panel(rot, lv_display_get_original_horizontal_resolution(d),
                        lv_display_get_original_vertical_resolution(d), sx, sy, &s_x, &s_y);
}

void test_poll(lv_display_t *d)
{
    if (!s_q) return;
    int64_t now = esp_timer_get_time() / 1000;
    if (s_release_at && now >= s_release_at) { s_down = false; s_release_at = 0; }
    if (now < s_resume_at || s_release_at) return;
    cmd_t c;
    if (xQueueReceive(s_q, &c, 0) != pdTRUE) return;
    int a, b, ms = 120;
    char arg[240];
    if (sscanf(c.line, "tap %d %d %d", &a, &b, &ms) >= 2) {
        s_active = true; to_panel(d, a, b); s_down = true; s_release_at = now + ms; s_resume_at = now + ms + 150;
    } else if (sscanf(c.line, "press %d %d", &a, &b) == 2) {
        s_active = true; to_panel(d, a, b); s_down = true; s_resume_at = now + 40;
    } else if (sscanf(c.line, "move %d %d", &a, &b) == 2) {
        to_panel(d, a, b); s_resume_at = now + 34;
    } else if (!strcmp(c.line, "release")) {
        s_down = false; s_resume_at = now + 300;
    } else if (sscanf(c.line, "key %d", &a) == 1) {
        player_key((uint32_t)a); s_resume_at = now + 100;
    } else if (!strncmp(c.line, "text ", 5)) {
        for (const char *p = c.line + 5; *p; p++) player_key((uint8_t)*p);
        s_resume_at = now + 100;
    } else if (sscanf(c.line, "wait %d", &a) == 1) {
        s_resume_at = now + a;
    } else if (sscanf(c.line, "snap %239s", arg) == 1) {
        lv_refr_now(d);
        ESP_LOGI(TAG, "snapshot %s: %s", arg, snapshot_write(arg) ? "ok" : "FAILED");
    } else if (!strcmp(c.line, "quit")) {
        s_quit = true;
    } else {
        ESP_LOGW(TAG, "unknown command: %s", c.line);
    }
}
