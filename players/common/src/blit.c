/* LVGL partial frames -> panel framebuffers, with the screen rotation applied in
   software, as esp_lvgl_port does on the board (lv_draw_sw_rotate). */
#include <stdlib.h>
#include <string.h>

#include "player.h"

void panel_area(lv_display_t *d, const lv_area_t *area, lv_area_t *out)
{
    *out = *area;
    if (lv_display_get_rotation(d) != LV_DISPLAY_ROTATION_0) lv_display_rotate_area(d, out);
}

static void put(const uint8_t *src, int sw, int sh, int sstride, const lv_area_t *pa, fb_target_t *t)
{
    /* clip the panel area to the target */
    for (int y = 0; y < sh; y++) {
        int ty = t->oy + pa->y1 + y;
        if (ty < 0 || ty >= t->h) continue;
        int x0 = t->ox + pa->x1, skip = 0, n = sw;
        if (x0 < 0) { skip = -x0; n -= skip; x0 = 0; }
        if (x0 + n > t->w) n = t->w - x0;
        if (n <= 0) continue;
        memcpy(t->px + (size_t)ty * (size_t)t->stride + (size_t)x0 * 4, src + (size_t)y * (size_t)sstride + (size_t)skip * 4, (size_t)n * 4);
    }
}

void blit_area(lv_display_t *d, const lv_area_t *area, const uint8_t *px, fb_target_t *t, int nt)
{
    int w = lv_area_get_width(area), h = lv_area_get_height(area);
    uint32_t sstride = lv_draw_buf_width_to_stride((uint32_t)w, LV_COLOR_FORMAT_XRGB8888);
    lv_display_rotation_t r = lv_display_get_rotation(d);
    lv_area_t pa;
    panel_area(d, area, &pa);
    if (r == LV_DISPLAY_ROTATION_0) {
        for (int i = 0; i < nt; i++) put(px, w, h, (int)sstride, &pa, &t[i]);
        return;
    }
    static uint8_t *tmp;
    static size_t tmp_n;
    size_t need = (size_t)w * (size_t)h * 4;
    if (need > tmp_n) {
        free(tmp);
        tmp = malloc(need);
        tmp_n = tmp ? need : 0;
        if (!tmp) return;
    }
    int rw = (r == LV_DISPLAY_ROTATION_180) ? w : h;
    int rh = (r == LV_DISPLAY_ROTATION_180) ? h : w;
    uint32_t dstride = (uint32_t)rw * 4;
    lv_draw_rotate(px, tmp, w, h, (int32_t)sstride, (int32_t)dstride, r, LV_COLOR_FORMAT_XRGB8888);
    for (int i = 0; i < nt; i++) put(tmp, rw, rh, (int)dstride, &pa, &t[i]);
}

void blit_area_logical(const lv_area_t *area, const uint8_t *px, fb_target_t *t)
{
    int w = lv_area_get_width(area), h = lv_area_get_height(area);
    uint32_t sstride = lv_draw_buf_width_to_stride((uint32_t)w, LV_COLOR_FORMAT_XRGB8888);
    put(px, w, h, (int)sstride, area, t);
}
