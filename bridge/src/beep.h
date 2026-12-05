/* Pass beeps on the ESP32-P4-ETH's speaker output (SPK): ES8311 codec over
 * I2S, NS4150B amplifier. Elsewhere (S3) there is no speaker and these do
 * nothing. GPL-3.0-or-later. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* S.beep values. */
#define BEEP_OFF 0
#define BEEP_PASS 1
/* S.beep_pitch values. */
#define BEEP_PITCH_FIXED 0
#define BEEP_PITCH_SEAT 1

/* Sets up the codec and starts the beep task. */
void beep_start(void);
/* A bit per seat with a new pass (lapwatch). Never blocks: called from the
 * forwarding task; the sound is made by a low-priority task. */
void beep_passes(uint8_t seats);
/* Console BEEP TEST: seat 0-7, or -1 for the fixed tone. */
void beep_test(int seat);
/* "ok", "error" (codec setup failed) or "none" (no speaker on this board). */
const char *beep_speaker(void);
uint32_t beep_count(void);
