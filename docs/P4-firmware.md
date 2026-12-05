# Rebuilding and flashing the ESP32-P4-ETH bridge

How to get a change to the bridge firmware (`bridge/src/`) onto a Waveshare
ESP32-P4-ETH, and check that it's running. One script does the steps:
[`tools/p4fw.py`](../tools/p4fw.py).

```
 edit bridge/src/…  ──►  build  ──►  flash (USB-C)  ──►  check: version, Ethernet, C5
                     python tools/p4fw.py   (all three in one go)
```

## Once

- **PlatformIO** (the same install as Widscan58's firmware). The script finds
  `pio` on PATH or in `~/.platformio/penv`; nothing else to install. The
  first build downloads ESP-IDF 5.5.5 and takes a few minutes; after that a
  full build is ~70 s, a small change much less.
- **A USB-C data cable** from the PC to the P4's **USB-C port (H2)**. That
  port is a CH343P serial chip with automatic reset: no BOOT or RESET buttons.
  It shows up as a COM port (VID 1A86). `python tools/p4fw.py ports` marks it.
  If nothing shows, install WCH's CH343 driver.
- Leave the C5 connected (J3 or P1). Flashing reboots the P4, which may
  cut the C5's power for a moment; RotorHazard reconnects by itself.
- PoE: not verified that the P4 may take USB-C and PoE power at the same
  time. Flash on the bench with the Ethernet cable out, then plug it back.

## The loop

From the repo root (PowerShell, cmd or Git Bash):

```sh
python tools/p4fw.py
```

1. **Build**: `pio run -e esp32p4eth` in `bridge/`.
2. **Flash**: PlatformIO uploads over the CH343P at 921600 baud and resets
   the P4 into the new firmware (~10 s). esptool's output is forced to UTF-8:
   on Windows its progress bar otherwise crashes it partway through a flash
   when the output goes to a pipe.
3. **Check**: opens the P4's console on the same port, without touching
   DTR/RTS (they'd reset the P4, and DTR alone pulls an Ethernet pin low),
   then sends `INFO` and `STATUS?` until Ethernet has an IP (up to 20 s).

A good run ends like this:

```
INFO   widscan58-bridge|c25deda|80:f1:b2:db:cc:90|192.168.1.116|widscan58-cc90
eth up  ip 192.168.1.116  host widscan58-cc90  link usb  c5 usb_open  uptime 4 s
version c25deda matches the last build
```

The script exits non-zero if the version differs from the build, or there's
no IP.

## One step at a time

| Command | Does |
|---|---|
| `python tools/p4fw.py build` | Compile only; prints the version it built |
| `python tools/p4fw.py flash` | Build if anything changed, then flash |
| `python tools/p4fw.py flash --no-build` | Flash the last build as it is (esptool directly: bootloader at 0x2000, partitions 0x8000, app 0x10000) |
| `python tools/p4fw.py check` | Ask the running P4 over USB-C |
| `python tools/p4fw.py check --host 192.168.1.116` | The same over the network (console port 2218) |
| `python tools/p4fw.py monitor` | Serial console with boot logs (Ctrl+C to leave) |
| `python tools/p4fw.py ports` | List COM ports, the P4 marked |

`--port COMx` picks the port when more than one CH343 is plugged in.
`--wait N` gives the check longer (e.g. a slow DHCP server).

## Versions

`INFO` and `STATUS?` report `git describe` at build time: the commit hash,
with `-dirty` if there were uncommitted changes. `bridge/version_check.py`
forces PlatformIO to pick up a new commit (without it, an incremental build
kept the old hash). So:

- `c25deda`: built from commit c25deda as committed;
- `c25deda-dirty`: built with local edits on top. Fine for testing; commit
  before flashing gates you'll race with, so you can tell what's on them.

## Settings survive

Flashing writes the bootloader, partition table and app. The settings in
NVS (`NET STATIC …`, `NAME`, `LINK …`, `PORT`, `BEEP …`, kept with `SAVE`) stay;
older settings load with the new ones at their defaults. To
start clean, use the console's `DEFAULTS` then `REBOOT`, or `pio run -e esp32p4eth -t erase` in
`bridge/` (erases everything) before flashing.

## A second gate, without building

The build leaves one image with everything in it:
`bridge/.pio/build/esp32p4eth/firmware.factory.bin`. Copy it to the other
machine and flash it at 0x0 with esptool (PlatformIO's is in
`~/.platformio/penv/Scripts/`):

```sh
esptool --chip esp32p4 -p COMx -b 921600 write-flash 0x0 firmware.factory.bin
```

## When it goes wrong

| Symptom | Try |
|---|---|
| `No CH343 port found` | Data cable (not a charge-only one) in the USB-C **H2** port; CH343 driver; `ports` |
| Upload can't connect | Close anything holding the port (monitor, `con.py`, a terminal); else hold **BOOT**, press **RESET**, release **BOOT**, flash, then press RESET |
| `No INFO reply` | The P4 may be stuck in download mode: press RESET, then `check` |
| Flash stuck for minutes, or a `UnicodeEncodeError` from esptool | An older `p4fw.py`, or esptool run by hand with piped output: set `PYTHONIOENCODING=utf-8`. Then flash again at once: a half-written board doesn't boot |
| `VERSION MISMATCH` | It didn't reset into the new image (press RESET), or you flashed another board |
| `No IP yet` | Ethernet cable, switch, DHCP; `STATUS?` on the console (`monitor`) |
| `check --host` can't connect | P4 powered and cabled? IP changed (DHCP)? Use `check` over USB to see the IP |
