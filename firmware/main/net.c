/*
 * Networking for all board profiles.
 *
 *  Ethernet  internal EMAC + IP101 PHY over RMII, external 50 MHz REF_CLK
 *            (Olimex ESP32-P4-PC and Waveshare ESP32-P4-Module-DEV-KIT use the
 *            same pins: MDC 31, MDIO 52, PHY reset 51, REF_CLK 50).
 *  Wi-Fi     ESP32-C6 co-processor over SDIO through ESP-Hosted; the normal
 *            esp_wifi API is provided by esp_wifi_remote (Waveshare boards).
 *
 * With both enabled, Ethernet is preferred (higher route priority) and Wi-Fi
 * carries the traffic whenever the cable is unplugged.
 */
#include "net.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "sdkconfig.h"
#if CONFIG_MAST_NET_WIFI
#include "esp_wifi.h"
#endif
#if CONFIG_MAST_NET_WIFI && CONFIG_ESP_HOSTED_ENABLED
#include "esp_hosted_event.h"
#endif

static const char *TAG = "net";

static volatile bool s_eth_ip, s_wifi_ip;
static volatile unsigned s_route_changes;
static char s_eth_ip_str[16];   /* under s_mtx */
static SemaphoreHandle_t s_mtx;

bool net_up(void) { return s_eth_ip || s_wifi_ip; }
unsigned net_route_changes(void) { return s_route_changes; }

/* -------------------------------------------------------------- address -- */
/* DHCP or a fixed address for each interface. A change is made in the event
   task, where the link events are handled too: the interface goes down, gets
   its new setting and comes up again, as after a cable or Wi-Fi drop. */
#define NVS_NS "mast"
static const char *const k_ip_key[NET_IF_COUNT] = { "ip_eth", "ip_wifi" };
static const char *const k_if_name[NET_IF_COUNT] = { "ethernet", "wifi" };
static esp_netif_t *s_netif[NET_IF_COUNT];
static net_ip_t s_ip_cfg[NET_IF_COUNT];      /* under s_mtx */
static bool s_link[NET_IF_COUNT];            /* cable in, Wi-Fi associated (event task only) */
ESP_EVENT_DEFINE_BASE(NET_IP_CHANGED);

static void ip_configure(net_if_t i)
{
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    const net_ip_t a = s_ip_cfg[i];
    xSemaphoreGive(s_mtx);
    esp_netif_t *nif = s_netif[i], *def = esp_netif_get_default_netif();
    /* the calls below clear the DNS servers of every interface: keep the one in use */
    esp_netif_dns_info_t keep;
    const bool other = def && def != nif && esp_netif_get_dns_info(def, ESP_NETIF_DNS_MAIN, &keep) == ESP_OK;
    if (a.fixed) {
        esp_netif_ip_info_t ip = { 0 };
        esp_netif_dns_info_t dns = { .ip.type = ESP_IPADDR_TYPE_V4 };
        esp_netif_dhcpc_stop(nif);      /* "already stopped" is fine */
        ip.ip.addr = esp_ip4addr_aton(a.ip);
        ip.netmask.addr = esp_ip4addr_aton(a.mask);
        if (a.gw[0]) ip.gw.addr = esp_ip4addr_aton(a.gw);
        esp_err_t err = esp_netif_set_ip_info(nif, &ip);
        if (a.dns[0]) dns.ip.u_addr.ip4.addr = esp_ip4addr_aton(a.dns);
        if (err == ESP_OK) err = esp_netif_set_dns_info(nif, ESP_NETIF_DNS_MAIN, &dns);
        if (err != ESP_OK) ESP_LOGE(TAG, "%s: address refused (%s)", k_if_name[i], esp_err_to_name(err));
        ESP_LOGI(TAG, "%s: fixed address %s, mask %s, gateway %s, DNS %s", k_if_name[i], a.ip, a.mask,
                 a.gw[0] ? a.gw : "none", a.dns[0] ? a.dns : "none");
    } else {
        ESP_LOGI(TAG, "%s: address from DHCP", k_if_name[i]);
        esp_netif_dhcpc_start(nif);     /* the interface is down: DHCP starts with the link */
    }
    if (other) esp_netif_set_dns_info(def, ESP_NETIF_DNS_MAIN, &keep);
}

static void ip_changed(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const net_if_t i = (net_if_t)id;
    volatile bool *up = i == NET_IF_ETH ? &s_eth_ip : &s_wifi_ip;
    if (*up && (i == NET_IF_ETH || !s_eth_ip)) s_route_changes++;   /* it carried the traffic: connect again */
    *up = false;
    if (s_link[i]) esp_netif_action_disconnected(s_netif[i], base, id, NULL);
    ip_configure(i);
    if (s_link[i]) esp_netif_action_connected(s_netif[i], base, id, NULL);
}

/* The interface exists: use its saved setting. */
static void ip_start(net_if_t i, esp_netif_t *nif)
{
    char t[NIP_SAVED_MAX] = "";
    size_t n = sizeof t;
    nvs_handle_t h;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, k_ip_key[i], t, &n) != ESP_OK) t[0] = 0;
        nvs_close(h);
    }
    nip_load(t, &s_ip_cfg[i]);
    s_netif[i] = nif;
    if (s_ip_cfg[i].fixed) ip_configure(i);
    ESP_ERROR_CHECK(esp_event_handler_register(NET_IP_CHANGED, i, ip_changed, NULL));
}

bool net_ip_get(net_if_t i, net_ip_t *cfg, net_ip_t *now)
{
    if (!s_mtx || !s_netif[i]) return false;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    const net_ip_t a = s_ip_cfg[i];
    xSemaphoreGive(s_mtx);
    if (cfg) *cfg = a;
    if (now) {
        memset(now, 0, sizeof *now);
        now->fixed = a.fixed;
        esp_netif_ip_info_t ip;
        esp_netif_dns_info_t dns;
        if ((i == NET_IF_ETH ? s_eth_ip : s_wifi_ip) && esp_netif_get_ip_info(s_netif[i], &ip) == ESP_OK) {
            snprintf(now->ip, sizeof now->ip, IPSTR, IP2STR(&ip.ip));
            snprintf(now->mask, sizeof now->mask, IPSTR, IP2STR(&ip.netmask));
            if (ip.gw.addr) snprintf(now->gw, sizeof now->gw, IPSTR, IP2STR(&ip.gw));
            if (esp_netif_get_dns_info(s_netif[i], ESP_NETIF_DNS_MAIN, &dns) == ESP_OK
                && dns.ip.type == ESP_IPADDR_TYPE_V4 && dns.ip.u_addr.ip4.addr)
                snprintf(now->dns, sizeof now->dns, IPSTR, IP2STR(&dns.ip.u_addr.ip4));
        }
    }
    return true;
}

nip_err_t net_ip_set(net_if_t i, const net_ip_t *in)
{
    if (!s_mtx || !s_netif[i]) return NIP_UNAVAILABLE;
    net_ip_t a;
    const nip_err_t e = nip_check(in, &a);
    if (e != NIP_OK) return e;
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    const net_ip_t *o = &s_ip_cfg[i == NET_IF_ETH ? NET_IF_WIFI : NET_IF_ETH];
    const bool taken = a.fixed && o->fixed && !strcmp(a.ip, o->ip);
    const bool same = !memcmp(&a, &s_ip_cfg[i], sizeof a);
    if (!taken) s_ip_cfg[i] = a;
    xSemaphoreGive(s_mtx);
    if (taken) return NIP_IP_TAKEN;
    if (same) return NIP_OK;

    char t[NIP_SAVED_MAX];
    nip_save(&a, t, sizeof t);
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = t[0] ? nvs_set_str(h, k_ip_key[i], t) : nvs_erase_key(h, k_ip_key[i]);
        if (err == ESP_ERR_NVS_NOT_FOUND) err = ESP_OK;
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    if (err != ESP_OK) ESP_LOGE(TAG, "address not saved (%s)", esp_err_to_name(err));
    esp_event_post(NET_IP_CHANGED, i, NULL, 0, pdMS_TO_TICKS(100));
    return err == ESP_OK ? NIP_OK : NIP_NOT_SAVED;
}

const char *net_active(void)
{
    if (s_eth_ip) return "ethernet";
    if (s_wifi_ip) return "wifi";
    return "none";
}

/* ------------------------------------------------------------- Ethernet -- */
#if CONFIG_MAST_NET_ETH
static void eth_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == ETH_EVENT && id == ETHERNET_EVENT_CONNECTED) {
        ESP_LOGI(TAG, "ethernet link up");
        s_link[NET_IF_ETH] = true;
    }
    if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) {
        ESP_LOGW(TAG, "ethernet link down");
        s_link[NET_IF_ETH] = false;
        if (s_eth_ip) s_route_changes++;   /* Ethernet has the higher route priority: it carried the traffic */
        s_eth_ip = false;
    }
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "ethernet IP " IPSTR, IP2STR(&e->ip_info.ip));
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        snprintf(s_eth_ip_str, sizeof s_eth_ip_str, IPSTR, IP2STR(&e->ip_info.ip));
        xSemaphoreGive(s_mtx);
        /* Wi-Fi carried the traffic until now: move it back to the cable */
        if (!s_eth_ip && s_wifi_ip) s_route_changes++;
        s_eth_ip = true;
    }
    if (base == IP_EVENT && id == IP_EVENT_ETH_LOST_IP) {
        if (s_eth_ip) s_route_changes++;
        s_eth_ip = false;
    }
    if (!s_eth_ip) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_eth_ip_str[0] = 0;
        xSemaphoreGive(s_mtx);
    }
}

static esp_err_t eth_start(void)
{
    /* Ethernet wins over Wi-Fi when both have an address (default STA prio is 100) */
    esp_netif_inherent_config_t base = *ESP_NETIF_BASE_DEFAULT_ETH;
    base.route_prio = 200;
    esp_netif_config_t ncfg = { .base = &base, .driver = NULL, .stack = ESP_NETIF_NETSTACK_DEFAULT_ETH };
    esp_netif_t *netif = esp_netif_new(&ncfg);

    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = CONFIG_MAST_ETH_PHY_ADDR;   /* -1 = scan the MDIO bus */
    phy_cfg.reset_gpio_num = CONFIG_MAST_ETH_PHY_RST_GPIO;

    eth_esp32_emac_config_t emac = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac.smi_gpio.mdc_num = CONFIG_MAST_ETH_MDC_GPIO;
    emac.smi_gpio.mdio_num = CONFIG_MAST_ETH_MDIO_GPIO;
    emac.interface = EMAC_DATA_INTERFACE_RMII;
    emac.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac.clock_config.rmii.clock_gpio = CONFIG_MAST_ETH_RMII_CLK_GPIO;

    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac, &mac_cfg);
    esp_eth_phy_t *phy = esp_eth_phy_new_ip101(&phy_cfg);
    if (!mac || !phy) return ESP_ERR_NO_MEM;

    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth = NULL;
    esp_err_t err = esp_eth_driver_install(&cfg, &eth);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ethernet PHY not found (%s) - check the board profile", esp_err_to_name(err));
        return err;
    }
    ESP_ERROR_CHECK(esp_netif_attach(netif, esp_eth_new_netif_glue(eth)));
    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, eth_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, eth_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, eth_event, NULL));
    ip_start(NET_IF_ETH, netif);
    return esp_eth_start(eth);
}
#endif

/* ---------------------------------------------------------------- Wi-Fi -- */
/* The settings below are shared by the event handler (event task), the
   control task and the UI (LVGL task): read and write them under s_mtx. */
static char s_ssid[NET_SSID_MAX];
static bool s_from_nvs;
static uint8_t s_reason;            /* last disconnect reason, 0 after a success */
static char s_wifi_ip_str[16];
#if CONFIG_MAST_NET_WIFI
static char s_pass[NET_PASS_MAX];
static bool s_wifi_ready;           /* esp_wifi_init() succeeded */
#endif
static net_ap_t s_aps[16];
static int s_naps = -1;             /* -1: no results (yet) */

static void mlock(void) { xSemaphoreTake(s_mtx, portMAX_DELAY); }
static void munlock(void) { xSemaphoreGive(s_mtx); }

const char *net_wifi_reason_text(uint8_t r)
{
#if CONFIG_MAST_NET_WIFI
    switch (r) {
    case 0: return "";
    case WIFI_REASON_NO_AP_FOUND:
    case WIFI_REASON_NO_AP_FOUND_IN_RSSI_THRESHOLD: return "network not found";
    case WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY:
    case WIFI_REASON_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD: return "security not supported";
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_MIC_FAILURE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT: return "wrong password?";
    case WIFI_REASON_BEACON_TIMEOUT: return "signal lost";
    default: break;
    }
    static char t[24];   /* LVGL task only */
    snprintf(t, sizeof t, "error %u", r);
    return t;
#else
    (void)r;
    return "";
#endif
}

#if CONFIG_MAST_NET_WIFI
static esp_timer_handle_t s_retry;
static int s_backoff_ms = 1000;
static QueueHandle_t s_ctl_q;
typedef enum { CTL_SCAN, CTL_APPLY, CTL_CP_RESTARTED } ctl_t;

/* NVS keys; the password is stored in plain text, like the menuconfig one */
#define NVS_SSID "wifi_ssid"
#define NVS_PASS "wifi_pass"

static void load_settings(void)
{
    nvs_handle_t h;
    size_t n1 = sizeof s_ssid, n2 = sizeof s_pass;
    if (nvs_open(NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        if (nvs_get_str(h, NVS_SSID, s_ssid, &n1) == ESP_OK && s_ssid[0]) {
            if (nvs_get_str(h, NVS_PASS, s_pass, &n2) != ESP_OK) s_pass[0] = 0;
            s_from_nvs = true;
        }
        nvs_close(h);
    }
    if (!s_from_nvs) {
        snprintf(s_ssid, sizeof s_ssid, "%s", CONFIG_MAST_WIFI_SSID);
        snprintf(s_pass, sizeof s_pass, "%s", CONFIG_MAST_WIFI_PASSWORD);
    }
}

static void fill_config(wifi_config_t *wc)
{
    memset(wc, 0, sizeof(*wc));
    mlock();
    memcpy(wc->sta.ssid, s_ssid, strnlen(s_ssid, sizeof(wc->sta.ssid)));
    memcpy(wc->sta.password, s_pass, strnlen(s_pass, sizeof(wc->sta.password)));
    wc->sta.threshold.authmode = s_pass[0] ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    munlock();
    wc->sta.pmf_cfg.capable = true;
}

static bool have_ssid(void)
{
    mlock();
    bool r = s_ssid[0] != 0;
    munlock();
    return r;
}

static void wifi_retry(void *arg)
{
    if (have_ssid()) esp_wifi_connect();
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (have_ssid()) esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_CONNECTED) {
        s_link[NET_IF_WIFI] = true;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_STOP) {
        s_link[NET_IF_WIFI] = false;
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_link[NET_IF_WIFI] = false;
        wifi_event_sta_disconnected_t *d = data;
        if (s_wifi_ip && !s_eth_ip) s_route_changes++;   /* Wi-Fi carried the traffic */
        s_wifi_ip = false;
        /* ASSOC_LEAVE is our own esp_wifi_disconnect() (new settings, scan):
           whoever called it connects again, so it is neither a failure nor a retry */
        bool own = d->reason == WIFI_REASON_ASSOC_LEAVE;
        mlock();
        if (!own) s_reason = d->reason;
        s_wifi_ip_str[0] = 0;
        munlock();
        if (own || !have_ssid()) return;
        ESP_LOGW(TAG, "wifi disconnected (reason %d), retry in %d ms", d->reason, s_backoff_ms);
        esp_timer_stop(s_retry);
        esp_timer_start_once(s_retry, (uint64_t)s_backoff_ms * 1000);
        if (s_backoff_ms < 30000) s_backoff_ms *= 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        mlock();
        ESP_LOGI(TAG, "wifi IP " IPSTR " (%s)", IP2STR(&e->ip_info.ip), s_ssid);
        snprintf(s_wifi_ip_str, sizeof s_wifi_ip_str, IPSTR, IP2STR(&e->ip_info.ip));
        s_reason = 0;
        munlock();
        s_wifi_ip = true;
        s_backoff_ms = 1000;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (s_wifi_ip && !s_eth_ip) s_route_changes++;
        s_wifi_ip = false;
        mlock();
        s_wifi_ip_str[0] = 0;
        munlock();
    }
}

static int ap_cmp(const void *a, const void *b)
{
    return ((const net_ap_t *)b)->rssi - ((const net_ap_t *)a)->rssi;
}

static void do_scan(void)
{
    wifi_scan_config_t sc = { .show_hidden = false };
    esp_err_t err = esp_wifi_scan_start(&sc, true);
    if (err == ESP_ERR_WIFI_STATE) {
        /* a connection attempt is running (e.g. to a network that is not
           there): stop it, scan, and let the retry timer start a new one */
        esp_timer_stop(s_retry);
        esp_wifi_disconnect();
        err = esp_wifi_scan_start(&sc, true);
        if (have_ssid()) esp_timer_start_once(s_retry, 500 * 1000);
    }
    uint16_t n = 0;
    wifi_ap_record_t *rec = NULL;
    if (err == ESP_OK && esp_wifi_scan_get_ap_num(&n) == ESP_OK && n) {
        if (n > 40) n = 40;
        rec = calloc(n, sizeof(*rec));
        if (!rec || esp_wifi_scan_get_ap_records(&n, rec) != ESP_OK) n = 0;
    }
    if (!rec) esp_wifi_clear_ap_list();
    if (err != ESP_OK) ESP_LOGW(TAG, "wifi scan failed (%s)", esp_err_to_name(err));

    net_ap_t aps[16];
    int na = 0;
    for (int i = 0; i < n; i++) {
        const char *name = (const char *)rec[i].ssid;
        if (!name[0]) continue;
        int k = 0;
        while (k < na && strcmp(aps[k].ssid, name)) k++;
        if (k < na) {   /* same network seen from another access point: keep the strongest */
            if (rec[i].rssi > aps[k].rssi) aps[k].rssi = rec[i].rssi;
            continue;
        }
        if (na == (int)(sizeof aps / sizeof aps[0])) continue;
        snprintf(aps[na].ssid, sizeof aps[na].ssid, "%s", name);
        aps[na].rssi = rec[i].rssi;
        aps[na].secure = rec[i].authmode != WIFI_AUTH_OPEN;
        na++;
    }
    free(rec);
    qsort(aps, na, sizeof aps[0], ap_cmp);
    ESP_LOGI(TAG, "wifi scan: %d networks (%u access points)", na, n);
    mlock();
    memcpy(s_aps, aps, sizeof(aps[0]) * na);
    s_naps = na;
    munlock();
}

static void do_apply(void)
{
    wifi_config_t wc;
    fill_config(&wc);
    esp_timer_stop(s_retry);
    s_backoff_ms = 2000;
    /* drop the current network; with a name set, connect to the new one */
    esp_wifi_disconnect();
    esp_err_t err = esp_wifi_set_config(WIFI_IF_STA, &wc);
    if (err != ESP_OK) ESP_LOGE(TAG, "wifi config refused (%s)", esp_err_to_name(err));
    if (wc.sta.ssid[0]) {
        ESP_LOGI(TAG, "wifi: connecting to %s", (const char *)wc.sta.ssid);
        esp_wifi_connect();
    } else {
        ESP_LOGI(TAG, "wifi: no network set");
    }
}

#if CONFIG_ESP_HOSTED_ENABLED
/* The C6 restarted on its own (power glitch, crash, its reset line) while the
   P4 kept running. It comes back with Wi-Fi off and sends no event about the
   old connection, and ESP-Hosted on the P4 still thinks the station is started
   and connected, so it would drop the new C6's start and connect events. Mark
   the link down, stop the station interface here, then start Wi-Fi again. */
static void do_cp_restarted(void)
{
    ESP_LOGW(TAG, "wifi co-processor restarted: starting Wi-Fi again");
    esp_timer_stop(s_retry);
    if (s_wifi_ip && !s_eth_ip) s_route_changes++;   /* Wi-Fi carried the traffic */
    s_wifi_ip = false;
    mlock();
    s_wifi_ip_str[0] = 0;
    munlock();
    /* the default Wi-Fi handlers take the station netif down (no IP, no DHCP) */
    esp_event_post(WIFI_EVENT, WIFI_EVENT_STA_STOP, NULL, 0, pdMS_TO_TICKS(1000));
    vTaskDelay(pdMS_TO_TICKS(200));

    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init);
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_STA);
    wifi_config_t wc;
    fill_config(&wc);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_STA, &wc);
    if (err == ESP_OK) {
        esp_wifi_set_ps(WIFI_PS_NONE);
        err = esp_wifi_start();   /* STA_START -> wifi_event() connects */
    }
    if (err != ESP_OK) ESP_LOGE(TAG, "wifi restart on the co-processor failed (%s)", esp_err_to_name(err));
}

static void cp_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    static unsigned n;   /* the first one is the boot of the C6 that the P4 reset */
    if (id != ESP_HOSTED_EVENT_CP_INIT) return;
    if (n++ == 0) return;
    if (s_ctl_q) {
        ctl_t c = CTL_CP_RESTARTED;
        xQueueSend(s_ctl_q, &c, 0);
    }
}
#endif

static void ctl_task(void *arg)
{
    for (;;) {
        ctl_t c;
        if (xQueueReceive(s_ctl_q, &c, portMAX_DELAY) != pdTRUE) continue;
        if (c == CTL_SCAN) do_scan();
#if CONFIG_ESP_HOSTED_ENABLED
        else if (c == CTL_CP_RESTARTED) do_cp_restarted();
#endif
        else do_apply();
    }
}

static esp_err_t wifi_start(void)
{
    load_settings();
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
#if CONFIG_ESP_HOSTED_ENABLED
    /* before esp_wifi_init(), which brings the C6 up: its boot event is counted */
    ESP_ERROR_CHECK(esp_event_handler_register(ESP_HOSTED_EVENT, ESP_HOSTED_EVENT_CP_INIT, cp_event, NULL));
#endif
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    esp_err_t err = esp_wifi_init(&init);   /* talks to the ESP32-C6 over SDIO */
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "wifi co-processor not answering (%s): check the C6 ESP-Hosted firmware", esp_err_to_name(err));
        return err;
    }
    const esp_timer_create_args_t t = { .callback = wifi_retry, .name = "wifi_retry" };
    ESP_ERROR_CHECK(esp_timer_create(&t, &s_retry));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_LOST_IP, wifi_event, NULL));
    ip_start(NET_IF_WIFI, netif);

    wifi_config_t wc;
    fill_config(&wc);
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    /* a display must answer touches quickly: no modem sleep */
    esp_wifi_set_ps(WIFI_PS_NONE);
    s_ctl_q = xQueueCreate(4, sizeof(ctl_t));
    if (!s_ctl_q || xTaskCreate(ctl_task, "net_ctl", 4096, NULL, 3, NULL) != pdPASS) return ESP_ERR_NO_MEM;
    if (!wc.sta.ssid[0]) ESP_LOGW(TAG, "wifi: no network set (tap the page title for settings)");
    err = esp_wifi_start();
    if (err == ESP_OK) s_wifi_ready = true;
    return err;
}

static esp_err_t ctl_post(ctl_t c)
{
    if (!s_wifi_ready) return ESP_ERR_INVALID_STATE;
    return xQueueSend(s_ctl_q, &c, 0) == pdTRUE ? ESP_OK : ESP_ERR_TIMEOUT;
}

static esp_err_t save_settings(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    if (ssid) {
        err = nvs_set_str(h, NVS_SSID, ssid);
        if (err == ESP_OK) err = nvs_set_str(h, NVS_PASS, pass);
    } else {
        nvs_erase_key(h, NVS_SSID);
        nvs_erase_key(h, NVS_PASS);
    }
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
#endif

esp_err_t net_wifi_scan_start(void)
{
#if CONFIG_MAST_NET_WIFI
    if (!s_wifi_ready) return ESP_ERR_INVALID_STATE;
    mlock();
    s_naps = -1;
    munlock();
    return ctl_post(CTL_SCAN);
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

int net_wifi_scan_results(net_ap_t *out, int max)
{
    if (!s_mtx) return -1;
    mlock();
    int n = s_naps < max ? s_naps : max;
    if (n > 0) memcpy(out, s_aps, sizeof(*out) * n);
    munlock();
    return n;
}

esp_err_t net_wifi_set(const char *ssid, const char *password)
{
#if CONFIG_MAST_NET_WIFI
    if (!s_wifi_ready) return ESP_ERR_INVALID_STATE;
    if (!ssid || !ssid[0] || strlen(ssid) >= NET_SSID_MAX) return ESP_ERR_INVALID_ARG;
    if (!password) password = "";
    size_t pl = strlen(password);
    if (pl >= NET_PASS_MAX || (pl > 0 && pl < 8)) return ESP_ERR_INVALID_ARG;   /* WPA2: 8..64 */
    esp_err_t err = save_settings(ssid, password);
    if (err != ESP_OK) ESP_LOGE(TAG, "wifi settings not saved (%s)", esp_err_to_name(err));
    mlock();
    snprintf(s_ssid, sizeof s_ssid, "%s", ssid);
    snprintf(s_pass, sizeof s_pass, "%s", password);
    s_from_nvs = err == ESP_OK;
    s_reason = 0;
    munlock();
    esp_err_t e2 = ctl_post(CTL_APPLY);
    return err != ESP_OK ? err : e2;
#else
    (void)ssid; (void)password;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t net_wifi_forget(void)
{
#if CONFIG_MAST_NET_WIFI
    if (!s_wifi_ready) return ESP_ERR_INVALID_STATE;
    esp_err_t err = save_settings(NULL, NULL);
    mlock();
    snprintf(s_ssid, sizeof s_ssid, "%s", CONFIG_MAST_WIFI_SSID);
    snprintf(s_pass, sizeof s_pass, "%s", CONFIG_MAST_WIFI_PASSWORD);
    s_from_nvs = false;
    s_reason = 0;
    munlock();
    esp_err_t e2 = ctl_post(CTL_APPLY);
    return err != ESP_OK ? err : e2;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

void net_wifi_status(net_wifi_status_t *st)
{
    memset(st, 0, sizeof(*st));
    if (s_mtx) {
        mlock();
        snprintf(st->ssid, sizeof st->ssid, "%s", s_ssid);
        st->from_nvs = s_from_nvs;
        st->reason = s_reason;
        snprintf(st->ip, sizeof st->ip, "%s", s_wifi_ip_str);
        snprintf(st->eth_ip, sizeof st->eth_ip, "%s", s_eth_ip_str);
        munlock();
    }
#if CONFIG_MAST_NET_WIFI
    if (!s_wifi_ready) st->state = NET_WIFI_NO_CHIP;
    else if (!st->ssid[0]) st->state = NET_WIFI_NOT_SET;
    else if (s_wifi_ip) st->state = NET_WIFI_CONNECTED;
    else if (st->reason) st->state = NET_WIFI_FAILED;
    else st->state = NET_WIFI_CONNECTING;
    st->rssi = net_wifi_rssi();
#else
    st->state = NET_WIFI_ABSENT;
#endif
}

int net_wifi_rssi(void)
{
#if CONFIG_MAST_NET_WIFI
    wifi_ap_record_t ap;
    if (s_wifi_ip && esp_wifi_sta_get_ap_info(&ap) == ESP_OK) return ap.rssi;
#endif
    return 0;
}

esp_err_t net_start(void)
{
    s_mtx = xSemaphoreCreateMutex();
    if (!s_mtx) return ESP_ERR_NO_MEM;
    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    int ok = 0;
#if CONFIG_MAST_NET_ETH
    if (eth_start() == ESP_OK) ok++;
#endif
#if CONFIG_MAST_NET_WIFI
    if (wifi_start() == ESP_OK) ok++;
#endif
    if (!ok) ESP_LOGE(TAG, "no network interface could be started");
    return ok ? ESP_OK : ESP_FAIL;
}
