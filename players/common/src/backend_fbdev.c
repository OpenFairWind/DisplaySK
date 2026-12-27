/*
 * Linux framebuffer back-end (/dev/fb0): older set-ups without KMS. 32 bpp
 * (XRGB8888) is drawn straight in; 16 bpp (RGB565) is converted. The panel is
 * --size, centred in the framebuffer (the framebuffer size when larger than it).
 */
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include "esp_log.h"
#include "player.h"
#include "player_config.h"

static const char *TAG = "fbdev";

static uint8_t *s_map;
static uint8_t *s_shadow;     /* 16 bpp: draw in 32 bpp, convert the changed rows */
static int s_bpp, s_stride, s_w, s_h;
static fb_target_t s_tgt;

static void flush_cb(lv_display_t *d, const lv_area_t *area, uint8_t *px)
{
    blit_area(d, area, px, &s_tgt, 1);
    if (s_bpp == 16) {
        lv_area_t pa;
        panel_area(d, area, &pa);
        for (int y = pa.y1 + s_tgt.oy; y <= pa.y2 + s_tgt.oy; y++) {
            if (y < 0 || y >= s_h) continue;
            const uint32_t *src = (const uint32_t *)(s_shadow + (size_t)y * (size_t)s_tgt.stride);
            uint16_t *dst = (uint16_t *)(s_map + (size_t)y * (size_t)s_stride);
            for (int x = pa.x1 + s_tgt.ox; x <= pa.x2 + s_tgt.ox; x++) {
                if (x < 0 || x >= s_w) continue;
                uint32_t c = src[x];
                dst[x] = (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
            }
        }
    }
    lv_display_flush_ready(d);
}

lv_display_t *backend_fbdev_create(void)
{
    int fd = open(g_cfg.fbdev, O_RDWR | O_CLOEXEC);
    if (fd < 0) { ESP_LOGE(TAG, "%s: %s", g_cfg.fbdev, strerror(errno)); return NULL; }
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    if (ioctl(fd, FBIOGET_VSCREENINFO, &v) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &f) < 0) {
        ESP_LOGE(TAG, "%s: not a framebuffer", g_cfg.fbdev);
        close(fd);
        return NULL;
    }
    s_bpp = (int)v.bits_per_pixel;
    if (s_bpp != 32 && s_bpp != 16) { ESP_LOGE(TAG, "%d bpp not supported (32 or 16)", s_bpp); close(fd); return NULL; }
    s_w = (int)v.xres;
    s_h = (int)v.yres;
    s_stride = (int)f.line_length;
    s_map = mmap(NULL, (size_t)s_stride * (size_t)v.yres_virtual, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (s_map == MAP_FAILED) { ESP_LOGE(TAG, "mmap: %s", strerror(errno)); close(fd); return NULL; }
    memset(s_map, 0, (size_t)s_stride * (size_t)s_h);

    /* no console text or cursor over the pages */
    int tty = open("/dev/tty0", O_RDWR | O_CLOEXEC);
    if (tty >= 0) { ioctl(tty, KDSETMODE, KD_GRAPHICS); close(tty); }

    int pw = g_cfg.width && g_cfg.width <= s_w ? g_cfg.width : s_w;
    int ph = g_cfg.height && g_cfg.height <= s_h ? g_cfg.height : s_h;
    if (s_bpp == 32) {
        s_tgt = (fb_target_t){ s_map, s_stride, s_w, s_h, (s_w - pw) / 2, (s_h - ph) / 2 };
    } else {
        s_shadow = calloc((size_t)s_w * (size_t)s_h, 4);
        if (!s_shadow) return NULL;
        s_tgt = (fb_target_t){ s_shadow, s_w * 4, s_w, s_h, (s_w - pw) / 2, (s_h - ph) / 2 };
    }
    fb_target_t snap = { s_tgt.px + (size_t)s_tgt.oy * (size_t)s_tgt.stride + (size_t)s_tgt.ox * 4, s_tgt.stride, pw, ph, 0, 0 };
    if (s_bpp == 32) snapshot_set_target(&snap);
    input_evdev_view(s_w, s_h, s_tgt.ox, s_tgt.oy, pw, ph);
    ESP_LOGI(TAG, "%s: %dx%d %d bpp, panel %dx%d", g_cfg.fbdev, s_w, s_h, s_bpp, pw, ph);

    lv_display_t *d = lv_display_create(pw, ph);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_XRGB8888);
    size_t bsz = (size_t)pw * (size_t)ph / 4 * 4;
    void *b1 = malloc(bsz), *b2 = malloc(bsz);
    if (!b1 || !b2) return NULL;
    lv_display_set_buffers(d, b1, b2, (uint32_t)bsz, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush_cb);
    return d;
}
