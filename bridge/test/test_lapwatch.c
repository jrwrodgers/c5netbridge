/* PC test for src/lapwatch.c. Build and run (any C compiler):
 *   cc -I../src ../src/lapwatch.c test_lapwatch.c -o test_lapwatch && ./test_lapwatch
 * GPL-3.0-or-later. */
#include <stdio.h>
#include <string.h>
#include "lapwatch.h"

static int fails, checks;
#define CHECK(c)                                                       \
    do {                                                               \
        checks++;                                                      \
        if (!(c)) {                                                    \
            fails++;                                                   \
            printf("FAIL line %d: %s\n", __LINE__, #c);                \
        }                                                              \
    } while (0)

static void select_seat(lapwatch_t *w, uint8_t seat) {
    const uint8_t cmd[] = {0x7A, seat, seat};
    lapwatch_client(w, cmd, sizeof cmd);
}

/* One READ_LAP_PASS_STATS round trip; reply split at 'split' bytes. */
static uint8_t poll(lapwatch_t *w, uint8_t seat, uint8_t lap, int split, int corrupt) {
    select_seat(w, seat);
    const uint8_t cmd = 0x0D;
    lapwatch_client(w, &cmd, 1);
    uint8_t r[9] = {lap, 0x01, 0x2C, 60, 90, 88, 0x03, 0xE8, 0};
    for (int i = 0; i < 8; i++) r[8] += r[i];
    if (corrupt) r[8] ^= 0x55;
    uint8_t passed = lapwatch_c5(w, r, (size_t)split);
    passed |= lapwatch_c5(w, r + split, 9 - (size_t)split);
    return passed;
}

int main(void) {
    lapwatch_t w;
    lapwatch_reset(&w);

    /* First sighting of each seat is a baseline: no pass. */
    for (uint8_t s = 0; s < 8; s++) CHECK(poll(&w, s, 5, 9, 0) == 0);
    /* Same count: nothing. */
    CHECK(poll(&w, 3, 5, 9, 0) == 0);
    /* Up by one: a pass on that seat only. */
    CHECK(poll(&w, 3, 6, 9, 0) == (1 << 3));
    CHECK(poll(&w, 4, 5, 9, 0) == 0);
    CHECK(w.passes == 1);
    /* A reply split across reads. */
    CHECK(poll(&w, 7, 6, 4, 0) == (1 << 7));
    CHECK(poll(&w, 7, 7, 1, 0) == (1 << 7));
    /* A bad checksum is ignored, and the next good one still counts. */
    CHECK(poll(&w, 0, 6, 9, 1) == 0);
    CHECK(poll(&w, 0, 6, 9, 0) == 1);
    /* A drop (new race) or a big jump is a new baseline, not a pass. */
    CHECK(poll(&w, 1, 0, 9, 0) == 0);
    CHECK(poll(&w, 1, 1, 9, 0) == (1 << 1));
    CHECK(poll(&w, 2, 40, 9, 0) == 0);
    /* Wraps at 256. */
    CHECK(poll(&w, 5, 255, 9, 0) == 0);
    CHECK(poll(&w, 5, 255, 9, 0) == 0);
    CHECK(poll(&w, 5, 0, 9, 0) == (1 << 5));

    /* Other commands and their replies don't confuse it: a frequency write,
     * a revision read with its reply, then a lap poll. */
    {
        const uint8_t wf[] = {0x51, 0x16, 0x1A, 0x30}; /* 5658 MHz, checksum 0x30 */
        lapwatch_client(&w, wf, sizeof wf);
        const uint8_t rev = 0x22, rev_reply[] = {0x25, 0x24, 0x49};
        lapwatch_client(&w, &rev, 1);
        CHECK(lapwatch_c5(&w, rev_reply, sizeof rev_reply) == 0);
        CHECK(poll(&w, 6, 6, 9, 0) == (1 << 6));
    }
    /* Select and read in one chunk, as one TCP segment may carry both. */
    {
        const uint8_t both[] = {0x7A, 2, 2, 0x0D};
        lapwatch_client(&w, both, sizeof both);
        uint8_t r[9] = {41, 0, 0, 0, 0, 0, 0, 0, 41};
        CHECK(lapwatch_c5(&w, r, 9) == (1 << 2));
    }
    /* Bytes with no command waiting (e.g. the C5's own output) are ignored. */
    {
        const uint8_t junk[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        CHECK(lapwatch_c5(&w, junk, sizeof junk) == 0);
    }
    /* After a reset (RotorHazard reconnected) counts are baselines again. */
    lapwatch_reset(&w);
    CHECK(poll(&w, 3, 9, 9, 0) == 0);
    CHECK(poll(&w, 3, 10, 9, 0) == (1 << 3));
    /* The older READ_LAP_STATS (16 data bytes) works too. */
    {
        select_seat(&w, 3);
        const uint8_t cmd = 0x05;
        lapwatch_client(&w, &cmd, 1);
        uint8_t r[17] = {11};
        r[16] = 11;
        CHECK(lapwatch_c5(&w, r, 17) == (1 << 3));
    }

    printf("lapwatch: %d checks, %d failures\n", checks, fails);
    return fails != 0;
}
