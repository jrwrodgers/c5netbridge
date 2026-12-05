/* GPL-3.0-or-later. See lapwatch.h. Command IDs and data sizes are those of
 * RotorHazard's serial node interface (written from its protocol, not its
 * code). */
#include <string.h>
#include "lapwatch.h"

#define READ_LAP_STATS 0x05
#define READ_LAP_PASS_STATS 0x0D
#define WRITE_FREQUENCY 0x51
#define WRITE_ENTER_AT_LEVEL 0x71
#define WRITE_EXIT_AT_LEVEL 0x72
#define SEND_STATUS_MESSAGE 0x75
#define FORCE_END_CROSSING 0x78
#define WRITE_CURNODE_INDEX 0x7A

/* A lap count step larger than this is a reset or a missed stretch, not a
 * pass: take it as the new baseline without a beep. */
#define MAX_STEP 3

void lapwatch_reset(lapwatch_t *w) { memset(w, 0, sizeof(*w)); }

/* Data bytes (including the checksum) after a write command; 0: a read. */
static uint8_t write_size(uint8_t cmd) {
    switch (cmd) {
    case WRITE_FREQUENCY:
    case SEND_STATUS_MESSAGE:
        return 3;
    case WRITE_ENTER_AT_LEVEL:
    case WRITE_EXIT_AT_LEVEL:
    case FORCE_END_CROSSING:
    case WRITE_CURNODE_INDEX:
        return 2;
    default:
        return 0;
    }
}

void lapwatch_client(lapwatch_t *w, const uint8_t *data, size_t n) {
    for (size_t i = 0; i < n; i++) {
        uint8_t b = data[i];
        if (w->need) {
            w->write_buf[w->write_len++] = b;
            if (--w->need) continue;
            /* A whole write: one data byte plus its checksum selects a seat. */
            if (w->write_cmd == WRITE_CURNODE_INDEX && w->write_buf[0] == w->write_buf[1] &&
                w->write_buf[0] < LAPWATCH_SEATS)
                w->selected = w->write_buf[0];
            continue;
        }
        /* A new command: whatever the C5 sends next answers it. */
        w->expect = 0;
        w->reply_len = 0;
        uint8_t k = write_size(b);
        if (k) {
            w->write_cmd = b;
            w->write_len = 0;
            w->need = k;
        } else if (b == READ_LAP_PASS_STATS || b == READ_LAP_STATS) {
            w->expect = b;
        }
    }
}

uint8_t lapwatch_c5(lapwatch_t *w, const uint8_t *data, size_t n) {
    uint8_t passed = 0;
    if (!w->expect) return 0;
    const uint8_t size = w->expect == READ_LAP_STATS ? 16 : 8; /* data, then a checksum */
    for (size_t i = 0; i < n && w->expect; i++) {
        w->reply[w->reply_len++] = data[i];
        if (w->reply_len < size + 1) continue;
        w->expect = 0; /* one reply per command */
        uint8_t sum = 0;
        for (uint8_t j = 0; j < size; j++) sum += w->reply[j];
        if (sum != w->reply[size]) break;
        w->replies++;
        const uint8_t seat = w->selected, lap = w->reply[0], bit = (uint8_t)(1u << seat);
        if (w->known & bit) {
            const uint8_t step = (uint8_t)(lap - w->lap[seat]); /* wraps at 256 */
            if (step >= 1 && step <= MAX_STEP) {
                passed |= bit;
                w->passes++;
            }
        }
        w->known |= bit;
        w->lap[seat] = lap;
    }
    return passed;
}
