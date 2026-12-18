# Network

The deck implements the `bitcraze.network` contract, version 1.0, at the
namespace `network` of its endpoint `deck:bcCam`, through the
[API Service](protocol/common/apiservice.md). The contract is documented with
the other API Service contracts in the crazyflie-firmware repository. It
defines the hostname, the IPv4 settings and modes, and the IPv4 state. The
link that carries the network is the [WiFi](wifi.md): `wifi.connect` applies
the settings of both contracts and brings the link up, and the network
follows the link up and down.

This page covers what the contract leaves to the device, and how the firmware
implements it.

The deck declares the contract in `meta` with the trusted-write flag
(`APISERVICE_CONTRACT` in `src/network/network_api.c`), like `bitcraze.wifi`:
`SET` and `CMD` under `network` are served only over a trusted link (USB),
since `wifi.connect` applies these settings. `GET` works over any link.

The endpoint's `max_request` is 85 bytes, above the 84 bytes the contract
needs for `SET network.hostname` with 63 bytes.

## Hostname

The default hostname is `bccam-` and the last 3 bytes of the MAC address in
lower-case hex, such as `bccam-1a2b3c`. Setting an empty hostname restores
it. The deck uses the hostname:

- as the DHCP client's host name (option 12) in auto mode,
- as its mDNS name, `<hostname>.local`. It also announces its MJPEG stream as
  a `_bccam._udp` service. The service belongs to the deck, not to the
  contract.

mDNS matches names without case, so the deck answers with the hostname in
lower case.

## IPv4 modes

The deck has no IPv6, so `ipv4.mode` 0 (disabled) is refused. The modes it
takes on each WiFi mode:

| `wifi.mode` | `ipv4.mode` |
|---|---|
| 0 station | 1 auto, 2 static |
| 1 AP | 2 static, 3 server |

Server mode is refused in station mode: the deck would compete with the
network's DHCP server. `wifi.connect` answers `command_rejected` for the
other modes, and for settings that are not valid together, with a detail
such as `no prefix length set` or `DHCP pool holds the device address`.

The deck applies the checks of the contract: unicast addresses (not in
0.0.0.0/8, 127.0.0.0/8, 224.0.0.0/4 or 240.0.0.0/4), a gateway that is
another host address of the subnet, and a pool that does not hold the
deck's address, the gateway or the DNS server.

### Auto

The deck runs the DHCP client of lwIP itself when the link is up. It does not
use the SDK's DHCP client, which drops the link and joins again when it gets
no lease within 15 s. The deck's client keeps asking while the link is up,
with `ipv4.state` at 1 (configuring), and the link stays connected. A lease
that is lost sets `ipv4.state` back to 1.

The deck uses a lease as soon as the server acknowledges it, without first
checking that no other host has the address (address conflict detection,
RFC 5227). lwIP's check, which the SDK's DHCP client also made, sends 3 ARP
probes with waits, and took about 7 s on hardware between the join and
`ipv4.state` 2. If a DHCP server gives an address in use, the deck keeps it
until the lease ends.

lwIP counts the lease in ticks of 60 s (`DHCP_COARSE_TIMER_SECS`). A lease
of 5 min was renewed in place on hardware. A lease under about 2 min is not
renewed: at the first tick after it ends, the deck drops the address and
asks for a new one, which came back within about 20 ms on hardware, with
`ipv4.state` going 2, 1, 2. When no server answers, lwIP asks again after
pauses that double up to 64 s.

### Static and server

The deck sets the address when the link is up, and `ipv4.state` goes to 2
(up) at once. On an AP the deck sets the address itself, not the SDK.

### Server: the DHCP server

The deck runs its own DHCP server, not the SDK's: the SDK's server always
gives the deck as router and as DNS server, and the deck runs no DNS server,
so the stations' lookups would time out.

- The pool: when `ipv4.dhcp_first` is 0.0.0.0 it starts at the address after
  the deck's, or after the network address when the deck has the last
  address of the subnet. When `ipv4.dhcp_count` is 0 it holds up to 8
  addresses, stopping before the deck's address or the broadcast address. The
  largest pool is 255 addresses, the range of `ipv4.dhcp_count`.
- The server keeps up to 8 leases at once, which is more than the 4 stations
  the AP takes: the rest remember the address of stations that left, so they
  get it back. When the table is full of leases that have not expired, a new
  client gets no offer.
- A lease lasts one hour. An offer holds its address for 30 s.
- A lease gives the subnet mask, and `ipv4.static_gateway` as router and
  `ipv4.static_dns` as DNS server only when they are set.
- The server is authoritative: a client that asks for an address it cannot
  have, for example after a restart of the deck, gets a NAK and starts over
  at once.
- It serves only the AP's link, with no relay agents. Replies are broadcast,
  except to a client that already has an address.
- The leases are lost when the link goes down, and on `wifi.connect`.

## Implementation

- `src/network/network_config.c`: the settings, the hostname rules, and the
  checks that `wifi.connect` makes, including the pool. Free of SDK
  dependencies, host tested by `tests/network/test_network_config.c`, run
  with `just test-network`.
- `src/network/network.c`: the IPv4 state, and the lwIP calls that bring the
  network up and down with the link. Called by the WiFi module:
  `network_prepare()` from `wifi.connect`, `network_set_link_up()` from the
  WiFi event task, and `network_set_link_down()` from the WiFi event task
  and from `wifi.connect` and `wifi.disconnect` in the API Service task. A
  link generation, changed on every link up and down, keeps an address
  change that DHCP reports in the WiFi event task from setting
  `ipv4.state` after the link went down or came back. The mDNS responder
  also announces again when it changes, so that a quick restart of the link
  with a new hostname is not missed.
- `src/network/network_api.c`: the paths.
- `src/dhcpserver/dhcpmessage.c`: the DHCP messages (RFC 2131) and the lease
  table, free of SDK dependencies, host tested by
  `tests/dhcpserver/test_dhcp_message.c`, run with `just test-dhcpserver`.
- `src/dhcpserver/dhcpserver.c`: runs them on an lwIP UDP socket on port 67,
  in the lwIP thread.

For the DHCP client to send the hostname, lwIP is built with
`LWIP_NETIF_HOSTNAME`, set by the SDK patch
`patches/qccsdk/0003-dhcp-client-hostname.patch`. The SDK patch
`patches/qccsdk/0004-dhcp-client-no-acd.patch` turns the address conflict
check off.
