# TODO

Tick items off as they're done; add the date and anything learned to
[docs/NetworkGate.md](docs/NetworkGate.md) (Status).

## 1. ESP32-P4-ETH bridge, LINK USB

- [x] Bridge firmware for the P4-ETH (rev v3.x chip): boots, console on USB-C, status LED pin
- [x] Ethernet + PoE: link up, DHCP (192.168.1.116), console on TCP 2218, mDNS answers (2026-12-03; Windows with NordVPN on didn't resolve `.local`, a direct mDNS query did)
- [ ] External status LED on P1-29 shows the expected patterns
- [x] J3 → USB-C lead made; C5 (Widscan58 `a9fff97`) enumerates on J3: `"c5":"usb_open"`, port 2217 listening
- [x] `rtt_check.py socket://192.168.1.116:2217`: 8 seats, round trip median 0.56 ms, 8-seat loop 14.5 ms, 0 errors; `rh_check.py`: 8 nodes in 0.7 s, 0 comm errors
- [ ] Find out why the P4 restarted when the C5 was plugged into J3 (5 V inrush?)
- [x] RotorHazard (`socket-serial-ports` branch) discovers the 8 seats through the bridge
- [x] RotorHazard recovery: C5 unplugged/replugged on J3, Ethernet pulled (P4 and C5 power off; back in ~30 s, mostly the 10 s retry cap, kept), RH restart
- [ ] RotorHazard laps with a VTX (gate passes)
- [x] PoE: P4 powered from the switch with the C5 attached

## 2. FPVGate C5MK over LINK USB ([docs/FPVGateC5MK.md](docs/FPVGateC5MK.md))

- [x] Flash C5MK ≥ 1.2.2 on a XIAO C5, set gain on a PC
- [x] RotorHazard through the bridge with C5MK: 8 seats, live RSSI on all
- [x] `rtt_check.py` with C5MK 1.3.0: round trip median 0.99 ms, 8-seat loop 23.8 ms, 0 errors (C5MK reads USB once per ~0.92 ms scan cycle)
- [ ] C5MK: calibration and laps with a VTX
- [ ] Recovery: C5 reboot, pulled cable, RH restart (0x22 re-claims USB)
- [ ] Bridge console `C5 status` between sessions; RH takes the port back after
- [ ] Compare lap times through the bridge with C5MK on direct USB

## 3. C5MK UART patch (LINK UART)

- [ ] Check the XIAO C5's 5V pin vs USB VBUS (two 5 V sources when a PC is plugged in)
- [ ] Design: 0x22 claims the link UART for RotorHazard; RotorHazard bytes serviced between pilot visits (not once per scan cycle); presence reply for the bridge probe; USB console/flashing while RH holds the UART
- [ ] Base the patch on C5MK 1.3.0+ (D6/D7 UART1 is now its standard wiring)
- [ ] Write the patch against C5MK's `multipilot/` (own folder, CC BY-NC-SA 4.0, or upstream)
- [ ] Host tests (C5MK's `test/run.sh`) and its RH integration test over the UART path
- [ ] On hardware: P4 `LINK UART 22 23 921600` ↔ XIAO D6/D7 (C5MK 1.3.0 `c5mkaio`); RotorHazard checks as in 2; `rtt_check.py` against the USB figures (0.99 ms, 23.8 ms)
- [ ] Flash a new C5MK build over the C5's USB while the gate stays wired and running

## 4. Tidy-up

- [ ] Firmware-neutral names (hostname, mDNS service, `INFO`) before more gates are set up
- [ ] Manual: P4-ETH and C5MK sections; refresh the hardware timings in `docs/RotorHazard-socket-PR.md`
- [ ] RotorHazard PR follow-up: S32_BPill flash update must not target `socket://` ports
- [ ] Datasheet PDFs: replace with links if the repo goes public
