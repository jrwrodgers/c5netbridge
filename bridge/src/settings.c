/* GPL-3.0-or-later. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "esp_mac.h"
#include "nvs.h"
#include "beep.h"
#include "board.h"
#include "settings.h"

#define NVS_NAMESPACE "bridge"
#define NVS_KEY "settings"

settings_t S, P;

void settings_defaults(settings_t *s) {
    memset(s, 0, sizeof(*s));
    s->version = SETTINGS_VERSION;
    /* USB host: works with the C5's stock firmware, over one USB-C cable. */
    s->link = LINK_USB;
    s->uart_tx = C5_UART_TX_DEFAULT;
    s->uart_rx = C5_UART_RX_DEFAULT;
    s->uart_baud = C5_UART_BAUD_DEFAULT;
    s->tcp_port = 2217;
    s->console_port = 2218;
    s->dhcp = 1;
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_ETH);
    snprintf(s->hostname, sizeof(s->hostname), "c5netbridge-%02x%02x", mac[4], mac[5]);
    s->beep = BEEP_PASS;
    s->beep_vol = 70;
    s->beep_pitch = BEEP_PITCH_FIXED;
}

void settings_load(void) {
    settings_defaults(&S);
    nvs_handle_t h;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &h) == ESP_OK) {
        settings_t s;
        size_t len = sizeof(s);
        esp_err_t e = nvs_get_blob(h, NVS_KEY, &s, &len);
        if (e == ESP_OK && len == sizeof(s) && s.version == SETTINGS_VERSION) {
            s.hostname[sizeof(s.hostname) - 1] = 0;
            S = s;
        } else if (e == ESP_OK && len == offsetof(settings_t, beep) && s.version == 1) {
            /* Version 1 (no beep settings): keep it, with the beep defaults. */
            memcpy(&S, &s, len);
            S.version = SETTINGS_VERSION;
            S.hostname[sizeof(S.hostname) - 1] = 0;
        }
        nvs_close(h);
    }
    P = S;
}

esp_err_t settings_save(void) {
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = nvs_set_blob(h, NVS_KEY, &P, sizeof(P));
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    return e;
}

esp_err_t settings_erase(void) {
    nvs_handle_t h;
    esp_err_t e = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &h);
    if (e != ESP_OK) return e;
    e = nvs_erase_key(h, NVS_KEY);
    if (e == ESP_ERR_NVS_NOT_FOUND) e = ESP_OK;
    if (e == ESP_OK) e = nvs_commit(h);
    nvs_close(h);
    if (e == ESP_OK) settings_defaults(&P);
    return e;
}

bool settings_pending(void) { return memcmp(&S, &P, sizeof(S)) != 0; }

const char *link_mode_name(uint8_t link) { return link == LINK_UART ? "UART" : "USB"; }
