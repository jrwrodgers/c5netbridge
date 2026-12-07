# Network gate manual

An ESP32-C5 timing gate on Ethernet: the C5 sits on the track, up to 100 m
from the RotorHazard laptop, on one Cat5e cable that carries power (PoE) and
data. A bridge board passes RotorHazard's serial node protocol between a TCP
port and the C5, byte for byte, and RotorHazard uses it as a network node
(`socket://host:port`), exactly as it would a USB node.

The bridge is a **Waveshare ESP32-P4-ETH** (tested) or a Waveshare
**ESP32-S3-ETH** (builds, not yet run on hardware). The C5 runs **Widscan58**
or **FPVGate C5MK** ([FPVGateC5MK.md](FPVGateC5MK.md) has C5MK's details).
Status and measurements: [the README](../README.md) and
[NetworkGate.md](NetworkGate.md).

![Wiring, ESP32-P4-ETH](wiring-p4.svg)

With C5MK: [wiring-p4-c5mk.svg](wiring-p4-c5mk.svg). With the S3-ETH:
[wiring.svg](wiring.svg).

## 1. What you need

Per gate:

| Part | Notes |
|---|---|
| Seeed XIAO ESP32-C5 | Antenna fitted. Widscan58, or C5MK ≥ 1.2.2 (LINK USB) / the `c5mkaio_rhuart` build (LINK UART). |
| Waveshare ESP32-P4-ETH with PoE | Rev v3.x chip. |
| **LINK USB:** a lead from J3 (4-pin USB) to USB-C | Must carry data. |
| **LINK UART:** 4 wires and a **Schottky diode** (SS14, SS34, 1N5817, 1N5819) | Not a 1N4007: see Power below. |
| Optional: an LED and a 330–470 Ω resistor | Status LED (section 8). |
| Optional: the small speaker that comes with the P4-ETH | Pass beeps, on the SPK plug (section 7). |

Shared: an IEEE 802.3af PoE switch (not passive 24 V PoE) and Cat5e cable;
the RotorHazard laptop on the same wired network, running RotorHazard with
`socket://` support (branch `socket-serial-ports` of
[jrwrodgers/RotorHazard](https://github.com/jrwrodgers/RotorHazard/tree/socket-serial-ports)).

### Which link?

| | LINK USB (default) | LINK UART |
|---|---|---|
| C5 firmware | Stock Widscan58 or stock C5MK | Widscan58 + `c5-uart-link.patch`, or C5MK `c5mkaio_rhuart` |
| Wiring | One USB lead, J3 → C5's USB-C | 4 wires to the P1 header |
| C5's USB-C | Used by the bridge | Free: web UI, console, flashing at the gate |
| Speed (C5MK, 8-seat loop) | 23.8 ms | 14.1 ms |
| Resets the C5 | Never | Never |

LINK USB needs nothing changed on the C5: start there. LINK UART frees the
C5's USB and, with C5MK, halves the round trip.

## 2. Wiring (ESP32-P4-ETH)

**LINK USB:** J3 (1 VCC_5V, 2 D−, 3 D+, 4 GND; the P4's USB 2.0 host port) to
the XIAO's USB-C. The C5 is powered through it.

**LINK UART:** the P1 header (Waveshare's pin numbers):

| P4-ETH P1 | Wire | XIAO ESP32-C5 |
|---|---|---|
| pin 39, VCC_5V | → Schottky (band toward the XIAO) → | 5V |
| pin 33, GND (or 38) | | GND |
| pin 32, GPIO22 (bridge TX) | → | D7 / GPIO12 (C5 RX) |
| pin 31, GPIO23 (bridge RX) | ← | D6 / GPIO11 (C5 TX) |

Both boards use 3.3 V logic: no level shifter. Keep the C5's antenna away
from the P4 board and the PoE module.

**Power:**

- P1-39 is the P4's 5 V rail after its own diode, about 4.7 V. The Schottky
  drops it to about 4.4 V at the XIAO, which is fine, and stops a PC on the
  C5's USB-C from feeding the P4: you can flash the C5 while it's wired.
- **Not a 1N4007** (or another silicon rectifier): its ~0.85 V drop browns
  the C5 out. In testing its TX sat low and it never answered the bridge.
- Without any diode it works, but then **don't plug the C5 into a PC**:
  the PC's 5 V would meet the P4's.
- The C5 takes about 100 mA.

## 3. Flash the bridge

Connect the P4's USB-C (H2, a CH343P serial chip with auto-reset) to the PC:

```sh
python tools/p4fw.py            # build, flash, check (from the repo root)
```

Details, single steps and troubleshooting: [P4-firmware.md](P4-firmware.md).
Settings in NVS survive a flash.

S3-ETH: `cd bridge && pio run -e esp32s3eth -t upload` over its USB-C. If the
upload can't connect, hold **BOOT**, press **RESET**, release **BOOT**, upload,
then press RESET.

The bridge boots with: LINK USB, DHCP, hostname `c5netbridge-xxxx` (the last
four hex digits of its MAC), node port **2217**, console port **2218**, pass
beeps on.

## 4. Set up the C5

**Widscan58, LINK USB:** nothing; it boots in RotorHazard mode. Set the
racing defaults (gain, FFT size, filter) with the web UI's RotorHazard page
and Save, or later through the bridge (`C5 …`, section 5).

**Widscan58, LINK UART:** the firmware needs the UART link patch. From the
widscan58 repo root, with this repo next to it as `c5netbridge`:

```sh
git apply ../c5netbridge/c5-uart-link/c5-uart-link.patch
cd firmware && pio run -e esp32c5 -t upload
cd .. && git apply -R ../c5netbridge/c5-uart-link/c5-uart-link.patch    # leave the repo clean
```

Then on the C5's USB (web UI's Protocol console, or
`python tools/widscan58cli.py cmd …`): `LINK UART 11 12 921600`, `LINK SAVE`.
`LINK?` should show `"uart":{"tx":11,"rx":12,"baud":921600}`.

**C5MK:** stock 1.2.2 or later for LINK USB; for LINK UART the
`c5mkaio_rhuart` build from the fork (flashing steps in
[FPVGateC5MK.md](FPVGateC5MK.md), "Setup with the ESP32-P4-ETH"). Its UART
link is on from boot.

## 5. Configure the bridge

The defaults work on a network with DHCP. For LINK UART, or to change
anything, open the configuration console:

- **USB-C** (P4-ETH, always): `python -m serial.tools.miniterm COM17 115200`
  (the CH343 port; `python tools/p4fw.py ports` finds it).
- **TCP** (once it has an address):
  `python -m serial.tools.miniterm socket://<ip>:2218`, or `nc <ip> 2218`.
- S3-ETH: TCP, or in LINK UART mode its USB-C.

Type a command and Enter. Network and link settings are *pending* until
`SAVE` and `REBOOT`; `STATUS?` shows what runs now, `PENDING?` what the next
boot uses. `BEEP` settings take effect at once.

| Command | Does |
|---|---|
| `INFO` | `c5netbridge\|<version>\|<MAC>\|<IP>\|<hostname>` |
| `STATUS?` | JSON: Ethernet, IP, LED state, link, C5 state, clients, owner, byte, probe and error counters, heap |
| `PENDING?` | The settings the next boot will use |
| `NET DHCP` | Address by DHCP (default) |
| `NET STATIC <ip> <mask> <gateway> [dns]` | Fixed address, e.g. `NET STATIC 192.168.1.51 255.255.255.0 192.168.1.1` |
| `NAME <hostname>` | mDNS name (`<hostname>.local`) and DHCP hostname |
| `PORT <n>` | Node port RotorHazard connects to (default 2217) |
| `CONSOLE <n>` / `CONSOLE OFF` | TCP console port (default 2218) |
| `LINK USB` | C5 on the USB host port (default; J3 on the P4) |
| `LINK UART [<tx> <rx> [baud]]` | C5 on a UART. P4 default GPIO22 TX, GPIO23 RX; S3 GPIO17, GPIO16; 921600 |
| `C5 <command>` | One text command to the C5 and its reply, e.g. `C5 CONFIG?`, `C5 GAIN MANUAL 45` (Widscan58). Only while RotorHazard isn't connected |
| `BEEP PASS` / `BEEP OFF` | Pass beeps on or off (default on; P4-ETH) |
| `BEEP VOL <0-100>` | Volume (default 70) |
| `BEEP PITCH FIXED` / `BEEP PITCH SEAT` | One 2 kHz tone, or a pitch per seat (seat 1 lowest, two semitones a seat) |
| `BEEP TEST [seat]` | Play a beep now: the fixed tone, or seat 1–8's |
| `BEEP?` | Speaker state, settings, beeps played, lap replies read and passes seen since RotorHazard connected |
| `SAVE` | Store the settings |
| `REBOOT` | Restart (applies saved settings) |
| `DEFAULTS` | Settings back to the defaults (then `SAVE`, `REBOOT`) |
| `HELP` | List the commands |

A gate on LINK UART with a fixed address and a name:

```
LINK UART 22 23 921600
NET STATIC 192.168.1.51 255.255.255.0 192.168.1.1
NAME gate1
SAVE
REBOOT
```

S3-ETH only: **holding BOOT for 3 seconds** switches to LINK UART and
reboots, the way back to its USB console if TCP can't be reached.

## 6. Add the gate to RotorHazard

In Advanced Settings → Hardware → Serial Ports, add `socket://gate1.local:2217`
or `socket://192.168.1.51:2217`; or in `config.json`:
`"SERIAL_PORTS": ["socket://192.168.1.51:2217"]`. Restart the server. The
gate shows up as 8 seats, like a USB node. If `.local` names don't resolve on
the laptop (some VPN clients block mDNS), use the IP address, and give the
gate a fixed one (`NET STATIC`, or a DHCP reservation).

### Check it

1. `STATUS?`: `"eth":"up"`, an IP, `"c5":"usb_open"` (LINK USB) or
   `"c5":"answering"` (LINK UART), `"listening":1`, LED `ready`.
2. With RotorHazard stopped: `python tools/rtt_check.py socket://<ip>:2217`.
   Expect 8 seats, a round trip under ~1 ms median and 0 errors.
3. Start RotorHazard. `STATUS?` shows `"owner":"<laptop ip>:<port>"`, the LED
   flickers and the byte counters grow.
4. Pull the gate's Ethernet cable and plug it back: RotorHazard reconnects
   by itself and restores frequencies and thresholds (about 30 s on PoE,
   most of it RotorHazard's 10 s retry).

## 7. Pass beeps (ESP32-P4-ETH)

Plug a small speaker (the 2-wire one sold with the board, or any 4–8 Ω
speaker) into **SPK**. The bridge beeps each time RotorHazard counts a pass:
one 100 ms tone per pass, ~0.1–0.4 s after the quad goes through (when the C5
closes the pass, plus up to one RotorHazard poll). `BEEP PITCH SEAT` gives
each seat its own pitch, so you can tell who passed.

How: the bridge reads the lap count in RotorHazard's own polling as it
forwards it (each seat's `READ_LAP_PASS_STATS` reply, checksum checked) and
beeps when one goes up. It changes and holds back nothing; the tone is played
by a low-priority task through the board's ES8311 codec and NS4150B
amplifier. Measured: round trip and polling loop unchanged with it on. No
beep for the first readings after RotorHazard connects or when the counts
drop (a new race), and no RotorHazard, no beeps.

The S3-ETH has no speaker; `BEEP?` there shows `"speaker":"none"`.

## 8. Status LED

P4-ETH: an external LED, GPIO26 (P1-29) → 330–470 Ω → LED → GND (P1-28).
S3-ETH: its RGB LED (blue). `STATUS?` reports the same as `led`.

| LED | `led` | Meaning |
|---|---|---|
| Short blip every 2 s | `no_link` | No Ethernet link |
| Slow blink | `no_ip` | Link up, no IP address yet |
| Double blink | `no_c5` | No C5 |
| Solid | `ready` | C5 there, no client |
| Fast flicker | `bridging` | RotorHazard (a client) owns the link |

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
  presence probe (one 0xFF byte, about once a second; both UART firmwares
  answer `FF 57 35 38`), and listens while the C5 answered in the last 3.5 s.
- **No radio on the bridge.** Wi-Fi and Bluetooth are never started; their
  drivers aren't in the firmware, so the bridge stays silent next to the
  C5's receiver.
- **Nothing resets the C5.** It keeps running across RotorHazard restarts
  and cable pulls; RotorHazard syncs to its lap counter.
- **A C5 with both ports (LINK UART).** The C5's USB stays usable. Widscan58
  answers whichever port spoke last, after the other has been quiet for
  200 ms; C5MK keeps RotorHazard on the port that claimed it and its USB
  console stays free. Close RotorHazard before using Widscan58's web UI on the
  C5's USB.

## Troubleshooting

| Symptom | Check |
|---|---|
| No address | `STATUS?` `"eth"`: `down` is the cable or switch. PoE needs an 802.3af switch port. |
| `"listening":0` | The C5 isn't seen. LINK USB: data lead? C5 running? LINK UART: TX/RX crossed? C5 firmware with the UART link? Same baud? Is the C5 powered (its LED)? |
| LINK UART, C5 LED on but no replies, TX stuck low | Low supply: a silicon diode in the 5 V wire. Use a Schottky. |
| RotorHazard finds no node | `"owner"` empty and `"listening":1`? Try `tools/rtt_check.py`. RotorHazard on the `socket-serial-ports` branch? |
| Slow updates | A wired network; nothing else on the gate's port (`STATUS?` `takeovers` rising means two programs fight over it). |
| No beeps | `BEEP?`: `"speaker":"ok"`, mode `PASS`? `BEEP TEST` audible? `lap_replies` growing while RotorHazard runs? |
| `uart_errors` grows at each C5 reset | Normal: the C5's ROM prints a boot banner at 115200 on its TX pin. |
| Flashing the P4 fails or hangs | [P4-firmware.md](P4-firmware.md), troubleshooting. |

## Known issues

- **P4-ETH restarted once** when a C5 was plugged into J3 while running
  (probably the C5's inrush on the 5 V rail). Plug the C5 in before power-up.
- **USB-C and PoE together** on the P4-ETH: not verified that both may feed
  the board at once. Flash on the bench with the Ethernet cable out, or
  check the schematic first.
- **Renamed bridge (version after c25deda):** the default hostname is now
  `c5netbridge-xxxx` (was `widscan58-xxxx`), the mDNS service
  `_c5netbridge._tcp` and the `INFO` reply `c5netbridge|…`. A bridge with
  saved settings keeps its old hostname until `NAME c5netbridge-xxxx`, `SAVE`,
  `REBOOT`; then update RotorHazard's `socket://` URL.
- The S3-ETH bridge and the Widscan58 UART patch are built but have not run
  on hardware.

## Files

| Path | What |
|---|---|
| `bridge/src/` | Bridge firmware: `main.c`, `eth.c` (P4 EMAC + IP101 or S3 W5500; DHCP/static, mDNS), `c5link.c` (UART or USB host), `server.c` (TCP, ownership), `console.c`, `settings.c` (NVS), `led.c`, `lapwatch.c` (passes from the forwarded traffic), `beep.c` (P4 speaker), `board.h` (pins) |
| `bridge/test/` | Host test for `lapwatch.c` (any C compiler; see the file's header) |
| `c5-uart-link/` | Patch for Widscan58: the UART host link (`LINK` commands) and the presence reply |
| `tools/` | `p4fw.py` (build/flash/check the P4), `netbridge.py` (the bridge as a PC program), `rtt_check.py` (timing) |
| `docs/` | This manual, wiring diagrams, design and status log, datasheets |
