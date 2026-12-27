/* QEMU has the PSRAM's memory (64 MB at 0x48000000) but not its mode registers, so ESP-IDF finds no
 * chip. Say that the boards' 32 MB are there: mapping, heap and everything after it is ESP-IDF's own. */
#include <stdint.h>
#include "esp_attr.h"
#include "esp_err.h"

#define SIZE (32u * 1024 * 1024)

esp_err_t __wrap_esp_psram_impl_enable(void) { return ESP_OK; }
esp_err_t __wrap_esp_psram_impl_get_physical_size(uint32_t *n) { *n = SIZE; return ESP_OK; }
esp_err_t __wrap_esp_psram_impl_get_available_size(uint32_t *n) { *n = SIZE; return ESP_OK; }
