# FPVGate C5MK behind the bridge

c5netbridge was built around the Widscan58 firmware, but the C5 can run
[FPVGate C5MK](https://github.com/LouisHitchcock/FPVGateC5MK) instead. This
page covers what changes. It is based on reading C5MK 1.2.5 (`multipilot/`,
`docs/USB_ROTORHAZARD.md`, `docs/LINK_PROTOCOL.md`). Nothing here has been
run on hardware yet; see [TODO.md](../TODO.md).

![C5MK wiring with the ESP32-P4-ETH](wiring-p4-c5mk.svg)

## Summary

| Link | Widscan58 | FPVGate C5MK |
|---|---|---|
| **LINK USB** (C5's USB-C into the bridge) | Works, stock firmware | **Works, stock firmware ≥ 1.2.2** (no bridge change) |
| **LINK UART** (4 wires, C5's USB free) | Needs `c5-uart-link.patch` | **Needs a C5MK patch** (planned, not written) |

The plan: get LINK USB running with the ESP32-P4-ETH first, then write a
C5MK patch for LINK UART. The UART link leaves the C5's USB-C free, so new
C5MK builds can be flashed from a laptop at the gate without unplugging
anything.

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
   `python rtt_check.py socket://widscan58-xxxx.local:2217` (8 seats, round
   trips), then stop it.
7. RotorHazard (the `socket-serial-ports` branch): add
   `socket://widscan58-xxxx.local:2217` to `SERIAL_PORTS`, restart, and check
   8 seats, frequencies, live RSSI, and calibrate EnterAt/ExitAt.
8. Failure tests: reboot the C5 (unplug J3 lead and back), pull the Ethernet
   cable, restart RotorHazard. Each time the seats should come back without a
   server restart.

### The PC bridge

For a C5MK on the PC's own USB: `python netbridge.py --firmware c5mk`. The
default (`widscan58`) sends `PROTOCOL RH` after opening the port, which a
C5MK already in node mode would take as RotorHazard bytes.

## Option B: LINK UART (planned C5MK patch)

What the patch would have to do, in C5MK's `multipilot/` source:

- Accept RotorHazard's protocol on the link UART too: a 0x22 there claims the
  UART the way it claims USB (`node.cpp` `usbByte()` → a transport-neutral
  version, with `rh_usb` writing to whichever port claimed it). C5MK's
  FPVGate S3 protocol stays as it is for anyone who uses it; a valid FPVGate
  line would still take the UART back.
- While RotorHazard holds the UART, the USB console stays usable (status,
  dashboard read-only?) and USB flashing works. To decide: whether a USB
  console command may take the radio while RotorHazard holds the UART.
- Answer RotorHazard promptly: check the UART for RotorHazard bytes between
  pilot visits (~121 µs apart), not once per scan cycle (~0.92 ms) as C5MK
  does for USB. RotorHazard places each read halfway through the round trip,
  so a reply that waits for the end of a cycle shifts the pass time by up to
  half that wait: 0–0.46 ms per pass now, at most ~0.06 ms per visit. The
  check is cheap (C5MK only reads its UART when bytes are waiting). Through
  the bridge over USB, C5MK 1.3.0 measured a 0.99 ms median round trip and a
  23.8 ms 8-seat loop; measure the patched UART link the same way
  (`rtt_check.py`, same C5).
- A presence reply the bridge can probe without disturbing anything. The
  bridge's LINK UART probe today sends a lone 0xFF and expects `FF 57 35 38`
  (Widscan58's patch). Either the C5MK patch answers the same probe, or the
  bridge gets a per-firmware probe (`LINK UART … C5MK`). Answering the same
  probe keeps the bridge unchanged.
- Pins: C5MK's existing link UART: from 1.3.0 the `c5mkaio` build's D6/D7
  (GPIO11 TX, GPIO12 RX), as Widscan58; older `xiaoc5` builds D4/D5. At 921600 baud.
- Base it on C5MK 1.3.0 or later, not 1.2.5: 1.3.0 reworked `node.cpp` (UART
  heartbeat, OTA trial images, status LEDs, a shared 95 ms median filter). It is
  in upstream's `work/remote-handoff-20261122` branch; the local clone's `main`
  is still at 1.2.5. The bridge side stays
  `LINK UART 22 23 921600` on the P4 (P1-32 TX, P1-31 RX).
- Power: with the UART link the C5 runs from the bridge's 5 V. Plugging a
  PC into the C5's USB-C at the same time gives it two 5 V sources: check
  the XIAO ESP32-C5 schematic for how its 5V pin and USB VBUS are joined
  before doing that. If they're joined directly, add a Schottky diode in the
  5 V wire from the bridge, or leave that wire off while a PC is connected.

### Licensing

C5MK is CC BY-NC-SA 4.0 (non-commercial; a commercial licence is available
from its author). c5netbridge is GPL-3.0-or-later and only interoperates
with C5MK over the wire, so no C5MK code goes into this repo's bridge or
tools. The UART patch is a modification of C5MK, so it must be published
under C5MK's licence, with credit: keep it in its own folder
(`c5mk-uart-link/`) with its own licence note, or offer it to C5MK upstream
(the cleaner route; the user's fork is `jrwrodgers/FPVGateC5MK`).

## Other bridge changes worth making

- Firmware-neutral names: the bridge's default hostname `widscan58-xxxx`,
  mDNS service `_widscan58._tcp` and `INFO widscan58-bridge` (e.g.
  `c5bridge-xxxx`). Changing the hostname changes the `socket://` URL of
  gates already set up, so do it once, before more gates exist.
- The Manual's C5 setup section: a short pointer to this page.
