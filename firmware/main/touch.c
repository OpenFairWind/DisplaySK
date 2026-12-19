/*
 * USB touchscreen input.
 *
 * The Sailproof screen's USB-A cable goes to one of the board's 4 USB host
 * ports (behind the FE1.1s hub). Every HID interface is opened and its report
 * descriptor parsed for the Tip Switch and absolute X/Y:
 *
 *  - touchscreens with X/Y feed an LVGL pointer input device: buttons,
 *    sliders and page swipes all work (LVGL rotates the points to portrait);
 *  - devices without usable X/Y fall back to tap = next page,
 *    long press = previous page.
 */
#include "touch.h"

#include <string.h>

#include "driver/gpio.h"
#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hid_touch_desc.h"
#include "sk_client.h"
#include "usb/hid_host.h"
#include "usb/usb_host.h"

static const char *TAG = "touch";

#define MAX_IFACES      6
#define BURST_GAP_MS    150   /* fallback for unknown devices: report silence = finger up */
#define RELEASE_LOST_MS 3000  /* no report for this long while "down" = treat as released */

typedef struct {
    hid_host_device_handle_t h;
    hid_touch_field_t field;
    volatile bool down;
    volatile uint16_t x, y;      /* 0..65535 */
    volatile int64_t last_ms;
} iface_t;

static iface_t s_if[MAX_IFACES];
static lv_display_t *s_disp;

static int64_t now_ms(void) { return esp_timer_get_time() / 1000; }

static void iface_cb(hid_host_device_handle_t h, const hid_host_interface_event_t ev, void *arg)
{
    iface_t *it = arg;
    switch (ev) {
    case HID_HOST_INTERFACE_EVENT_INPUT_REPORT: {
        uint8_t rep[64];
        size_t n = 0;
        if (hid_host_device_get_raw_input_report_data(h, rep, sizeof(rep), &n) != ESP_OK) break;
        it->last_ms = now_ms();
        if (it->field.found) {
            uint16_t x, y;
            if (hid_touch_read_xy(&it->field, rep, n, &x, &y)) { it->x = x; it->y = y; }
            int v = hid_touch_read(&it->field, rep, n);
            if (v >= 0) it->down = v;
        }
        break;
    }
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        ESP_LOGI(TAG, "touch device removed");
        hid_host_device_close(h);
        it->down = false;
        it->h = NULL;
        break;
    default:
        break;
    }
}

static void driver_cb(hid_host_device_handle_t h, const hid_host_driver_event_t ev, void *arg)
{
    if (ev != HID_HOST_DRIVER_EVENT_CONNECTED) return;

    hid_host_dev_params_t p;
    if (hid_host_device_get_params(h, &p) == ESP_OK && p.proto == HID_PROTOCOL_KEYBOARD) {
        return;   /* ignore keyboards */
    }

    iface_t *it = NULL;
    for (int i = 0; i < MAX_IFACES && !it; i++) {
        if (s_if[i].h == NULL) it = &s_if[i];
    }
    if (!it) {
        ESP_LOGW(TAG, "too many HID interfaces, ignoring one");
        return;
    }
    memset(it, 0, sizeof(*it));

    const hid_host_device_config_t cfg = { .callback = iface_cb, .callback_arg = it };
    if (hid_host_device_open(h, &cfg) != ESP_OK) return;
    it->h = h;

    size_t dlen = 0;
    const uint8_t *desc = hid_host_get_report_descriptor(h, &dlen);
    if (desc && hid_touch_parse(desc, dlen, &it->field)) {
        ESP_LOGI(TAG, "HID iface %d: %s at report %u bit %u, %s", p.iface_num,
                 it->field.is_tip ? "touch tip switch" : "mouse button",
                 it->field.report_id, it->field.bit_offset,
                 it->field.has_xy ? "absolute X/Y: swipes + widgets" : "no X/Y: tap/long-press only");
    } else {
        ESP_LOGW(TAG, "HID iface %d: no tip switch found, using activity detection", p.iface_num);
    }
    hid_host_device_start(h);
}

static void usb_lib_task(void *arg)
{
    for (;;) {
        uint32_t flags;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

/* LVGL pointer: first interface with X/Y that is touched. */
static void indev_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    static int32_t lx, ly;
    data->state = LV_INDEV_STATE_RELEASED;
    int64_t now = now_ms();
    for (int i = 0; i < MAX_IFACES; i++) {
        iface_t *it = &s_if[i];
        if (!it->h || !it->field.has_xy || !it->down) continue;
        if (now - it->last_ms > RELEASE_LOST_MS) continue;
        uint32_t nx = it->x, ny = it->y;
#if CONFIG_MAST_TOUCH_SWAP_XY
        uint32_t t = nx; nx = ny; ny = t;
#endif
#if CONFIG_MAST_TOUCH_INVERT_X
        nx = 65535 - nx;
#endif
#if CONFIG_MAST_TOUCH_INVERT_Y
        ny = 65535 - ny;
#endif
        /* points are in the panel's own (unrotated) frame; LVGL applies the rotation */
        int32_t w = lv_display_get_original_horizontal_resolution(s_disp);
        int32_t h = lv_display_get_original_vertical_resolution(s_disp);
        lx = (int32_t)(nx * (uint32_t)(w - 1) / 65535);
        ly = (int32_t)(ny * (uint32_t)(h - 1) / 65535);
        data->state = LV_INDEV_STATE_PRESSED;
        break;
    }
    data->point.x = lx;
    data->point.y = ly;
}

static void gesture_task(void *arg)
{
    touch_gesture_t g;
    touch_gesture_init(&g, CONFIG_MAST_TOUCH_MIN_TAP_MS, CONFIG_MAST_TOUCH_LONG_MS,
                       CONFIG_MAST_TOUCH_LOCKOUT_MS);
    for (;;) {
        int64_t now = now_ms();
        bool down = false;
        for (int i = 0; i < MAX_IFACES; i++) {
            iface_t *it = &s_if[i];
            if (!it->h || it->field.has_xy) continue;   /* X/Y devices go through LVGL */
            int64_t age = now - it->last_ms;
            if (it->field.found) {
                if (it->down && age > RELEASE_LOST_MS) it->down = false;
                down |= it->down;
            } else {
                down |= it->last_ms != 0 && age < BURST_GAP_MS;
            }
        }
        int step = touch_gesture_step(&g, down, now);
        if (step) sk_client_page_step(step);
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

void touch_create_indev(lv_display_t *disp)
{
    s_disp = disp;
    lv_indev_t *indev = lv_indev_create();
    lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(indev, indev_read);
    lv_indev_set_display(indev, disp);
    /* a deliberate swipe: ~1/9 of the screen width, not a wet-finger wobble */
    lv_indev_set_gesture_min_distance(indev, CONFIG_MAST_TOUCH_SWIPE_MIN_PX);
    lv_indev_set_long_press_time(indev, CONFIG_MAST_TOUCH_LONG_MS);
}

void touch_start(void)
{
#if CONFIG_MAST_USB_HUB_RST_GPIO >= 0
    /* Reset the board's FE1.1s USB hub (HUB_RST#, active low), as in Olimex's demo. */
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_MAST_USB_HUB_RST_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&io);
    gpio_set_level(CONFIG_MAST_USB_HUB_RST_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(20));
    gpio_set_level(CONFIG_MAST_USB_HUB_RST_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(200));
#endif

    const usb_host_config_t host_cfg = {
        .skip_phy_setup = false,
        .intr_flags = ESP_INTR_FLAG_LEVEL1,
    };
    if (usb_host_install(&host_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "USB host install failed, touch disabled");
        return;
    }
    xTaskCreate(usb_lib_task, "usb_lib", 4096, NULL, 10, NULL);

    const hid_host_driver_config_t hid_cfg = {
        .create_background_task = true,
        .task_priority = 5,
        .stack_size = 4096,
        .core_id = tskNO_AFFINITY,
        .callback = driver_cb,
        .callback_arg = NULL,
    };
    if (hid_host_install(&hid_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "HID host install failed, touch disabled");
        return;
    }
    xTaskCreate(gesture_task, "gesture", 3072, NULL, 4, NULL);
    ESP_LOGI(TAG, "touch ready");
}
