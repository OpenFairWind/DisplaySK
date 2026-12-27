/* net.c asks for the chip's Ethernet and an IP101: QEMU has an OpenCores MAC with a DP83848 instead. */
#include "esp_eth.h"
#include "esp_eth_mac_openeth.h"

esp_eth_mac_t *__wrap_esp_eth_mac_new_esp32(const eth_esp32_emac_config_t *e, const eth_mac_config_t *c)
{
    return esp_eth_mac_new_openeth(c);
}

esp_eth_phy_t *__wrap_esp_eth_phy_new_ip101(const eth_phy_config_t *c)
{
    eth_phy_config_t p = *c;
    p.phy_addr = 1;
    p.reset_gpio_num = -1;
    p.autonego_timeout_ms = 100;      /* there is no other end */
    return esp_eth_phy_new_dp83848(&p);
}
