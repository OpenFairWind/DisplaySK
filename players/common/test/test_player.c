/* Host tests of the players' pure parts (Linux: needs linux/input.h).
 *   players/common/test/run.sh   (or in the Linux build container)
 * nmcli parsing, Linux keys -> the firmware's keyboard logic, settings parsing. */
#include <assert.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hid_boot.h"
#include "player_config.h"
#include "player_pure.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void test_nm(void)
{
    char l1[] = "Pontoon B\\:2:35:WPA1 WPA2";
    char *f[4];
    CHECK(nm_split(l1, f, 4) == 3);
    CHECK(!strcmp(f[0], "Pontoon B:2") && !strcmp(f[1], "35") && !strcmp(f[2], "WPA1 WPA2"));
    char l2[] = ":20:WPA2";                       /* hidden network */
    CHECK(nm_split(l2, f, 4) == 3 && f[0][0] == 0);
    char l3[] = "yes:Back\\\\slash:72";          /* \\ -> \ */
    CHECK(nm_split(l3, f, 4) == 3 && !strcmp(f[1], "Back\\slash"));
    char l4[] = "a:b:c:d:e";                      /* more fields than asked: the rest stays in the last */
    CHECK(nm_split(l4, f, 3) == 3 && !strcmp(f[2], "c:d:e"));
    char l5[] = "GENERAL.STATE:100 (connected)";
    CHECK(nm_split(l5, f, 2) == 2 && !strcmp(f[1], "100 (connected)"));
}

/* Press keys as input_evdev.c does: a boot report from the Linux codes held. */
typedef struct { uint8_t cur[8], prev[8]; bool caps; } kb_t;
static int press(kb_t *k, const int *codes, int n, uint32_t *out)
{
    memset(k->cur, 0, 8);
    int s = 2;
    for (int i = 0; i < n; i++) {
        uint8_t m = evdev_mod_bit(codes[i]);
        if (m) k->cur[0] |= m;
        else if (evdev_hid_usage(codes[i]) && s < 8) k->cur[s++] = evdev_hid_usage(codes[i]);
    }
    int r = hid_kbd_new_keys(k->prev, k->cur, &k->caps, out, 8);
    memcpy(k->prev, k->cur, 8);
    return r;
}
static uint32_t one(kb_t *k, int a, int b)
{
    uint32_t out[8];
    int codes[2] = { a, b };
    int n = press(k, codes, b ? 2 : 1, out);
    uint32_t r = n == 1 ? out[0] : 0;
    press(k, NULL, 0, out);   /* release all */
    return r;
}

static void test_keys(void)
{
    kb_t k;
    memset(&k, 0, sizeof k);
    CHECK(one(&k, KEY_A, 0) == 'a');
    CHECK(one(&k, KEY_LEFTSHIFT, KEY_A) == 'A');
    CHECK(one(&k, KEY_RIGHTSHIFT, KEY_1) == '!');
    CHECK(one(&k, KEY_0, 0) == '0');
    CHECK(one(&k, KEY_SPACE, 0) == ' ');
    CHECK(one(&k, KEY_DOT, 0) == '.');
    CHECK(one(&k, KEY_LEFTSHIFT, KEY_SEMICOLON) == ':');
    CHECK(one(&k, KEY_ENTER, 0) == HK_ENTER);
    CHECK(one(&k, KEY_KPENTER, 0) == HK_ENTER);
    CHECK(one(&k, KEY_ESC, 0) == HK_ESC);
    CHECK(one(&k, KEY_TAB, 0) == HK_NEXT);
    CHECK(one(&k, KEY_LEFTSHIFT, KEY_TAB) == HK_PREV);
    CHECK(one(&k, KEY_BACKSPACE, 0) == HK_BACKSPACE);
    CHECK(one(&k, KEY_DELETE, 0) == HK_DEL);
    CHECK(one(&k, KEY_F2, 0) == HK_F2);
    CHECK(one(&k, KEY_UP, 0) == HK_UP && one(&k, KEY_DOWN, 0) == HK_DOWN);
    CHECK(one(&k, KEY_LEFT, 0) == HK_LEFT && one(&k, KEY_RIGHT, 0) == HK_RIGHT);
    CHECK(one(&k, KEY_PAGEUP, 0) == HK_PGUP && one(&k, KEY_PAGEDOWN, 0) == HK_PGDN);
    CHECK(one(&k, KEY_HOME, 0) == HK_HOME && one(&k, KEY_END, 0) == HK_END);
    CHECK(one(&k, KEY_F1, 0) == 0);              /* not used by the UI */
    CHECK(one(&k, KEY_CAPSLOCK, 0) == 0 && k.caps);
    CHECK(one(&k, KEY_B, 0) == 'B');             /* Caps Lock: letters only */
    CHECK(one(&k, KEY_2, 0) == '2');
    CHECK(one(&k, KEY_CAPSLOCK, 0) == 0 && !k.caps);
    CHECK(evdev_hid_usage(-1) == 0 && evdev_hid_usage(KEY_MAX) == 0);
    /* a key held while another goes down: only the new one */
    uint32_t out[8];
    int ab[2] = { KEY_A, KEY_B }, a1[1] = { KEY_A };
    press(&k, a1, 1, out);
    CHECK(press(&k, ab, 2, out) == 1 && out[0] == 'b');
    press(&k, NULL, 0, out);
}

static bool load(const char **args, int n)
{
    char *argv[32];
    argv[0] = "player";
    for (int i = 0; i < n; i++) argv[i + 1] = (char *)args[i];
    return player_config_load(n + 1, argv);
}

static void test_config(void)
{
    char dir[] = "/tmp/dsk-test-XXXXXX";
    assert(mkdtemp(dir));
    char conf[128];
    snprintf(conf, sizeof conf, "%s/player.conf", dir);
    FILE *f = fopen(conf, "w");
    fprintf(f, "# comment\nid = cockpit\nserver = 10.0.0.5:3001\n  size = 800x1280  \nbackend=drm\n"
               "dual = independent\noutput = HDMI-A-1\noutput2 = HDMI-A-2\ninput2 = usb-0:1.2\n"
               "touch_swap_xy = yes\nnetwork = networkmanager\n");
    fclose(f);
    const char *a1[] = { "--config", conf, "--data-dir", dir };
    CHECK(load(a1, 4));
    CHECK(!strcmp(g_cfg.id, "cockpit") && !strcmp(g_cfg.sk_host, "10.0.0.5") && g_cfg.sk_port == 3001);
    CHECK(g_cfg.width == 800 && g_cfg.height == 1280 && g_cfg.backend == PB_DRM && g_cfg.dual == PD_INDEPENDENT);
    CHECK(g_cfg.touch_swap_xy && g_cfg.net == PN_NM && !strcmp(g_cfg.output, "HDMI-A-1"));
    CHECK(strstr(g_cfg.data_dir, "/cockpit") != NULL);
    /* the command line wins; the second display of a dual set-up */
    const char *a2[] = { "--config", conf, "--data-dir", dir, "--instance", "2", "--server=boat.local" };
    CHECK(load(a2, 7));
    CHECK(!strcmp(g_cfg.id, "cockpit_2") && !strcmp(g_cfg.output, "HDMI-A-2") && !strcmp(g_cfg.input, "usb-0:1.2"));
    CHECK(!strcmp(g_cfg.sk_host, "boat.local") && g_cfg.sk_port == 3001 && !g_cfg.sk_tls);
    const char *a3[] = { "--config", conf, "--data-dir", dir, "--instance", "2", "--id2", "helm" };
    CHECK(load(a3, 8) && !strcmp(g_cfg.id, "helm"));
    /* an address with a scheme, as on the Settings screen */
    const char *a5[] = { "--config", conf, "--data-dir", dir, "--server", "wss://boat.local:3443" };
    CHECK(load(a5, 6) && !strcmp(g_cfg.sk_host, "boat.local") && g_cfg.sk_port == 3443 && g_cfg.sk_tls);
    const char *a6[] = { "--config", conf, "--data-dir", dir, "--server", "ws://10.0.0.7:3000/signalk" };
    CHECK(load(a6, 6) && !strcmp(g_cfg.sk_host, "10.0.0.7") && g_cfg.sk_port == 3000 && !g_cfg.sk_tls);
    const char *b7[] = { "--config", conf, "--data-dir", dir, "--server", "tcp://10.0.0.7" };
    CHECK(!load(b7, 6));
    /* bad values are refused */
    const char *b1[] = { "--config", conf, "--data-dir", dir, "--id", "List" };
    CHECK(!load(b1, 6));
    const char *b2[] = { "--config", conf, "--data-dir", dir, "--id", "list" };
    CHECK(!load(b2, 6));
    const char *b3[] = { "--config", conf, "--data-dir", dir, "--id", "abcdefghijklmnop" };
    CHECK(!load(b3, 6));
    const char *b4[] = { "--config", conf, "--backend", "x11" };
    CHECK(!load(b4, 4));
    const char *b5[] = { "--config", conf, "--size", "big" };
    CHECK(!load(b5, 4));
    const char *b6[] = { "--config", "/nonexistent/player.conf" };
    CHECK(!load(b6, 2));
    /* no id anywhere: one from the host name, always valid */
    const char *a4[] = { "--config", "/dev/null", "--data-dir", dir };
    CHECK(load(a4, 4) && strlen(g_cfg.id) >= 1 && strlen(g_cfg.id) <= 15);
    for (const char *p = g_cfg.id; *p; p++) CHECK((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '_');
    printf("id from the host name: %s\n", g_cfg.id);
}

int main(void)
{
    test_nm();
    test_keys();
    test_config();
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    printf("player tests: all passed\n");
    return 0;
}
