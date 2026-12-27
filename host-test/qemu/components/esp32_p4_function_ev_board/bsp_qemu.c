/* The HDMI panel as a picture in PSRAM, behind the boards' own esp_lvgl_port: the same LVGL task,
 * partial draw buffer and software rotation. qemu.py copies the picture through QEMU's monitor. */
#include <string.h>
#include "bsp/esp32_p4_function_ev_board.h"
#include "esp_heap_caps.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io_interface.h"
#include "esp_log.h"
#include "qemu_dev.h"

static const char *TAG = "qemu";
uint8_t *g_fb;

static esp_lcd_panel_io_callbacks_t s_cbs;
static void *s_ctx;

static esp_err_t io_register(esp_lcd_panel_io_t *io, const esp_lcd_panel_io_callbacks_t *cbs, void *ctx)
{
    s_cbs = *cbs;
    s_ctx = ctx;
    return ESP_OK;
}

static esp_err_t draw_bitmap(esp_lcd_panel_t *p, int x1, int y1, int x2, int y2, const void *data)
{
    if (x1 < 0 || y1 < 0 || x2 > FB_W || y2 > FB_H || x1 >= x2 || y1 >= y2) {
        ESP_LOGE(TAG, "drawing outside the panel: %d,%d %d,%d", x1, y1, x2, y2);
        return ESP_ERR_INVALID_ARG;
    }
    const size_t row = (size_t)(x2 - x1) * 3;
    const uint8_t *s = data;
    for (int y = y1; y < y2; y++, s += row) memcpy(g_fb + ((size_t)y * FB_W + (size_t)x1) * 3, s, row);
    if (s_cbs.on_color_trans_done) s_cbs.on_color_trans_done(NULL, NULL, s_ctx);
    return ESP_OK;
}

static esp_err_t ok2(esp_lcd_panel_t *p, bool a, bool b) { return ESP_OK; }
static esp_err_t ok1(esp_lcd_panel_t *p, bool a) { return ESP_OK; }

lv_display_t *bsp_display_start(void)
{
    g_fb = heap_caps_calloc(FB_W * FB_H, 3, MALLOC_CAP_SPIRAM);
    if (!g_fb) return NULL;
    static esp_lcd_panel_io_t io = { .register_event_callbacks = io_register };
    static esp_lcd_panel_t panel = { .draw_bitmap = draw_bitmap, .mirror = ok2, .swap_xy = ok1, .disp_on_off = ok1 };
    const lvgl_port_cfg_t port = ESP_LVGL_PORT_INIT_CONFIG();
    if (lvgl_port_init(&port) != ESP_OK) return NULL;
    const lvgl_port_display_cfg_t cfg = {      /* as bsp_display_start() of the BSP */
        .io_handle = &io,
        .panel_handle = &panel,
        .buffer_size = 800 * 50,             /* BSP_LCD_DRAW_BUFF_SIZE */
        .hres = FB_W,
        .vres = FB_H,
        .color_format = LV_COLOR_FORMAT_RGB888,
        .flags = { .sw_rotate = true },
    };
    lv_display_t *d = lvgl_port_add_disp(&cfg);
    ESP_LOGI(TAG, "panel %dx%d at %p", FB_W, FB_H, g_fb);
    console_start();
    return d;
}

bool bsp_display_lock(uint32_t timeout_ms) { return lvgl_port_lock(timeout_ms); }
void bsp_display_unlock(void) { lvgl_port_unlock(); }
