/*
 * Two independent outputs (dual = independent): one player process per output,
 * each a DisplaySK of its own (its own display id, layout, page, Settings and
 * data folder). The firmware UI keeps its state in statics, so two displays
 * means two processes.
 *
 *  - drm: this process opens the card as DRM master and leases each output
 *    (connector + CRTC + primary plane) to a child, which drives it alone.
 *  - sdl, qt: each child opens a full-screen window on its own display.
 *  - fbdev: each child opens its own framebuffer (output = /dev/fb0, output2 = /dev/fb1).
 *
 * A child that stops is started again (after 2 s; 30 s after a settings error).
 */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "esp_log.h"
#include "plat.h"
#include "player.h"
#include "player_config.h"

#define DESKTOP(b) ((b) == PB_SDL || (b) == PB_QT)

static const char *TAG = "supervisor";

#ifdef PLAYER_HAS_DRM
/* backend_drm.c: lease two outputs; fds[i] = lessee fd, names[i] = connector name */
int drm_lease_outputs(const char *want1, const char *want2, int fds[2], char names[2][32]);
#endif

static volatile sig_atomic_t s_stop;
static void on_term(int s) { (void)s; s_stop = 1; }

static pid_t spawn(int argc, char **argv, int inst, const char *output, int fd)
{
    pid_t pid = fork();
    if (pid != 0) return pid;
    char **av = calloc((size_t)argc + 10, sizeof *av);
    int n = 0;
    for (int i = 0; i < argc; i++) av[n++] = argv[i];
    char ib[8], fb[16];
    snprintf(ib, sizeof ib, "%d", inst);
    av[n++] = "--instance"; av[n++] = ib;
    if (output && output[0]) {
        av[n++] = g_cfg.backend == PB_FBDEV ? "--fbdev" : "--output";
        av[n++] = (char *)output;
    }
    if (fd >= 0) {
        snprintf(fb, sizeof fb, "%d", fd);
        av[n++] = "--drm-fd"; av[n++] = fb;
    }
    if (DESKTOP(g_cfg.backend)) { av[n++] = "--fullscreen"; av[n++] = "yes"; }
    av[n] = NULL;
    char self[1024];
    ssize_t l = readlink("/proc/self/exe", self, sizeof self - 1);
    if (l > 0) { self[l] = 0; execv(self, av); }
    execvp(argv[0], av);
    fprintf(stderr, "cannot start %s: %s\n", argv[0], strerror(errno));
    _exit(127);
}

int supervisor_run(int argc, char **argv)
{
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);
    char outs[2][64] = { "", "" };
    int fds[2] = { -1, -1 };

    if (g_cfg.backend == PB_DRM) {
#ifdef PLAYER_HAS_DRM
        char names[2][32];
        for (int tries = 0; !s_stop; tries++) {
            if (drm_lease_outputs(g_cfg.output, g_cfg.output2, fds, names) == 0) break;
            if (tries == 0) ESP_LOGW(TAG, "two connected outputs not found yet: retrying every 5 s");
            plat_sleep_ms(5000);
        }
        if (s_stop) return 0;
        snprintf(outs[0], sizeof outs[0], "%s", names[0]);
        snprintf(outs[1], sizeof outs[1], "%s", names[1]);
#else
        ESP_LOGE(TAG, "no drm back-end in this build");
        return 2;
#endif
    } else if (DESKTOP(g_cfg.backend)) {
        snprintf(outs[0], sizeof outs[0], "%s", g_cfg.output[0] ? g_cfg.output : "0");
        snprintf(outs[1], sizeof outs[1], "%s", g_cfg.output2[0] ? g_cfg.output2 : "1");
    } else {
        snprintf(outs[0], sizeof outs[0], "%s", g_cfg.output[0] ? g_cfg.output : g_cfg.fbdev);
        snprintf(outs[1], sizeof outs[1], "%s", g_cfg.output2[0] ? g_cfg.output2 : "/dev/fb1");
    }
    ESP_LOGI(TAG, "two independent displays: %s and %s", outs[0], outs[1]);

    pid_t pid[2] = { 0, 0 };
    int64_t restart_at[2] = { 0, 0 };
    while (!s_stop) {
        for (int i = 0; i < 2; i++) {
            if (!pid[i] && plat_mono_us() >= restart_at[i]) {
                pid[i] = spawn(argc, argv, i + 1, outs[i], fds[i]);
                if (pid[i] < 0) { pid[i] = 0; restart_at[i] = plat_mono_us() + 5000000; }
                else ESP_LOGI(TAG, "display %d (%s): pid %d", i + 1, outs[i], (int)pid[i]);
            }
        }
        int st;
        pid_t p = waitpid(-1, &st, WNOHANG);
        if (p > 0) {
            for (int i = 0; i < 2; i++) {
                if (pid[i] != p) continue;
                int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
                ESP_LOGW(TAG, "display %d stopped (%d): starting it again", i + 1, code);
                pid[i] = 0;
                restart_at[i] = plat_mono_us() + (code == 2 ? 30000000 : 2000000);
            }
            continue;
        }
        plat_sleep_ms(200);
    }
    for (int i = 0; i < 2; i++) if (pid[i]) kill(pid[i], SIGTERM);
    for (int i = 0; i < 2; i++) if (pid[i]) waitpid(pid[i], NULL, 0);
    return 0;
}
