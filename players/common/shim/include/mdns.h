#pragma once
/* The mDNS query the firmware uses (PTR browse), over a plain UDP socket (player shim). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#define ESP_IPADDR_TYPE_V4 0
#define ESP_IPADDR_TYPE_V6 6
typedef struct { uint32_t addr; } esp_ip4_addr_t;   /* network byte order */
typedef struct {
    struct { esp_ip4_addr_t ip4; } u_addr;
    uint8_t type;
} esp_ip_addr_t;
typedef struct mdns_ip_addr_s { esp_ip_addr_t addr; struct mdns_ip_addr_s *next; } mdns_ip_addr_t;
typedef struct mdns_result_s {
    struct mdns_result_s *next;
    char *instance_name;
    char *hostname;
    uint16_t port;
    mdns_ip_addr_t *addr;
} mdns_result_t;
#define IPSTR "%d.%d.%d.%d"
#define IP2STR(a) (int)(((const uint8_t *)&(a)->addr)[0]), (int)(((const uint8_t *)&(a)->addr)[1]), \
                  (int)(((const uint8_t *)&(a)->addr)[2]), (int)(((const uint8_t *)&(a)->addr)[3])
esp_err_t mdns_init(void);
#define MDNS_TYPE_PTR 12
typedef struct mdns_search_once_s mdns_search_once_t;
/* PTR only: name and notifier are ignored, as the firmware passes NULL. */
mdns_search_once_t *mdns_query_async_new(const char *name, const char *service, const char *proto, uint16_t type,
                                         uint32_t timeout_ms, size_t max, void *notifier);
/* Waits up to timeout_ms; true when the search has ended. */
bool mdns_query_async_get_results(mdns_search_once_t *q, uint32_t timeout_ms, mdns_result_t **results, uint8_t *num);
esp_err_t mdns_query_async_delete(mdns_search_once_t *q);
void mdns_query_results_free(mdns_result_t *results);
