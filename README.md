# c5netbridge: ESP32-C5 timing gates on Ethernet

A companion to [Widscan58](https://github.com/CapnBry/widscan58): run an
ESP32-C5 5.8 GHz timing node out on the track, up to 100 m from the
RotorHazard laptop, on one PoE Ethernet cable. A small Ethernet board (the
*bridge*) passes RotorHazard's serial node protocol between a TCP port and the
C5, byte for byte, and RotorHazard uses the gate as `socket://host:port`
exactly as it would a USB node: 8 seats per gate.

![Overview: RotorHazard laptop, PoE switch, one bridge + C5 per gate](docs/overview.png)

The C5 can run either firmware:

- **Widscan58**, the ESP32-C5 SDR scanner;
- **[FPVGate C5MK](https://github.com/LouisHitchcock/FPVGateC5MK)** (see
  [docs/FPVGateC5MK.md](docs/FPVGateC5MK.md)).

RotorHazard needs `socket://` serial ports: the `socket-serial-ports` branch
of [jrwrodgers/RotorHazard](https://github.com/jrwrodgers/RotorHazard/tree/socket-serial-ports)
([PR notes](docs/RotorHazard-socket-PR.md)).

## What runs (2026-12-05)

| Setup | Status | Round trip / 8-seat loop |
|---|---|---|
| ESP32-P4-ETH, LINK USB, Widscan58 | Tested with RotorHazard: 8 seats, cable-pull recovery | 0.56 ms / 14.5 ms |
| ESP32-P4-ETH, LINK USB, C5MK 1.3.0 (stock) | Tested with RotorHazard: 8 seats, live RSSI | 0.99 ms / 23.8 ms |
| ESP32-P4-ETH, LINK UART, C5MK `c5mkaio_rhuart` (fork) | Tested with RotorHazard: laps and pass beeps | **0.52 ms / 14.1 ms** |
| ESP32-P4-ETH, LINK UART, Widscan58 + `c5-uart-link.patch` | Builds; not run on hardware | |
| ESP32-S3-ETH bridge (either link) | Builds; not run on hardware | |
| `tools/netbridge.py` (PC as the bridge) | Tested with Widscan58 and RotorHazard | 0.13 ms / 3.8 ms |

Round trips are medians from `tools/rtt_check.py`, a Windows PC on the same
switch. On the P4-ETH, the bridge also **beeps on each pass** RotorHazard
counts, through a speaker on its SPK plug.

## Start here

| Path | What |
|---|---|
| [docs/Manual.md](docs/Manual.md) | **The manual**: parts, wiring, flashing, setup, console commands, pass beeps, troubleshooting, known issues |
| [docs/P4-firmware.md](docs/P4-firmware.md) | Rebuild and flash the P4-ETH bridge: `python tools/p4fw.py` |
| [docs/FPVGateC5MK.md](docs/FPVGateC5MK.md) | FPVGate C5MK on the C5: LINK USB with stock firmware, LINK UART with the `c5mkaio_rhuart` build |
| [docs/wiring-p4.svg](docs/wiring-p4.svg), [docs/wiring-p4-c5mk.svg](docs/wiring-p4-c5mk.svg), [docs/wiring.svg](docs/wiring.svg) | Wiring: P4-ETH with Widscan58, P4-ETH with C5MK, S3-ETH |
| [docs/Receiver-methods.md](docs/Receiver-methods.md) | How Widscan58 and C5MK measure 5.8 GHz |
| [docs/NetworkGate.md](docs/NetworkGate.md) | Design, measurements and the dated status log |

| Code | What |
|---|---|
| [bridge/](bridge/) | Bridge firmware (PlatformIO, ESP-IDF 5.5.5): `esp32p4eth` (Waveshare ESP32-P4-ETH, rev v3.x chip) and `esp32s3eth` (Waveshare ESP32-S3-ETH). Host test: `bridge/test/` |
| [c5-uart-link/](c5-uart-link/) | Patch for the Widscan58 C5 firmware, for LINK UART only |
| `tools/p4fw.py` | Build, flash and check the P4 bridge |
| `tools/netbridge.py` | The bridge as a PC program, for a C5 on this computer's USB |
| `tools/rtt_check.py` | Round-trip and polling-loop timing through any bridge |

The C5MK UART change lives in the fork
[jrwrodgers/FPVGateC5MK](https://github.com/jrwrodgers/FPVGateC5MK), branch
`rh-uart-link` (C5MK has its own licence, so none of its code is here).

## The PC bridge: tools/netbridge.py

Makes a C5 plugged into this computer's USB reachable over TCP, as the
hardware bridge does: for testing the network path without a bridge board.

```
RotorHazard (socket:// branch) ──TCP, TCP_NODELAY──► netbridge.py ──USB serial──► C5 (RotorHazard mode)
```

```sh
pip install pyserial
python tools/netbridge.py --stats 10              # the only Espressif USB device, TCP port 2217
python tools/netbridge.py -p COM7 --listen 127.0.0.1
python tools/netbridge.py --open-cmd ""           # FPVGate C5MK: nothing is sent to the C5 on open
```

In RotorHazard: Advanced Settings → Hardware → Serial Ports, add
`socket://127.0.0.1:2217` (same machine) or `socket://<this PC's IP>:2217`;
or in `config.json`: `"SERIAL_PORTS": ["socket://127.0.0.1:2217"]`. Close the
web UI and other tools first: only one program can hold the C5's serial port.

It behaves as the hardware bridge does:

- **Port open.** DTR and RTS cleared, as RotorHazard does. After `--settle`
  seconds (2) it sends `--open-cmd`, by default Widscan58's `PROTOCOL RH`
  (`--open-cmd ""` sends nothing).
- **Listens only while the C5 is there**, so RotorHazard notices a node that
  appears later. Unplugged: clients are dropped and the port is retried every
  second.
- **One owner.** The client that last sent data owns the link; the previous
  one is disconnected. Reachability checks (connect, close) don't disturb it.
- **No buffering:** TCP_NODELAY and keepalive on every connection.

Options: `--trace` prints every byte in hex, `-v` logs connections,
`--stats N` prints counters every N seconds, `-p` takes a pyserial URL too.

### Measuring: tools/rtt_check.py

With RotorHazard **not** connected (it takes over the link):

```sh
python tools/rtt_check.py socket://192.168.1.126:2217            # round trips + 8-seat polling loops
python tools/rtt_check.py socket://127.0.0.1:2217 --nagle        # with Nagle on, to see the stall
```

To check RotorHazard's own node code against a gate:
`python ../widscan58/tools/rh_check.py --rh ../RotorHazard --port socket://<host>:2217`
(Widscan58 on the C5, RotorHazard's Python environment).

## License

GPL-3.0-or-later (see [LICENSE](LICENSE)), as Widscan58. The bridge uses
Espressif's ESP-IDF components (Apache-2.0), including `esp_codec_dev` for the
P4-ETH's audio codec.
