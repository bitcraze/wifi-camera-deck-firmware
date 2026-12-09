# WiFi

The deck implements the [`bitcraze.wifi`][contract] contract, version 0.1, at
the namespace `wifi` of its endpoint `deck:bcCam`, through the
[API Service](protocol/common/apiservice.md). The contract defines the paths,
the states and the flows: the deck joins a network as a station, or runs an
access point (AP) that other devices join. The address of the deck on the
network belongs to [`bitcraze.network`](network.md).

This page covers what the contract leaves to the device, and how the firmware
implements it.

The deck declares the contract in `meta` with the trusted-write flag
(`APISERVICE_CONTRACT` in `src/wifi/wifi_api.c`): the Crazyflie serves `SET`
and `CMD` under `wifi` only over a trusted link (USB), and refuses them over
the radio with `access_denied`. `GET` works over any link.

[contract]: https://github.com/bitcraze/crazyflie-firmware/blob/master/docs/functional-areas/apiservice-contracts/wifi.md

## Settings

No network is built into the firmware: after power on the radio is idle and
the deck is on no network. The Crazyflie replays the settings from its API
storage each time the deck comes up. The deck keeps them in RAM only.

The endpoint's `max_request` is 85 bytes, above the 81 bytes the contract
needs for `SET wifi.password` with a 63-byte passphrase.

## Country

`wifi.country` takes the codes of the contract, which are the codes of the
WiFi manager of the SDK (`country_list` in `libqcc74x_fhost.a`): the SDK
gives each the same channels as the contract. The SDK takes any code and
gives 11 channels to one it does not know, so the deck checks the code
against its own copy of the list, `src/wifi/wifi_country.c`.

- After boot `wifi.country` is `WW`. The SDK starts with the code of the
  board file ("US", `info.brd.country_code` in
  `bsp/camera_deck/config/*.dts`), with the same channels, 1 to 11; the deck
  gives it `WW` at the first `wifi.connect` or `wifi.scan`.
- The deck gives the SDK the stored country
  (`wifi_mgmr_set_country_code()`) at `wifi.connect`, after the old link is
  stopped and before the new one starts, and at `wifi.scan` while the link
  is idle; only when it differs from the SDK's. If the SDK refuses it, a
  station `wifi.connect` answers `internal_error` and the link stays idle; an
  AP fails with `fail_reason` 3 (ap_start), as for a refused AP start.
  `wifi.scan` answers `internal_error`.
- The country only sets the channels: of the scans, of the joins, and that
  the AP may use. The transmit power does not depend on it: the SDK limits
  the power per country only with a regulatory database
  (`wireless_regdb_init()`), which the board does not install, so the power
  tables of the board file apply in every country.
- 802.11d is off: the WiFi manager of the SDK would otherwise take the
  country that the AP joined sends in its beacons, while joined, in place of
  `wifi.country` (`ieee80211d_enable`, on after `wifi_mgmr_init()`, which the
  deck clears at `CODE_WIFI_ON_MGMR_DONE`).

## Station

- A join scans all channels and picks the AP with the best signal
  (`scan_mode` 1 of the SDK).
- Protected management frames (PMF, 802.11w) are optional (`pmf_cfg` 1 of
  the SDK, `ieee80211w=1` of wpa_supplicant). A network in WPA2/WPA3
  transition mode may let the join use WPA3-SAE, which needs them: without
  them the AP refused the association (status code 5) on hardware.
- The deck keeps joining again until `wifi.disconnect`: a wrong password is
  retried with growing pauses, an AP that is not found about every 7 s.
  On hardware the deck rejoined by itself after a wrong password was fixed
  on the AP, after AP outages of 5 to 90 s, and when the AP appeared after
  the join had started.
- The station keep-alive is 5 s, see [Short AP restarts](#short-ap-restarts).
- `wifi.rssi` is the signal of the last beacon of the AP joined.

## Access point

- `wifi.ap_channel` must be one of the channels of `wifi.country`.
  `wifi.connect` answers `command_rejected` with the detail `AP channel not
  allowed in this country` otherwise.
- The SDK takes the SSID of an AP as a C string: `wifi.connect` answers
  `command_rejected` for an AP SSID with a NUL byte.
- The AP is open with an empty password, WPA2-PSK otherwise. It takes at most
  4 stations, the limit of the SDK (`CFG_STA_MAX`).
- If the SDK refuses to start the AP, `wifi.connect` still answers `OK`, and
  `wifi.state` goes to failed with `wifi.fail_reason` 3 (ap_start).
- The deck does not use the SDK's DHCP server: the network module sets the
  address of the AP and runs its own, see [Network](network.md).

## State

`wifi.state` follows the SDK events, `CODE_WIFI_ON_*` in `wifi_mgmr_ext.h`
of the SDK:

| Event | Code | Mode | Effect |
|---|---|---|---|
| `CODE_WIFI_ON_MGMR_DONE` | 2 | | The WiFi manager is ready; `wifi.connect` is accepted from then on, `busy` before |
| `CODE_WIFI_ON_CONNECTED` | 4 | station | connected |
| `CODE_WIFI_ON_DISCONNECT` | 5 | station | failed, with a status code, see [Fail reasons](#fail-reasons) |
| `CODE_WIFI_ON_GOT_IP` | 7 | station | Passed to the network module |
| `CODE_WIFI_ON_CONNECTING` | 8 | station | connecting; a rejoin after a failure stays failed |
| `CODE_WIFI_ON_SCAN_DONE` | 9 | | A scan started by `wifi.scan` is done |
| `CODE_WIFI_ON_AP_STARTED` | 11 | AP | connected |
| `CODE_WIFI_ON_AP_STOPPED` | 12 | AP | failed, unless the deck stopped the AP itself |
| `CODE_WIFI_ON_AP_STA_ADD` | 21 | AP | `wifi.ap_clients` up by one |
| `CODE_WIFI_ON_AP_STA_DEL` | 22 | AP | `wifi.ap_clients` down by one |
| `CODE_WIFI_ON_LOST_IP` | 26 | station | Passed to the network module |

Events of the other mode, and events while the link is idle, do not change
the state. The other codes are not used. The WiFi manager is a prebuilt
library, so the events are known from its header and from tests on hardware.

```mermaid
stateDiagram-v2
    state "0 idle" as IDLE
    state "1 connecting" as CONNECTING
    state "2 connected" as CONNECTED
    state "3 failed" as FAILED

    [*] --> IDLE
    IDLE --> CONNECTING: wifi.connect

    state "Link active" as ACTIVE {
        CONNECTING --> CONNECTED: ON_CONNECTED, ON_AP_STARTED
        CONNECTING --> FAILED: ON_DISCONNECT, ON_AP_STOPPED, AP start refused
        CONNECTED --> FAILED: ON_DISCONNECT, ON_AP_STOPPED
        FAILED --> CONNECTED: ON_CONNECTED (station)
    }

    ACTIVE --> CONNECTING: wifi.connect (apply the settings again)
    ACTIVE --> IDLE: wifi.disconnect
```

- Station: failed means that the last join failed and that the deck keeps
  trying. A rejoin (`ON_CONNECTING`) leaves the state at failed, until the
  join succeeds (`ON_CONNECTED`). A new failure updates `wifi.fail_reason`.
- The first `ON_DISCONNECT` after the deck leaves a network, on
  `wifi.disconnect` or on a `wifi.connect` that restarts the link, does not
  change the state, whatever its status code. It is forgotten when the next
  join starts (`ON_CONNECTING`).
- Any other `ON_DISCONNECT` is a failure, including the status codes 19 and
  20 (`WLAN_FW_DISCONNECT_BY_USER_*`): the WiFi stack gives them to every
  disconnect it makes while joined, also the ones the deck did not ask for,
  such as after an SA Query that the AP does not answer (see
  [Short AP restarts](#short-ap-restarts)).
- `ON_AP_STOPPED` after the deck stopped the AP, on `wifi.disconnect` or on a
  `wifi.connect` that restarts the link, does not change the state either.
  The event may come after the new link has started. Stops asked for that
  gave no event are forgotten when a station link starts.
- The SDK events do not say which link they belong to. An event of the old
  link that is still queued when `wifi.connect` restarts the link applies to
  the new one. For example an old `ON_AP_STARTED` can bring the network up
  a little early, or an old `ON_DISCONNECT` can use up the expected one, so
  that the leave shows the new link as failed until it joins. This needs
  `wifi.connect` within milliseconds of a link event, and clears itself with
  the next events of the new link.
- The network module follows the link: it is brought up when the state enters
  connected, and down when it leaves it.
- `wifi.fail_reason` is set before the state goes to failed, and set back to
  0 by `wifi.connect` and by a join after a failure.

## Fail reasons

In station mode the deck takes the fail reason from the SDK status code of
the disconnect (`wifi_mgmr_sta_info_status_code_get()`, the `WLAN_FW_*`
codes of `qcc74x_fw_api.h`):

| `fail_reason` | Station: status codes |
|---|---|
| 1 not_found | 12 `SCAN_NO_BSSID_AND_CHANNEL` |
| 2 auth | 7 `DEAUTH_BY_AP_WHEN_CONNECTION` before the join completed, 2, 8 and 17 |
| 4 other | Any other code, also 7 after the join completed and 19 or 20 |

In AP mode: 3 (ap_start) when the SDK refuses the start or the AP stops
before it has started, 4 (other) when it stops later.

## Scan

- The list keeps at most 50 APs. A scan that has not finished after 10 s is
  considered lost, and a new one may then be started.
- The deck scans worse while the Crazyflie talks over the Crazyradio, since
  both use the 2.4 GHz band: on hardware, with the radio on channel 57
  (2457 MHz) and the network on WiFi channel 8, a scan found 0 or 1 APs over
  the radio, and 3 to 5 over USB.
- `cf.wifi.scan()` in crazyflie-lib-python runs the flow;
  [`examples/apiservice/wifi_scan.py`](https://github.com/bitcraze/crazyflie-lib-python/tree/master/examples/apiservice/wifi_scan.py)
  prints the APs.

### Known issue: scan start refused during a join

While a station link is active, the WiFi supplicant scans for the network to
join about once a second while it is not in range. Each such scan takes up to
a few seconds. The SDK refuses `wifi_mgmr_sta_scan()` while one of them runs,
and `wifi.scan` then answers `busy` with the detail `WiFi busy, try again`.
On hardware, with a network that was not in range, 4 of 17 scan starts were
refused this way; three of them were retries, one second apart, during the
same join scan of about 2.5 s. The other direction also happens: a join scan
that starts during a `wifi.scan` fails (`CTRL-EVENT-SCAN-FAILED`) and is
retried by the supplicant.

The contract lets the device answer `busy` here, and the client sends
`wifi.scan` again, as `cf.wifi.scan()` does.

Alternatives, not implemented:

- Pause the rejoin while scanning: stop it, and abort a pending join, when
  `wifi.scan` arrives, and restore it when the scan is done. This avoids the
  clash, but interferes with the link handling, and a join in progress is
  lost.
- Retry in the deck: let the deck retry `wifi_mgmr_sta_scan()` for a while
  before it answers, or keep the request pending and start the scan when the
  join scan is done. This hides the clash from the client, but blocks the API
  Service task or needs a pending state in the deck.
- Use the scan results of the join: the supplicant's own scans only look for
  the configured SSID, so they do not give a full list.

## Short AP restarts

With protected management frames, which the deck uses whenever the AP
offers them, a station ignores an unprotected deauthentication. When an AP
restarts it has forgotten the deck, and nothing tells the deck at once:

- The AP's goodbye when it stopped did not reach the deck on hardware, with
  an ESP32-C5 AP in WPA2 (on an open AP it did, and the deck rejoined at
  once).
- An AP that is back within the beacon loss time, about 10 s, keeps the
  link looking alive: the deck still sees its beacons.

The deck finds out at its next frame to the AP: the restarted AP answers it
with an unprotected deauthentication, the WiFi stack checks the link with
an SA Query (802.11w), which the AP cannot answer, and leaves after about
1 s with the status code 19. The deck then fails with `fail_reason` 4 and
joins again.

So that an idle deck sends frames, the station keep-alive of the SDK is set
to 5 s (`wifi_mgmr_sta_keepalive_time_set()`). On hardware, after a 2 s
restart of the AP, the deck failed 3 to 4 s after the AP was back and was
connected again with its address 3 s later. Without the keep-alive, it
still showed connected after 40 s with no link, and found out when its
DHCP lease ran out. An AP that is down for longer than the beacon loss time
is lost after about 10 s, with or without PMF.

## Implementation

- `src/wifi/wifi_conn.c`: the settings, the link state, the fail reason and
  the AP station count, and the SDK calls that start and stop the link and
  set the country. The
  state logic is free of SDK dependencies; the whole unit is host tested by
  `tests/wifi/test_wifi_conn.c` with fakes of the SDK, run with
  `just test-wifi`.
- `src/wifi/wifi_scan.c`: the scan list, host tested by
  `tests/wifi/test_wifi_scan.c`.
- `src/wifi/wifi_country.c`: the country codes and their channels, host
  tested by `tests/wifi/test_wifi_country.c`.
- `src/wifi/wifi.c`: the SDK events and the status getters. The SDK calls
  `wifi_event_handler()` in the timer task with the scheduler suspended, so
  the handler reads the status code and queues the event, without blocking,
  to the WiFi event task (`wifi_evt`), where it may take the locks. The task
  also collects the scan results. It sleeps on the queue between events, at
  a priority below the SDK's WiFi task, so that the work stays out of the
  timer task, which runs above all other tasks.
- `src/wifi/wifi_api.c`: the paths.

A station is started without the SDK's DHCP client (`use_dhcp` 0), and an AP
without the SDK's DHCP server (`use_dhcpd` false): the network module runs
both, see [Network](network.md#implementation).
