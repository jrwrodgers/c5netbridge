/* TCP side: the node port (RotorHazard) and the configuration console.
 * GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t server_start(void);
/* A client owns the link. */
bool server_has_owner(void);
/* No client owns the link and no console command is talking to the C5: a
 * presence probe may go out. */
bool server_link_idle(void);
/* Send a text command to the C5 and collect its reply (up to cap - 1 bytes,
 * NUL-terminated). Refused (false) while a client owns the link. */
bool server_c5_command(const char *line, char *out, size_t cap);

typedef struct {
    bool listening;
    int clients;
    char owner[24]; /* "ip:port", or empty */
    uint32_t connections, takeovers, refused, to_client_bytes, from_client_bytes;
} server_stats_t;
void server_stats(server_stats_t *s);
/* Lap-stats replies seen and passes found (lapwatch) since the owner connected. */
void server_lap_stats(uint32_t *replies, uint32_t *passes);
