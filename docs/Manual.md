# Network gate manual

A Widscan58 C5 timing gate on Ethernet: the C5 sits on the track, up to 100 m
from the RotorHazard laptop, on one Cat5e cable that carries power (PoE) and
data. A Waveshare ESP32-S3-ETH board passes RotorHazard's serial node protocol
between a TCP port and the C5, byte for byte, and RotorHazard uses it as a
network node (`socket://host:port`), exactly as it would a USB node.

> **Status (2026-11-26):** the bridge firmware and the C5 UART patch build,
> but neither has run on hardware yet. The PC bridge (`netbridge.py`) has been
> tested with a real C5. Please report what you find; the design is in
> [NetworkGate.md](NetworkGate.md).

![Wiring](wiring.svg)

With a Waveshare ESP32-P4-ETH as the bridge instead, see [wiring-p4.svg](wiring-p4.svg). With FPVGate C5MK on the C5 instead
of Widscan58, see [FPVGateC5MK.md](FPVGateC5MK.md).

## 1. What you need

Per gate:

| Part | Notes |
|---|---|
| Seeed XIAO ESP32-C5 with Widscan58 firmware | Antenna fitted. |
| Waveshare ESP32-S3-ETH **with the PoE module (B)** | Sold as ESP32-S3-POE-ETH; the -M variants have headers soldered. |
| **Option A (USB link):** a short USB-C to USB-C cable | Must carry data, not just power. |
| **Option B (UART link):** 4 jumper wires | Plus the C5 firmware patch in `c5-uart-link/`. |

Shared: one IEEE 802.3af PoE switch (not passive 24 V PoE) and Cat5e cable;
the RotorHazard laptop on the same wired network, running RotorHazard with
`socket://` support (branch `socket-serial-ports` of
[jrwrodgers/RotorHazard](https://github.com/jrwrodgers/RotorHazard/tree/socket-serial-ports)).

### Which link?

| | A: LINK USB (default) | B: LINK UART |
|---|---|---|
| C5 firmware | Stock Widscan58 | Widscan58 + `c5-uart-link.patch` |
| Wiring | One USB-C cable | 4 wires to the headers |
| C5's USB port | Used by the bridge | Free (web UI, flashing) |
| S3's USB port | USB host for the C5; configure the bridge over TCP | Configuration console |
| Resets the C5 | Never (the bridge doesn't touch DTR/RTS) | Never |

Start with **A**: nothing to change on the C5. Use **B** when you want the C5's
USB free at the gate, or a permanent wired build.

## 2. Wiring

**Option A:** USB-C cable from the S3 board's USB-C port to the XIAO's USB-C
port. The S3 board's USB-C VBUS is the PoE 5 V rail (same net in Waveshare's
schematic), so the C5 is powered through the cable.

**Option B:** header H1 on the S3 board (pin 1 is VBUS, at the end of the
row; the pin numbers below are Waveshare's schematic numbering):

| S3-ETH header H1 | Wire | XIAO ESP32-C5 |
|---|---|---|
| pin 1, VBUS (5 V from PoE) | red | 5V |
| pin 3, GND (or 8, 13, 18) | black | GND |
| pin 7, GPIO17 (bridge TX) | → | D7 / GPIO12 (C5 RX) |
| pin 9, GPIO16 (bridge RX) | ← | D6 / GPIO11 (C5 TX) |

Both boards use 3.3 V logic, so no level shifter. Keep the C5's antenna away
from the S3 board, the W5500 and the PoE module.

**Safety and power:**

- Waveshare doesn't say whether the PoE module isolates its output. Until you
  know it does, **don't plug a laptop into either board while the gate is on
  PoE**: the S3's USB VBUS, the header VBUS pin and the PoE 5 V are one net.
- On the bench without PoE (option A): the S3's only USB-C port goes to the
  C5, so power the S3 board through header H1 pin 1 (5 V) and GND.
- The C5 takes about 100 mA in RotorHazard mode.

## 3. Flash the bridge (S3-ETH)

Needs PlatformIO (the same setup as the Widscan58 firmware; on Windows run it
from PowerShell or cmd, not Git Bash).

```sh
cd bridge
pio run -t upload          # S3 board's USB-C to the PC
```

If the upload can't connect (a board running something else, or the bridge
in LINK USB mode): hold **BOOT**, press **RESET**, release **BOOT**, then upload
again, and press RESET afterwards.

The bridge boots with: LINK USB, DHCP, hostname `widscan58-xxxx` (the last
four hex digits of its MAC), node port **2217**, console port **2218**.

## 4. Set up the C5

**Option A:** nothing. Any Widscan58 firmware boots in RotorHazard mode.
Set the receiver defaults you want for racing (gain, FFT size, filter) with
the web UI's RotorHazard page and Save, as for a USB node; you can also do
it later through the bridge (`C5 …` below).

**Option B:** the C5 needs firmware with the UART link. From the widscan58
repo root (with this repo checked out next to it as `c5netbridge`):

```sh
git apply ../c5netbridge/c5-uart-link/c5-uart-link.patch
cd firmware && pio run -e esp32c5 -t upload
cd .. && git apply -R ../c5netbridge/c5-uart-link/c5-uart-link.patch    # leave the repo clean
```

Then, still on USB (web UI's Protocol console, or
`python tools/widscan58cli.py cmd …`):

```
LINK UART 11 12 921600
LINK SAVE
LINK?
```

`LINK?` should answer
`LINK {"owner":"USB","uart":{"tx":11,"rx":12,"baud":921600},"saved":{…},…}`.
The UART link is off until configured, so boards using those pins for
something else are unaffected.

## 5. Configure the bridge (optional)

The defaults work on a network with DHCP. To change them, open the
configuration console:

- **TCP** (always, once it has an address):
  `python -m serial.tools.miniterm socket://widscan58-xxxx.local:2218`
  (or the IP address; `nc host 2218` works too).
- **USB** (LINK UART mode only): the S3's USB-C port as a serial port, e.g.
  `python -m serial.tools.miniterm COM9 115200`.

Type a command and Enter. Settings changes are *pending* until `SAVE` and
`REBOOT`; `STATUS?` shows what runs now, `PENDING?` what the next boot will
use.

| Command | Does |
|---|---|
| `INFO` | `widscan58-bridge\|<version>\|<MAC>\|<IP>\|<hostname>` |
| `STATUS?` | JSON: Ethernet, IP, link, C5 state, clients, owner, byte and error counters, heap |
| `PENDING?` | The settings the next boot will use |
| `NET DHCP` | Address by DHCP (default) |
| `NET STATIC <ip> <mask> <gateway> [dns]` | Fixed address, e.g. `NET STATIC 192.168.1.51 255.255.255.0 192.168.1.1` |
| `NAME <hostname>` | mDNS name (`<hostname>.local`) and DHCP hostname |
| `PORT <n>` | Node port RotorHazard connects to (default 2217) |
| `CONSOLE <n>` / `CONSOLE OFF` | TCP console port (default 2218) |
| `LINK USB` | C5 on the S3's USB-C (default) |
| `LINK UART [<tx> <rx> [baud]]` | C5 on a UART (default GPIO17 TX, GPIO16 RX, 921600) |
| `C5 <command>` | Send one Widscan58 command to the C5 and print its reply, e.g. `C5 CONFIG?`, `C5 GAIN MANUAL 45`, `C5 CONFIG SAVE`. Only while RotorHazard isn't connected |
| `SAVE` | Store the pending settings |
| `REBOOT` | Restart (applies saved settings) |
| `DEFAULTS` | Pending settings back to the defaults (then `SAVE`, `REBOOT`) |
| `HELP` | List the commands |

**Holding BOOT for 3 seconds** while the bridge runs switches it to LINK UART
and reboots: the way back to the USB console if the TCP console can't be
reached.

Example, a gate with a fixed address and a name:

```
NET STATIC 192.168.1.51 255.255.255.0 192.168.1.1
NAME gate1
SAVE
REBOOT
```

## 6. Add the gate to RotorHazard

RotorHazard needs the `socket-serial-ports` branch (see section 1). In
Advanced Settings → Hardware → Serial Ports, add

```
socket://gate1.local:2217
```

(or `socket://192.168.1.51:2217`), or in `config.json`:
`"SERIAL_PORTS": ["socket://gate1.local:2217"]`. Restart the server. The gate
shows up as 8 seats, like a USB node. If mDNS names don't resolve on the
laptop, use the IP address.

## 7. Check it

1. `STATUS?` on the console: `"eth":"up"`, an IP, `"c5":"usb_open"` (LINK USB)
   or `"c5":"answering"` (LINK UART), `"listening":1`.
2. With RotorHazard stopped, from the laptop:
   `python rtt_check.py socket://gate1.local:2217`. Expect a round
   trip under ~1 ms median and 0 errors. (Through `netbridge.py` on a PC, a
   C5 measured 0.13 ms.)
3. Start RotorHazard. `STATUS?` now shows `"owner":"<laptop ip>:<port>"` and
   growing byte counters.
4. Pull the gate's Ethernet cable for a few seconds and plug it back: within
   about 5 s RotorHazard reconnects and restores the frequencies and
   thresholds.

## How it behaves

- **Transparent.** Bytes are forwarded as they arrive, both ways, with
  TCP_NODELAY and TCP keepalive (5 s idle, 1 s interval, 3 probes).
- **One owner.** Several clients may connect, but the one that last sent data
  owns the link; the previous owner is disconnected. RotorHazard's
  reachability checks (connect and close) never disturb the running server,
  and a restarted server takes over a stale connection at once.
- **Listens only while the C5 answers.** RotorHazard opens a configured node
  when its port appears. LINK USB: the port listens while the C5's USB is
  open. LINK UART: while no client owns the link the bridge sends the C5 a
  presence probe (one 0xFF byte, about once a second; the patched firmware
  answers `FF 57 35 38` and treats it as nothing else), and listens while
  the C5 answered in the last 3.5 s.
- **No radio on the bridge.** Wi-Fi and Bluetooth are never started; their
  drivers aren't in the firmware at all, and the build fails if a dependency
  ever adds them. The S3 stays silent next to the C5's receiver.
- **Nothing resets the C5.** The C5 keeps running across RotorHazard
  restarts and cable pulls; RotorHazard syncs to its lap counter.
- **C5 with both ports (option B).** The C5 answers whichever port spoke
  last, but a port only takes over after the other has been quiet for
  200 ms; input in between is dropped and counted (`LINK?` "conflicts"). So
  close RotorHazard (or unplug the gate) before using the web UI on the C5's
  USB, and the reverse.

## Troubleshooting

| Symptom | Check |
|---|---|
| No address | `STATUS?` `"eth"`: `down` is the cable or switch. PoE needs an 802.3af switch port. |
| `"listening":0` | The C5 isn't seen. LINK USB: data cable? C5 running? LINK UART: TX/RX crossed? `LINK?` on the C5 shows the UART? Same baud on both? |
| RotorHazard finds no node | Is `"owner"` empty and `"listening":1`? Try `rtt_check.py`. Is RotorHazard on the `socket-serial-ports` branch? |
| Slow updates | A wired network; nothing else using the gate's port (`STATUS?` "takeovers" rising means two programs fight over it). |
| Lost the console in LINK USB mode | TCP port 2218, or hold BOOT 3 s (back to LINK UART and the USB console). |
| `"uart_errors"` grows at every C5 reset | Normal: the C5's ROM prints a boot banner at 115200 on its TX pin. |
| Upload to the S3 fails | BOOT + RESET (section 3). |

## Files

| Path | What |
|---|---|
| `bridge/` | S3-ETH bridge firmware (PlatformIO + ESP-IDF 5.5.5): `main.c`, `eth.c` (W5500, DHCP/static, mDNS `_widscan58._tcp`), `c5link.c` (UART or USB host), `server.c` (TCP), `console.c`, `settings.c`, `board.h` (pins) |
| `c5-uart-link/` | Patch for the Widscan58 C5 firmware: the UART host link (`LINK` commands) and the presence probe |
| `netbridge.py` | The same bridge as a PC program, for a C5 on the PC's USB |
| `rtt_check.py` | Round-trip and polling-loop timing through any bridge |
| `docs/` | This manual, the wiring diagram, the design plan (NetworkGate.md), datasheets |
