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
- `wifi.channel_width` and `wifi.center_freq` are those of the channel that
  the SDK uses for the link (`fhost_get_vif_status()`). The SDK joins a
  40 MHz network with 40 MHz, its default (`ht40_enable`). It may change the
  width while joined, when the AP announces another one.

## Access point

- `wifi.ap_channel` must be one of the channels of `wifi.country`.
  `wifi.connect` answers `command_rejected` with the detail `AP channel not
  allowed in this country` otherwise.
- The AP is 20 MHz wide.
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
| `CODE_WIFI_ON_CONNECTING` | 8 | station | connecting; a rejoin after a failure stays failed. Not seen on hardware |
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
        CONNECTED --> FAILED: ON_DISCONNECT, ON_AP_STOPPED, AP silent
        FAILED --> CONNECTED: ON_CONNECTED, AP heard again (station)
    }

    ACTIVE --> CONNECTING: wifi.connect (apply the settings again)
    ACTIVE --> IDLE: wifi.disconnect
```

- Station: failed means that the last join failed and that the deck keeps
  trying. A rejoin (`ON_CONNECTING`) leaves the state at failed, until the
  join succeeds (`ON_CONNECTED`). A new failure updates `wifi.fail_reason`.
- A station also goes to failed when its AP is silent, before the SDK reports
  it, see [Silent AP](#silent-ap).
- The first `ON_DISCONNECT` after the deck leaves a network, on
  `wifi.disconnect` or on a `wifi.connect` that restarts the link, does not
  change the state, whatever its status code. It is forgotten when the next
  join starts (`ON_CONNECTING`) or is done (`ON_CONNECTED`): a leave while
  the SDK is between two of its own joins, after a loss, gives no
  `ON_DISCONNECT`, and the SDK did not post `ON_CONNECTING` in tests on
  hardware. If the next join fails instead, its first failure is taken for
  the leave, and the state shows failed at the next try.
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
| 2 auth | 2, 7 `DEAUTH_BY_AP_WHEN_CONNECTION`, 8 and 17, and 6 when the AP rejected a WPA3 password |
| 4 other | Any other code |
| 5 lost | Any code after the join completed, and a [silent AP](#silent-ap) |

Seen on hardware with an ESP32-S3 AP:

| Join | Status codes | `fail_reason` |
|---|---|---|
| Wrong password, WPA or WPA2 | 7, after 4 to 24 s | auth |
| Wrong password, WPA3 or WPA2/WPA3 | 2 or 6, after 1 s | auth |
| Right password, the AP disconnects the deck during a WPA3 join | 6 | other |
| Right password, the AP has no room for the deck | 1 (WPA2), 6 (WPA3) | other |
| Right password, the AP disappears during the join | 24 or 11, then 12 | other, then not_found |
| No password for a secured network, or a password for an open one | 12 | not_found |

- With WPA2 the AP does not say that the password is wrong: it gives up the
  handshake. The same happens when the link is too bad for the handshake.
- With WPA3 the AP does say it, in the answer to the last authentication frame
  of the deck (status 15, challenge failed). It also disconnects the deck, and
  the status code of the SDK is 2 or 6 by which comes first.
  `src/wifi/wifi_auth_hook.c` reads the answer, so that both give auth, and a
  6 without this answer does not.
- The SDK leaves out the APs with another kind of security than the deck is
  set up for, so they are not found.
- After a failed authentication, wpa_supplicant leaves the network out of the
  next joins for 10, 20, 30 s and more, and the SDK reports them as not found
  (12). Seen on hardware with WPA2 and WPA3. So while the deck tries again,
  12 does not replace auth: `fail_reason` stays 2 until a join succeeds or
  `wifi.connect`.

A network that is lost is joined again at once, so `fail_reason` goes on from
5 to 1 (not_found) when the AP is not found.

In AP mode: 3 (ap_start) when the SDK refuses the start or the AP stops
before it has started, 4 (other) when it stops later.

## Scan

- The list keeps at most 50 APs. A scan that has not finished after 10 s is
  considered lost, and a new one may then be started.
- The scan items of the SDK have the primary channel of an AP, but not the
  width. The deck reads it from the HT Operation element of the beacons and
  probe responses, see [Implementation](#implementation). An AP without this
  element is 20 MHz wide. `channel_width` and `center_freq` are 0 if no frame
  of the AP could be read. With more than 50 APs around, they are kept for the
  50 strongest.
- The deck scans worse while the Crazyflie talks over the Crazyradio, since
  both use the 2.4 GHz band: on hardware, with the radio on channel 57
  (2457 MHz) and the network on WiFi channel 8, a scan found 0 or 1 APs over
  the radio, and 3 to 5 over USB.
- `cf.wifi.scan()` in crazyflie-lib-python runs the flow;
  [`examples/apiservice/wifi_scan.py`](https://github.com/bitcraze/crazyflie-lib-python/tree/master/examples/apiservice/wifi_scan.py)
  prints the APs.
- Scan is only available while WiFi is idle. In AP mode, a scan
  would take the radio of the channel, and infrastructure mode it risks
  stalling the deck due to queue build-up.

## Short AP restarts

With protected management frames, which the deck uses whenever the AP
offers them, a station ignores an unprotected deauthentication. When an AP
restarts it has forgotten the deck, and nothing tells the deck at once:

- The AP's goodbye when it stopped did not reach the deck on hardware, with
  an ESP32-C5 AP in WPA2 (on an open AP it did, and the deck rejoined at
  once).
- An AP that is back within 3 s keeps the link looking alive: the deck still
  sees its beacons. After a longer silence the deck reports the network as
  lost, see [Silent AP](#silent-ap), but the SDK only gives up the link after
  about 10 s.

The deck finds out at its next frame to the AP: the restarted AP answers it
with an unprotected deauthentication, the WiFi stack checks the link with
an SA Query (802.11w), which the AP cannot answer, and leaves after about
1 s with the status code 19. The deck then fails with `fail_reason` 5 and
joins again.

So that an idle deck sends frames, the station keep-alive of the SDK is set
to 5 s (`wifi_mgmr_sta_keepalive_time_set()`). The SDK sends it, a null
data frame, when it handles a beacon of the AP. Without beacons, the deck's
own null frames of [Silent AP](#silent-ap) take its place. The frame matters:
on hardware, an ESP32-S3 AP in WPA2 answered null frames with a
deauthentication, and ignored ARP requests and UDP datagrams. And any frame
of the deck that the AP acknowledges resets the count of missed beacons of
the SDK, which then does not check the AP with its own null frame after 100
of them. On hardware, after a 2 s
restart of the AP, the deck failed 3 to 4 s after the AP was back and was
connected again with its address 3 s later. Without the keep-alive, it
still showed connected after 40 s with no link, and found out when its
DHCP lease ran out.

## Silent AP

The SDK reports an AP that is gone, for example switched off or out of range,
only after more than 100 missed beacons, about 10 s, a limit that is fixed in
its MAC library. The deck reports it earlier, from the time of the last frame
that the MAC received from the AP, or that the AP acknowledged
(`sta_idx_get_last_active()`). It checks this time every 500 ms while a
network is joined:

| Silent for | Effect |
|---|---|
| 2 s | The deck sends a null data frame at each check, the frame of the keep-alive of the SDK: an AP that is there acknowledges it, also when its beacons are not received |
| 3 s | `wifi.state` goes to failed with `wifi.fail_reason` 5 (lost), and the network goes down: `network.ipv4.state` 0, no address |

The deck does not leave the network in the SDK, so what follows is up to
what happens to the AP:

- It stays silent: the SDK gives up after about 10 s and joins again. The
  state stays failed until the join succeeds.
- It is heard again before that: after 2 s in which it is not silent for 1 s
  or more, the state goes back to connected and the network comes up again,
  with a new DHCP request in auto mode.
- It restarted: it is heard again, but has forgotten the deck. The deck sends
  null frames during the 2 s, so that the WiFi stack finds out, leaves and
  joins again, see [Short AP restarts](#short-ap-restarts).

So on a marginal connection the state may go to failed for a few seconds.

## Implementation

- `src/wifi/wifi_conn.c`: the settings, the link state, the fail reason and
  the AP station count, and the SDK calls that start and stop the link and
  set the country. The
  state logic is free of SDK dependencies; the whole unit is host tested by
  `tests/wifi/test_wifi_conn.c` with fakes of the SDK, run with
  `just test-wifi`.
- `src/wifi/wifi_scan.c`: the scan list, host tested by
  `tests/wifi/test_wifi_scan.c`.
- `src/wifi/wifi_scan_hook.c`: takes the beacons and probe responses on their
  way through the SDK, for the channel width. The prebuilt
  `libqcc74x_fhost.a` gives its scan items to `wifi_mgmr_scan_beacon_save()`,
  a function of another object, just after `rxu_mgt_ind_get_rssi()` on the
  frame. The linker puts the deck's functions in place of both (`--wrap` in
  `CMakeLists.txt`), and these call the originals. Check this after an SDK
  update: if it no longer works, a scan gives a `channel_width` of 0 for
  every AP.
- `src/wifi/wifi_auth_hook.c`: reads the answer of the AP to a WPA3 password,
  on its way to `sme_external_auth_mgmt_rx()` of wpa_supplicant, which the
  linker replaces in the same way. Check this after an SDK update: if it no
  longer works, a wrong WPA3 password sometimes gives the `fail_reason` other.
- `src/wifi/wifi_channel.c`: the width and the centre frequency of a channel,
  host tested by `tests/wifi/test_wifi_channel.c`.
- `src/wifi/wifi_country.c`: the country codes and their channels, host
  tested by `tests/wifi/test_wifi_country.c`.
- `src/wifi/wifi.c`: the SDK events and the status getters. The SDK calls
  `wifi_event_handler()` in the timer task with the scheduler suspended, so
  the handler reads the status code and queues the event, without blocking,
  to the WiFi event task (`wifi_evt`), where it may take the locks. The task
  also collects the scan results, and checks every 500 ms that the AP joined
  is heard. It runs at a priority below the SDK's WiFi task, so that the work
  stays out of the timer task, which runs above all other tasks.
- `src/wifi/wifi_api.c`: the paths.

A station is started without the SDK's DHCP client (`use_dhcp` 0), and an AP
without the SDK's DHCP server (`use_dhcpd` false): the network module runs
both, see [Network](network.md#implementation).
