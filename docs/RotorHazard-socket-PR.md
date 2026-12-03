## Network nodes: `socket://` serial ports

Lets a node be connected over the network through a TCP serial bridge, such as ser2net, an ESP32 Ethernet-to-serial bridge or a script on another computer. Enter the port as `socket://host:port`, in Advanced Settings → Serial Ports or in `SERIAL_PORTS` in `config.json`. The server then talks to the node with the normal node protocol, exactly as it does over USB. The node firmware needs no changes.

### What it does

- **Opening:** URL ports are opened with pyserial's `serial_for_url`. Nagle's algorithm is turned off (`TCP_NODELAY`): the node protocol is many small request/reply exchanges, and Nagle together with delayed ACK would stall each of them by 40–200 ms. TCP keepalive is also turned on (Linux, Windows and macOS).
- **Discovery:** a network port counts as present only if a node answers `READ_REVISION_CODE` on it; a bridge that accepts connections with no node behind it doesn't count. One that doesn't answer at startup is retried (2 s, up to 10 s apart) and opened once it does. URL ports try one baud rate.
- **Detecting a lost connection:** a network node that stops answering without closing the connection (cable pulled, bridge powered off) is treated like an unplugged USB node. That takes 8 empty reads in a row *and* 2 s with no data. Requiring both means a node that just doesn't answer one command isn't mistaken for a lost connection. The existing reopen logic then reconnects and restores the node's frequencies and thresholds.
- **Reopening:** a background greenlet opens the port and checks that the node answers, outside the node I/O lock, so an absent host doesn't stall other nodes. Failed attempts back off from 2 s to 10 s. A lost network port keeps its seats when another port is opened.
- **Port listing:** List Ports shows configured network nodes, and whether they respond. An open network port is never probed, so single-client bridges keep their connection. `port_present` and the port-name normalisation handle URLs.
- **Docs:** a new "Network Nodes" section in `doc/USB Nodes.md`.

Serial ports behave exactly as before. Each change is behind a check for a URL port.

### Tests

**Unit tests:** `src/tests/test_socket_ports.py` (17 tests). They run against a fake node, a threaded TCP server that answers the node protocol (API level 36, 2 seats):

| Test | Checks |
|---|---|
| URL helpers | `socket://` parsing; serial port names are not URLs; unsupported URLs are skipped |
| Discover | Node found over TCP, with API level and seat count |
| Nodelay / reopen delay | `TCP_NODELAY` set on the socket; quick reopen delay used |
| Polling | Repeated lap-stats / extremum reads with good checksums |
| Unreachable | A dead address is skipped quickly at discovery |
| Silent far end | The connection stays open but no data comes back; the port is marked lost |
| Unanswered command | A node that ignores one command is *not* marked lost |
| Far-end restart | The fake node restarts; the server reconnects and restores its settings |
| Port info | `port_present` and List Ports for URL ports |
| Silent node, bridge up | Few reconnects, loss logged once, another node not held up |
| Node off at first | Counts as missing until it answers |
| Open port | Not probed by port status or List Ports; kept if the bridge refuses more connections; a closed connection is noticed |
| Reopen | Backoff; a slow connect doesn't stall another node; a port removed meanwhile stays closed |

- The tests pass with plain threads and with gevent monkey patching, as the server runs.
- They also pass after a rebase onto `main` (4.6.0-dev.2).
- The 52 existing server tests, `test_frequencies` and `test_Sensors` passed with the patch applied.
- The test module isn't named `*_node.py`, because the server loads modules with that suffix as node plugins.

**End to end, simulated:** this branch's node code → a Python TCP↔serial bridge → the fake node, on one PC.

- Discovery and polling worked through the bridge.
- `rh_check.py` (which runs this branch's own interface code) set frequencies and thresholds and polled with 0 comm errors in 252 reads.
- Stopping the fake node made the server mark the port lost. Starting it again made the server reconnect by itself and restore its settings.
- The bridge added about 0.04 ms per round trip.

**End to end, real hardware:**

- Setup: an ESP32-C5 node running RotorHazard's node protocol (API 36, 8 seats) on USB, a Python bridge serving it on TCP port 2217, and the server on the same Windows 11 PC with `socket://127.0.0.1:2217` as its serial port.
- The server discovered the node and timed normally over the network port.
- Measured through the bridge, 500 round trips and 50 polling loops:

| | min | median | p99 | max |
|---|---:|---:|---:|---:|
| `READ_REVISION_CODE` round trip | 0.10 ms | 0.13 ms | 0.21 ms | 0.24 ms |
| Polling loop, 8 seats (select + 3 reads per seat, 24 round trips) | 3.52 ms | 3.81 ms | 4.22 ms | 4.22 ms |

- 0 errors.
- The polling loop's worst case of 4.2 ms shows there are no Nagle stalls.

### Notes / limits

- Use a wired network. Each update needs many short exchanges, so Wi-Fi delay slows down every update.
- The bridge should forward bytes as soon as they arrive and set `TCP_NODELAY` on its side as well.
- All nodes still share the one global node I/O lock. That's fine for a few network nodes; a lock per port would be a separate change.
