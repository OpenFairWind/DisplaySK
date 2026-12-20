/*
 * Host reset over a GPIO, for an ESP32-C6 ESP-Hosted SPI slave whose EN pin
 * the host cannot reach (Olimex ESP32-C6-DevKit-Lipo on the ESP32-P4-PC's
 * UEXT ribbon: UEXT has no reset line).
 *
 * ESP-Hosted's SPI host pulses its "reset slave" GPIO high -> low (10 ms) ->
 * high at every start and then waits for the slave's start-up event. The
 * slave's own "reset GPIO" option only reserves the pin, so this file does the
 * restart: a low level that lasts >= 3 ms on MAST_C6_HOST_RESET_GPIO, after
 * the line has been high once, restarts the C6.
 *
 * Built into the slave by prepare_c6_slave.sh; linked through a constructor
 * (no change to ESP-Hosted's own sources).
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_system.h"
#include "esp_log.h"

#ifndef MAST_C6_HOST_RESET_GPIO
#define MAST_C6_HOST_RESET_GPIO 4   /* UEXT pin 4: P4 GPIO38 <-> C6 GPIO4 */
#endif
#define LOW_MS 3

static const char *TAG = "host_reset_pin";
static TaskHandle_t s_task;

/* Referenced with -u from main/CMakeLists.txt so the linker keeps this file. */
int mast_c6_host_reset_link;

static void IRAM_ATTR on_fall(void *arg)
{
    BaseType_t woken = pdFALSE;
    if (s_task) vTaskNotifyGiveFromISR(s_task, &woken);
    portYIELD_FROM_ISR(woken);
}

static void host_reset_task(void *arg)
{
    const gpio_num_t pin = (gpio_num_t)MAST_C6_HOST_RESET_GPIO;
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .intr_type = GPIO_INTR_NEGEDGE,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    /* Let ESP-Hosted install the GPIO ISR service first (it starts in
     * app_main, ~0.7 s after boot); ours then just adds a handler. A reset request in the first seconds after boot is moot. */
    vTaskDelay(pdMS_TO_TICKS(2000));

    /* A line held low (host off or still in reset) must not restart us over
     * and over: only arm once it has been seen high. */
    while (gpio_get_level(pin) == 0) vTaskDelay(pdMS_TO_TICKS(10));

    /* ESP-Hosted has installed it already (same flags, 0): mute the driver's
     * "already installed" error for this one call. */
    esp_log_level_t lvl = esp_log_level_get("gpio");
    esp_log_level_set("gpio", ESP_LOG_NONE);
    esp_err_t err = gpio_install_isr_service(0);
    esp_log_level_set("gpio", lvl);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "isr service: %s", esp_err_to_name(err));
        vTaskDelete(NULL);
    }
    ESP_ERROR_CHECK(gpio_isr_handler_add(pin, on_fall, NULL));
    ESP_LOGI(TAG, "host reset on GPIO%d (low >= %d ms)", (int)pin, LOW_MS);

    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(LOW_MS));
        if (gpio_get_level(pin) == 0) {
            ESP_LOGW(TAG, "reset requested by host");
            esp_restart();
        }
    }
}

__attribute__((constructor)) static void host_reset_start(void)
{
    xTaskCreate(host_reset_task, "host_reset_pin", 2560, NULL, 5, &s_task);
}
