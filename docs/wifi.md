# WiFi

The client sets the network that the camera deck joins, lets the deck join
and leave it, and lets it scan for WiFi access points (APs), through the
[API Service](protocol/common/apiservice.md).

In crazyflie-lib-python, `cf.wifi` runs these flows: `set_credentials()`,
`connect()`, `disconnect()`, `state()`, `ip_info()` and `scan()`.

## Connection

No credentials are built into the firmware: after power on the deck has no
network and does not join one. The credentials are kept in RAM only.

### Paths

| Path | Operation | Type | Meaning |
|---|---|---|---|
| `wifi.ssid` | GET, SET | bytes, 1 to 32 | Network to join. Empty until set. |
| `wifi.password` | SET | string, 0 or 8 to 63 | Passphrase, write-only. Empty for an open network. A 64 hex digit PSK is not accepted. |
| `wifi.connect` | CMD | no argument, answers OK | Join `wifi.ssid` with `wifi.password`, and keep rejoining after a loss |
| `wifi.disconnect` | CMD | no argument, answers OK | Leave the network and stop rejoining |
| `wifi.state` | GET, NOTIFY | u8 | 0 disconnected, 1 connecting, 2 connected, 3 got IP, 4 failed, trying to reconnect |
| `wifi.fail_reason` | GET, NOTIFY | u8 | Why the last join failed: 0 none, 1 AP not found, 2 authentication failed, 3 no IP address, 4 other |
| `wifi.ip` | GET | bytes, 4 | IPv4 address |
| `wifi.netmask` | GET | bytes, 4 | IPv4 netmask |
| `wifi.gateway` | GET | bytes, 4 | IPv4 gateway |
| `wifi.dns` | GET | bytes, 4 | IPv4 DNS server |

The SSID is bytes, like the SSID of a scan result, since an SSID is not
guaranteed to be UTF-8. Any network found by a scan can then be joined.

The address paths are in network byte order, the order of the dotted notation:
192.168.1.5 is `C0 A8 01 05`. They are 0.0.0.0 while the deck has no address.

`wifi.ssid` and `wifi.password` answer `invalid_value` for a value of the
wrong length. `wifi.connect` answers `command_rejected` when no SSID is set,
and `busy` while the WiFi has not started yet after power on.

### Flow

1. `SET wifi.ssid`, then `SET wifi.password`.
2. Turn on NOTIFY forwarding for the deck endpoint, if the Crazyflie supports
   it, and `CMD wifi.connect`. The deck answers OK once the join has started,
   sets `wifi.state` to 1 (connecting) and `wifi.fail_reason` to 0.
3. Wait for `wifi.state` 3 (got IP) or 4 (failed), from a NOTIFY or by
   polling, with a timeout. On failed, read `wifi.fail_reason`.
4. On failed or timeout, `CMD wifi.disconnect`, see below.
5. `CMD wifi.disconnect` leaves the network. `wifi.state` goes to 0.

`wifi.connect` while the deck is on a network, or joining one, leaves it and
joins the network that is set now.

The deck keeps rejoining after a failed join or a loss of the network, until
`wifi.disconnect`. `wifi.state` follows the SDK events, so it stays at failed
while the deck retries a join that fails. A wrong password is retried with
growing pauses, an AP that is not found about every 7 s. Failed means that the
last join attempt failed and that the deck is trying to reconnect; the deck
never stops trying on its own. This is why the client invokes
`wifi.disconnect` when it gives up.

### State machine

`wifi.state` changes on the commands `wifi.connect` and `wifi.disconnect`, on
the SDK events `CODE_WIFI_ON_*`, and when the DHCP timeout runs out. Between
`wifi.connect` and `wifi.disconnect` the join is active and the SDK rejoins on
its own (auto-reconnect). While no join is active, every event leaves the
state at disconnected.

The SDK events, `CODE_WIFI_ON_*` in `wifi_mgmr_ext.h` of the SDK.

| Event | Code | Sent by the SDK when |
|---|---|---|
| `CODE_WIFI_ON_INIT_DONE` | 1 | The WiFi firmware has started; the deck then initializes the WiFi manager |
| `CODE_WIFI_ON_MGMR_DONE` | 2 | The WiFi manager is ready; `wifi.connect` is accepted from then on |
| `CODE_WIFI_ON_CONNECTED` | 4 | The deck has joined the AP, before DHCP |
| `CODE_WIFI_ON_DISCONNECT` | 5 | A join failed, or the network was left, with a status code |
| `CODE_WIFI_ON_PRE_GOT_IP` | 6 | Before an IPv4 address is set (TBC) |
| `CODE_WIFI_ON_GOT_IP` | 7 | DHCP gave an IPv4 address |
| `CODE_WIFI_ON_CONNECTING` | 8 | A join attempt starts, also a rejoin by auto-reconnect (TBC) |
| `CODE_WIFI_ON_SCAN_DONE` | 9 | A scan started by `wifi.scan` is done |
| `CODE_WIFI_ON_SCAN_DONE_ONJOIN` | 10 | The scan of a join is done |
| `CODE_WIFI_ON_AP_STARTED` | 11 | Access point mode started (TBC) |
| `CODE_WIFI_ON_AP_STOPPED` | 12 | Access point mode stopped (TBC) |
| `CODE_WIFI_ON_PROV_SSID` | 13 | Provisioning: SSID received (TBC) |
| `CODE_WIFI_ON_PROV_BSSID` | 14 | Provisioning: BSSID received (TBC) |
| `CODE_WIFI_ON_PROV_PASSWD` | 15 | Provisioning: password received (TBC) |
| `CODE_WIFI_ON_PROV_CONNECT` | 16 | Provisioning: connect requested (TBC) |
| `CODE_WIFI_ON_PROV_DISCONNECT` | 17 | Provisioning: disconnect requested (TBC) |
| `CODE_WIFI_ON_PROV_SCAN_START` | 18 | Provisioning: scan requested (TBC) |
| `CODE_WIFI_ON_PROV_STATE_GET` | 19 | Provisioning: state requested (TBC) |
| `CODE_WIFI_ON_MGMR_DENOISE` | 20 | WiFi manager denoise (TBC) |
| `CODE_WIFI_ON_AP_STA_ADD` | 21 | Access point mode: a station joined (TBC) |
| `CODE_WIFI_ON_AP_STA_DEL` | 22 | Access point mode: a station left (TBC) |
| `CODE_WIFI_ON_EMERGENCY_MAC` | 23 | Emergency MAC recovery (TBC) |
| `CODE_WIFI_ON_EXIT_PS` | 24 | Power save left (TBC) |
| `CODE_WIFI_ON_GOT_IP6` | 25 | An IPv6 address was set |
| `CODE_WIFI_ON_LOST_IP` | 26 | The IPv4 address was lost, still joined |
| `CODE_WIFI_ON_LOST_IP6` | 27 | An IPv6 address was lost |

TBC: not confirmed in the SDK sources, the WiFi manager is a prebuilt library.
The code 3 is not defined. 

```mermaid
stateDiagram-v2
    state "0 disconnected" as DISCONNECTED
    state "1 connecting" as CONNECTING
    state "2 connected" as CONNECTED
    state "3 got IP" as GOT_IP
    state "4 failed, trying to reconnect" as FAILED

    [*] --> DISCONNECTED
    DISCONNECTED --> CONNECTING: wifi.connect

    state "Join active, auto-reconnect" as ACTIVE {
        CONNECTING --> CONNECTED: ON_CONNECTED
        CONNECTING --> FAILED: ON_DISCONNECT
        CONNECTED --> GOT_IP: ON_GOT_IP
        CONNECTED --> FAILED: ON_DISCONNECT, or no IP within 15 s
        GOT_IP --> CONNECTED: ON_LOST_IP
        GOT_IP --> FAILED: ON_DISCONNECT
        FAILED --> CONNECTED: ON_CONNECTED
        FAILED --> GOT_IP: ON_GOT_IP (late address)
    }

    ACTIVE --> CONNECTING: wifi.connect (join the new network)
    ACTIVE --> DISCONNECTED: wifi.disconnect
```

- `ON_DISCONNECT` with the status code 19 or 20 is a disconnect that the deck
  asked for, and is ignored while a join is active. It comes from
  `wifi.connect` leaving the previous network, while the state already is
  connecting for the new one.
- The DHCP timeout starts on `ON_CONNECTED` and `ON_LOST_IP`, and is stopped
  when the state leaves connected.
- An address that arrives after the DHCP timeout moves the state from failed
  to got IP, and sets `wifi.fail_reason` back to 0.
- `wifi.fail_reason` is set on the transitions to failed, and cleared by
  `wifi.connect` and `ON_GOT_IP`. It is kept through a rejoin, until one of
  those.

### Fail reasons

`wifi.fail_reason` is set before `wifi.state` goes to 4. The deck takes it from
the SDK status code of the disconnect (`wifi_mgmr_sta_info_status_code_get()`,
the `WLAN_FW_*` codes of `qcc74x_fw_api.h`):

| `fail_reason` | Status codes |
|---|---|
| 1 AP not found | 12 `SCAN_NO_BSSID_AND_CHANNEL` |
| 2 authentication failed | 7 `DEAUTH_BY_AP_WHEN_CONNECTION` before the join completed, 2, 8 and 17 |
| 3 no IP address | Connected, but no IP address from DHCP within 15 s |
| 4 other | Any other code |

## Scan

The client can let the deck scan for APs and read the list of APs it found.

### Paths

| Path | Operation | Type | Meaning |
|---|---|---|---|
| `wifi.scan` | CMD | no argument, answers OK | Start a scan. `busy` if a scan is running, or if the WiFi cannot start one now, see [Known issue](#known-issue-scan-start-rejected-during-a-join). |
| `wifi.scan_state` | GET, NOTIFY | u8 | 0 idle, 1 scanning, 2 done, 3 failed |
| `wifi.scan_count` | GET | u8 | Number of APs found by the last scan, 0 unless the scan is done |
| `wifi.scan_result` | CMD | u8 index, answers bytes | One AP of the last scan, see below |

`wifi.scan_result` answers `command_rejected` when no scan is done, and
`invalid_value` when the index is not below `wifi.scan_count`.

### Flow

1. Turn on NOTIFY forwarding for the deck endpoint, if the Crazyflie supports
   it.
2. `CMD wifi.scan`. Send it again, after a short delay, while it answers
   `busy`.
3. Wait for a NOTIFY of `wifi.scan_state` that is not 1 (scanning). Poll
   `wifi.scan_state` as well, since a NOTIFY may be lost.
4. `GET wifi.scan_count`, then `CMD wifi.scan_result` with each index.

The deck keeps the list of the last scan until a new scan is started, so the
list does not change while the client reads it. Only APs seen during the last
scan are in the list, at most 50. Hidden networks are included, with an empty
SSID.

A scan that has not finished after 10 seconds is considered lost, and a new
scan may then be started.

A scan is allowed while the deck is connected. The radio then leaves the
channel of the network for a while, which may delay the camera stream.

### Known issue: scan start rejected during a join

While the deck is joining a network, after `wifi.connect` and until
`wifi.disconnect`, auto-reconnect keeps trying to join it, and the WiFi supplicant then scans for that SSID about
once a second. Each such scan takes up to a few seconds when the network is
not in range. The SDK rejects `wifi_mgmr_sta_scan()` while one of them runs,
and `wifi.scan` then answers `busy` with the detail `WiFi busy, try again`.
On hardware, with a configured network that was not in range, 4 of 17 scan
starts were rejected this way; three of them were retries, one second apart,
during the same join scan of about 2.5 s. The other direction also happens: a join scan that
starts during a `wifi.scan` fails (`CTRL-EVENT-SCAN-FAILED`) and is retried by
the supplicant.

The current handling is that the client sends `wifi.scan` again while it
answers `busy`, as `cf.wifi.scan()` in cflib does.

Alternatives, not implemented:

- Pause auto-reconnect while scanning: stop it, and abort a pending join, when
  `wifi.scan` arrives, and restore it when the scan is done. This avoids the
  clash, but interferes with the connection handling, and a join in progress
  is lost.
- Retry in the deck: let the deck retry `wifi_mgmr_sta_scan()` for a while
  before it answers, or keep the request pending and start the scan when the
  join scan is done. This hides the clash from the client, but blocks the API
  Service task or needs a pending state in the deck.
- Use the scan results of the join: the supplicant's own scans only look for
  the configured SSID, so they do not give a full list. Not usable as is.

### Result encoding

```text
ssid_len:u8   0..32, 0 for a hidden network
ssid:ssid_len bytes, not NUL-terminated, not necessarily UTF-8
rssi:i8       dBm
channel:u8
auth:u8       0 open, 1 WEP, 2 WPA-PSK, 3 WPA2-PSK, 4 WPA/WPA2-PSK,
              5 WPA-Enterprise, 6 WPA3-SAE, 7 WPA2-PSK/WPA3-SAE, 0xff unknown
bssid:6 bytes
```

At most 42 bytes, so that the VALUE response fits in a 64-byte API Service
message, which leaves room below the 85-byte Link MTU.

### Example

`cf.wifi.scan()` in crazyflie-lib-python runs the flow and returns the APs.
[`examples/apiservice/wifi_scan.py`](https://github.com/bitcraze/crazyflie-lib-python/tree/master/examples/apiservice/wifi_scan.py)
uses it and prints them.

The WiFi of the deck scans worse while the Crazyflie is connected over the
Crazyradio, since both use the 2.4 GHz band: on hardware, with the radio on
channel 57 (2457 MHz) and the network on WiFi channel 8, a scan found 0 or 1
APs over the radio, and 3 to 5 over USB.

## Implementation

- `src/wifi/wifi_conn.c`: the credentials, the state and the fail reason,
  free of SDK dependencies. Host tested by `tests/wifi/test_wifi_conn.c`, run
  with `just test-wifi`.
- `src/wifi/wifi.c`: the SDK calls, and the SDK events. The SDK calls
  `wifi_event_handler()` in the timer task with the scheduler suspended, so the
  handler reads the status code and queues the state update, without
  blocking, to the WiFi event task (`wifi_evt`), where it may take the lock.
  The task also collects the scan results and handles the DHCP timeout,
  whose timer only queues it. It sleeps on the queue between events, at a
  priority below the SDK's WiFi task, so that the work stays out of the timer
  task, which runs above all other tasks.
- `src/wifi/wifi_api.c`: the paths.

The join uses a full scan (`scan_mode` 1), so that the AP with the best signal
is picked, DHCP, and the country code of the board file.
