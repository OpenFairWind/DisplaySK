/* USB for touch.c: a touchscreen, a mouse and a keyboard, with the report descriptors of the real
 * ones (host-test/test_touch.c, test_hid_boot.c). The HID driver's functions are replaced at link
 * time; reports arrive in a task of their own, as from the driver. */
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "qemu_dev.h"
#include "usb/hid_host.h"
#include "usb/usb_host.h"

/* a multi-touch screen: report 2, X/Y 0..4095, one feature report */
static const uint8_t k_touch[] = {
    0x05, 0x0D, 0x09, 0x04, 0xA1, 0x01, 0x85, 0x02,       /* Digitizer, Touch Screen, report ID 2 */
    0x09, 0x22, 0xA1, 0x02,                               /*  Finger */
    0x09, 0x42, 0x15, 0x00, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02, /* Tip Switch */
    0x09, 0x32, 0x81, 0x02,                               /*  In Range */
    0x95, 0x06, 0x81, 0x03,                               /*  6 bit padding */
    0x75, 0x08, 0x09, 0x51, 0x95, 0x01, 0x81, 0x02,       /*  Contact ID */
    0x05, 0x01, 0x26, 0xFF, 0x0F, 0x75, 0x10, 0x09, 0x30, 0x81, 0x02, 0x09, 0x31, 0x81, 0x02, /* X, Y */
    0xC0,
    0x05, 0x0D, 0x09, 0x22, 0xA1, 0x02,                   /*  2nd finger */
    0x09, 0x42, 0x25, 0x01, 0x75, 0x01, 0x95, 0x01, 0x81, 0x02,
    0x95, 0x07, 0x81, 0x03,
    0xC0,
    0x05, 0x0D, 0x09, 0x54, 0x25, 0x7F, 0x95, 0x01, 0x75, 0x08, 0x81, 0x02, /* Contact count */
    0x85, 0x03, 0x09, 0x55, 0x25, 0x0A, 0xB1, 0x02,       /* feature: max contacts */
    0xC0,
};
/* a Rapoo 24ae:1006 receiver: 16-bit relative X/Y */
static const uint8_t k_mouse[] = {
    0x05,0x01,0x09,0x02,0xa1,0x01,0x09,0x01,0xa1,0x00,0x05,0x09,0x19,0x01,0x29,0x05,
    0x15,0x00,0x25,0x01,0x95,0x05,0x75,0x01,0x81,0x02,0x95,0x01,0x75,0x03,0x81,0x03,
    0x05,0x01,0x09,0x30,0x09,0x31,0x16,0x01,0x80,0x26,0xff,0x7f,0x75,0x10,0x95,0x02,
    0x81,0x06,0x09,0x38,0x15,0x81,0x25,0x7f,0x75,0x08,0x95,0x01,0x81,0x06,0x05,0x0c,
    0x0a,0x38,0x02,0x95,0x01,0x81,0x06,0xc0,0xc0
};
static const uint8_t k_kbd[] = {
    0x05,0x01,0x09,0x06,0xa1,0x01,0x05,0x07,0x19,0xe0,0x29,0xe7,0x15,0x00,0x25,0x01,
    0x75,0x01,0x95,0x08,0x81,0x02,0x95,0x01,0x75,0x08,0x81,0x03,0x95,0x05,0x75,0x01,
    0x05,0x08,0x19,0x01,0x29,0x05,0x91,0x02,0x95,0x01,0x75,0x03,0x91,0x03,0x95,0x06,
    0x75,0x08,0x15,0x00,0x26,0xff,0x00,0x05,0x07,0x19,0x00,0x29,0xff,0x81,0x00,0xc0
};

typedef struct hid_interface {
    const uint8_t *desc;
    size_t len;
    uint16_t vid, pid;
    uint8_t sub, proto;
    bool plugged, open, started;
    hid_host_interface_event_cb_t cb;
    void *arg;
    uint8_t rep[16];
    size_t n;
} dev_t_;

static dev_t_ s_dev[3] = {
    { k_touch, sizeof k_touch, 0x222a, 0x0001, 0, HID_PROTOCOL_NONE, .plugged = true },
    { k_mouse, sizeof k_mouse, 0x24ae, 0x1006, HID_SUBCLASS_BOOT_INTERFACE, HID_PROTOCOL_MOUSE, .plugged = true },
    { k_kbd, sizeof k_kbd, 0x24ae, 0x1006, HID_SUBCLASS_BOOT_INTERFACE, HID_PROTOCOL_KEYBOARD, .plugged = true },
};
static hid_host_driver_event_cb_t s_drv;
static void *s_drv_arg;

typedef struct { uint8_t dev, ev, n, rep[9]; } msg_t;      /* ev 0 report, 1 unplugged, 2 plugged in */
static QueueHandle_t s_q;

static void hid_task(void *arg)
{
    msg_t m;
    for (;;) {
        if (xQueueReceive(s_q, &m, portMAX_DELAY) != pdTRUE) continue;
        dev_t_ *d = &s_dev[m.dev];
        if (m.ev == 2) {
            d->plugged = true;
            s_drv(d, HID_HOST_DRIVER_EVENT_CONNECTED, s_drv_arg);
        } else if (m.ev == 1) {
            d->plugged = false;
            if (d->open) d->cb(d, HID_HOST_INTERFACE_EVENT_DISCONNECTED, d->arg);
        } else if (d->started) {
            memcpy(d->rep, m.rep, m.n);
            d->n = m.n;
            d->cb(d, HID_HOST_INTERFACE_EVENT_INPUT_REPORT, d->arg);
        }
    }
}

static void post(int dev, int ev, const uint8_t *rep, size_t n)
{
    msg_t m = { .dev = (uint8_t)dev, .ev = (uint8_t)ev, .n = (uint8_t)n };
    if (n) memcpy(m.rep, rep, n);
    if (s_q) xQueueSend(s_q, &m, portMAX_DELAY);
}

void usb_qemu_touch(int down, int x, int y)
{
    const int hx = (x * 4095 + FB_W / 2) / (FB_W - 1), hy = (y * 4095 + FB_H / 2) / (FB_H - 1);
    const uint8_t r[] = { 2, down ? 3 : 0, 0, (uint8_t)hx, (uint8_t)(hx >> 8), (uint8_t)hy, (uint8_t)(hy >> 8), 0, down ? 1 : 0 };
    post(0, 0, r, sizeof r);
}

void usb_qemu_key(uint8_t mod, uint8_t usage)
{
    const uint8_t dn[8] = { mod, 0, usage }, up[8] = { 0 };
    post(2, 0, dn, 8);
    post(2, 0, up, 8);
}

void usb_qemu_mouse(int dx, int dy, int button)
{
    const uint8_t r[7] = { button ? 1 : 0, (uint8_t)dx, (uint8_t)(dx >> 8), (uint8_t)dy, (uint8_t)(dy >> 8) };
    post(1, 0, r, sizeof r);
}

void usb_qemu_unplug(int dev)
{
    if (dev >= 0 && dev < 3) post(dev, s_dev[dev].plugged ? 1 : 2, NULL, 0);
}

esp_err_t __wrap_usb_host_install(const usb_host_config_t *c) { return ESP_OK; }

esp_err_t __wrap_usb_host_lib_handle_events(TickType_t t, uint32_t *flags)
{
    *flags = 0;
    vTaskDelay(t);
    return ESP_OK;
}

esp_err_t __wrap_hid_host_install(const hid_host_driver_config_t *c)
{
    s_drv = c->callback;
    s_drv_arg = c->callback_arg;
    s_q = xQueueCreate(32, sizeof(msg_t));
    if (!s_q || xTaskCreate(hid_task, "USB HID Host", c->stack_size, NULL, c->task_priority, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    for (int i = 0; i < 3; i++) post(i, 2, NULL, 0);
    return ESP_OK;
}

esp_err_t __wrap_hid_host_device_open(hid_host_device_handle_t h, const hid_host_device_config_t *c)
{
    if (h->open || !h->plugged) return ESP_ERR_INVALID_STATE;
    h->cb = c->callback;
    h->arg = c->callback_arg;
    h->open = true;
    return ESP_OK;
}

esp_err_t __wrap_hid_host_device_close(hid_host_device_handle_t h) { h->open = h->started = false; return ESP_OK; }

esp_err_t __wrap_hid_host_device_start(hid_host_device_handle_t h)
{
    if (!h->open) return ESP_ERR_INVALID_STATE;
    h->started = true;
    return ESP_OK;
}

esp_err_t __wrap_hid_host_device_get_params(hid_host_device_handle_t h, hid_host_dev_params_t *p)
{
    *p = (hid_host_dev_params_t){ .addr = 1, .iface_num = (uint8_t)(h - s_dev), .sub_class = h->sub, .proto = h->proto };
    return ESP_OK;
}

esp_err_t __wrap_hid_host_get_device_info(hid_host_device_handle_t h, hid_host_dev_info_t *i)
{
    memset(i, 0, sizeof *i);
    i->VID = h->vid;
    i->PID = h->pid;
    return ESP_OK;
}

uint8_t *__wrap_hid_host_get_report_descriptor(hid_host_device_handle_t h, size_t *n)
{
    *n = h->len;
    return (uint8_t *)h->desc;
}

esp_err_t __wrap_hid_host_device_get_raw_input_report_data(hid_host_device_handle_t h, uint8_t *data, size_t max, size_t *n)
{
    *n = h->n < max ? h->n : max;
    memcpy(data, h->rep, *n);
    return ESP_OK;
}

esp_err_t __wrap_hid_class_request_get_report(hid_host_device_handle_t h, uint8_t type, uint8_t id, uint8_t *data, size_t *n)
{
    data[0] = id;
    data[1] = 10;
    *n = 2;
    return ESP_OK;
}

esp_err_t __wrap_hid_class_request_set_idle(hid_host_device_handle_t h, uint8_t d, uint8_t id) { return ESP_OK; }
esp_err_t __wrap_hid_class_request_set_protocol(hid_host_device_handle_t h, hid_report_protocol_t p) { return ESP_OK; }
