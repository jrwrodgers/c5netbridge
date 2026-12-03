# C5 firmware patch: UART host link

`c5-uart-link.patch` adds a second host port to the Widscan58 firmware: a UART
next to USB Serial/JTAG, for a network gate wired to an ESP32-S3-ETH bridge
(LINK UART, see [../docs/Manual.md](../docs/Manual.md)). It is kept here, out
of the main firmware, so widscan58 itself is unchanged. A gate using LINK USB
doesn't need it.

Apply, build and flash, then revert (from the widscan58 repo root, with this repo checked out next to it as `c5netbridge`):

```sh
git apply ../c5netbridge/c5-uart-link/c5-uart-link.patch
cd firmware && pio run -e esp32c5 -t upload && cd ..
git apply -R ../c5netbridge/c5-uart-link/c5-uart-link.patch
```

Made against widscan58 `6c3f7e4`. If it no longer applies, `git apply -3`
or apply it to that commit.

## What it changes

- `proto/link.c`, `link.h`: input from both ports through one queue (a reader
  task per port); output to the *owner*, the port that last delivered input.
  The UART is UART1, 8N1, no flow control, pull-up on RX, RX timeout of two
  byte times; all its state is on the heap (the C5's static RAM is nearly
  full).
- `proto/commands.c`: port arbitration (another port takes over only after
  the owner has been quiet for 200 ms; input before that is dropped and
  counted), the presence probe, and the commands below. `STATUS?`/`CONFIG?`
  gain `"link"` and `"link_conflicts"`; `GPIO?` shows the UART's pins as
  `x`, and `GPIO <n>` refuses them.
- `main.c`: a failed boot reports on whichever port spoke.
- `proto/rh.c`: `rh_rx_reset()` (a new owner starts with a clean parser).

| Command (also allowed in RotorHazard mode) | Does |
|---|---|
| `LINK UART <tx> <rx> [baud]` | Start the UART now (default 921600; 115200 to 3000000). XIAO ESP32-C5: `LINK UART 11 12` (D6 TX, D7 RX) |
| `LINK UART OFF` | Stop it (the default) |
| `LINK SAVE` | Keep the running setting for boot (NVS key `link`) |
| `LINK?` | `LINK {"owner":"USB\|UART","uart":{…}\|null,"saved":{…}\|null,"conflicts":N,"probes":N,"drops":N}` |

**Presence probe:** a lone `0xFF` byte, from a port that doesn't own the link
or between commands on the owner's, is answered at once on its own port with
`FF 57 35 38` ("\xffW58") and does nothing else (no owner change, no parser).
The bridge uses it to know the C5 is there.

Built with the C5 target (no warnings; static RAM still fits under the RF
dump bank). Not yet run on hardware.
