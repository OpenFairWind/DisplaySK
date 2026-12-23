#pragma once
/*
 * Player settings: what menuconfig (Kconfig.projbuild) sets on the ESP32-P4
 * board, read at start-up from a config file and the command line instead.
 * The firmware sources see them through the CONFIG_MAST_* macros of the
 * player's sdkconfig.h.
 */
#include <stdbool.h>

typedef enum { PB_SDL, PB_DRM, PB_FBDEV, PB_QT } player_backend_t;
typedef enum { PD_SINGLE, PD_MIRROR, PD_INDEPENDENT } player_dual_t;
typedef enum { PN_AUTO, PN_SYSTEM, PN_NM } player_net_t;

typedef struct {
    char id[16];            /* displays.<id>.*: ^[a-z0-9_]{1,15}$ */
    char board[32];         /* sent in the announce, e.g. "raspberry-pi" */
    char sk_host[64];       /* fixed Signal K server ("" = Settings screen / mDNS); SKU_HOST_MAX */
    int sk_port;
    bool sk_tls;            /* wss:// */
    char sk_token[512];
    int rot_offset;         /* CONFIG_MAST_ROTATION_OFFSET */

    player_backend_t backend;
    player_dual_t dual;     /* two HDMI outputs: mirrored, or one DisplaySK each */
    char output[32];        /* display index (sdl, qt), or DRM connector name ("HDMI-A-1"); "" = first */
    char output2[32];       /* second output for dual modes ("" = the next one) */
    char card[64];          /* DRM device ("" = the first with connected outputs) */
    char fbdev[64];         /* /dev/fb0 */
    int width, height;      /* panel size; 0 = output's preferred mode (DRM) */
    bool fullscreen;        /* sdl, qt */
    bool window_frame;      /* sdl, qt: decorations */
    bool turn_window;       /* sdl, qt: the window turns with the layout (portrait window) */
    int instance;           /* 0 = single or supervisor, 1/2 = a child of a dual set-up */
    int drm_fd;             /* lease fd handed down by the supervisor, -1 = none */

    char input[128];        /* evdev: comma-separated name/path substrings to use ("" = all) */
    char input_exclude[128];
    bool touch_swap_xy, touch_invert_x, touch_invert_y;
    int swipe_min_px;       /* CONFIG_MAST_TOUCH_SWIPE_MIN_PX */
    int long_ms;            /* CONFIG_MAST_TOUCH_LONG_MS */
    bool hide_cursor;       /* never show the mouse cursor */

    player_net_t net;       /* Wi-Fi on the Settings screen: NetworkManager or the OS */
    char data_dir[512];     /* NVS file, per display id */
    char config_file[512];
    bool verbose;
    bool test_stdin;        /* scripted tests: commands on stdin (player.h) */
    char test_file[512];    /* the same from a file (phones have no stdin) */
} player_config_t;

extern player_config_t g_cfg;

/* Defaults, then the config file (--config, else the platform's default path),
   then the command line. Returns false (after printing why) on bad arguments. */
bool player_config_load(int argc, char **argv);
void player_config_usage(const char *argv0);
/* Path of a file in the instance's data directory. */
const char *player_data_path(const char *name, char *out, int n);
