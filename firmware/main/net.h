#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
#include "net_ip.h"

/* Start the networks enabled for this board profile (Ethernet and/or Wi-Fi).
   Returns immediately; links come up in the background and reconnect by themselves. */
esp_err_t net_start(void);

/* Interface currently carrying the traffic: "ethernet", "wifi" or "none". */
const char *net_active(void);

/* Wi-Fi signal in dBm, or 0 when Wi-Fi is not connected. */
int net_wifi_rssi(void);

/* True when at least one interface has an IP address. */
bool net_up(void);

/* Counts how often the interface carrying the traffic changed: it went away
   (Ethernet cable pulled, Wi-Fi dropped while it was the only link), or
   Ethernet came back while Wi-Fi carried it. A TCP connection opened on the
   old interface is dead, or stuck on Wi-Fi with no loss counted if Wi-Fi then
   drops, so it should be reopened over the new route. */
unsigned net_route_changes(void);

/* ------------------------------------------------------- address (UI) --
 * Each interface gets its address from DHCP or has a fixed one (net_ip.h),
 * kept in NVS. Safe from the LVGL task. */
typedef enum { NET_IF_ETH, NET_IF_WIFI, NET_IF_COUNT } net_if_t;

/* False when this display has no such interface, or the operating system
   manages it (players). cfg: the setting; now: what is in use, "" where
   nothing is (its fixed is the setting's). Either may be NULL. */
bool net_ip_get(net_if_t i, net_ip_t *cfg, net_ip_t *now);
/* Check it, save it and use it at once: the connection moves to the new address. */
nip_err_t net_ip_set(net_if_t i, const net_ip_t *a);

/* ------------------------------------------------ Wi-Fi settings (UI) --
 * The network name and password live in NVS (namespace "mast"); the
 * menuconfig values are the fallback when NVS holds none. Every call below
 * is non-blocking and safe from the LVGL task: the work that talks to the
 * Wi-Fi co-processor runs in net.c's own task. */

#define NET_SSID_MAX 33   /* 32 + NUL */
#define NET_PASS_MAX 65   /* 64 + NUL */

typedef enum {
    NET_WIFI_ABSENT,      /* this board profile has no Wi-Fi */
    NET_WIFI_NO_CHIP,     /* enabled, but the co-processor did not answer */
    NET_WIFI_NOT_SET,     /* no network name configured */
    NET_WIFI_CONNECTING,
    NET_WIFI_CONNECTED,   /* has an IP address */
    NET_WIFI_FAILED,      /* last attempt failed; it keeps retrying */
    NET_WIFI_SYSTEM,      /* players (players/): the operating system manages the network; ip = its address */
} net_wifi_state_t;

typedef struct {
    net_wifi_state_t state;
    char ssid[NET_SSID_MAX];
    bool from_nvs;        /* false: the menuconfig value (or none) */
    uint8_t reason;       /* last disconnect reason (WIFI_REASON_*), 0 if none */
    char ip[16];          /* Wi-Fi address, "" if none */
    int rssi;             /* dBm, 0 if not connected */
    char eth_ip[16];      /* Ethernet address, "" if none */
} net_wifi_status_t;

typedef struct {
    char ssid[NET_SSID_MAX];
    int8_t rssi;
    bool secure;          /* needs a password */
} net_ap_t;

void net_wifi_status(net_wifi_status_t *st);
/* Short human-readable text for a disconnect reason, e.g. "wrong password". */
const char *net_wifi_reason_text(uint8_t reason);

/* Start a scan. Results come through net_wifi_scan_results(). */
esp_err_t net_wifi_scan_start(void);
/* -1 while a scan runs (or none was started), else the number of networks
   copied (strongest first, one entry per name, hidden networks left out). */
int net_wifi_scan_results(net_ap_t *out, int max);

/* Save the network to NVS and connect to it now (the old one is dropped).
   An empty password means an open network. */
esp_err_t net_wifi_set(const char *ssid, const char *password);
/* Erase the saved network from NVS; the menuconfig one (if any) is used again. */
esp_err_t net_wifi_forget(void);
