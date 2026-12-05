# Network gates: a Widscan58 C5 on Ethernet for RotorHazard

Plan, 2026-11-26. Status (2026-12-05): WP3 done (pushed to the fork); WP2 runs on
the ESP32-P4-ETH with RotorHazard over LINK USB (Widscan58 and C5MK) and LINK
UART (C5MK `c5mkaio_rhuart`), with pass beeps; WP1 (Widscan58 UART patch) and
the S3-ETH bridge build but have not run on hardware (see Status).

Everything lives in this repo (c5netbridge; it began as the `netbridge/` folder of widscan58), a satellite of widscan58: WP1 is a patch
(`c5-uart-link/`), not a change to `firmware/`; WP2 is
`bridge/`. The user manual is [Manual.md](Manual.md).

This document is for two readers. The first sections (Summary to Timing
budget) describe the design for anyone who wants to know what this is and
why. The work packages (WP1 to WP5) are detailed enough for an agent to
implement each one and check it against its acceptance criteria.

## Summary

A Widscan58 C5 timing gate can sit up to 100 m from the RotorHazard laptop,
on one Cat5 cable that carries both power (PoE) and data. Each gate is a XIAO
ESP32-C5 running the Widscan58 firmware, wired by UART to a Waveshare
ESP32-S3-ETH board with its PoE module. The S3 is a transparent bridge: it
passes RotorHazard's serial node protocol between a TCP socket and the UART,
byte for byte. On the server, RotorHazard gets a small change: `SERIAL_PORTS`
accepts `socket://host:port` as well as device paths. RotorHazard then talks
to the gate exactly as it talks to a USB node: same protocol, same polling,
same lap logic.

```json
"SERIAL_PORTS": ["/dev/ttyACM0", "socket://gate1.local:2217", "socket://192.168.1.52:2217"]
```

Three pieces of work, plus testing and docs:

| WP | What | Where |
|---|---|---|
| WP1 | C5 firmware: a UART link next to USB | `c5-uart-link/` (a patch for `firmware/`) |
| WP2 | Bridge firmware for the ESP32-S3-ETH | `bridge/` |
| WP3 | RotorHazard: `socket://` serial ports | `../RotorHazard` (fork `jrwrodgers/RotorHazard`) |
| WP4 | Integration testing, staged so most of it needs no new hardware | both |
| WP5 | Docs | both |

WP3 and WP1 are independent and can start in parallel. WP2 needs WP1 to test
end to end, but can be developed against a USB-TTL adapter.

### Goals

- A gate on the network looks to RotorHazard like a USB node: no plugin and no
  second server process for a gate on its own.
- Lap times as accurate as over USB: about 1 ms of extra jitter at most.
- Recovers on its own from a cable pull, a bridge reboot, a C5 reboot or a
  server restart, as the USB path does today.
- The C5's USB port keeps working for flashing, the web UI and the tools.

### Out of scope (possible follow-ups)

- **Split times in a single RotorHazard instance.** In stock RotorHazard each
  split gate is a separate RotorHazard server (a "secondary", in split mode).
  Two ways forward: run one secondary process per gate on the same laptop,
  which works today with no code; or write a plugin that feeds gate passes
  into RotorHazard's split code (`ClusterNodeSet.SecondaryNode.on_pass_record`).
  The `socket://` support built here is the transport for either.
- A streaming (push) protocol in place of polling.
- Reflashing the C5 over the network (RFC2217 with EN/BOOT control). The
  wiring in WP2 leaves room for it.
- Wi-Fi bridges. The C5's own radio is busy being the receiver, and a 5 GHz
  bridge would transmit into the band being measured.

## Top-level design

### Hardware per gate

```
            Cat5e (PoE 802.3af, up to 100 m)
PoE switch ═══════════════════════════════╗
                                          ║
                        ┌─────────────────╨──────────────────┐
                        │ Waveshare ESP32-S3-ETH + PoE module│
                        │  W5500 (SPI) ── ESP32-S3           │
                        │  bridge firmware (WP2)             │
                        │  UART1 TX ──────────────┐          │
                        │  UART1 RX ◄───────────┐ │          │
                        │  5V ──────────────┐   │ │          │
                        │  GND ───────────┐ │   │ │          │
                        └─────────────────┼─┼───┼─┼──────────┘
                                          │ │   │ │   3.3 V logic, 921600 8N1
                        ┌─────────────────┼─┼───┼─┼──────────┐
                        │ XIAO ESP32-C5   GND 5V  TX RX        │
                        │  Widscan58 firmware, RotorHazard mode│
                        │  UART link (WP1) + USB (unchanged)   │
                        │  5.8 GHz antenna (away from the S3)  │
                        └──────────────────────────────────────┘
```

TX goes to RX in both directions, with a common ground. The C5 is powered from
the S3 board's 5 V, which comes from PoE.

### Information flow

```
 Laptop                                   Gate (one per position on the track)
┌──────────────────────────────────┐     ┌───────────────────────┐     ┌────────────────────────────┐
│ RotorHazard server               │     │ ESP32-S3-ETH bridge   │     │ XIAO ESP32-C5              │
│                                  │     │                       │     │                            │
│ RHInterface.update() every 100 ms│     │                       │     │ commands.c: port arbiter   │
│  per seat: select, read 0x0D,    │     │                       │     │   USB ─┐                   │
│  read 0x0E  (~24 exchanges)      │     │                       │     │   UART ┴─► rh.c (node      │
│        │                         │     │                       │     │            protocol, API 36)│
│ serial_node.py                   │     │                       │     │              │             │
│  serial_for_url("socket://…")    │     │  TCP server :2217     │     │  lap.c ◄─────┘ crossing,   │
│  TCP_NODELAY, keepalive (WP3)    │     │  one client,          │     │   pass, peaks/low points   │
│        │                         │ TCP │  TCP_NODELAY          │UART │              ▲             │
│        └─────────────────────────┼────►│  socket ⇄ UART1,      ├────►│  scanner: levels per seat  │
│                                  │◄────┼  no buffering         │◄────┤  (radio as SDR)            │
└──────────────────────────────────┘ Eth └───────────────────────┘     └────────────────────────────┘

Bytes on every hop are RotorHazard's serial node protocol, unchanged:
  read:  → [cmd]                ← [data …][sum(data) & 0xFF]
  write: → [cmd][data …][sum(data) & 0xFF]   (no reply)
Protocol stack:  laptop ⇄ bridge: node protocol / TCP / IP / Ethernet
                 bridge ⇄ C5:     node protocol / UART 921600 8N1
```

One polling exchange for one seat:

```mermaid
sequenceDiagram
    participant RH as RotorHazard (serial_node.py)
    participant BR as S3 bridge
    participant C5 as C5 (rh.c)
    RH->>BR: 7A 02 02  WRITE_CURNODE_INDEX (seat 2)
    BR->>C5: 7A 02 02
    RH->>BR: 3A  READ_CURNODE_INDEX
    BR->>C5: 3A
    C5-->>BR: 02 02
    BR-->>RH: 02 02
    RH->>BR: 0D  READ_LAP_PASS_STATS
    BR->>C5: 0D
    C5-->>BR: lap, ms since pass, level, peaks, loop µs + checksum (9 bytes)
    BR-->>RH: 9 bytes
    Note over RH: lap counter changed → pass at<br/>(reply time − round trip/2 − ms since pass)
    RH->>BR: 0E  READ_LAP_EXTREMUMS
    BR->>C5: 0E
    C5-->>BR: flags, low points, one queued peak/low point (9 bytes)
    BR-->>RH: 9 bytes
```

Connection life cycle:

```mermaid
sequenceDiagram
    participant RH as RotorHazard
    participant BR as S3 bridge
    participant C5 as C5
    RH->>BR: TCP connect (replaces any older client)
    BR->>BR: flush UART RX
    RH->>BR: 22 READ_REVISION_CODE
    BR->>C5: 22
    C5-->>RH: 25 24 49 (via bridge): "RotorHazard node", API 36
    RH->>C5: 39, 3D–40, per-seat reads, frequency/threshold writes (via bridge)
    loop every ~100 ms
        RH->>C5: per-seat polling (above)
    end
    Note over RH,BR: cable pulled: reads time out → after ~2 s RH closes the socket,<br/>retries every 2 s, and on reconnect restores frequencies and thresholds
```

### The node protocol in one paragraph

The server sends a one-byte command, optionally followed by data and a
checksum. For reads, the node replies with a fixed number of bytes known for
that command, then a checksum: the sum of the data bytes, modulo 256.
Multi-byte numbers are big-endian. There is no framing and no addressing; one
port carries up to 32 seats, picked with `WRITE_CURNODE_INDEX`. Laps are
reported as a lap counter plus "ms since the pass", so the node and server
clocks never have to agree. The full description is in
[RotorHazard.md](RotorHazard.md) and in this repo's `firmware/src/proto/rh.c`.

### Why this design

Alternatives that were considered:

| Option | Why not (for now) |
|---|---|
| RS-485 / RS-422 | Cheaper and needs no bridge firmware, but no PoE, no isolation without isolated transceivers, custom cables, and no remote flashing or web UI |
| RS-485 daisy chain | One node protocol per port has no addresses: needs a host bus daemon plus addressing in the C5 |
| CAN | No RotorHazard support; replies longer than 8 bytes would need splitting into frames; its multi-drop strengths don't help a polled protocol |
| USB/IP or USB-over-Cat5 extenders | A Linux board per gate (USB/IP) or variable reliability (extenders); no USB/IP server exists for the S3 |
| S3 as USB host to the C5 | No C5 changes, but a USB host stack in the bridge is more work and harder to make robust; the UART is simpler |
| Streaming instead of polling | Lower pass delay, but needs a RotorHazard plugin and a new protocol; a possible later step |

The chosen design keeps RotorHazard's node protocol unchanged on every hop,
uses standard Ethernet cabling with PoE and isolation, and puts all
networking on the S3, keeping it off the C5's CPU.

### Timing budget (estimates, to be measured in WP4)

| Part | Per exchange |
|---|---|
| Laptop ⇄ switch ⇄ bridge, wired, `TCP_NODELAY` | 0.2–0.5 ms round trip |
| Bridge forwarding, both directions | < 0.3 ms (event-driven; WP2 target) |
| UART, 2 bytes out and 9 back at 921600 | ~0.12 ms |
| C5 reply (`rh.c`) | < 0.1 ms |
| **Total** | **~0.5–1 ms**, up to ~3 ms under load |

About 24 exchanges per polling loop with 8 seats adds roughly 12–70 ms per
loop. RotorHazard sleeps 100 ms between loops, so a seat updates every
~115–170 ms instead of ~110 ms over USB.

**`TCP_NODELAY` on both ends is essential.** Without it, Nagle's algorithm
plus delayed ACKs stalls each reply-less `WRITE_CURNODE_INDEX` followed by
the next command, by 40–200 ms per seat select.

RotorHazard does all node I/O under one global lock (`node_io_rlock_obj`), so
several network gates on one server add up. A lock per port is a possible
later improvement, not part of this plan.

## Hardware

### Bill of materials, per gate

- Seeed XIAO ESP32-C5 running Widscan58 firmware (WP1 or later).
- Waveshare ESP32-S3-ETH with its PoE module (802.3af).
- 4 jumper wires: TX, RX, GND, 5 V. Two more for EN/BOOT if remote flashing
  is added later.
- Cat5e cable. Shared: one 802.3af PoE switch (not passive 24 V PoE).

### Things to verify on the real boards (open questions)

1. **Waveshare pin map.** The W5500 pins the plan assumes are INT GPIO10,
   MOSI 11, MISO 12, SCLK 13, CS 14, RST 9. These are from memory: check them
   against Waveshare's wiki and schematic. Pick two free header GPIOs for the
   UART to the C5 that the W5500, SD card slot and strapping pins don't use.
   Make them configurable anyway (WP2).
2. **XIAO ESP32-C5 pins.** The plan proposes the XIAO's labelled TX/RX pads,
   which are UART0's pins. The ROM prints its boot banner there at reset; that
   is harmless (see WP1) and keeps the door open for UART flashing. Confirm
   the GPIO numbers from Seeed's pinout. Our firmware has the IDF console and
   all logging off (`sdkconfig.defaults`: `CONFIG_ESP_CONSOLE_NONE`,
   `CONFIG_BOOTLOADER_LOG_LEVEL_NONE`), so only the ROM banner appears.
3. **Power.** Check that the PoE module's 5 V rail can supply the S3, the
   W5500 and the XIAO together (the C5 draws about 100 mA in RotorHazard
   mode).
4. **Isolation.** Find out whether the PoE module isolates its output. If it
   doesn't, never plug a laptop into the S3's or the C5's USB while the gate
   runs on PoE.
5. **RF.** The W5500, its 25 MHz crystal and the PoE converter sit next to a
   5.8 GHz receiver. Look for new spurs in monitor mode with the bridge
   running (WP4), and keep the C5's antenna away from the S3 board.

## WP1: C5 firmware, a UART link

**Goal:** the C5 speaks both protocols (RotorHazard and monitor) on a UART as
well as on USB Serial/JTAG. It is off by default and configured by command.

### Current structure (read these first)

- `firmware/src/proto/link.c` / `link.h`: the only code that touches the host
  port. `link_task` drains a ring buffer (`queue`) to
  `usb_serial_jtag_write_bytes`. `link_read()` wraps
  `usb_serial_jtag_read_bytes`. `link_raw`, `link_text` and `link_frame*`
  queue output.
- `firmware/src/proto/commands.c`, `commands_task` (around line 615): the
  only reader. It calls `link_read()` with 20 ms (or `PROBE_QUIET_MS`)
  timeouts, feeds bytes to `rh_rx()` (RotorHazard mode) or `line_byte()`
  (text commands), and calls `rh_poll()` when idle. It also handles the
  monitor-mode RotorHazard probe (a lone 0x22 after 100 ms of silence) and
  text commands inside RotorHazard mode (`rh_text_start`, `rh_allowed`).
- `firmware/src/main.c`, `boot_failed()`: drains USB directly to detect a
  host.
- `firmware/src/gpio_out.c`: `gpio_out_allowed()` already excludes the USB
  pins and IDF-reserved pins. Reuse it to validate UART pins, and refuse pins
  currently driven by `GPIO` outputs.

### Design

1. **Transport layer in `link.c`.**
   - Install the UART driver (`UART_NUM_1`, 8N1, no flow control) only when
     configured: `uart_driver_install` with an RX buffer of 1024 and a TX
     buffer of 4096, both on the heap. Static RAM below the RF dump bank is
     nearly full (CLAUDE.md), so add no static buffers: allocate them, or put
     them in the existing heap-allocated state.
   - Set `uart_set_rx_timeout` to about 2 symbols and a low RX FIFO threshold,
     so a 1-byte RotorHazard command is seen within ~20 µs, not after a FIFO
     fill.
   - Add `esp_driver_uart` to `REQUIRES` in `firmware/src/CMakeLists.txt`
     (slim build).
2. **One reader for both ports.** Create one small reader task per port
   (`usb_serial_jtag_read_bytes` / `uart_read_bytes`, blocking). Each pushes
   `{port, len, bytes}` into one FreeRTOS message buffer (~1 KB, heap).
   `link_read()` reads from that buffer and also returns which port the bytes
   came from: new signature `link_read(buf, cap, timeout_ms, &port)`. Don't
   poll the two ports with short timeouts; that would add up to a tick of
   delay to every RotorHazard exchange.
3. **Port arbitration in `commands_task`.**
   - The *owner* is the port that last delivered input. Output (`link_task`)
     goes only to the owner.
   - Input from the other port is accepted, and makes it the owner, only if
     the owner has been silent for at least 200 ms. Otherwise it is dropped,
     counted (`link_conflicts`, reported in `STATUS?`/`CONFIG?`), and the
     sender gets nothing.
   - On an owner change: `link_flush()` the output queue, and reset the text
     line parser and the RotorHazard byte parser (expose `rh_rx_reset()` from
     `rh.c` if needed). The protocol mode (`PROTOCOL RH|MONITOR`) is global
     and doesn't change with the port. The existing probe rule switches a
     monitor-mode port to RotorHazard mode as it does over USB.
   - Frames (`link_set_streaming`) follow the owner as well.
   - Nobody is expected to use both ports at once. This only has to keep a
     stray byte on the idle port from corrupting a session.
4. **Configuration command**, allowed in both modes (add it to `rh_allowed`):
   - `UARTLINK <tx> <rx> [baud]`: apply now (default baud 921600; accept
     115200 to 3000000).
   - `UARTLINK OFF`.
   - `UARTLINK SAVE`: store in NVS; applied at boot right after
     `nvs_flash_init`, as `gpio_out.c` does.
   - `UARTLINK?` →
     `UARTLINK {"active":{"tx":N,"rx":N,"baud":N}|null,"saved":…,"conflicts":N}`.
   - Default: off, so boards that use those pins for something else are
     unaffected.
5. **`main.c` `boot_failed()`:** also drain the UART if it is configured, so
   a gate reports `ERR boot …` to the bridge too.
6. **No reset on connect.** Over USB, RotorHazard's port open resets the C5
   (DTR/RTS). Over UART nothing does. The C5 keeps running across server
   restarts, as an S32_BPill node on a Pi UART does, and RotorHazard handles
   that already (it syncs to the lap counter it reads).

### Rules (from CLAUDE.md)

- Hot-path code is `IRAM_ATTR`. The UART path is not in the scan loop, but
  `link_frame` is called from it. Keep `frame_put` as it is.
- After a link failure with "RF dump bank overlaps BSS", move the new state to
  the heap.
- Check the hop time with `TIMING?` before and after: it must not change.

### Acceptance criteria

- [ ] With `UARTLINK OFF` (the default), behaviour and hop timing are
      unchanged; `pio test -e native` and the web UI e2e pass.
- [ ] With a USB-TTL adapter on the configured pins, `../widscan58/tools/rh_check.py
      --port <adapter>` passes: discovery, 8 seats, polling, passes, 0 comm
      errors over 10 minutes.
- [ ] `tools/widscan58cli.py --port <adapter> info` / `monitor` work over the
      UART (monitor mode at 921600 may drop frames; drops are counted, not
      fatal).
- [ ] USB still works with the UART configured but idle. Switching from one
      port to the other after 200 ms of silence works; simultaneous input is
      dropped and counted.
- [ ] `UARTLINK SAVE` survives a reboot; `UARTLINK?` reports it.
- [ ] CLAUDE.md "Useful commands" lists `UARTLINK`; the RotorHazard mode
      section notes it is allowed there.

## WP2: bridge firmware for the ESP32-S3-ETH

**Goal:** a transparent, low-delay TCP ⇄ UART bridge, configured over its USB
port, that recovers from everything without a power cycle.

### Project

- New folder `bridge/` in this repo: PlatformIO with ESP-IDF on the same
  platform pin as `firmware/` (pioarduino 55.03.312-1, ESP-IDF 5.5.5), env
  `esp32s3eth`, board `esp32-s3-devkitc-1` with the right flash size.
  License GPL-3.0-or-later.
- Components: `esp_eth`, `esp_netif`, `lwip`, `esp_driver_spi`,
  `esp_driver_uart`, `esp_driver_gpio`, `esp_driver_usb_serial_jtag`,
  `nvs_flash`, and the managed component `espressif/mdns`. In IDF 5.5 the
  W5500 driver is part of `esp_eth` (`CONFIG_ETH_SPI_ETHERNET_W5500=y`); if it
  isn't, use the `espressif/w5500` registry component.
- Wi-Fi and Bluetooth are not started.

### Design

1. **Ethernet.**
   - W5500 on SPI2 at 20 MHz to start, using the pins from the open question
     above (in a `board.h`).
   - MAC from `esp_read_mac(…, ESP_MAC_ETH)`.
   - DHCP by default, or a static IP from NVS. Hostname from NVS, default
     `widscan58-<last 4 MAC hex>`.
   - mDNS: the hostname, plus a service `_widscan58._tcp` on the TCP port with
     a TXT record `ver=<bridge version>`.
2. **UART to the C5.** `UART_NUM_1`, pins and baud from NVS (default 921600;
   pins per `board.h`), 8N1, no flow control. RX buffer 4096, TX buffer 4096.
   Set `uart_set_rx_timeout` to ~2 symbols and the RX full threshold to ~32
   bytes, and use the driver's event queue.
3. **TCP server**, port 2217 by default (NVS):
   - **The client that last sent data owns the link** (as `netbridge.py`
     does). Several clients may be connected; the owner's bytes go to the C5
     and the C5's bytes go to the owner. When another client sends data it
     becomes the owner and the previous one is closed. This is how
     RotorHazard's reconnect gets through after a half-open connection, and
     it keeps RotorHazard's reachability checks (connect, then close without
     sending anything: `SerialPortInfo.port_present`, the reopen probe) from
     disturbing the owner. Don't simply let a new connection replace the old
     one: those checks would cut off the running server every few seconds.
   - On accept: `TCP_NODELAY=1`, `SO_KEEPALIVE=1`, `TCP_KEEPIDLE=5`,
     `TCP_KEEPINTVL=1`, `TCP_KEEPCNT=3`. On a change of owner:
     `uart_flush_input()`.
   - **Listen only while the C5 answers.** RotorHazard opens a configured port
     when it appears, but doesn't retry one that is present and yields no node
     until it disappears and reappears. The PC bridge listens only while the
     C5's serial port is open. Over a UART there is no such signal: while no
     client owns the link, send `0x22` (READ_REVISION_CODE) to the C5 every
     ~1 s, and close the listening socket while it gets no valid reply.
   - **Socket → UART task:** blocking `recv()`, then `uart_write_bytes()` of
     what arrived, at once.
   - **UART → socket task:** wait on the UART event queue. On `UART_DATA`,
     read everything buffered and `send()` it at once. Never wait to fill a
     buffer.
   - With no client: read and discard UART data.
   - Count bytes each way, connections, replaced connections and UART
     errors/overflows.
4. **Configuration console** on the S3's USB (USB Serial/JTAG), line based,
   in the style of the C5's commands:
   - `INFO` → `widscan58-bridge|<version>|<MAC>|<IP>|<hostname>`
   - `STATUS?` → JSON: link up/down, IP, client address, counters, uptime.
   - `NET DHCP`, `NET STATIC <ip> <mask> <gw> [dns]`, `NAME <hostname>`,
     `PORT <n>`, `UART <tx> <rx> <baud>`
   - `SAVE`, `REBOOT`
   - Changes apply after `SAVE` + `REBOOT` (simplest; it's set up once).
5. **Optional, behind config:** a status LED (Ethernet link / client
   connected / data); a C5 power or reset GPIO to recover a wedged C5.
   RFC2217 and the C5's EN/BOOT pins for remote flashing are a later work
   package.

### Acceptance criteria

- [ ] Boots without Wi-Fi; gets an address by DHCP and by static IP; answers
      ping; resolves as `<hostname>.local`.
- [ ] Loopback test (C5 UART TX wired to RX, or a USB-TTL adapter in
      loopback): a Python client sending 1-byte messages and waiting for the
      echo measures median < 1 ms and 99th percentile < 3 ms round trip on a
      wired LAN.
- [ ] A client that sends data takes over from a half-open one at once; a
      client that connects and closes without sending leaves the owner
      connected. A cable pull and re-plug, and an S3 reboot, recover without
      touching the C5.
- [ ] With the C5 disconnected the TCP port refuses connections; once the C5
      answers again, RotorHazard opens the node by itself.
- [ ] 24 h soak with RotorHazard polling a C5 through it: no stalls,
      bridge counters show no UART overflows.
- [ ] A `bridge/README.md` (or a section in this document) with wiring, the
      pin table and configuration commands.

## WP3: RotorHazard accepts `socket://` serial ports

**Repo:** `../RotorHazard` (fork `jrwrodgers/RotorHazard`), new branch
`socket-serial-ports`. Keep the changes small and general (any node behind
ser2net, ESP-Link or a bridge benefits), so they can go upstream.

pyserial 3.5 (`requirements.txt`) already supports `socket://host:port` and
`rfc2217://host:port` through `serial.serial_for_url()`. Its socket object
has the `read`, `write`, `reset_input_buffer`, `close` and `open` that
`SerialNode` uses, and raises `SerialException` (an `IOError`) on a closed
connection, so RotorHazard's existing lost-port/reopen logic applies. pyserial
does **not** set `TCP_NODELAY` (checked in its source).

### Changes

1. **`src/interface/serial_node.py`**
   - `is_url_port(comm)`: `isinstance(comm, str) and '://' in comm`.
   - In `discover()` (where it builds `serial.Serial(port=None, …)`, ~line
     346), for URL ports use `serial.serial_for_url(comm, do_not_open=True,
     baudrate=…, timeout=0.25, write_timeout=SERIAL_WRITE_TIMEOUT_SECS)`.
     Skip `setDTR`/`setRTS`/`setPort` for them.
   - `tune_socket(ser)`: if `getattr(ser, '_socket', None)` exists, set
     `TCP_NODELAY`, `SO_KEEPALIVE` and short keepalive times (Linux:
     `TCP_KEEPIDLE`/`TCP_KEEPINTVL`/`TCP_KEEPCNT`; Windows:
     `sock.ioctl(socket.SIO_KEEPALIVE_VALS, (1, 5000, 1000))`; macOS:
     `TCP_KEEPALIVE`). Call it after **every** open: inside
     `open_serial_port()`, and after the direct `node_serial_obj.open()` in
     `discover()`. Reopens after a lost port go through `open_serial_port()`
     (`port_available()`).
   - Discovery for URL ports: one baud rate (it means nothing over TCP); at
     most 2 connection attempts; `rh_reopen_delay_secs = REOPEN_S32_DELAY_SECS`
     (0.25 s, nothing resets on connect) and no 2 s `BOOTLOADER_CHILL_TIME`.
     pyserial's socket connect waits up to 5 s, so before opening do a
     reachability check, `socket.create_connection(addr, timeout=1.0)` then
     close, run through `gevent.get_hub().threadpool` like `open_serial_port`,
     so an offline gate costs ~1 s at startup, not tens of seconds.
   - **Silent connection loss:** a pulled cable sends nothing, so reads just
     time out and RotorHazard never reopens (it only does so after an
     `IOError`). In `read_block`, for URL ports, count consecutive reads that
     returned no data. After ~8 in a row (~2 s), call
     `handle_port_error(interface, 'no response from network node')`, which
     closes the port and reopens it every `REOPEN_INTERVAL_SECS`. Reset the
     count on any successful read. Keepalive is the backstop.
2. **`src/server/util/SerialPortInfo.py`**
   - `_norm_key()`: return URL ports stripped and lower-cased as they are.
     Today POSIX runs them through `os.path.realpath`, which would turn
     `socket://h:1` into a filesystem path; Windows upper-cases them.
   - `port_present()`: for URL ports, a TCP connect check with a 0.5 s
     timeout, cached for ~2 s. This matters: `check_serial_ports_appeared()`
     in `server.py` (~line 4262) only retries a configured port when it goes
     from absent to present. If URLs always counted as present, a gate that
     was offline at startup would never be opened. With the connect check, a
     gate that comes up later is opened automatically, as a USB node plugged
     in later is. Make sure the check never runs on the main greenlet without
     yielding: gevent's monkey patching makes the socket cooperative.
   - `list_serial_ports()`: list configured URL ports as network ports
     (description "Network node", `configured: true`), not under
     `configured_missing`.
3. **UI** (`src/server/templates/advanced-settings.html`): check that a typed
   `socket://…` entry can be added, shows its status (responding / lost) and
   can be removed. The status comes from `get_serial_port_status()`, which
   needs no change once `port_present()` handles URLs.
4. **Docs:** a "Network nodes" section in `doc/USB Nodes.md` (or
   `doc/Hardware Setup.md`): the `socket://host:port` syntax, the need for a
   bridge that forwards bytes immediately and sets `TCP_NODELAY`, and wired
   Ethernet rather than Wi-Fi for timing.

### Tests (`src/tests/test_socket_ports.py`, unittest)

Build a fake node: a thread with a TCP server on 127.0.0.1 that implements
enough of the node protocol (`0x22`, `0x39` = 2 seats, `0x3D`–`0x40` 16-byte
strings, `0x11` = 0, `0x7A`/`0x3A`, `0x51`/`0x03`, `0x71`/`0x72`/`0x31`/`0x32`,
`0x23`/`0x24`, `0x0D`, `0x0E`), with the checksum rule above. Then:

- [ ] `serial_node.discover(0, None, ports=['socket://127.0.0.1:<port>'])`
      finds 2 nodes with the right API level and firmware strings.
- [ ] The opened socket has `TCP_NODELAY` set (`getsockopt`).
- [ ] With no server listening, discovery returns no nodes within ~2 s.
- [ ] Stop the fake node: the port is marked lost (`rh_reopen_pending`).
      Restart it: the port is reopened within a few seconds.
- [ ] Make the fake node stop answering without closing the socket (the
      cable-pull case): the port is marked lost after ~2 s.
- [ ] `port_present` and `_norm_key` on URLs (unit tests).
- [ ] The existing tests still pass.

### Acceptance criteria

- [ ] The tests above pass on Linux and Windows.
- [ ] Against a real C5 behind `netbridge.py` (WP4 stage A), the
      server discovers 8 seats, races work, and the comm error counters stay
      at 0 over 10 minutes.
- [ ] Changes are confined to `serial_node.py`, `SerialPortInfo.py`, tests and
      docs (plus the UI only if needed).

## WP4: integration testing, staged

Each stage needs less new hardware than the next, so problems show up early.

**Stage A: no new hardware (after WP3 only).** C5 on a PC's USB, with
`netbridge.py` in front of it (see [its README](../README.md)).
Then:

- `rtt_check.py socket://<pc>:2217`: round trips and polling-loop
  times, without RotorHazard.
- `../widscan58/tools/rh_check.py --rh ../RotorHazard --port socket://<pc>:2217`. It runs
  the node code of the RotorHazard checkout given by `--rh` (default
  `ref/RotorHazard`), so point it at the WP3 branch. The USB reset happens once,
  when the bridge opens the port, not when RotorHazard connects.
- A RotorHazard server with `SERIAL_PORTS: ["socket://<pc>:2217"]`: races,
  pass recording, threshold changes.

**Stage B: C5 UART (after WP1).** USB-TTL adapter on the C5's UART pins, same
tests with `--port /dev/ttyUSB0`. Then the adapter behind `netbridge.py -p
<adapter> --baud 921600`.

**Stage C: the real gate (after WP2).** C5 + S3-ETH on PoE.

What to measure and record (in this document's Status section):

| Check | How | Pass |
|---|---|---|
| Polling time | RotorHazard debug log, or time `RHInterface.update()` | ≤ 80 ms of I/O per loop with 8 seats |
| Comm errors | RotorHazard's read/write error counters | 0 over 30 min |
| Pass time agreement | One VTX pass seen by two C5s on the same frequency, one on USB, one on the network, same server; compare pass times over ≥ 20 passes | median difference ≤ 2 ms, spread ≤ 2 ms |
| Recovery | Pull the cable / reboot the S3 / reboot the C5 / restart the server, mid-race and between races | Back within 5 s, settings restored, no phantom laps |
| RF | Monitor-mode spectrum (web UI over USB) with the bridge running vs off | No new spurs inside any channel's RSSI window |
| Soak | 24 h polling | No stalls or leaks (bridge `STATUS?`, C5 `CONFIG?`) |

## WP5: docs

- This document: fill in the Status section, the confirmed pin tables and
  measurements.
- `docs/RotorHazard.md`: a short "Network gates" section that links here.
- `README.md`: one paragraph and the hardware picture.
- CLAUDE.md: layout table (`bridge/`), the `UARTLINK` command, the bridge's
  build/flash commands.
- RotorHazard docs (WP3).

## Risks

| Risk | Mitigation |
|---|---|
| `TCP_NODELAY` missed on one end | Set on both ends; WP3 test checks it; the WP2 loopback test would show 40–200 ms stalls |
| Half-open TCP after a cable pull | No-response detection in WP3, keepalive, and "the client that sends data owns the link" in WP2 |
| One global node I/O lock in RotorHazard | Fine for 1–2 network gates; a lock per port is a later change |
| New spurs from the S3 board, W5500 or PoE converter | Measure in WP4, keep distance, add shielding if needed |
| C5 static RAM is nearly full | All new UART state on the heap (WP1) |
| PoE module not isolated | Don't connect USB while on PoE; document it |
| Pin conflicts on either board | Pins configurable on both sides; verified tables in WP5 |

## Status

| Date | Note |
|---|---|
| 2026-11-26 | Plan written. |
| 2026-11-26 | WP3 implemented in `../RotorHazard`, branch `socket-serial-ports` (not committed): `socket://` ports, TCP_NODELAY and keepalive, quick discovery, lost-connection detection (8 empty reads and 2 s with no data), reopen through a background reachability check (the reopen runs with the node I/O lock held), `port_present` / `_norm_key` / port listing for URLs, docs (`doc/USB Nodes.md`), tests (`src/tests/test_socket_ports.py`, 9 tests, also under gevent monkey patching; the 52 existing server tests pass). A test module must not end in `_node`: RotorHazard loads such modules as node plugins. |
| 2026-11-26 | `netbridge/` added: PC bridge (`netbridge.py`) and `rtt_check.py`. Tested end to end against a fake node (RotorHazard's node code → bridge → fake node): discovery, polling, `rh_check.py` with 0 comm errors, takeover by a second client, loss and recovery when the node goes away. Not yet tested with a real C5. |
| 2026-11-26 | Stage A with a real C5 (USB on Windows, `netbridge.py`, RotorHazard on the same PC): works. `rtt_check.py -n 500`: node API 36, 8 seats; READ_REVISION_CODE round trip min 0.10, median 0.13, p99 0.21, max 0.24 ms; 8-seat polling loop (per seat: select, 0x3A, 0x0D, 0x0E; 24 round trips) min 3.52, median 3.81, p99 4.22 ms, about 0.16 ms per round trip; 0 errors. The C5's USB is most of the round trip (the bridge alone adds ~0.04 ms). |
| 2026-11-26 | Moved everything into `netbridge/` (satellite utility; widscan58 itself unchanged): plan, manual, wiring diagram and datasheets in `netbridge/docs/`. |
| 2026-11-26 | Pins confirmed from the datasheets: XIAO ESP32-C5 TX = GPIO11 (D6), RX = GPIO12 (D7). Waveshare ESP32-S3-ETH schematic (2024-12-21): W5500 MISO 12, MOSI 11, SCLK 13, CS 14, INT 10, RST 9 (as assumed); USB-C on the S3's native USB (GPIO19/20); USB-C VBUS, header H1 pin 1 and the PoE 5 V are one net; header H1/H2 pinout in `bridge/src/board.h`. Bridge UART: GPIO17 TX (H1-7), GPIO16 RX (H1-9). PoE isolation still unknown. |
| 2026-11-26 | WP1 as `netbridge/c5-uart-link/c5-uart-link.patch` (applies to `6c3f7e4`): command `LINK UART <tx> <rx> [baud]` / `LINK UART OFF` / `LINK SAVE` / `LINK?` (renamed from `UARTLINK`: RotorHazard mode only takes our lines starting with A–P or T), input from both ports through one queue, 200 ms owner hold, and a presence probe (a lone 0xFF answered with `FF 57 35 38` on its own port, no other effect) so the bridge can tell the C5 answers without disturbing a USB session. Builds for the C5 without warnings; static RAM fits. |
| 2026-11-26 | WP2 as `netbridge/bridge/` (ESP-IDF 5.5.5, W5500, mDNS 1.15, usb_host_cdc_acm 2.4): both links, **LINK USB by default** (the S3 as USB host to the C5's own USB-C port: works with the stock C5 firmware, the C5 is powered from the PoE 5 V through VBUS, DTR/RTS never touched), LINK UART with the probe. Node port 2217, TCP console 2218 (and USB console in LINK UART mode), owner = last sender, listen only while the C5 answers, settings in NVS (`SAVE` + `REBOOT`), `C5 <cmd>` passthrough, BOOT held 3 s → LINK UART. Builds: 564 KB flash, 21 KB static RAM. Not yet run on hardware. |
| 2026-12-03 | Moved out of widscan58's `netbridge/` folder into its own repo, c5netbridge (widscan58 unchanged). Paths in the docs are now relative to this repo; the patch is applied from a widscan58 checkout next to it. |
| 2026-12-03 | ESP32-P4-ETH bridge on hardware, PoE-powered, C5 (Widscan58 `a9fff97`) on J3: Ethernet up, DHCP, mDNS answers (Windows with NordVPN on didn't resolve `.local`), console on TCP 2218. `rtt_check.py -n 500 --loops 100`: node API 36, 8 seats; READ_REVISION_CODE round trip min 0.54, median 0.56, p99 0.68, max 0.81 ms; 8-seat polling loop median 14.53, p99 14.99 ms; 0 errors. `rh_check.py` (RotorHazard `socket-serial-ports` 1ffffff4): 8 nodes in 0.7 s, 0 comm errors, levels 22–28 (no VTX). The round trip is ~4× USB on the PC (0.13 ms); not yet explained (USB host on the P4?). The P4 restarted once when the C5 was plugged into J3. |
| 2026-12-03 | RotorHazard server (`socket-serial-ports`) runs against the P4 bridge at `socket://192.168.1.116:2217`: works (8 seats). With the server stopped, `rtt_check.py -n 1000 --loops 200` from the Windows PC: round trip min 0.46, median 0.49, p99 0.62, max 2.88 ms (one outlier); 8-seat polling loop min 11.82, median 12.20, p99 13.04 ms; 0 errors. Ping to the bridge < 1 ms (Windows' resolution), 50/50. No P4 restart since the first C5 plug-in (uptime 509 s at the check). |
| 2026-12-03 | P4 bridge with RotorHazard: recovery passes all three tests without a server restart: C5 unplugged and replugged on J3; Ethernet pulled (PoE: P4 and C5 lose power), seats back after ~30 s, most of it RotorHazard's retry gap (2, 4, 8, then 10 s; cap kept at 10 s); RotorHazard restarted. |
| 2026-12-03 | FPVGate C5MK `1.3.0+c5mkaio` on the XIAO C5 behind the P4 bridge (LINK USB, no bridge or RotorHazard change): RotorHazard finds 8 seats with live RSSI. `rtt_check.py -n 1000 --loops 200`: round trip min 0.78, median 0.99, p99 1.13, max 1.20 ms; 8-seat loop median 23.83 ms; 0 errors. About twice Widscan58's: C5MK services USB once per scan pass, and in node mode a pass is a whole scan cycle (`cycle 918 us` in its status). `C5 status` through the bridge works (C5MK frames its console text in binary frames, shown raw). C5MK 1.3.0 reports its link UART on GPIO11/12 (D6/D7, the same pins as Widscan58's UART link); RotorHazard is still USB-only in 1.3.0. P4 `usb_opens` 69 since boot, steady while running; cause not known. |
| 2026-12-03 | Pins for C5MK over LINK UART checked against both schematics; C5MK UART change written in the fork `jrwrodgers/FPVGateC5MK`, branch `rh-uart-link` (`c5mkaio_rhuart`, `NODE_RH_UART=1`): 0x22 claims the link UART, UART read between pilot visits, presence reply `FF 57 35 38`, USB console free. C5MK host tests pass. `tools/p4fw.py` and [P4-firmware.md](P4-firmware.md): build/flash/check workflow for the P4. |
| 2026-12-05 | LINK UART on hardware, P4-ETH + XIAO C5 with `c5mkaio_rhuart`, wired P1-39/33/32/31 ↔ 5V/GND/D7/D6. A 1N4007 in the 5 V wire (~0.85 V drop) browned the C5 out (TX stuck low, no replies); fixed by removing it, a Schottky is the part to use. Presence replies 39/39 (also after an RH session); `rtt_check.py`: round trip median 0.52 ms (p99 0.63), 8-seat loop 14.25 ms, 0 errors; the same C5MK over LINK USB gave 0.99 / 23.8 ms. |
| 2026-12-05 | Pass beeps on the P4-ETH speaker (SPK): `lapwatch.c` reads each seat's lap count from the forwarded `READ_LAP_PASS_STATS` replies (host test, 29 checks), `beep.c` plays a tone through the ES8311 codec + NS4150B amplifier (I2C 7/8, I2S 9/10/12/13, PA GPIO53) from a low-priority task. `BEEP` console commands; settings v2 (v1 loads with beep defaults). On hardware: speaker up, `rtt_check.py` unchanged (0.52 ms, loop 14.11 ms, 0 errors), 400/400 lap replies read; beeps on real passes in RotorHazard. `p4fw.py`: esptool output forced to UTF-8 (its progress bar crashed it mid-flash on Windows when piped), `flash --no-build` via esptool directly. |
| 2026-12-05 | Tidy-up: `netbridge.py` and `rtt_check.py` moved to `tools/`; TODO list retired (open points in the manual's "Known issues"); README and manual rewritten around the P4-ETH. |
