#pragma once
#include <stdint.h>
#include "esp_err.h"
typedef enum { ESP_MAC_BASE = 0, ESP_MAC_WIFI_STA, ESP_MAC_ETH } esp_mac_type_t;
/* A stable 6-byte machine id (a network MAC where the OS gives one, else a hash of the host name). */
esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type);
