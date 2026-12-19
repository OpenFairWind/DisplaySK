#pragma once
#include "esp_err.h"
#include <stdbool.h>

/* Start the networks enabled for this board profile (Ethernet and/or Wi-Fi).
   Returns immediately; links come up in the background and reconnect by themselves. */
esp_err_t net_start(void);

/* Interface currently carrying the traffic: "ethernet", "wifi" or "none". */
const char *net_active(void);

/* Wi-Fi signal in dBm, or 0 when Wi-Fi is not connected. */
int net_wifi_rssi(void);

/* True when at least one interface has an IP address. */
bool net_up(void);

/* Counts how often the interface carrying the traffic went away (Ethernet
   cable pulled, Wi-Fi dropped while it was the only link). A TCP connection
   opened on that interface is dead even if no error shows yet. */
unsigned net_route_losses(void);
