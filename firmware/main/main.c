/*
 * Mast display (ESP32-P4)
 *
 * Board profiles: Olimex ESP32-P4-PC, or Waveshare ESP32-P4-Module-DEV-KIT
 * with the Olimex MIPI-HDMI module (see profiles/).
 *
 * HDMI (LT8912B, via Olimex's BSP) -> sunlight-readable screen, portrait or landscape.
 * USB touch (screen's USB-A cable) -> swipe between pages, touch active widgets.
 * Ethernet and/or Wi-Fi (board profile) -> Signal K server (fixed address or mDNS).
 * Pages and widgets come from the MDL layout
 * compiled by the signalk-mast-display plugin; touch events go back to it.
 * A built-in "Sail" page is shown until the plugin answers.
 */
#include "bsp/esp32_p4_function_ev_board.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "net.h"
#include "sk_client.h"
#include "touch.h"
#include "ui.h"

static const char *TAG = "mast";

#if CONFIG_MAST_BTN_GPIO >= 0
/* Optional extra waterproof push-button to GND on CONFIG_MAST_BTN_GPIO:
   short press = next page, long press (1.5 s) = previous page. */
static void button_task(void *arg)
{
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << CONFIG_MAST_BTN_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);

    int held_ms = 0;
    bool long_done = false;
    for (;;) {
        bool down = gpio_get_level(CONFIG_MAST_BTN_GPIO) == 0;
        if (down) {
            held_ms += 20;
            if (!long_done && held_ms >= 1500) {
                long_done = true;
                sk_client_page_step(-1);
            }
        } else {
            if (held_ms >= 40 && !long_done) sk_client_page_step(+1);
            held_ms = 0;
            long_done = false;
        }
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}
#endif

void app_main(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    sk_client_init();

    lv_display_t *disp = bsp_display_start();
    if (!disp) {
        /* The HDMI bridge has no reset line in HDMI mode, so a bridge that did
         * not answer on I2C may answer after a restart. Retry slowly instead of
         * leaving a blank screen, and never in a fast loop. */
        ESP_LOGE(TAG, "HDMI init failed, restarting in 10 s");
        vTaskDelay(pdMS_TO_TICKS(10000));
        esp_restart();
    }
    if (bsp_display_lock(portMAX_DELAY)) {
        /* portrait/landscape is applied by the UI from each layout (see ui.c) */
        ui_create();
#if CONFIG_MAST_TOUCH
        touch_create_indev(disp);
#endif
        bsp_display_unlock();
    }

    sk_client_set_panel(lv_display_get_original_horizontal_resolution(disp),
                        lv_display_get_original_vertical_resolution(disp));
    net_start();   /* Ethernet and/or Wi-Fi, per board profile; links come up in the background */
    sk_client_start();

#if CONFIG_MAST_TOUCH
    touch_start();
#endif

#if CONFIG_MAST_BTN_GPIO >= 0
    xTaskCreate(button_task, "btn", 3072, NULL, 4, NULL);
#endif
}
