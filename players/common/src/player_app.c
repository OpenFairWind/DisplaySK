/*
 * DisplaySK player: the mast display firmware's UI and Signal K client
 * (firmware/main/ui.c, settings_ui.c, layout.c, sk_client.c, unchanged) on a
 * computer instead of the ESP32-P4. The ESP-IDF calls go through players/common/shim.
 *
 * Same start-up as firmware/main/main.c: display -> UI -> input -> network -> Signal K.
 * main.c (Raspberry Pi) and players/qt/src/main.cpp (every other player) call it.
 * Each player is one DisplaySK (one display id); with two independent HDMI
 * outputs the supervisor runs one player per output.
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "net.h"
#include "plat.h"
#include "player.h"
#include "player_config.h"
#include "sk_client.h"
#include "ui.h"

#ifndef PLAYER_VERSION
#define PLAYER_VERSION "0.5.1"
#endif

static const char *TAG = "player";
static volatile sig_atomic_t s_quit;
extern int shim_log_verbose;
void shim_init(void);

static void on_signal(int s) { (void)s; s_quit = 1; }
static uint32_t tick_cb(void) { return (uint32_t)(esp_timer_get_time() / 1000); }

void player_key(uint32_t key) { ui_key(key); }

/* LV_ASSERT_HANDLER: a frozen screen helps nobody at sea; exit and let the
   service manager start a fresh player (systemd Restart=always, launchd KeepAlive). */
void player_assert_fail(const char *file, int line)
{
    ESP_LOGE(TAG, "LVGL assertion failed at %s:%d: restarting", file, line);
    exit(4);
}

static const char *backend_name(player_backend_t b)
{
    return b == PB_QT ? "qt" : b == PB_SDL ? "sdl" : b == PB_DRM ? "drm" : "fbdev";
}

int player_init(int argc, char **argv)
{
    shim_init();
    if (!player_config_load(argc, argv)) return 2;
    shim_log_verbose = g_cfg.verbose;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);

#ifdef PLAYER_HAS_SUPERVISOR
    if (g_cfg.dual == PD_INDEPENDENT && g_cfg.instance == 0) return supervisor_run(argc, argv);
#else
    if (g_cfg.dual == PD_INDEPENDENT) {
        ESP_LOGW(TAG, "dual = independent is not available here: run two players with --output 0 and --output 1");
        g_cfg.dual = PD_SINGLE;
    }
#endif

    ESP_LOGI(TAG, "DisplaySK player %s (%s), display id \"%s\", %s back-end, data in %s",
             PLAYER_VERSION, g_cfg.board, g_cfg.id, backend_name(g_cfg.backend), g_cfg.data_dir);

    lv_init();
    lv_tick_set_cb(tick_cb);
    sk_client_init();
    return -1;
}

void player_start(lv_display_t *disp)
{
    ui_create();
#ifdef PLAYER_HAS_EVDEV
    if (g_cfg.backend == PB_DRM || g_cfg.backend == PB_FBDEV) input_evdev_create(disp);
#endif
    sk_client_set_panel(lv_display_get_original_horizontal_resolution(disp),
                        lv_display_get_original_vertical_resolution(disp));
    net_start();
    sk_client_start();
    if (g_cfg.test_stdin || g_cfg.test_file[0]) test_start();
}

bool player_step(lv_display_t *disp, uint32_t *next_ms)
{
    if (s_quit || test_quit()) return false;
    test_poll(disp);
    uint32_t next = lv_timer_handler();
    *next_ms = next == LV_NO_TIMER_READY || next > 10 ? 10 : next;
    return true;
}

int player_run(void)
{
    lv_display_t *disp = NULL;
    for (int tries = 0; !disp && !s_quit; tries++) {
        switch (g_cfg.backend) {
#ifdef PLAYER_HAS_SDL
        case PB_SDL: disp = backend_sdl_create(); break;
#endif
#ifdef PLAYER_HAS_DRM
        case PB_DRM: disp = backend_drm_create(); break;
#endif
#ifdef PLAYER_HAS_FBDEV
        case PB_FBDEV: disp = backend_fbdev_create(); break;
#endif
        default:
            ESP_LOGE(TAG, "the %s back-end is not built into this player", backend_name(g_cfg.backend));
            return 2;
        }
        if (disp) break;
        if (g_cfg.backend == PB_SDL) return 1;
        /* no screen yet (HDMI unplugged, display off): try again, never give up at sea */
        if (tries == 0) ESP_LOGW(TAG, "no display yet: retrying every 5 s");
        plat_sleep_ms(5000);
    }
    if (!disp) return 0;

    player_start(disp);
    uint32_t next;
    while (player_step(disp, &next)) {
#ifdef PLAYER_HAS_SDL
        if (g_cfg.backend == PB_SDL) {
            backend_sdl_wait(next);
            if (!backend_sdl_poll()) break;
            continue;
        }
#endif
#ifdef PLAYER_HAS_EVDEV
        input_evdev_poll();
#endif
        plat_sleep_ms((int)next);
    }
    ESP_LOGI(TAG, "stopping");
    return 0;
}
