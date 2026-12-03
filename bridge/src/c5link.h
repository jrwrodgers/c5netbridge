/* The C5 end: UART (LINK UART) or the C5's own USB with the S3 as USB host
 * (LINK USB). GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"

esp_err_t c5_start(void); /* from S (settings.h) */
esp_err_t c5_write(const uint8_t *data, size_t n);
/* Bytes from the C5, for the forwarding task only (one reader). */
size_t c5_read(uint8_t *buf, size_t cap, TickType_t wait);
size_t c5_bytes_waiting(void);
/* Drop what the driver holds but hasn't passed on yet (a new client). */
void c5_flush_driver(void);

/* Whether a C5 answers: LINK USB, while its USB port is open; LINK UART,
 * while it answered a presence probe in the last few seconds. */
bool c5_present(void);
/* The C5 counts as answering from now (it just talked to a client). */
void c5_mark_alive(void);
/* Bytes from the C5 that no client owns: looked at for a probe reply. */
void c5_probe_rx(const uint8_t *data, size_t n);
/* When the last presence probe went out (esp_timer_get_time). */
int64_t c5_last_probe_us(void);

typedef struct {
    uint32_t tx_bytes, rx_bytes, rx_dropped, uart_errors, probes, probe_replies, usb_opens;
} c5_stats_t;
void c5_stats(c5_stats_t *s);
const char *c5_state(void); /* "present", "absent", "usb_closed" ... */
