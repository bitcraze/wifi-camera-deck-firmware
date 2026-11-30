# WiFi connection

The client sets the network that the camera deck joins, and lets the deck
join and leave it, through the [API Service](protocol/common/apiservice.md).
No credentials are built into the firmware: after power on the deck has no
network and does not join one. The credentials are kept in RAM only.

In crazyflie-lib-python, `cf.wifi` runs these flows: `set_credentials()`,
`connect()`, `disconnect()`, `state()` and `ip_info()`. Scanning for networks
is described in [WiFi scan](wifi-scan.md).

## Paths

| Path | Operation | Type | Meaning |
|---|---|---|---|
| `wifi.ssid` | GET, SET | bytes, 1 to 32 | Network to join. Empty until set. |
| `wifi.password` | SET | string, 0 or 8 to 63 | Passphrase, write-only. Empty for an open network. A 64 hex digit PSK is not accepted. |
| `wifi.connect` | CMD | no argument, answers OK | Join `wifi.ssid` with `wifi.password`, and keep rejoining after a loss |
| `wifi.disconnect` | CMD | no argument, answers OK | Leave the network and stop rejoining |
| `wifi.state` | GET, NOTIFY | u8 | 0 disconnected, 1 connecting, 2 connected, 3 got IP, 4 failed |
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

## Flow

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
`wifi.disconnect`. `wifi.state` follows the SDK events, so it goes between
connecting and failed while the join fails. A wrong password is retried with
growing pauses, an AP that is not found about every 7 s. Failed therefore does
not mean that the deck has stopped trying, which is why the client invokes
`wifi.disconnect` when it gives up.

## Fail reasons

`wifi.fail_reason` is set before `wifi.state` goes to 4. The deck takes it from
the SDK status code of the disconnect (`wifi_mgmr_sta_info_status_code_get()`,
the `WLAN_FW_*` codes of `qcc74x_fw_api.h`):

| `fail_reason` | Status codes |
|---|---|
| 1 AP not found | 12 `SCAN_NO_BSSID_AND_CHANNEL` |
| 2 authentication failed | 7 `DEAUTH_BY_AP_WHEN_CONNECTION` before the join completed, 2, 8 and 17 |
| 3 no IP address | Connected, but no IP address from DHCP within 15 s |
| 4 other | Any other code |

The codes 19 and 20 are a disconnect that the deck asked for, for example when
it leaves one network for another, and are not a failure.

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
