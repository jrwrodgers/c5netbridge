#!/usr/bin/env python3
"""Build, flash and check the bridge firmware on a Waveshare ESP32-P4-ETH.

  python tools/p4fw.py              build, flash, then check (the usual loop)
  python tools/p4fw.py build        compile only
  python tools/p4fw.py flash        flash (builds first if the source changed)
  python tools/p4fw.py check        ask the running P4 for INFO / STATUS? over USB
  python tools/p4fw.py check --host 192.168.1.116   ... or over TCP 2218
  python tools/p4fw.py monitor      serial console (Ctrl+C to leave)
  python tools/p4fw.py ports        list serial ports, the P4's CH343P marked

The P4's USB-C is a CH343P (VID 1A86) on UART0 with automatic reset, so no
BOOT/RESET buttons are needed. The port is found by itself; give --port COMx
if more than one CH343 is plugged in. Needs PlatformIO (found on PATH or in
~/.platformio/penv) and pyserial (the script re-runs itself with PlatformIO's
Python if this one lacks it).

GPL-3.0-or-later.
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BRIDGE = os.path.join(ROOT, "bridge")
ENV = "esp32p4eth"
BUILD = os.path.join(BRIDGE, ".pio", "build", ENV)
CH343_VID = 0x1A86
PENV = os.path.join(os.path.expanduser("~"), ".platformio", "penv",
                    "Scripts" if os.name == "nt" else "bin")


def find_pio():
    exe = shutil.which("pio") or shutil.which("platformio")
    if exe:
        return exe
    cand = os.path.join(PENV, "pio.exe" if os.name == "nt" else "pio")
    if os.path.isfile(cand):
        return cand
    sys.exit("PlatformIO not found: install it, or put pio on PATH")


def ensure_pyserial():
    try:
        import serial  # noqa: F401
        return
    except ImportError:
        pass
    py = os.path.join(PENV, "python.exe" if os.name == "nt" else "python")
    if os.path.isfile(py) and os.path.abspath(sys.executable) != os.path.abspath(py):
        sys.exit(subprocess.call([py, os.path.abspath(__file__)] + sys.argv[1:]))
    sys.exit("pyserial missing: pip install pyserial")


def utf8_env():
    """esptool 5 draws its progress bar with box characters. On Windows,
    with its output going to a pipe, Python falls back to the ANSI codepage
    and esptool dies partway through a flash (a board left half written)."""
    env = dict(os.environ)
    env["PYTHONIOENCODING"] = "utf-8"
    env["PYTHONUTF8"] = "1"
    return env


def esptool_flash(port):
    """Flash the images already built, without PlatformIO: its `-t nobuild`
    leaves the addresses out of esptool's write-flash."""
    build = os.path.join(BRIDGE, ".pio", "build", ENV)
    images = [("0x2000", "bootloader.bin"), ("0x8000", "partitions.bin"), ("0x10000", "firmware.bin")]
    for _, name in images:
        if not os.path.exists(os.path.join(build, name)):
            sys.exit("%s not built yet: run without --no-build" % name)
    exe = os.path.join(os.path.dirname(find_pio()), "esptool" + (".exe" if os.name == "nt" else ""))
    cmd = [exe] if os.path.exists(exe) else [sys.executable, "-m", "esptool"]
    cmd += ["--chip", "esp32p4", "--port", port, "--baud", "921600", "--before", "default-reset",
            "--after", "hard-reset", "write-flash", "-z"]
    for addr, name in images:
        cmd += [addr, name]
    print("$", " ".join(cmd), flush=True)
    rc = subprocess.call(cmd, cwd=build, env=utf8_env())
    if rc:
        sys.exit("esptool failed (exit %d)" % rc)


def pio(*args):
    cmd = [find_pio(), "run", "-e", ENV] + list(args)
    print("$", " ".join(cmd), flush=True)
    t = time.time()
    rc = subprocess.call(cmd, cwd=BRIDGE, env=utf8_env())
    print("(%.0f s)" % (time.time() - t))
    if rc:
        sys.exit("pio failed (exit %d)" % rc)


def built_version():
    try:
        with open(os.path.join(BUILD, "project_description.json")) as fp:
            return json.load(fp).get("project_version")
    except (OSError, ValueError):
        return None


def find_port(port):
    if port:
        return port
    from serial.tools import list_ports
    p4 = [p.device for p in list_ports.comports() if p.vid == CH343_VID]
    if len(p4) == 1:
        return p4[0]
    if not p4:
        sys.exit("No CH343 port found: is the P4's USB-C plugged into this PC? "
                 "(python tools/p4fw.py ports)")
    sys.exit("Several CH343 ports (%s): pick one with --port" % ", ".join(p4))


def open_port(port):
    import serial
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 0.1
    # DTR/RTS stay off: the CH343P's auto-reset circuit would reset the P4,
    # and DTR alone pulls GPIO35 (Ethernet TXD1) low.
    s.dtr = s.rts = False
    s.open()
    return s


def ask(send, recv, cmd, prefix, wait=2.0):
    """Send one console line, return the first reply line starting with prefix."""
    send((cmd + "\n").encode())
    buf, end = b"", time.time() + wait
    while time.time() < end:
        buf += recv()
        for line in buf.decode("utf-8", "replace").splitlines():
            if line.startswith(prefix + " "):
                return line[len(prefix) + 1:]
    return None


def check(args):
    want = built_version()
    if args.host:
        try:
            s = socket.create_connection((args.host, 2218), timeout=3)
        except OSError as e:
            sys.exit("Can't reach %s:2218 (%s): powered, cabled, right IP?" % (args.host, e))
        s.settimeout(0.2)

        def recv():
            try:
                return s.recv(4096)
            except socket.timeout:
                return b""
        send, where = s.sendall, "%s:2218" % args.host
    else:
        ser = open_port(find_port(args.port))
        send, recv, where = ser.write, (lambda: ser.read(4096)), ser.port
    print("Checking the bridge on", where)

    info = None
    for _ in range(int(args.wait)):  # the P4 may still be booting after a flash
        info = ask(send, recv, "INFO", "INFO", 1.0)
        if info:
            break
    if not info:
        sys.exit("No INFO reply from %s" % where)
    print("INFO  ", info)

    st, end = None, time.time() + args.wait
    while time.time() < end:  # wait for Ethernet to get an address
        raw = ask(send, recv, "STATUS?", "STATUS", 1.5)
        if raw:
            try:
                st = json.loads(raw)
            except ValueError:
                st = None
            if st and st.get("ip") not in (None, "", "0.0.0.0"):
                break
        time.sleep(1)
    ok = True
    if st:
        print("eth %s  ip %s  host %s  link %s  c5 %s  uptime %s s" % (
            st.get("eth"), st.get("ip"), st.get("hostname"), st.get("link"),
            st.get("c5"), st.get("uptime_s")))
        have = st.get("version")
        if want and have != want:
            print("VERSION MISMATCH: the P4 runs %s, the last build is %s" % (have, want))
            ok = False
        elif want:
            print("version %s matches the last build" % have)
        if st.get("ip") in (None, "", "0.0.0.0"):
            print("No IP yet: Ethernet cable / DHCP?")
            ok = False
    else:
        print("No STATUS? reply")
        ok = False
    if not ok:
        sys.exit(1)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("step", nargs="?", default="all",
                    choices=["all", "build", "flash", "check", "monitor", "ports"])
    ap.add_argument("--port", help="the P4's serial port (default: the only CH343)")
    ap.add_argument("--host", help="check over TCP 2218 at this address instead of USB")
    ap.add_argument("--no-build", action="store_true",
                    help="flash the last build as it is")
    ap.add_argument("--wait", type=float, default=20,
                    help="seconds to wait for the P4 to answer and get an IP (default 20)")
    args = ap.parse_args()

    if args.step == "build":
        pio()
        print("Built", built_version())
        return
    if args.step == "ports":
        ensure_pyserial()
        from serial.tools import list_ports
        for p in list_ports.comports():
            mark = "  <- ESP32-P4-ETH (CH343P)" if p.vid == CH343_VID else ""
            print("%-8s %s%s" % (p.device, p.description, mark))
        return
    if args.step == "check" and args.host:
        check(args)
        return

    ensure_pyserial()
    if args.step == "monitor":
        port = find_port(args.port)
        # platformio.ini keeps DTR/RTS off for the monitor too.
        sys.exit(subprocess.call(
            [find_pio(), "device", "monitor", "-e", ENV, "-p", port], cwd=BRIDGE))
    if args.step in ("all", "flash"):
        port = find_port(args.port)
        if args.no_build:
            esptool_flash(port)
        else:
            pio("-t", "upload", "--upload-port", port)
        print("Flashed", built_version(), "to", port)
        args.port = port
        if args.step == "flash":
            return
        time.sleep(1)
    check(args)


if __name__ == "__main__":
    main()
