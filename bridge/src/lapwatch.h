/* Watches the RotorHazard traffic the bridge forwards and reports passes:
 * a seat whose lap count went up. Read-only: it never changes or holds a
 * byte. Plain C (no ESP-IDF), so it can be tested on a PC
 * (bridge/test/test_lapwatch.c). GPL-3.0-or-later.
 *
 * RotorHazard's node protocol is request/response: the server selects a seat
 * (WRITE_CURNODE_INDEX), sends a read command and waits for the reply (the
 * data and a checksum, the 8-bit sum of the data) before its next command.
 * The bytes from the C5 between two commands are therefore the first one's
 * reply. A lap-stats reply (READ_LAP_PASS_STATS, or the older
 * READ_LAP_STATS) starts with the seat's lap count. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define LAPWATCH_SEATS 8

typedef struct {
    uint8_t need;     /* data bytes still to come for a write command */
    uint8_t write_cmd;
    uint8_t write_len, write_buf[4];
    uint8_t selected; /* seat of WRITE_CURNODE_INDEX */
    uint8_t expect;   /* read command whose reply is coming, 0: none */
    uint8_t reply_len, reply[17];
    uint8_t known;    /* bit per seat: a lap count has been seen */
    uint8_t lap[LAPWATCH_SEATS];
    uint32_t replies, passes;
} lapwatch_t;

/* Forget everything: a new client (RotorHazard reconnected) starts afresh,
 * so its first readings set the baseline and don't beep. */
void lapwatch_reset(lapwatch_t *w);
/* Bytes from RotorHazard to the C5, before they are sent on. */
void lapwatch_client(lapwatch_t *w, const uint8_t *data, size_t n);
/* Bytes from the C5 to RotorHazard. Returns a bit per seat whose lap count
 * went up. */
uint8_t lapwatch_c5(lapwatch_t *w, const uint8_t *data, size_t n);
