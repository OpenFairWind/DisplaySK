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
 *    long press = previous page;
 *  - boot-protocol mice (relative X/Y) drive a second LVGL pointer with an
 *    on-screen cursor, hidden while the mouse is idle;
 *  - boot-protocol keyboards drive the whole UI without touch (ui_key():
 *    F2 = Settings, arrows = pages, Enter/Space = focus the page's buttons
 *    and sliders) and type into the Settings text fields.
 */
#include "touch.h"

#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_intr_alloc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "hid_boot.h"
#include "hid_touch_desc.h"
#include "settings_ui.h"
#include "ui.h"
#include "sk_client.h"
#include "usb/hid_host.h"
#include "usb/usb_host.h"
#if CONFIG_MAST_USB_FULL_SPEED
#include "soc/usb_dwc_struct.h"
#endif

static const char *TAG = "touch";

#define MAX_IFACES      6
#define BURST_GAP_MS    150   /* fallback for unknown devices: report silence = finger up */
#define RELEASE_LOST_MS 3000  /* no report for this long while "down" = treat as released */

typedef enum { DEV_TOUCH = 0, DEV_MOUSE, DEV_KEYBOARD } dev_kind_t;

typedef struct {
    hid_host_device_handle_t h;
    dev_kind_t kind;
    uint8_t last_keys[8];        /* keyboard: previous boot report */
    hid_mouse_layout_t mouse;    /* mouse: report layout (ok = false: boot protocol) */
    hid_touch_field_t field;
    volatile bool down;
    volatile uint16_t x, y;      /* 0..65535 */
    volatile int64_t last_ms;
    touch_queue_t tq;            /* the finger as LVGL sees it; under s_touch_mux */
} iface_t;

static iface_t s_if[MAX_IFACES];
static portMUX_TYPE s_touch_mux = portMUX_INITIALIZER_UNLOCKED;
static lv_display_t *s_disp;

/* Mouse: movement summed in the USB task, applied to the cursor in the LVGL
   task (which knows the current rotation). */
#define CURSOR_IDLE_MS 10000
static portMUX_TYPE s_mouse_mux = portMUX_INITIALIZER_UNLOCKED;
static int32_t s_mouse_dx, s_mouse_dy;
static volatile bool s_mouse_btn, s_mouse_seen;
static volatile int64_t s_mouse_ms;
static lv_obj_t *s_cursor;

/* Keyboard: keys queued by the USB task, handled in the LVGL task. */
static QueueHandle_t s_key_q;
static bool s_caps;
static QueueHandle_t s_open_q;   /* new HID interfaces, opened by open_task */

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
        if (it->kind == DEV_KEYBOARD) {
            if (n >= 8) {
                uint32_t keys[6];
                int k = hid_kbd_new_keys(it->last_keys, rep, &s_caps, keys, 6);
                memcpy(it->last_keys, rep, 8);
                for (int i = 0; i < k && s_key_q; i++) xQueueSend(s_key_q, &keys[i], 0);
            }
            break;
        }
        if (it->kind == DEV_MOUSE) {
            hid_mouse_report_t m = it->mouse.ok ? hid_mouse_read(&it->mouse, rep, (int)n)
                                                : hid_mouse_parse(rep, (int)n);
            if (m.ok) {
                portENTER_CRITICAL(&s_mouse_mux);
                s_mouse_dx += m.dx;
                s_mouse_dy += m.dy;
                portEXIT_CRITICAL(&s_mouse_mux);
                s_mouse_btn = m.buttons & 1;
                s_mouse_ms = it->last_ms;
                s_mouse_seen = true;
            }
            break;
        }
        if (it->field.found) {
            int v = hid_touch_read(&it->field, rep, n);
            uint16_t x, y;
            /* positions in "released" reports can jump: keep the last one pressed */
            if (v == 1 && hid_touch_read_xy(&it->field, rep, n, &x, &y)) { it->x = x; it->y = y; }
            if (v >= 0) {
                it->down = v;
                portENTER_CRITICAL(&s_touch_mux);
                touch_queue_feed(&it->tq, v, it->x, it->y, it->last_ms);
                portEXIT_CRITICAL(&s_touch_mux);
            }
        }
        break;
    }
    case HID_HOST_INTERFACE_EVENT_DISCONNECTED:
        if (it->h != h) break;   /* closed by open_iface (not an input device) */
        ESP_LOGI(TAG, "%s removed", it->kind == DEV_KEYBOARD ? "keyboard"
                                       : it->kind == DEV_MOUSE ? "mouse" : "touch device");
        hid_host_device_close(h);
        if (it->kind == DEV_MOUSE) s_mouse_btn = false;
        it->down = false;
        it->h = NULL;
        break;
    default:
        break;
    }
}

/* Runs in the HID driver's event task. That task also delivers the
   completion of control transfers, so a blocking request here (such as
   reading the report descriptor) can only end in its 5 s timeout: hand the
   interface to open_task instead. */
static void driver_cb(hid_host_device_handle_t h, const hid_host_driver_event_t ev, void *arg)
{
    if (ev != HID_HOST_DRIVER_EVENT_CONNECTED) return;
    if (xQueueSend(s_open_q, &h, 0) != pdTRUE) ESP_LOGW(TAG, "HID interface queue full, ignoring one");
}

static void open_iface(hid_host_device_handle_t h)
{
    hid_host_dev_params_t p = { 0 };
    hid_host_device_get_params(h, &p);
    /* Boot-subclass keyboards are used in boot protocol; other keyboards
       (report protocol only) are ignored. */
    if (p.proto == HID_PROTOCOL_KEYBOARD && p.sub_class != HID_SUBCLASS_BOOT_INTERFACE) return;

    iface_t *it = NULL;
    for (int i = 0; i < MAX_IFACES && !it; i++) {
        if (s_if[i].h == NULL) it = &s_if[i];
    }
    if (!it) {
        ESP_LOGW(TAG, "too many HID interfaces, ignoring one");
        return;
    }
    memset(it, 0, sizeof(*it));
    touch_queue_init(&it->tq, CONFIG_MAST_TOUCH_RELEASE_MS);

    const hid_host_device_config_t cfg = { .callback = iface_cb, .callback_arg = it };
    if (hid_host_device_open(h, &cfg) != ESP_OK) return;
    it->h = h;

    hid_host_dev_info_t info;
    if (hid_host_get_device_info(h, &info) == ESP_OK) {
        ESP_LOGI(TAG, "HID iface %d: USB %04x:%04x, subclass %d, protocol %d", p.iface_num,
                 info.VID, info.PID, p.sub_class, p.proto);
    }
    size_t dlen = 0;
    const uint8_t *desc = hid_host_get_report_descriptor(h, &dlen);
    bool parsed = desc && hid_touch_parse(desc, dlen, &it->field);
    hid_desc_info_t di = { 0 };
    if (desc) hid_desc_scan(desc, dlen, &di);
    /* Keyboards: boot protocol (8-byte reports). An interface that calls
       itself a keyboard but has no keys (system/media controls) is skipped. */
    if (p.proto == HID_PROTOCOL_KEYBOARD) {
        if (desc && !di.keyboard) {
            ESP_LOGI(TAG, "HID iface %d: no keyboard keys (media/system controls), ignored", p.iface_num);
            it->h = NULL;   /* before close: its DISCONNECTED event is then ignored */
            hid_host_device_close(h);
            return;
        }
        it->kind = DEV_KEYBOARD;
        memset(&it->field, 0, sizeof(it->field));
        hid_class_request_set_protocol(h, HID_REPORT_PROTOCOL_BOOT);
        hid_class_request_set_idle(h, 0, 0);   /* reports on change only */
        ESP_LOGI(TAG, "HID iface %d: keyboard", p.iface_num);
        hid_host_device_start(h);
        return;
    }
    /* Relative mice: decoded with their report descriptor, which many mice
       follow even when asked for boot protocol; boot protocol only when the
       descriptor has no relative X/Y. A touchscreen may call itself a boot
       mouse: absolute X/Y wins. */
    bool rel_mouse = !(parsed && it->field.has_xy)
                     && (di.mouse.ok || (p.proto == HID_PROTOCOL_MOUSE && p.sub_class == HID_SUBCLASS_BOOT_INTERFACE));
    if (rel_mouse) {
        it->kind = DEV_MOUSE;
        memset(&it->field, 0, sizeof(it->field));
        it->mouse = di.mouse;
        if (!di.mouse.ok) hid_class_request_set_protocol(h, HID_REPORT_PROTOCOL_BOOT);
        ESP_LOGI(TAG, "HID iface %d: mouse (%s)", p.iface_num,
                 di.mouse.ok ? "report descriptor" : "boot protocol");
        hid_host_device_start(h);
        return;
    }
    if (parsed) {
        ESP_LOGI(TAG, "HID iface %d: %s at report %u bit %u, %s", p.iface_num,
                 it->field.is_tip ? "touch tip switch" : "mouse button",
                 it->field.report_id, it->field.bit_offset,
                 it->field.has_xy ? "absolute X/Y: swipes + widgets" : "no X/Y: tap/long-press only");
        if (it->field.alt_found) {
            ESP_LOGI(TAG, "HID iface %d: also mouse button at report %u bit %u, absolute X/Y", p.iface_num,
                     it->field.alt_report_id, it->field.alt_bit_offset);
        }
        /* Read the feature reports Windows reads: some touchscreens only send
           multi-touch reports after that. Done before start, while no input
           transfers run. A failure is harmless: the mouse reports remain. */
        for (int k = 0; k < it->field.n_features; k++) {
            static uint8_t buf[260];   /* the certification blob is 257 bytes */
            size_t blen = sizeof(buf);
            esp_err_t err = hid_class_request_get_report(h, HID_REPORT_TYPE_FEATURE, it->field.feature_ids[k],
                                                         buf, &blen);
            ESP_LOGI(TAG, "HID iface %d: feature report %u: %s", p.iface_num, it->field.feature_ids[k],
                     err == ESP_OK ? "read" : esp_err_to_name(err));
        }
    } else {
        ESP_LOGW(TAG, "HID iface %d: no tip switch found, using activity detection", p.iface_num);
    }
    hid_host_device_start(h);
}

static void open_task(void *arg)
{
    for (;;) {
        hid_host_device_handle_t h;
        if (xQueueReceive(s_open_q, &h, portMAX_DELAY) == pdTRUE) open_iface(h);
    }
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
        if (!it->h || !it->field.has_xy) continue;
        uint16_t qx, qy;
        bool more;
        portENTER_CRITICAL(&s_touch_mux);
        if (it->tq.raw && now - it->last_ms > RELEASE_LOST_MS) touch_queue_feed(&it->tq, false, 0, 0, now);
        const bool down = touch_queue_read(&it->tq, now, &qx, &qy, &more);
        portEXIT_CRITICAL(&s_touch_mux);
        if (!down && !more) continue;
        uint32_t nx = qx, ny = qy;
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
        data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        data->continue_reading = more;
        break;
    }
    data->point.x = lx;
    data->point.y = ly;
}

/* LVGL pointer for a mouse: the cursor moves in screen coordinates (as the
   screen is seen, rotated) and is handed to LVGL in the panel's frame, which
   LVGL then rotates back. */
static void mouse_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    static int32_t sx = -1, sy = -1;
    int32_t w = lv_display_get_horizontal_resolution(s_disp);
    int32_t h = lv_display_get_vertical_resolution(s_disp);
    if (sx < 0) { sx = w / 2; sy = h / 2; }
    int32_t dx, dy;
    portENTER_CRITICAL(&s_mouse_mux);
    dx = s_mouse_dx; dy = s_mouse_dy;
    s_mouse_dx = s_mouse_dy = 0;
    portEXIT_CRITICAL(&s_mouse_mux);
    hid_cursor_move(&sx, &sy, dx, dy, w, h);   /* also re-clamps after a rotation */

    int rot = 0;
    switch (lv_display_get_rotation(s_disp)) {
    case LV_DISPLAY_ROTATION_90:  rot = 90; break;
    case LV_DISPLAY_ROTATION_180: rot = 180; break;
    case LV_DISPLAY_ROTATION_270: rot = 270; break;
    default: break;
    }
    int32_t px, py;
    hid_screen_to_panel(rot, lv_display_get_original_horizontal_resolution(s_disp),
                        lv_display_get_original_vertical_resolution(s_disp), sx, sy, &px, &py);
    data->point.x = px;
    data->point.y = py;
    data->state = s_mouse_btn ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;

    /* the cursor shows only while a mouse is in use */
    bool show = s_mouse_seen && now_ms() - s_mouse_ms < CURSOR_IDLE_MS;
    if (s_cursor && show == lv_obj_is_hidden(s_cursor)) lv_obj_set_hidden(s_cursor, !show);
}

/* Keys from a USB keyboard, in the LVGL task. */
static void key_timer_cb(lv_timer_t *t)
{
    (void)t;
    uint32_t k;
    while (xQueueReceive(s_key_q, &k, 0) == pdTRUE) {
        ui_key(k);   /* Settings when open, else the pages (ui.c) */
    }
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
            if (!it->h || it->field.has_xy || it->kind != DEV_TOUCH) continue;   /* X/Y devices go through LVGL */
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

    /* USB mouse: a second pointer, with a cursor on the system layer */
    s_cursor = lv_obj_create(lv_layer_sys());
    lv_obj_remove_style_all(s_cursor);
    lv_obj_set_size(s_cursor, 22, 22);
    lv_obj_set_style_radius(s_cursor, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(s_cursor, LV_OPA_70, 0);
    lv_obj_set_style_bg_color(s_cursor, lv_color_hex(0xffffff), 0);
    lv_obj_set_style_border_width(s_cursor, 3, 0);
    lv_obj_set_style_border_color(s_cursor, lv_color_hex(0x000000), 0);
    lv_obj_set_hidden(s_cursor, true);
    lv_obj_set_clickable(s_cursor, false);
    lv_indev_t *mouse = lv_indev_create();
    lv_indev_set_type(mouse, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(mouse, mouse_read);
    lv_indev_set_display(mouse, disp);
    lv_indev_set_gesture_min_distance(mouse, CONFIG_MAST_TOUCH_SWIPE_MIN_PX);
    lv_indev_set_long_press_time(mouse, CONFIG_MAST_TOUCH_LONG_MS);
    lv_indev_set_cursor(mouse, s_cursor);

    /* USB keyboard */
    s_key_q = xQueueCreate(32, sizeof(uint32_t));
    if (s_key_q) lv_timer_create(key_timer_cb, 30, NULL);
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
#if CONFIG_MAST_USB_FULL_SPEED
        .root_port_unpowered = true,   /* set the speed before anything connects */
#endif
    };
    if (usb_host_install(&host_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "USB host install failed, touch disabled");
        return;
    }
#if CONFIG_MAST_USB_FULL_SPEED
    /* HCFG.FSLSSupp: enumerate as a full-speed host, so the board's USB 2.0
       hub runs at full speed and its full/low-speed devices need no
       transaction translator (not supported by the ESP-IDF hub driver).
       ESP-IDF has no option for it; the core was reset by usb_host_install()
       and nothing touches this bit afterwards. */
    USB_DWC_HS.hcfg_reg.fslssupp = 1;
    if (usb_host_lib_set_root_port_power(true) != ESP_OK) {
        ESP_LOGE(TAG, "USB root port power on failed, touch disabled");
        return;
    }
    ESP_LOGI(TAG, "USB host at full speed");
#endif
    xTaskCreate(usb_lib_task, "usb_lib", 4096, NULL, 10, NULL);

    s_open_q = xQueueCreate(MAX_IFACES, sizeof(hid_host_device_handle_t));
    if (!s_open_q || xTaskCreate(open_task, "hid_open", 4096, NULL, 5, NULL) != pdPASS) {
        ESP_LOGE(TAG, "no memory for the HID open task, touch disabled");
        return;
    }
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
