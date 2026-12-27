#pragma once
/* DisplaySK player: back-ends behind the firmware's UI. */
#include <stdbool.h>
#include <stdint.h>
#include "lvgl.h"

/* The start-up shared by every player (player_app.c).
   player_init: settings, log, LVGL, the supervisor of two independent outputs; -1 = go on, else the exit status.
   player_run: a back-end without an event loop of its own (sdl, drm, fbdev), until the player stops.
   player_start / player_step: the same for an application that has one (players/qt): call player_start
   with the LVGL display, then player_step again after *next_ms until it returns false. */
int player_init(int argc, char **argv);
int player_run(void);
void player_start(lv_display_t *disp);
bool player_step(lv_display_t *disp, uint32_t *next_ms);
/* The app was suspended by the OS (Android, iOS) and runs again: the Signal K connection is
   dead, open it again at once. */
void net_player_resumed(void);

/* A framebuffer the UI is drawn into: XRGB8888, the panel's own (unrotated)
   orientation. ox/oy: where the panel's top-left lands (centred on a bigger output). */
typedef struct {
    uint8_t *px;
    int stride;          /* bytes per row */
    int w, h;            /* output size */
    int ox, oy;
} fb_target_t;

/* Copy an LVGL area (logical, rotated coordinates) into every target, rotating it
   to the panel's orientation (as esp_lvgl_port does with lv_draw_sw_rotate). */
void blit_area(lv_display_t *d, const lv_area_t *area, const uint8_t *px, fb_target_t *t, int nt);
/* Copy an area as it is (no rotation): windows that turn with the layout. */
void blit_area_logical(const lv_area_t *area, const uint8_t *px, fb_target_t *t);
/* Panel-frame bounding box of an area (for partial texture uploads). */
void panel_area(lv_display_t *d, const lv_area_t *area, lv_area_t *out);

/* Back-ends: create the LVGL display (and its pointer/keyboard input); NULL on failure. */
lv_display_t *backend_sdl_create(void);
bool backend_sdl_poll(void);           /* false: the user closed the window */
void backend_sdl_wait(uint32_t ms);
lv_display_t *backend_drm_create(void);
lv_display_t *backend_fbdev_create(void);

/* Linux input devices (touchscreens, mice, keyboards) for drm/fbdev. */
void input_evdev_create(lv_display_t *disp);
/* Where the panel is shown on a screen of sw x sh pixels (a touchscreen measures the whole screen). */
void input_evdev_view(int sw, int sh, int x, int y, int w, int h);
void input_evdev_poll(void);

/* A key for the UI (hid_boot.h HK_* or ASCII): Settings when open, else the pages. */
void player_key(uint32_t key);

/* Test hook (--test-stdin yes, or --test-file FILE): commands on stdin or in FILE drive the pointer and keys and
   save the screen, for scripted tests of a real build.
     tap X Y [MS] | press X Y | move X Y | release | key CODE | text STRING | snap FILE.ppm | quit
   X/Y are screen coordinates as the user sees the screen (after rotation). */
void test_start(void);
void test_poll(lv_display_t *d);          /* in the LVGL loop */
bool test_quit(void);
/* Pointer override for the back-ends' read callbacks: true while a test drives it. */
bool test_pointer(int32_t *x, int32_t *y, bool *down);
/* The framebuffer that holds the whole panel, for snapshots (set by the back-end). */
void snapshot_set_target(const fb_target_t *t);
bool snapshot_write(const char *path);

/* Supervisor for two independent outputs (POSIX): forks one player per output. */
int supervisor_run(int argc, char **argv);
