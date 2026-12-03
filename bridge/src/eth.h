/* W5500 Ethernet, IP (DHCP or static) and mDNS. GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

esp_err_t eth_start(void); /* from S (settings.h) */
bool eth_link_up(void);
bool eth_has_ip(void);
/* "a.b.c.d" of what is in use now (empty without an address). */
void eth_ip_info(char *ip, char *mask, char *gw, size_t len);
void eth_mac_str(char *s, size_t len);
