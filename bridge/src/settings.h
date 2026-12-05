/* Bridge settings in NVS. GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum { LINK_USB = 0, LINK_UART = 1 } link_mode_t;

#define SETTINGS_VERSION 2
typedef struct {
    uint8_t version;
    uint8_t link;            /* link_mode_t */
    int8_t uart_tx, uart_rx; /* GPIOs, LINK UART */
    uint32_t uart_baud;
    uint16_t tcp_port;       /* the node port RotorHazard connects to */
    uint16_t console_port;   /* the configuration console; 0: off */
    uint8_t dhcp;
    uint8_t pad[3];
    uint32_t ip, mask, gw, dns; /* static IP, network byte order (esp_ip4_addr_t) */
    char hostname[32];
    /* Version 2: pass beeps (beep.h). They take effect at once (S and P). */
    uint8_t beep;            /* BEEP_OFF, BEEP_PASS */
    uint8_t beep_vol;        /* 0-100 */
    uint8_t beep_pitch;      /* BEEP_PITCH_FIXED, BEEP_PITCH_SEAT */
    uint8_t pad2;
} settings_t;

/* S: what this boot runs. P: what the console has set since, saved by SAVE
 * and applied by the next boot. */
extern settings_t S, P;

void settings_defaults(settings_t *s);
/* After nvs_flash_init: S = P = saved, or the defaults. */
void settings_load(void);
esp_err_t settings_save(void);
esp_err_t settings_erase(void);
bool settings_pending(void);
const char *link_mode_name(uint8_t link);
