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

#include <string.h>

#include "esp_eth.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "sdkconfig.h"
#if CONFIG_MAST_NET_WIFI
#include "esp_wifi.h"
#endif

static const char *TAG = "net";

static volatile bool s_eth_ip, s_wifi_ip;
static volatile unsigned s_route_losses;

bool net_up(void) { return s_eth_ip || s_wifi_ip; }
unsigned net_route_losses(void) { return s_route_losses; }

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
    if (base == ETH_EVENT && id == ETHERNET_EVENT_CONNECTED) ESP_LOGI(TAG, "ethernet link up");
    if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) {
        ESP_LOGW(TAG, "ethernet link down");
        if (s_eth_ip) s_route_losses++;   /* Ethernet has the higher route priority: it carried the traffic */
        s_eth_ip = false;
    }
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "ethernet IP " IPSTR, IP2STR(&e->ip_info.ip));
        s_eth_ip = true;
    }
    if (base == IP_EVENT && id == IP_EVENT_ETH_LOST_IP) {
        if (s_eth_ip) s_route_losses++;
        s_eth_ip = false;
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
    return esp_eth_start(eth);
}
#endif

/* ---------------------------------------------------------------- Wi-Fi -- */
#if CONFIG_MAST_NET_WIFI
static esp_timer_handle_t s_retry;
static int s_backoff_ms = 1000;

static void wifi_retry(void *arg)
{
    esp_wifi_connect();
}

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *d = data;
        if (s_wifi_ip && !s_eth_ip) s_route_losses++;   /* Wi-Fi carried the traffic */
        s_wifi_ip = false;
        ESP_LOGW(TAG, "wifi disconnected (reason %d), retry in %d ms", d->reason, s_backoff_ms);
        esp_timer_stop(s_retry);
        esp_timer_start_once(s_retry, (uint64_t)s_backoff_ms * 1000);
        if (s_backoff_ms < 30000) s_backoff_ms *= 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "wifi IP " IPSTR " (%s)", IP2STR(&e->ip_info.ip), CONFIG_MAST_WIFI_SSID);
        s_wifi_ip = true;
        s_backoff_ms = 1000;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_LOST_IP) {
        if (s_wifi_ip && !s_eth_ip) s_route_losses++;
        s_wifi_ip = false;
    }
}

static esp_err_t wifi_start(void)
{
    if (strlen(CONFIG_MAST_WIFI_SSID) == 0) {
        ESP_LOGW(TAG, "wifi enabled but no SSID set (menuconfig > Mast display > Network)");
        return ESP_ERR_INVALID_ARG;
    }
    esp_netif_create_default_wifi_sta();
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

    wifi_config_t wc = { 0 };
    strncpy((char *)wc.sta.ssid, CONFIG_MAST_WIFI_SSID, sizeof(wc.sta.ssid) - 1);
    strncpy((char *)wc.sta.password, CONFIG_MAST_WIFI_PASSWORD, sizeof(wc.sta.password) - 1);
    wc.sta.threshold.authmode = strlen(CONFIG_MAST_WIFI_PASSWORD) ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    wc.sta.pmf_cfg.capable = true;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wc));
    /* a display must answer touches quickly: no modem sleep */
    esp_wifi_set_ps(WIFI_PS_NONE);
    return esp_wifi_start();
}
#endif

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
