/* GPL-3.0-or-later. */
#include <stdio.h>
#include <string.h>
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_app_desc.h"
#include "esp_eth.h"
#include "esp_eth_mac_esp.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "mdns.h"
#include "board.h"
#include "eth.h"
#include "settings.h"

static const char *TAG = "eth";
static esp_netif_t *netif;
static esp_eth_handle_t eth;
static volatile bool link_up, has_ip;
static uint8_t mac[6];

static void apply_static_ip(void) {
    esp_netif_dhcpc_stop(netif);
    esp_netif_ip_info_t ip = {.ip.addr = S.ip, .netmask.addr = S.mask, .gw.addr = S.gw};
    esp_netif_set_ip_info(netif, &ip);
    if (S.dns) {
        esp_netif_dns_info_t dns = {.ip.type = ESP_IPADDR_TYPE_V4, .ip.u_addr.ip4.addr = S.dns};
        esp_netif_set_dns_info(netif, ESP_NETIF_DNS_MAIN, &dns);
    }
}

static void on_eth(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    (void)base;
    (void)data;
    if (id == ETHERNET_EVENT_CONNECTED) {
        link_up = true;
        if (!S.dhcp) {
            apply_static_ip();
            has_ip = true;
        }
        ESP_LOGW(TAG, "link up");
    } else if (id == ETHERNET_EVENT_DISCONNECTED) {
        link_up = false;
        if (S.dhcp) has_ip = false;
        ESP_LOGW(TAG, "link down");
    }
}

static void on_ip(void *arg, esp_event_base_t base, int32_t id, void *data) {
    (void)arg;
    (void)base;
    if (id == IP_EVENT_ETH_GOT_IP) {
        const ip_event_got_ip_t *e = data;
        has_ip = true;
        ESP_LOGW(TAG, "got " IPSTR, IP2STR(&e->ip_info.ip));
    } else if (id == IP_EVENT_ETH_LOST_IP) {
        has_ip = false;
    }
}

static void mdns_start(void) {
    if (mdns_init() != ESP_OK) return;
    mdns_hostname_set(S.hostname);
    mdns_instance_name_set("Widscan58 network bridge");
    mdns_txt_item_t txt[] = {{"ver", esp_app_get_description()->version}, {"link", link_mode_name(S.link)}};
    mdns_service_add(NULL, "_widscan58", "_tcp", S.tcp_port, txt, sizeof(txt) / sizeof(txt[0]));
}

esp_err_t eth_start(void) {
    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t e = gpio_install_isr_service(0);
    if (e != ESP_OK && e != ESP_ERR_INVALID_STATE) return e;

#if CONFIG_IDF_TARGET_ESP32P4
    eth_esp32_emac_config_t emac = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = ETH_PHY_ADDR;
    phy_cfg.reset_gpio_num = ETH_RST;
    esp_eth_mac_t *m = esp_eth_mac_new_esp32(&emac, &mac_cfg);
    esp_eth_phy_t *p = esp_eth_phy_new_ip101(&phy_cfg);
#else
    spi_bus_config_t bus = {
        .miso_io_num = ETH_SPI_MISO,
        .mosi_io_num = ETH_SPI_MOSI,
        .sclk_io_num = ETH_SPI_SCLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
    };
    e = spi_bus_initialize(ETH_SPI_HOST, &bus, SPI_DMA_CH_AUTO);
    if (e != ESP_OK) return e;
    spi_device_interface_config_t dev = {
        .mode = 0,
        .clock_speed_hz = ETH_SPI_MHZ * 1000 * 1000,
        .queue_size = 20,
        .spics_io_num = ETH_SPI_CS,
    };
    eth_w5500_config_t w5500 = ETH_W5500_DEFAULT_CONFIG(ETH_SPI_HOST, &dev);
    w5500.int_gpio_num = ETH_INT;
    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.reset_gpio_num = ETH_RST;
    esp_eth_mac_t *m = esp_eth_mac_new_w5500(&w5500, &mac_cfg);
    esp_eth_phy_t *p = esp_eth_phy_new_w5500(&phy_cfg);
#endif
    if (!m || !p) return ESP_FAIL;
    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(m, p);
    e = esp_eth_driver_install(&cfg, &eth);
    if (e != ESP_OK) return e;
    /* The W5500 has no MAC address of its own: use the chip's Ethernet one. */
    esp_read_mac(mac, ESP_MAC_ETH);
    e = esp_eth_ioctl(eth, ETH_CMD_S_MAC_ADDR, mac);
    if (e != ESP_OK) return e;

    esp_netif_config_t ncfg = ESP_NETIF_DEFAULT_ETH();
    netif = esp_netif_new(&ncfg);
    esp_netif_set_hostname(netif, S.hostname);
    e = esp_netif_attach(netif, esp_eth_new_netif_glue(eth));
    if (e != ESP_OK) return e;
    esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, on_eth, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, on_ip, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, on_ip, NULL);
    e = esp_eth_start(eth);
    if (e != ESP_OK) return e;
    mdns_start();
    return ESP_OK;
}

bool eth_link_up(void) { return link_up; }
bool eth_has_ip(void) { return has_ip; }

void eth_ip_info(char *ip, char *mask, char *gw, size_t len) {
    esp_netif_ip_info_t i = {0};
    if (netif && has_ip) esp_netif_get_ip_info(netif, &i);
    snprintf(ip, len, IPSTR, IP2STR(&i.ip));
    snprintf(mask, len, IPSTR, IP2STR(&i.netmask));
    snprintf(gw, len, IPSTR, IP2STR(&i.gw));
}

void eth_mac_str(char *s, size_t len) {
    snprintf(s, len, "%02x:%02x:%02x:%02x:%02x:%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
