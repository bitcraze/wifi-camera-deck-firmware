# WiFi Camera Deck firmware

Firmware for the Bitcraze WiFi Camera Deck, a Crazyflie deck that streams
video from its camera over WiFi. It runs on the deck's Qualcomm QCC743 WiFi
chip.

The deck is made to be used with a Crazyflie. The Crazyflie configures the
deck, flashes its firmware and relays its console; a computer on the same
WiFi network receives the video.

## Using the deck

The deck is configured through the API Service of the Crazyflie, at the
endpoint `deck:bcCam`. The Crazyflie keeps the settings in its API storage
and sends them to the deck each time the deck starts. The deck stores
nothing itself.

- `wifi` and `network`: the WiFi network to join, or the access point to
  run, and the IPv4 settings. No network is built into the firmware: after
  power on the radio is idle until the Crazyflie has sent the settings and
  run `wifi.connect`. See [WiFi](docs/wifi.md) and [Network](docs/network.md).
- `camera`: picture, frame rate and exposure. Start with the
  [Camera settings guide](docs/camera-settings-guide.md). All settings are in
  the [bcCam.camera contract](docs/bccam-camera-contract.md).
- `console`: the console output of the deck, read through the Crazyflie. See
  [Console implementation](docs/console-implementation.md).

### Defaults

| Setting | Default |
|---|---|
| Hostname | `bccam-XXXXXX`, where `XXXXXX` is the end of the WiFi MAC address in lower-case hex, such as `bccam-1a2b3c` |
| mDNS host name | `<hostname>.local`, such as `bccam-1a2b3c.local` |
| mDNS service | `<hostname>._bccam._udp.local`: a `_bccam._udp` service on UDP port 5005 |
| Video stream | UDP port 5005 |
| JPEG quality | 50 |
| Frame rate | As fast as the sensor allows |
| Exposure | Automatic |

### Finding the deck on the network

The deck answers mDNS queries for its host name and announces its video
stream as a `_bccam._udp` service:

```bash
avahi-browse -rt _bccam._udp        # Linux, from avahi-utils
dns-sd -B _bccam._udp               # macOS
ping bccam-XXXXXX.local
```

mDNS only reaches the local network segment, so the computer must be on the
same WiFi network as the deck, not one routed to it.

### Video stream

The deck sends the video as JPEG frames over UDP, to the client that last
sent a packet to its port 5005. See [Video stream](docs/video-stream.md) for
the registration and the packet format.

### LEDs

The orange LED shows the WiFi link, the red/green LED the state of the
system and of the stream: green on while streaming to a client, red on an
error. See [LEDs](docs/leds.md) for all the patterns.

## Troubleshooting

### Reading the console

The LEDs give a first indication of the state of the deck. For more, connect
the Crazyflie to a client and read the console of the deck. When the normal
console output is not enough, flash a debug build (`just build-debug`): it
prints more.

### Getting a smooth video stream

The camera deck sends its video over WiFi. At the default settings one
deck sends about 10 Mbit/s, which is a lot for a 2.4 GHz WiFi network to
carry for one small device. Everything else on the same WiFi channel
shares that capacity with the deck: other camera decks, laptops, phones,
and even neighbouring networks. When the channel is busy, the deck has to
wait for its turn, video frames are dropped, and the stream becomes choppy
or freezes for a few seconds.

A good signal is not enough. In our tests the deck had a strong signal
and still stalled when the channel was busy.

1. **Connect your computer to the router with a network cable.** If the
   computer is also on WiFi, every video packet goes over the air twice:
   from the deck to the router, and from the router to the computer. That
   halves the capacity left for the deck.
1. **Give the camera decks their own WiFi network if you can.** A separate
   router or access point, used only by the decks, avoids competing with
   the laptops and phones on your office or home network.
1. **Use a quiet channel.** The deck uses the 2.4 GHz band. Use a WiFi
   analyser app on a phone or laptop to see which channels nearby networks
   use, and set your router to the least used of channels 1, 6 and 11.
1. **Move other devices to 5 GHz.** If your router has a 5 GHz network,
   connect laptops and phones to that one, so they leave the 2.4 GHz band to
   the decks.
1. **Stream from as few decks at a time as possible.** Each deck needs
   about 7 Mbit/s. Switch off decks that you do not watch: a deck keeps
   sending once a viewer has connected. Several decks may congest the
   WiFi channel.
1. **Lower the frame rate, JPEG quality or resolution.** The deck then has
   less data to send. See [Slow WiFi](docs/camera-settings-guide.md#slow-wifi)
   in the camera settings guide.
1. **Keep the Crazyradio channel outside the WiFi channel.** The
   Crazyradio also uses the 2.4 GHz band. Its channel number is the
   frequency above 2400 MHz: channel 80 is 2480 MHz. A WiFi channel is
   about 20 MHz wide, so each one covers about 20 Crazyradio channels:

   | WiFi channel | Covers Crazyradio channels |
   |--------------|----------------------------|
   | 1            | 2–22                       |
   | 6            | 27–47                      |
   | 11           | 52–72                      |
   | 13           | 62–82                      |

   (For WiFi channel N, the Crazyradio channels from 5 × N − 3 to
   5 × N + 17.) Pick a Crazyradio channel outside that range, with a few
   channels of margin. The default channel 80 is clear of WiFi channels 1
   to 11. If the router uses a 40 MHz wide channel on 2.4 GHz, it covers
   twice as many channels; set it to 20 MHz. The least disturbance from
   the radio is of course when the radio is off.

## Building

Install the host tools:

- [`just`](https://github.com/casey/just)
- [`uv`](https://docs.astral.sh/uv/)
- `git`
- [`cfcli`](https://github.com/bitcraze/cfcli), to flash the deck

The toolchain comes with the QCC74x SDK, which the project fetches; it does
not need to be installed. Set up the project once, then build:

```bash
just init-project
just build
```

`just init-project` fetches the QCC74x SDK at the version in
`config/qccsdk_version` into `deps/QCCSDK-QCC74x`, applies the patches in
`patches/qccsdk/`, and installs the Python tooling with `uv sync`. Run `just`
to list all the commands.

The firmware is `build/build_out/camera_deck_firmware_qcc743.bin`.

## Flashing

Mount the deck on a Crazyflie that runs the latest firmware from master,
select the Crazyflie in `cfcli`, then flash the built firmware:

```bash
just bootload
```

`just bootload` does not build: run `just build` first after a change.

Without `cfcli`, `cfloader` from the Crazyflie PC client flashes the deck over
the radio, which is slower than over USB:

```bash
cfloader flash build/build_out/camera_deck_firmware_qcc743.bin deck-bcCam:qcc-fw -w radio://0/80/2M/E7E7E7E7E7
```

Replace the URI with the address of your Crazyflie.

## Releasing

Versions follow [semantic versioning](https://semver.org/), without a `v`
prefix: `1.0.0`, or `1.0.0-rc.1` for a pre-release. To release, tag the
commit and push the tag:

```bash
git tag -a 1.0.0 -m "Release 1.0.0"
git push origin 1.0.0
```

Pushing the tag runs the Release workflow, which runs the checks, builds the
firmware at the tag and creates a draft GitHub release with:

- `wifi-camera-deck.bin`, the firmware to flash
- `wifi-camera-deck.elf`, to debug a crash
- `apiservice-toc.yaml`, the API Service paths and commands

The firmware reports the tag as its version; the workflow fails if it does
not. A tag with a `-` makes a pre-release. Check the draft on the Releases
page, then publish it.

The Crazyflie release (crazyflie-release) downloads `wifi-camera-deck.bin`
from the published release of the version it lists, so do not rename it.

To redo a release before it is published, delete the draft and the tag, then
tag again:

```bash
gh release delete 1.0.0 --cleanup-tag
git tag -d 1.0.0
```

## QCC74x SDK

The firmware builds on the upstream QCC74x SDK from CodeLinaro
(<https://git.codelinaro.org/clo/qcc7xx/QCCSDK-QCC74x>), at the version in
`config/qccsdk_version`. The board support for the deck is in
`bsp/camera_deck/`, used through the SDK's `BOARD_DIR`, and the sensor
register tables in `bsp/common/image_sensor/`. The few changes the SDK needs
are patches in `patches/qccsdk/`, see its [README](patches/qccsdk/README.md).

## Documentation

- [Application software architecture](docs/application-software-architecture.md)
- [Coding standard](docs/coding-standard.md)
- [Protocol](docs/protocol/README.md): the link and the API Service between
  the Crazyflie and the deck
- [WiFi](docs/wifi.md), [Network](docs/network.md),
  [Camera settings guide](docs/camera-settings-guide.md),
  [bcCam.camera contract](docs/bccam-camera-contract.md)
- [Video stream](docs/video-stream.md), [LEDs](docs/leds.md),
  [Console implementation](docs/console-implementation.md)


## License

Licensed under either of [Apache License, Version 2.0](LICENSE-APACHE) or [MIT license](LICENSE-MIT) at your option.

Some files are copied or derived from other projects and keep their own license, given in a header at the top of each file:

- Board support files, linker scripts, flash configuration and the JPEG header code, from the QCC74x SDK (QCCSDK-QCC74x): BSD-3-Clause, see [LICENSES/BSD-3-Clause-Qualcomm.txt](LICENSES/BSD-3-Clause-Qualcomm.txt).
- `config/FreeRTOSConfig.h`, from FreeRTOS: MIT.
- `config/mbedtls_sample_config.h`, from Mbed TLS: Apache-2.0.

The patches in `patches/qccsdk/` quote lines of QCC74x SDK files, which are under the SDK's BSD-3-Clause license.

Unless you explicitly state otherwise, any contribution intentionally submitted for inclusion in this project by you, as defined in the Apache-2.0 license, shall be dual licensed as above, without any additional terms or conditions.
