# FPVGate C5MK behind the bridge

c5netbridge was built around the Widscan58 firmware, but the C5 can run
[FPVGate C5MK](https://github.com/LouisHitchcock/FPVGateC5MK) instead. This
page covers what changes. Both links run on hardware behind the
ESP32-P4-ETH: option A (LINK USB) with stock C5MK 1.3.0 (2026-12-03), and
option B (LINK UART) with the `c5mkaio_rhuart` build from the fork
`jrwrodgers/FPVGateC5MK`, branch `rh-uart-link` (2026-12-05), round trips
halved.

![C5MK wiring with the ESP32-P4-ETH](wiring-p4-c5mk.svg)

## Summary

| Link | Widscan58 | FPVGate C5MK |
|---|---|---|
| **LINK USB** (C5's USB-C into the bridge) | Works, stock firmware (tested) | **Works, stock firmware ≥ 1.2.2** (tested with 1.3.0; no bridge change) |
| **LINK UART** (4 wires, C5's USB free) | Needs `c5-uart-link.patch` | **`c5mkaio_rhuart` build** (fork branch `rh-uart-link`; tested: 0.52 ms round trip, 14.1 ms 8-seat loop) |

The UART link leaves the C5's USB-C free, so new C5MK builds can be flashed
from a laptop at the gate without unplugging anything (with the Schottky in
the 5 V wire).

## How C5MK talks to RotorHazard

- **USB is a RotorHazard node** (from 1.2.0; API 36 and the fixes that matter
  here from 1.2.2): 8 seats on one port, like Widscan58.
- After a reset it sends **nothing** on USB until the host sends a byte.
- RotorHazard's first byte, `READ_REVISION_CODE` (0x22), switches USB from
  C5MK's console to node mode. It stays in node mode however long RotorHazard
  is quiet, until a whole console command line (`status`, `scan`, `node`,
  `gain`, `pilots`, `regs`, `help`, `timer`) takes it back.
- If an FPVGate S3 holds the radio over C5MK's UART link, 0x22 on USB is
  ignored. Don't wire an S3 up as well.
- **The UART is not a RotorHazard port**: it speaks C5MK's own link protocol
  for an FPVGate S3 host (checksummed text lines such as `P,…`, `G,…`, `Q`,
  `S,…`, and binary scan records, 921600 baud). From C5MK 1.3.0 the standard
  wiring (`c5mkaio` build, the C5MK AIO board) is UART1 on **D6/D7** (GPIO11 TX,
  GPIO12 RX), the same pins as Widscan58's UART link; the older `xiaoc5`
  build uses D4/D5 (GPIO23 RX, GPIO24 TX). Still no RotorHazard on the UART
  in 1.3.0: `usbByte()` only claims USB.
- Levels: C5MK's own filtered RSSI divided by 4, as the highest sample of the
  last ~250 ms. Its scale differs from Widscan58's, so calibrate EnterAt/ExitAt
  in RotorHazard again; don't reuse Widscan58 thresholds.
- Pass times are measured on the C5 and reported as an age, as Widscan58
  does, so the network adds no error to lap times beyond what USB has.

![Who owns C5MK's USB port](c5mk-usb-session.svg)

## Option A: LINK USB (now)

Nothing changes in the bridge firmware:

- The bridge counts the C5 as present when its USB enumerates, whatever runs
  on it, and never touches DTR/RTS (so it never resets the C5).
- RotorHazard's discovery starts with 0x22, which claims C5MK's USB. After a
  C5 reboot or a pulled cable, RotorHazard's reopen check (the
  `socket-serial-ports` branch) also starts with 0x22, so the port recovers by
  itself. C5MK's own docs say to restart RotorHazard if a direct USB
  connection does not recover; through the bridge it should.
- The bridge console's `C5 <command>` passes C5MK console commands, e.g.
  `C5 status`. That hands USB back to C5MK's console, which is harmless: the
  bridge only allows `C5 …` while no client is connected, and RotorHazard's
  next 0x22 takes it again. Widscan58 commands (`CONFIG?`, `PROTOCOL RH`) mean
  nothing to C5MK.
- C5MK's web dashboard and flasher use Web Serial on the C5's own USB, so
  they can't reach it through the bridge. Set C5MK up (firmware, gain) on a
  PC first, and move the USB-C lead to a PC to reflash.

### Setup with the ESP32-P4-ETH

1. Flash C5MK 1.2.2 or later (1.2.5 tested in its own repo) onto the XIAO
   ESP32-C5, on a PC, with C5MK's own release images and instructions. Set
   its gain there.
2. Bridge in LINK USB (the default; the P4 console `STATUS?` shows `"link":"usb"`).
3. Wire the C5 to the P4's **J3** (1 5 V, 2 D−, 3 D+, 4 GND) with a J3 to
   USB-C lead ([wiring-p4.svg](wiring-p4.svg), option A).
4. Plug the P4 into the PoE switch. LED (if fitted): blip → slow blink →
   double blink → **solid** once it has an IP and sees the C5.
5. On the P4 console (USB-C, COM port): `STATUS?` should show the C5
   (`"c5":"usb_open"`) and the IP. Optional: `C5 status` for
   C5MK's own status line.
6. From the RotorHazard PC:
   `python tools/rtt_check.py socket://widscan58-xxxx.local:2217` (8 seats, round
   trips), then stop it.
7. RotorHazard (the `socket-serial-ports` branch): add
   `socket://widscan58-xxxx.local:2217` to `SERIAL_PORTS`, restart, and check
   8 seats, frequencies, live RSSI, and calibrate EnterAt/ExitAt.
8. Failure tests: reboot the C5 (unplug J3 lead and back), pull the Ethernet
   cable, restart RotorHazard. Each time the seats should come back without a
   server restart.

### The PC bridge

For a C5MK on the PC's own USB: `python tools/netbridge.py --firmware c5mk`. The
default (`widscan58`) sends `PROTOCOL RH` after opening the port, which a
C5MK already in node mode would take as RotorHazard bytes.

## Option B: LINK UART (C5MK `c5mkaio_rhuart`)

The change, in C5MK's `multipilot/` source (fork `jrwrodgers/FPVGateC5MK`,
branch `rh-uart-link`, from the `v1.3.0` tag). The `c5mkaio_rhuart` build
turns it on with `NODE_RH_UART=1`; stock builds are unchanged.

- **0x22 on the link UART claims it for RotorHazard**, the way it claims USB:
  `rh_usb` (the RotorHazard core) replies on whichever port claimed it. A
  session ends as a USB one does (`node off`, RF error). C5MK's FPVGate S3
  protocol on the UART is untouched while RotorHazard doesn't hold it.
- **The USB console stays free** while RotorHazard holds the UART: status,
  `node`, settings and USB flashing work. `node` ends with
  `rotorhazard off|on USB|on UART (uart link on)`.
- **Prompt replies:** the UART is read between pilot visits (a hook after
  each slot of the scan cycle, ~121 µs apart), not once per scan cycle
  (~0.92 ms) as C5MK does for USB. RX timeout one character. Frequency
  writes that arrive mid-cycle are held to the end of the cycle. Result:
  round trip 0.99 → 0.52 ms, 8-seat loop 23.8 → 14.1 ms.
- **Presence reply:** a lone 0xFF while idle gets `FF 57 35 38`, the same
  reply as Widscan58's patch, so the bridge needs no per-firmware setting.
- **Pins:** the `c5mkaio` build's link UART, D6 / GPIO11 TX and D7 / GPIO12
  RX, at 921600 baud. The bridge side is `LINK UART 22 23 921600` on the P4
  (P1-32 TX, P1-31 RX).
- **Host tests** (MSVC or gcc): node, rh_usb and host suites pass unchanged.
- Power: with the UART link the C5 runs from the bridge's 5 V (P1-39,
  ~4.7 V, already after the P4's own diode D2) through a Schottky diode in
  the 5 V wire (e.g. SS14; anode at P1-39, band toward the XIAO). A PC on the
  C5's USB-C then can't feed the P4, so the C5 can be flashed while wired.
  About 4.4 V reaches the XIAO: check its 3V3 once. It must be a Schottky:
  a 1N4007 (silicon, ~0.8–0.9 V drop) browned the C5 out in testing (its
  TX sat low and it never answered the bridge).

### Setup with the ESP32-P4-ETH (option B)

1. Wire it as in [wiring-p4-c5mk.svg](wiring-p4-c5mk.svg), option B: P1-39
   → Schottky → XIAO 5V, P1-33 → GND, P1-32 → D7, P1-31 → D6, LED on
   P1-29/28. Unplug the J3 lead.
2. Flash the C5 from a PC over its own USB-C (the gate can stay wired). In
   PowerShell, in the fork's `multipilot/`, with C5MK's own PlatformIO
   folder (it pins an older ESP-IDF whose Python packages must not mix with
   the bridge's and Widscan58's):
   ```powershell
   $env:PLATFORMIO_CORE_DIR = "$env:USERPROFILE\.platformio-c5mk"
   & "$env:USERPROFILE\.platformio\penv\Scripts\pio.exe" run -e c5mkaio_rhuart -t upload --upload-port COMx
   ```
3. C5MK's USB console (`mp.py` or a terminal): `node` ends with
   `rotorhazard off (uart link on)`.
4. P4 console (USB-C, or TCP 2218): `LINK UART 22 23 921600`, `SAVE`,
   `REBOOT`. `STATUS?` then shows `"link":"uart"` and the C5 answering the
   probe; the LED goes solid.
5. `python tools/rtt_check.py socket://<P4 IP>:2217`: measured 2026-12-05, round
   trip median 0.52 ms (p99 0.63), 8-seat loop 14.25 ms, 0 errors. Over LINK
   USB the same C5MK gave 0.99 ms and 23.8 ms: reading the UART between pilot
   visits halves the round trip.
6. RotorHazard: 8 seats, live RSSI; `node` on the C5's USB console shows
   `rotorhazard on UART`.
7. Flash a new build over the C5's USB-C while RotorHazard is running: the
   seats should come back by themselves after the C5 restarts.

### Licensing

C5MK is CC BY-NC-SA 4.0 (non-commercial; a commercial licence is available
from its author). c5netbridge is GPL-3.0-or-later and only interoperates
with C5MK over the wire, so no C5MK code goes into this repo's bridge or
tools. The UART change is a modification of C5MK, so it lives in the fork
`jrwrodgers/FPVGateC5MK` (branch `rh-uart-link`) under C5MK's licence, with
its credit, not in this repo. Once tested it can be offered upstream.

## Other bridge changes worth making

- Firmware-neutral names: the bridge's default hostname `widscan58-xxxx`,
  mDNS service `_widscan58._tcp` and `INFO widscan58-bridge` (e.g.
  `c5bridge-xxxx`). Changing the hostname changes the `socket://` URL of
  gates already set up, so do it once, before more gates exist.
- The Manual's C5 setup section: a short pointer to this page.
