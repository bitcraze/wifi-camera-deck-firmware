# WiFi scan

The client can let the camera deck scan for WiFi access points (APs) and read
the list of APs it found, through the [API Service](protocol/common/apiservice.md).

## Paths

| Path | Operation | Type | Meaning |
|---|---|---|---|
| `wifi.scan` | CMD | no argument, answers OK | Start a scan. `busy` if a scan is running, or if the WiFi cannot start one now, see [Known issue](#known-issue-scan-start-rejected-during-a-join). |
| `wifi.scan_state` | GET, NOTIFY | u8 | 0 idle, 1 scanning, 2 done, 3 failed |
| `wifi.scan_count` | GET | u8 | Number of APs found by the last scan, 0 unless the scan is done |
| `wifi.scan_result` | CMD | u8 index, answers bytes | One AP of the last scan, see below |

`wifi.scan_result` answers `command_rejected` when no scan is done, and
`invalid_value` when the index is not below `wifi.scan_count`.

## Flow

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

## Known issue: scan start rejected during a join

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

## Result encoding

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

## Example

`cf.wifi.scan()` in crazyflie-lib-python runs the flow and returns the APs.
[`examples/apiservice/wifi_scan.py`](https://github.com/bitcraze/crazyflie-lib-python/tree/master/examples/apiservice/wifi_scan.py)
uses it and prints them.

The WiFi of the deck scans worse while the Crazyflie is connected over the
Crazyradio, since both use the 2.4 GHz band: on hardware, with the radio on
channel 57 (2457 MHz) and the network on WiFi channel 8, a scan found 0 or 1
APs over the radio, and 3 to 5 over USB. See also
[WiFi connection](wifi-connection.md) for joining a network.
