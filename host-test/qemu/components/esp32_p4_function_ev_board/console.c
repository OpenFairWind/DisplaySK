/* Commands on the console (UART0), for qemu.py. One per line, each answered with "qemu: ok":
 *   touch 1 X Y | touch 0 X Y    finger down or moved, finger up (pixels as the user sees the page)
 *   key MOD USAGE                a USB keyboard key (HID usage), pressed and released
 *   mouse DX DY BUTTON
 *   unplug N                     touchscreen 0, mouse 1, keyboard 2; again: plugged in
 *   server TEXT                  as typed on the Settings screen
 *   stats                        free memory and the unused stack of every task
 *   restart */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "driver/uart.h"
#include "driver/uart_vfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp/esp32_p4_function_ev_board.h"
#include "qemu_dev.h"

static const char *TAG = "qemu";
/* of the firmware (sk_client.h, hid_boot.h) */
extern int sk_client_set_server(const char *text);
extern void hid_screen_to_panel(int rot, int32_t w, int32_t h, int32_t sx, int32_t sy, int32_t *px, int32_t *py);

/* The touchscreen knows nothing of the rotation: from the page to the panel, as the players' tests do. */
static void touch(int down, int x, int y)
{
    int32_t px, py;
    lvgl_port_lock(0);
    const lv_display_rotation_t r = lv_display_get_rotation(lv_display_get_default());
    lvgl_port_unlock();
    hid_screen_to_panel(r == LV_DISPLAY_ROTATION_90 ? 90 : r == LV_DISPLAY_ROTATION_180 ? 180 : r == LV_DISPLAY_ROTATION_270 ? 270 : 0,
                        FB_W, FB_H, x, y, &px, &py);
    usb_qemu_touch(down, (int)px, (int)py);
}

static void stats(void)
{
    ESP_LOGI(TAG, "heap internal free %u min %u, psram free %u min %u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM), (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM));
    const UBaseType_t n = uxTaskGetNumberOfTasks() + 4;
    TaskStatus_t *t = malloc(n * sizeof *t);
    if (!t) return;
    const UBaseType_t got = uxTaskGetSystemState(t, n, NULL);
    for (UBaseType_t i = 0; i < got; i++) ESP_LOGI(TAG, "stack %s: %u bytes never used", t[i].pcTaskName, (unsigned)t[i].usStackHighWaterMark);
    free(t);
    ESP_LOGI(TAG, "heap check: %s", heap_caps_check_integrity_all(true) ? "good" : "CORRUPT");
}

static void task(void *arg)
{
    char l[160];
    for (;;) {
        if (!fgets(l, sizeof l, stdin)) { clearerr(stdin); vTaskDelay(pdMS_TO_TICKS(20)); continue; }
        l[strcspn(l, "\r\n")] = 0;
        int a, b, c;
        if (sscanf(l, "touch %d %d %d", &a, &b, &c) == 3) touch(a, b, c);
        else if (sscanf(l, "key %d %d", &a, &b) == 2) usb_qemu_key((uint8_t)a, (uint8_t)b);
        else if (sscanf(l, "mouse %d %d %d", &a, &b, &c) == 3) usb_qemu_mouse(a, b, c);
        else if (sscanf(l, "unplug %d", &a) == 1) usb_qemu_unplug(a);
        else if (!strncmp(l, "server ", 7)) ESP_LOGI(TAG, "set server: %d", sk_client_set_server(l + 7));
        else if (!strcmp(l, "stats")) stats();
        else if (!strcmp(l, "restart")) esp_restart();
        else if (l[0]) { ESP_LOGE(TAG, "unknown command: %s", l); continue; }
        else continue;
        ESP_LOGI(TAG, "ok");
    }
}

void console_start(void)
{
    uart_driver_install(CONFIG_ESP_CONSOLE_UART_NUM, 1024, 0, 0, NULL, 0);
    uart_vfs_dev_use_driver(CONFIG_ESP_CONSOLE_UART_NUM);
    xTaskCreate(task, "qemu_console", 4096, NULL, 3, NULL);
}
