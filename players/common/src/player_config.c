/* Player settings: defaults < config file < command line. */
#include "player_config.h"
#include "sk_url.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <winsock2.h>
#define mkdir_one(p) _mkdir(p)
#define strcasecmp _stricmp
#else
#include <strings.h>
#include <unistd.h>
#define mkdir_one(p) mkdir(p, 0755)
#endif

#ifndef PLAYER_BOARD
#define PLAYER_BOARD "player"
#endif
#ifndef PLAYER_DEFAULT_BACKEND
#define PLAYER_DEFAULT_BACKEND "sdl"
#endif
#ifndef PLAYER_DEFAULT_NET
#define PLAYER_DEFAULT_NET "auto"
#endif
#ifndef PLAYER_DEFAULT_FULLSCREEN
#define PLAYER_DEFAULT_FULLSCREEN 0
#endif
#ifndef PLAYER_DEFAULT_TURN_WINDOW
#define PLAYER_DEFAULT_TURN_WINDOW 0
#endif

player_config_t g_cfg;

static char s_id2[16], s_output2_input[128];
static bool s_id_set;

static void mkdirs(const char *path)
{
    char p[600];
    snprintf(p, sizeof p, "%s", path);
    for (char *c = p + 1; *c; c++) {
        if (*c == '/' || *c == '\\') {
            char s = *c;
            *c = 0;
            mkdir_one(p);
            *c = s;
        }
    }
    mkdir_one(p);
}

#ifndef _WIN32
static const char *home_dir(void)
{
    const char *h = getenv("HOME");
#ifdef _WIN32
    if (!h) h = getenv("USERPROFILE");
#endif
    return h ? h : ".";
}
#endif

/* Where config and data live by default. */
static void default_dirs(char *conf, int cn, char *data, int dn)
{
#if defined(_WIN32)
    const char *a = getenv("APPDATA");
    snprintf(conf, (size_t)cn, "%s\\DisplaySK\\player.conf", a ? a : ".");
    snprintf(data, (size_t)dn, "%s\\DisplaySK", a ? a : ".");
#elif defined(__APPLE__)
    snprintf(conf, (size_t)cn, "%s/Library/Application Support/DisplaySK/player.conf", home_dir());
    snprintf(data, (size_t)dn, "%s/Library/Application Support/DisplaySK", home_dir());
#else
    struct stat st;
    if (stat("/etc/displaysk/player.conf", &st) == 0) snprintf(conf, (size_t)cn, "/etc/displaysk/player.conf");
    else {
        const char *x = getenv("XDG_CONFIG_HOME");
        if (x) snprintf(conf, (size_t)cn, "%s/displaysk/player.conf", x);
        else snprintf(conf, (size_t)cn, "%s/.config/displaysk/player.conf", home_dir());
    }
    if (geteuid() == 0) snprintf(data, (size_t)dn, "/var/lib/displaysk");
    else {
        const char *x = getenv("XDG_DATA_HOME");
        if (x) snprintf(data, (size_t)dn, "%s/displaysk", x);
        else snprintf(data, (size_t)dn, "%s/.local/share/displaysk", home_dir());
    }
#endif
}

/* Display id from the host name: ^[a-z0-9_]{1,15}$ */
static void id_from_host(char *out, int n)
{
    char h[256] = "";
    gethostname(h, sizeof h);
    int k = 0;
    for (const char *p = h; *p && *p != '.' && k < n - 1 && k < 15; p++) {
        char c = (char)tolower((unsigned char)*p);
        out[k++] = (isalnum((unsigned char)c) && (unsigned char)c < 128) ? c : '_';
    }
    out[k] = 0;
    if (!k) snprintf(out, (size_t)n, "player");
}

static bool valid_id(const char *s)
{
    size_t n = strlen(s);
    if (n < 1 || n > 15) return false;
    static const char *reserved[] = { "announce", "list", "scene", "scenes", "activescene", "all" };
    for (size_t i = 0; i < sizeof reserved / sizeof *reserved; i++) if (!strcmp(s, reserved[i])) return false;
    for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || (*s >= '0' && *s <= '9') || *s == '_')) return false;
    return true;
}

static bool truthy(const char *v) { return !strcasecmp(v, "1") || !strcasecmp(v, "yes") || !strcasecmp(v, "true") || !strcasecmp(v, "on"); }

#define CP(dst, v) snprintf(dst, sizeof(dst), "%s", v)

/* One setting; false if unknown or bad. */
static bool set_opt(const char *k, const char *v)
{
    if (!strcmp(k, "id")) { if (strlen(v) >= sizeof g_cfg.id) return false; CP(g_cfg.id, v); s_id_set = true; }
    else if (!strcmp(k, "id2")) { if (strlen(v) >= sizeof s_id2) return false; CP(s_id2, v); }
    else if (!strcmp(k, "board")) CP(g_cfg.board, v);
    else if (!strcmp(k, "server")) {
        /* "host", "host:port" (the menuconfig MAST_SK_HOST/PORT), or an address as on the
           Settings screen: ws://, wss://, http://, https:// (MAST_SK_TLS) */
        if (strstr(v, "://"))
            return sk_url_parse(v, g_cfg.sk_host, sizeof g_cfg.sk_host, &g_cfg.sk_port, &g_cfg.sk_tls) == SKU_OK;
        g_cfg.sk_tls = false;
        const char *c = strrchr(v, ':');
        if (c && !strchr(v, ']') && strchr(v, ':') == c) {
            snprintf(g_cfg.sk_host, sizeof g_cfg.sk_host, "%.*s", (int)(c - v), v);
            g_cfg.sk_port = atoi(c + 1);
        } else CP(g_cfg.sk_host, v);
    }
    else if (!strcmp(k, "port")) g_cfg.sk_port = atoi(v);
    else if (!strcmp(k, "token")) CP(g_cfg.sk_token, v);
    else if (!strcmp(k, "rotation-offset")) g_cfg.rot_offset = atoi(v);
    else if (!strcmp(k, "backend")) {
        if (!strcmp(v, "qt")) g_cfg.backend = PB_QT;
#if defined(PLAYER_HAS_QT)
        else if (!strcmp(v, "sdl")) g_cfg.backend = PB_QT;   /* settings written for the players up to 0.5.1 */
#else
        else if (!strcmp(v, "sdl")) g_cfg.backend = PB_SDL;
#endif
        else if (!strcmp(v, "drm")) g_cfg.backend = PB_DRM;
        else if (!strcmp(v, "fbdev")) g_cfg.backend = PB_FBDEV;
        else return false;
    }
    else if (!strcmp(k, "dual")) {
        if (!strcmp(v, "off") || !strcmp(v, "single")) g_cfg.dual = PD_SINGLE;
        else if (!strcmp(v, "mirror")) g_cfg.dual = PD_MIRROR;
        else if (!strcmp(v, "independent")) g_cfg.dual = PD_INDEPENDENT;
        else return false;
    }
    else if (!strcmp(k, "output")) CP(g_cfg.output, v);
    else if (!strcmp(k, "output2")) CP(g_cfg.output2, v);
    else if (!strcmp(k, "card")) CP(g_cfg.card, v);
    else if (!strcmp(k, "fbdev")) CP(g_cfg.fbdev, v);
    else if (!strcmp(k, "size")) {
        int w = 0, h = 0;
        if (sscanf(v, "%dx%d", &w, &h) != 2 || w < 0 || h < 0 || w > 8192 || h > 8192) return false;
        g_cfg.width = w;
        g_cfg.height = h;
    }
    else if (!strcmp(k, "fullscreen")) g_cfg.fullscreen = truthy(v);
    else if (!strcmp(k, "window-frame")) g_cfg.window_frame = truthy(v);
    else if (!strcmp(k, "turn-window")) g_cfg.turn_window = truthy(v);
    else if (!strcmp(k, "instance")) g_cfg.instance = atoi(v);
    else if (!strcmp(k, "drm-fd")) g_cfg.drm_fd = atoi(v);
    else if (!strcmp(k, "input")) CP(g_cfg.input, v);
    else if (!strcmp(k, "input2")) CP(s_output2_input, v);
    else if (!strcmp(k, "input-exclude")) CP(g_cfg.input_exclude, v);
    else if (!strcmp(k, "touch-swap-xy")) g_cfg.touch_swap_xy = truthy(v);
    else if (!strcmp(k, "touch-invert-x")) g_cfg.touch_invert_x = truthy(v);
    else if (!strcmp(k, "touch-invert-y")) g_cfg.touch_invert_y = truthy(v);
    else if (!strcmp(k, "swipe-min-px")) g_cfg.swipe_min_px = atoi(v);
    else if (!strcmp(k, "long-press-ms")) g_cfg.long_ms = atoi(v);
    else if (!strcmp(k, "hide-cursor")) g_cfg.hide_cursor = truthy(v);
    else if (!strcmp(k, "network")) {
        if (!strcmp(v, "auto")) g_cfg.net = PN_AUTO;
        else if (!strcmp(v, "system")) g_cfg.net = PN_SYSTEM;
        else if (!strcmp(v, "networkmanager") || !strcmp(v, "nm")) g_cfg.net = PN_NM;
        else return false;
    }
    else if (!strcmp(k, "data-dir")) CP(g_cfg.data_dir, v);
    else if (!strcmp(k, "verbose")) g_cfg.verbose = truthy(v);
    else if (!strcmp(k, "test-stdin")) g_cfg.test_stdin = truthy(v);
    else if (!strcmp(k, "test-file")) CP(g_cfg.test_file, v);
    else return false;
    return true;
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    if (e - s >= 2 && ((*s == '"' && e[-1] == '"') || (*s == '\'' && e[-1] == '\''))) { e[-1] = 0; s++; }
    return s;
}

static bool load_file(const char *path, bool must)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        if (must) fprintf(stderr, "cannot open config file %s: %s\n", path, strerror(errno));
        return !must;
    }
    char line[1024];
    int ln = 0;
    bool ok = true;
    while (fgets(line, sizeof line, f)) {
        ln++;
        char *s = trim(line);
        if (!*s || *s == '#' || *s == ';') continue;
        char *eq = strchr(s, '=');
        if (!eq) { fprintf(stderr, "%s:%d: expected key = value\n", path, ln); ok = false; continue; }
        *eq = 0;
        char *k = trim(s), *v = trim(eq + 1);
        for (char *p = k; *p; p++) if (*p == '_') *p = '-';
        if (!set_opt(k, v)) { fprintf(stderr, "%s:%d: unknown setting or bad value: %s = %s\n", path, ln, k, v); ok = false; }
    }
    fclose(f);
    return ok;
}

void player_config_usage(const char *argv0)
{
    fprintf(stderr,
        "DisplaySK player (%s)\n"
        "usage: %s [--config FILE] [--option value ...]\n"
        "  --id ID                display id, ^[a-z0-9_]{1,15}$ (default: from the host name)\n"
        "  --server HOST[:PORT]   fixed Signal K server, or wss://HOST[:PORT] with SSL on\n"
        "                         (default: Settings screen, then mDNS)\n"
        "  --token TOKEN          fixed Signal K token (default: device access request)\n"
        "  --backend qt|sdl|drm|fbdev   (what this build has; sdl also means qt in the Qt players)\n"
        "  --size WxH             panel size (default 1280x720)\n"
        "  --fullscreen yes|no    (sdl, qt; F11 toggles)\n"
        "  --turn-window yes|no   (sdl, qt) a portrait layout turns the window, not the picture\n"
        "  --output N|NAME        display index (sdl, qt), or DRM connector (HDMI-A-1)\n"
        "  --dual off|mirror|independent   two outputs: same picture, or one DisplaySK each\n"
        "  --output2, --id2, --input2      the second output's settings (dual independent)\n"
        "  --card /dev/dri/cardN  (drm)    --fbdev /dev/fb0 (fbdev)\n"
        "  --input LIST           evdev devices to use: comma-separated name or path parts\n"
        "  --touch-swap-xy, --touch-invert-x, --touch-invert-y yes|no\n"
        "  --rotation-offset DEG  panels whose native orientation is portrait\n"
        "  --network auto|system|networkmanager   Wi-Fi on the Settings screen\n"
        "  --data-dir DIR         where the token, server and Wi-Fi choice are kept\n"
        "  --verbose yes\n"
        "Every option can also be written as 'name = value' in the config file.\n",
        PLAYER_BOARD, argv0);
}

bool player_config_load(int argc, char **argv)
{
    memset(&g_cfg, 0, sizeof g_cfg);
    s_id2[0] = 0;
    s_output2_input[0] = 0;
    s_id_set = false;
    CP(g_cfg.board, PLAYER_BOARD);
    g_cfg.sk_port = 3000;
    set_opt("backend", PLAYER_DEFAULT_BACKEND);
    set_opt("network", PLAYER_DEFAULT_NET);
    g_cfg.fullscreen = PLAYER_DEFAULT_FULLSCREEN;
    g_cfg.window_frame = true;
    g_cfg.turn_window = PLAYER_DEFAULT_TURN_WINDOW;
    g_cfg.width = 1280;
    g_cfg.height = 720;
    g_cfg.swipe_min_px = 80;
    g_cfg.long_ms = 1000;
    g_cfg.drm_fd = -1;
    CP(g_cfg.fbdev, "/dev/fb0");

    char data[512];
    default_dirs(g_cfg.config_file, sizeof g_cfg.config_file, data, sizeof data);
    bool explicit_conf = false;
    for (int i = 1; i < argc - 1; i++) {
        if (!strcmp(argv[i], "--config")) { CP(g_cfg.config_file, argv[i + 1]); explicit_conf = true; }
    }
    if (!load_file(g_cfg.config_file, explicit_conf)) return false;

    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "-h") || !strcmp(a, "--help")) { player_config_usage(argv[0]); return false; }
        if (strncmp(a, "--", 2) != 0) { fprintf(stderr, "unexpected argument: %s\n", a); return false; }
        char key[64];
        const char *val;
        const char *eq = strchr(a, '=');
        if (eq) { snprintf(key, sizeof key, "%.*s", (int)(eq - a - 2), a + 2); val = eq + 1; }
        else {
            CP(key, a + 2);
            if (i + 1 >= argc) { fprintf(stderr, "%s needs a value\n", a); return false; }
            val = argv[++i];
        }
        if (!strcmp(key, "config")) continue;
        if (!set_opt(key, val)) { fprintf(stderr, "unknown option or bad value: --%s %s\n", key, val); return false; }
    }

    /* the second display of a dual independent set-up */
    if (g_cfg.instance == 2) {
        if (s_id2[0]) CP(g_cfg.id, s_id2);
        else if (s_id_set) {
            char b[16];
            snprintf(b, sizeof b, "%.13s_2", g_cfg.id);
            CP(g_cfg.id, b);
            s_id_set = true;
        }
        if (g_cfg.output2[0]) CP(g_cfg.output, g_cfg.output2);
        if (s_output2_input[0]) CP(g_cfg.input, s_output2_input);
    }
    if (!s_id_set) {
        char b[16];
        id_from_host(b, sizeof b);
        if (g_cfg.instance == 2) {
            char b2[16];
            snprintf(b2, sizeof b2, "%.13s_2", b);
            CP(b, b2);
        }
        CP(g_cfg.id, b);
    }
    if (!valid_id(g_cfg.id)) {
        fprintf(stderr, "bad display id \"%s\": use 1-15 of a-z 0-9 _ (not announce, list, scene, scenes, activescene, all)\n", g_cfg.id);
        return false;
    }
    if (!g_cfg.data_dir[0]) CP(g_cfg.data_dir, data);
    /* one data folder per display id, as each board has its own NVS */
    size_t dl = strlen(g_cfg.data_dir);
    if (dl + 1 + strlen(g_cfg.id) >= sizeof g_cfg.data_dir) { fprintf(stderr, "data-dir too long\n"); return false; }
    g_cfg.data_dir[dl] = '/';
    memcpy(g_cfg.data_dir + dl + 1, g_cfg.id, strlen(g_cfg.id) + 1);
    mkdirs(g_cfg.data_dir);
    if (g_cfg.swipe_min_px <= 0) g_cfg.swipe_min_px = 80;
    if (g_cfg.long_ms <= 0) g_cfg.long_ms = 1000;
    return true;
}

const char *player_data_path(const char *name, char *out, int n)
{
    snprintf(out, (size_t)n, "%s/%s", g_cfg.data_dir, name);
    return out;
}
