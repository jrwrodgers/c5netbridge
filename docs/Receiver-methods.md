# How the two C5 firmwares listen to 5.8 GHz

A short comparison of how Widscan58 and FPVGate C5MK turn the ESP32-C5's
radio into RotorHazard RSSI readings. Both firmwares work as 8-seat
RotorHazard nodes, over USB or through this bridge.

Sources: widscan58 `PLAN.md` (§1, §4.3–4.5, Status), its `CLAUDE.md` and
`firmware/src/scan/`; C5MK 1.2.5 `docs/SCAN_ENGINE.md`,
`docs/RADIO_INTERNALS.md`, `docs/RF_RESEARCH.md` and `multipilot/src/`.
The figures are each project's own measurements. They haven't been compared
side by side on one board.

## What they share

The same receiver trick, from [esp-sdr](https://github.com/ESPARGOS/esp-sdr):
- the PHY's ADC dump engine captures raw 10-bit I/Q at 80 MS/s into a
  reserved SRAM bank;
- retuning is PLL-only (no full channel setup per hop);
- the gain is forced to a fixed index (no AGC);
- nothing transmits.

Both measure a few µs of RF per channel visit, filter the level on the C5,
detect crossings on the C5, and time a pass at the middle of its peak
plateau. RotorHazard gets that pass time from the C5, so USB or network
latency doesn't affect lap times.

## Where they differ

| | **Widscan58** (RotorHazard mode defaults) | **FPVGate C5MK** (node scan mode) |
|---|---|---|
| LO plan | **Group mode:** channels within 40 MHz share one LO. Raceband: 4 LOs for 8 channels (pairs at −19 / +18 MHz). `MODE SINGLE`: one LO per channel | **One LO per pilot**, 10 MHz below it. The pilot's mirror (20 MHz below the pilot) is empty on Raceband |
| Capture | 256 samples (3.2 µs) per LO | 256 samples (3.2 µs) per pilot, via a direct register trigger (~10 µs) |
| Image handling | Digital IQ-imbalance correction (`IQCORR`), taking image rejection from the PHY's 20–40 dB to 50+ dB. Pair mode needs it | None. It relies on the LO offset; ~18 dB image rejection at gain 30 |
| Level measurement | Welch PSD: 4 × 64-point FFT (1.25 MHz bins), power summed over **±5 MHz** of the channel; DC bins excluded | Time-domain: mix the pilot to 0 Hz, Hann window over 8-sample blocks, mean \|block\|²: **one ~10 MHz-wide bin** (wider skirts) |
| Optional metrics | `METRICS SNR` (noise floor + SNR) instead of RSSI. In monitor mode: full spectrum, centre frequency, occupied bandwidth, spurs | RSSI only in node mode. Its USB dashboard shows the same readings |
| Tune per hop | ~0.23 ms (PLL-only retune + per-LO calibration cache restore); 100 µs settle overlapped with the DSP | **68 µs** (PLL-only, Espressif's fixed 300 µs wait removed, no settle) |
| Time per hop | ~0.5 ms per LO (tune + capture + FFT DSP), covering 2 channels | ~121 µs per pilot (hop 68, capture 10, meter 33, rest 10) |
| Updates per seat, 8 channels | **~510 /s** (R1–R8; ~660 /s with R1–R6) | **~1030 /s** |
| Level filter | **255 ms running median**, as RotorHazard's own nodes (default), or `LEVELFILTER EMA` (median of 3 + EMA, τ 2.72 ms, modelled on C5MK) | Median of 3 + EMA (α 0.3 at ~1 kHz); optional `node detect … smooth` |
| Crossing logic | EnterAt/ExitAt crossing; pass at the middle of the highest plateau. Peaks and nadirs queued (8 each) for RotorHazard's graph | The same idea, plus: a pass ends only after 300 ms under ExitAt (multipath dips merged); VTX power-on/channel-change bursts rejected (90 ms hold); crossing flag held 250 ms; RSSI to RotorHazard = max of the last ~250 ms |
| Level units to RotorHazard | 0.25 dB codes, dBFS (RSSI) or dB (SNR) | C5MK's 0–1023 filter output ÷ 4 |
| Settings | Gain, FFT size, metric, LO plan, filter saved in NVS (`CONFIG SAVE`) | Gain saved; thresholds from RotorHazard |
| Licence | GPL-3.0-or-later | CC BY-NC-SA 4.0 (non-commercial; commercial licence on request) |

## Pros and cons

### Widscan58: FFT on a shared LO

**Pros**
- **Selective measurement:** a ±5 MHz sum of 1.25 MHz bins has sharp edges,
  so a strong neighbour 20 MHz away (bands A, B, F) leaks in less.
- **IQ correction** keeps images 50+ dB down, so ~20 MHz-spaced plans and
  pair mode are clean.
- **Two channels per capture** on Raceband: one tune serves two seats.
- **Noise floor and SNR** are measured in the same capture (`METRICS SNR`),
  which makes the reading independent of a changing noise floor or gain.
- **Same firmware as the spectrum scanner:** you can look at the band
  (spurs, IMD, video centre frequency) with the web UI before racing.
- **The 255 ms median matches RotorHazard's own nodes,** so thresholds
  behave as RotorHazard users expect. EMA is there for faster response.

**Cons**
- **About half the update rate** of C5MK (~510 vs ~1030 per seat with 8
  channels), mainly the 0.23 ms tune (calibration restore) and the FFT.
- **More moving parts:** calibration cache, IQ correction, LO planner and
  FFT, all needing care with IRAM and static RAM (the C5 is nearly full).
- **Fewer race-hardening rules:** no VTX-burst rejection and no 300 ms
  multipath merge, so in a small room or with VTXs switching channels on the
  line, crossings may need wider hysteresis.

### C5MK: one LO per pilot, single-bin meter

**Pros**
- **~1 kHz per seat with 8 pilots:** the fastest path found so far. That
  helps short passes and fast whoops.
- **Simple DSP:** no FFT. The meter is ~33 µs and the whole visit fits a
  125 µs budget.
- **Race-hardened detection:** burst rejection, multipath merge and the
  crossing-flag hold, each tested against a bench recording or a whoop
  hall.
- **The level RotorHazard graphs** is the max of the last ~250 ms, so short
  passes show at their real height.

**Cons**
- **Images:** ~18 dB rejection. A strong VTX 20 MHz below a pilot can show
  as a ghost on ~20 MHz-spaced plans (A, B, F, mixed plans). Raceband is fine.
- **A wide, soft-edged meter bin** (Hann over 8 samples) collects more
  neighbour energy than a ±5 MHz window. It also collects more of the FM
  video signal, which suits Raceband.
- **No noise floor or SNR:** the level moves with gain and the noise floor.
- **8 tunes per cycle:** every seat costs a hop, and C5MK rejected pairing
  until it has IQ correction.
- **Some settings live in RAM:** `node reject` and `node detect` reset on
  reboot.
- **Licence:** non-commercial. Fine for clubs, but not for selling gates.

## What it means for a network gate

- **Either firmware works behind the bridge with LINK USB.** Lap times
  come from the C5, so the network doesn't change them.
- **Raceband racing with 8 pilots:** C5MK's faster updates and race rules
  are an advantage. Widscan58's 510 /s with a 255 ms median is the
  RotorHazard-node standard and is ample for gate timing.
- **Mixed or ~20 MHz-spaced channel plans:** Widscan58's IQ correction and
  narrower window should give cleaner seats.
- **Venue diagnosis:** Widscan58's spectrum view, over USB before the race.
- **Worth measuring on one C5, side by side:**
  - lap time agreement against video for both firmwares;
  - ghosting with a VTX 20 MHz below a seat;
  - behaviour in a multipath-heavy room;
  - Widscan58 with `LEVELFILTER EMA` against C5MK.
