/*
 * Splash screen (see splash.h). The image is decoded by LVGL's own decoders:
 * lodepng (PNG from memory), the BMP decoder (it reads files only, so the image
 * is handed over as a memory-mapped file, LV_USE_FS_MEMFS) and lv_gif (animated).
 * The BMP decoder hands out one line at a time, which LVGL cannot scale: its
 * lines are gathered into one draw buffer first.
 */
#include "splash.h"

#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"
#include "src/lvgl_private.h"   /* lv_image_cache_drop() and lv_image_decoder_dsc_t: not in lvgl.h in 9.6 */
#include "splash_store.h"

static const char *TAG = "splash";

extern const uint8_t splash_logo_png[];   /* splash_logo.c, generated from splash/displaysk.png */
extern const uint32_t splash_logo_png_size;

static lv_obj_t *s_box, *s_img;
static uint8_t *s_buf;                    /* the stored image (PSRAM), NULL = the logo */
static lv_image_dsc_t s_dsc;              /* PNG and GIF from memory */
static lv_fs_path_ex_t s_path;            /* BMP as a memory-mapped file */
static lv_draw_buf_t *s_bmp;              /* the BMP, decoded */
static uint8_t s_fmt;
static int s_w, s_h;                      /* image size in pixels */
static int32_t s_fit_w = -1, s_fit_h = -1;
static int64_t s_start, s_until;

bool splash_is_open(void) { return s_box != NULL; }

static void fit(void)
{
    int32_t bw = lv_obj_get_width(s_box), bh = lv_obj_get_height(s_box);
    if (bw == s_fit_w && bh == s_fit_h) return;
    s_fit_w = bw;
    s_fit_h = bh;
    /* larger than the screen: shrink to fit; never enlarge (keeps it sharp) */
    uint32_t scale = LV_SCALE_NONE;
    if (s_w > bw || s_h > bh) {
        uint32_t sx = (uint32_t)bw * LV_SCALE_NONE / (uint32_t)s_w, sy = (uint32_t)bh * LV_SCALE_NONE / (uint32_t)s_h;
        scale = sx < sy ? sx : sy;
        if (scale < 1) scale = 1;
    }
    lv_image_set_scale(s_img, scale);
    lv_obj_center(s_img);
}

/* The whole BMP through LVGL's decoder, line by line, into one draw buffer. */
static lv_draw_buf_t *bmp_decode(const char *path)
{
    lv_image_decoder_dsc_t d;
    if (lv_image_decoder_open(&d, path, NULL) != LV_RESULT_OK) return NULL;
    int32_t w = d.header.w, h = d.header.h;
    lv_draw_buf_t *out = lv_draw_buf_create(w, h, d.header.cf, LV_STRIDE_AUTO);
    lv_area_t full = { 0, 0, w - 1, h - 1 }, part = { LV_COORD_MIN, LV_COORD_MIN, LV_COORD_MIN, LV_COORD_MIN };
    int rows = 0;
    while (out && lv_image_decoder_get_area(&d, &full, &part) == LV_RESULT_OK && d.decoded) {
        for (int32_t y = part.y1; y <= part.y2 && y >= 0 && y < h; y++, rows++) {
            const uint8_t *src = d.decoded->data + (size_t)(y - part.y1) * d.decoded->header.stride;
            uint32_t n = d.decoded->header.stride < out->header.stride ? d.decoded->header.stride : out->header.stride;
            memcpy(out->data + (size_t)y * out->header.stride, src, n);
        }
        if (part.y2 >= h - 1) break;
    }
    lv_image_decoder_close(&d);
    if (out && rows < h) {
        lv_draw_buf_destroy(out);
        out = NULL;
    }
    return out;
}

static void click_cb(lv_event_t *e)
{
    (void)e;
    splash_close();
}

void splash_show(void)
{
    splash_cfg_t c;
    splash_store_read(&c);
    if (c.ms == 0) return;   /* turned off in the editor */
    s_buf = splash_store_load(&c);
    s_fmt = s_buf ? c.fmt : SPL_PNG;
    const uint8_t *data = s_buf ? s_buf : splash_logo_png;
    uint32_t size = s_buf ? c.size : splash_logo_png_size;
    if (splash_sniff(data, size, &s_w, &s_h) == SPL_NONE) return;

    s_box = lv_obj_create(lv_layer_top());   /* above the pages, the page title and Settings */
    lv_obj_remove_style_all(s_box);
    lv_obj_set_size(s_box, lv_pct(100), lv_pct(100));
    lv_obj_set_style_bg_color(s_box, lv_color_hex(c.bg), 0);
    lv_obj_set_style_bg_opa(s_box, LV_OPA_COVER, 0);
    lv_obj_set_scrollable(s_box, false);
    lv_obj_add_event_cb(s_box, click_cb, LV_EVENT_CLICKED, NULL);   /* a tap skips it */

    s_dsc = (lv_image_dsc_t){ 0 };
    s_dsc.header.magic = LV_IMAGE_HEADER_MAGIC;
    s_dsc.header.cf = LV_COLOR_FORMAT_RAW_ALPHA;
    s_dsc.header.w = s_w;
    s_dsc.header.h = s_h;
    s_dsc.data = data;
    s_dsc.data_size = size;
    if (s_fmt == SPL_GIF) {
        s_img = lv_gif_create(s_box);
        lv_gif_set_src(s_img, &s_dsc);
    } else {
        s_img = lv_image_create(s_box);
        if (s_fmt == SPL_BMP) {
            lv_fs_make_path_from_buffer(&s_path, LV_FS_MEMFS_LETTER, data, size, "bmp");
            s_bmp = bmp_decode(s_path.path);
            if (s_bmp) lv_image_set_src(s_img, s_bmp);
            else ESP_LOGW(TAG, "BMP not decoded");
        } else {
            lv_image_set_src(s_img, &s_dsc);
        }
    }
    lv_obj_set_clickable(s_img, false);
    lv_obj_update_layout(s_box);
    s_fit_w = s_fit_h = -1;   /* a new image: fit it even on a screen of the same size */
    fit();
    s_start = esp_timer_get_time() / 1000;
    s_until = s_start + c.ms;
    ESP_LOGI(TAG, "%s %dx%d, up to %lu ms", s_buf ? splash_fmt_name(c.fmt) : "built-in logo", s_w, s_h,
             (unsigned long)c.ms);
}

void splash_close(void)
{
    if (!s_box) return;
    lv_obj_delete(s_box);   /* the gif (its timer) goes with it */
    s_box = s_img = NULL;
    if (s_bmp) {
        lv_image_cache_drop(s_bmp);
        lv_draw_buf_destroy(s_bmp);
        s_bmp = NULL;
    } else {
        lv_image_cache_drop(&s_dsc);
    }
    if (s_buf) heap_caps_free(s_buf);
    s_buf = NULL;
    ESP_LOGI(TAG, "splash closed after %ld ms", (long)(esp_timer_get_time() / 1000 - s_start));
}

void splash_poll(bool data, int64_t now_ms)
{
    if (!s_box) return;
    if (data || now_ms >= s_until) {
        splash_close();
        return;
    }
    fit();   /* the screen turned (portrait layout) */
}
