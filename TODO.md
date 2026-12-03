# TODO

Tick items off as they're done; add the date and anything learned to
[docs/NetworkGate.md](docs/NetworkGate.md) (Status).

## 1. ESP32-P4-ETH bridge, LINK USB

- [x] Bridge firmware for the P4-ETH (rev v3.x chip): boots, console on USB-C, status LED pin
- [ ] Ethernet: cable in, DHCP address, `widscan58-xxxx.local` resolves (mDNS)
- [ ] External status LED on P1-29 shows the expected patterns
- [ ] J3 → USB-C lead made; C5 (Widscan58) enumerates on J3: `STATUS?` shows the C5
- [ ] `rtt_check.py socket://widscan58-xxxx.local:2217`: 8 seats, round trips, no errors
- [ ] RotorHazard (`socket-serial-ports` branch) against it: discovery, laps, recovery after a C5 reboot, a pulled cable and a RH restart
- [ ] PoE: P4 powered from the switch with the C5 attached

## 2. FPVGate C5MK over LINK USB ([docs/FPVGateC5MK.md](docs/FPVGateC5MK.md))

- [ ] Flash C5MK ≥ 1.2.2 on a XIAO C5, set gain on a PC
- [ ] Same checks as above with C5MK: discovery (8 seats), RSSI, calibration, laps
- [ ] Recovery: C5 reboot, pulled cable, RH restart (0x22 re-claims USB)
- [ ] Bridge console `C5 status` between sessions; RH takes the port back after
- [ ] Compare lap times through the bridge with C5MK on direct USB

## 3. C5MK UART patch (LINK UART)

- [ ] Check the XIAO C5's 5V pin vs USB VBUS (two 5 V sources when a PC is plugged in)
- [ ] Design: 0x22 claims the link UART for RotorHazard; presence reply for the bridge probe; USB console/flashing while RH holds the UART
- [ ] Write the patch against C5MK's `multipilot/` (own folder, CC BY-NC-SA 4.0, or upstream)
- [ ] Host tests (C5MK's `test/run.sh`) and its RH integration test over the UART path
- [ ] On hardware: P4 `LINK UART 22 23 921600` ↔ XIAO D4/D5; RotorHazard checks as in 2
- [ ] Flash a new C5MK build over the C5's USB while the gate stays wired and running

## 4. Tidy-up

- [ ] Firmware-neutral names (hostname, mDNS service, `INFO`) before more gates are set up
- [ ] Manual: P4-ETH and C5MK sections; refresh the hardware timings in `docs/RotorHazard-socket-PR.md`
- [ ] RotorHazard PR follow-up: S32_BPill flash update must not target `socket://` ports
- [ ] Datasheet PDFs: replace with links if the repo goes public
