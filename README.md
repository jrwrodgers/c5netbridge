# c5netbridge: Widscan58 C5 timing nodes over the network

A companion to [Widscan58](https://github.com/CapnBry/widscan58): everything
for running a Widscan58 C5 as a RotorHazard node over TCP. Widscan58 itself
needs no changes (the UART link is a patch, below). It started as the
`netbridge/` folder of a widscan58 checkout.

RotorHazard uses such a node as `socket://host:port`, which needs
the `socket-serial-ports` branch of
[jrwrodgers/RotorHazard](https://github.com/jrwrodgers/RotorHazard/tree/socket-serial-ports).

| Path | What |
|---|---|
| [docs/Manual.md](docs/Manual.md) | **Network gate manual**: S3-ETH + PoE + C5 at the track, wiring, setup, commands |
| [docs/wiring.svg](docs/wiring.svg) | Wiring diagram, ESP32-S3-ETH (USB link and UART link) |
| [docs/wiring-p4.svg](docs/wiring-p4.svg) | Wiring diagram, ESP32-P4-ETH (USB link, UART link and status LED) |
| [docs/FPVGateC5MK.md](docs/FPVGateC5MK.md) | Running FPVGate C5MK on the C5 instead of Widscan58: USB link now, UART link planned (with [wiring](docs/wiring-p4-c5mk.svg) and [USB session](docs/c5mk-usb-session.svg) diagrams) |
| [docs/Receiver-methods.md](docs/Receiver-methods.md) | How Widscan58 and C5MK measure 5.8 GHz: methods, pros and cons |
| [TODO.md](TODO.md) | What's done and what's next |
| [bridge/](bridge/) | Firmware for the Waveshare ESP32-S3-ETH bridge (`esp32s3eth`) and the ESP32-P4-ETH (`esp32p4eth`; rev v3.x chip, not yet tested with a C5) (PlatformIO, ESP-IDF) |
| [c5-uart-link/](c5-uart-link/) | Patch for the C5 firmware, only for the UART link |
| `netbridge.py` | The bridge as a PC program, for a C5 on this computer's USB (below) |
| `rtt_check.py` | Round-trip and polling-loop timing through any bridge |
| [docs/NetworkGate.md](docs/NetworkGate.md) | Design plan, measurements and status |
| `docs/` | Also the XIAO ESP32-C5 and ESP32-S3 datasheets |

## Status LED

The S3-ETH's RGB LED (blue), or on the P4-ETH, which has no LED the firmware
can drive, an external one: GPIO26 (P1-29) → 330–470 Ω → LED → GND (P1-28).
`STATUS?` reports the same as `led`.

| LED | `led` | Meaning |
|---|---|---|
| Short blip every 2 s | `no_link` | No Ethernet link |
| Slow blink | `no_ip` | Link up, no IP address yet |
| Double blink | `no_c5` | No C5 |
| Solid | `ready` | C5 there, no client (RotorHazard) |
| Fast flicker | `bridging` | A client owns the link |

## The PC bridge: netbridge.py

`netbridge.py` makes a Widscan58 C5 plugged into this computer's USB reachable
over TCP. It behaves like the S3-ETH bridge, so the network path can be
tested without that hardware.

```
RotorHazard (socket:// patch) ──TCP, TCP_NODELAY──► netbridge.py ──USB serial──► C5 (RotorHazard mode)
```

### Use

```sh
pip install pyserial
python netbridge.py --stats 10              # the only Espressif USB device, TCP port 2217
python netbridge.py -p COM7 --listen 127.0.0.1
```

In RotorHazard: Advanced Settings → Hardware → Serial Ports, add
`socket://127.0.0.1:2217` (same machine) or `socket://<this PC's IP>:2217`.
Or in its `config.json`: `"SERIAL_PORTS": ["socket://127.0.0.1:2217"]`.

Close the web UI and other tools first: only one program can hold the C5's
serial port.

### Behaviour

- **Opening the port.** The port is opened with DTR and RTS cleared, as
  RotorHazard does; on the C5's USB this may reset the board. The bridge waits
  `--settle` seconds (2), then sends `PROTOCOL RH` (unless `--no-rh-mode`) so a
  board left in monitor mode answers RotorHazard.
- **Listening only while the board is there.** The TCP port accepts
  connections only while the serial port is open. RotorHazard uses that to
  notice a node that appears later, as it does for USB nodes. When the board is
  unplugged or the port fails, clients are dropped and the bridge stops
  listening, then reopens the port every second.
- **One owner.** Any number of clients may connect, but the one that last sent
  data owns the link: its bytes go to the C5, the C5's bytes go to it, and the
  previous owner is disconnected. RotorHazard's reachability checks (connect
  and close, no data) never disturb the owner, and a reconnecting server takes
  over a stale connection at once.
- **No buffering.** Bytes are forwarded as soon as they arrive, with
  TCP_NODELAY and TCP keepalive on each connection.

Options: `--trace` prints every byte in hex; `-v` logs each connection;
`--stats N` prints traffic counters every N seconds; `-p` also takes a pyserial
URL (e.g. `socket://…` to a fake node, for testing).

### Measuring: rtt_check.py

Times the node protocol through the bridge as RotorHazard would use it, with
RotorHazard **not** connected (it takes over the link):

```sh
python rtt_check.py socket://127.0.0.1:2217            # READ_REVISION_CODE round trips + polling loops
python rtt_check.py socket://127.0.0.1:2217 --nagle    # the same with Nagle on, to see the stall
```

Against a fake node on the same machine (no USB in the path) the bridge adds
about 0.04 ms per round trip; a 2-seat polling loop took 0.4 ms.
With a real C5 on USB (Windows), a READ_REVISION_CODE round trip took 0.13 ms
(median, p99 0.21 ms) and an 8-seat polling loop 3.8 ms (24 round trips), with
no errors.

### Testing it all on one machine

1. Plug in the C5 (Widscan58 firmware; it boots in RotorHazard mode).
2. `python netbridge.py --stats 10`
3. Optional: `python rtt_check.py socket://127.0.0.1:2217`, then
   stop it.
4. Check RotorHazard's own node code against it:
   `python ../widscan58/tools/rh_check.py --rh ../RotorHazard --port socket://127.0.0.1:2217`
   (from this repo, with RotorHazard's Python environment).
5. Run the RotorHazard server (the `socket-serial-ports` branch) with
   `socket://127.0.0.1:2217` as its serial port.
6. Try failures: stop and restart the bridge, unplug and re-plug the C5,
   restart the server. Each should recover by itself within a few seconds,
   with frequencies and thresholds restored.

## License

GPL-3.0-or-later (see [LICENSE](LICENSE)), as Widscan58.
