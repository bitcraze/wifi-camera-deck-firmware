# Camera Deck Firmware

Firmware project for the Bitcraze WiFi Camera Deck.

This repository contains camera deck application code and project tooling. It uses the Qualcomm/CodeLinaro QCC74x SDK, which is fetched into `deps/QCCSDK-QCC74x` and is ignored by git.

## Prerequisites

Install the host tools used by the project:

- [`just`](https://github.com/casey/just)
- [`uv`](https://docs.astral.sh/uv/)
- `git`
- [`cfcli`](https://github.com/bitcraze/cfcli)

The QCC74x SDK toolchain is provided by the fetched SDK; it does not need to be installed globally.

## Quick start

```bash
just
just init-project
```

The default `just` target prints the available development commands.

`just init-project`:

1. fetches the upstream CodeLinaro QCCSDK ref configured in `config/qccsdk_version` into ignored `deps/QCCSDK-QCC74x`,
2. applies camera deck SDK patches from `patches/qccsdk/`,
3. installs Python tooling with `uv sync`.

## WiFi network

No WiFi network is built into the firmware. After power on the radio is idle
and the deck is on no network. A client writes the settings through the API
Service, over USB, then runs `wifi.connect`: the deck joins a network as a
station, or runs its own access point. The Crazyflie keeps these steps in its
API storage and replays them each time the deck comes up, so the deck gets
that Crazyflie's network. The deck keeps the settings in RAM only.

See [WiFi](docs/wifi.md) and [Network](docs/network.md) for what the deck
implements of the `bitcraze.wifi` and `bitcraze.network` contracts.

## Camera settings

The camera settings are paths of the API Service, under `camera`. See the
[bcCam.camera contract](docs/bccam-camera-contract.md) for all of them.

## Building and flashing

Build the firmware:

```bash
just build
```

The main output is:

```text
build/build_out/camera_deck_firmware_qcc743.bin
```

To flash, connect the camera deck to a Crazyflie that has been flashed with the latest firmware from master. Select the Crazyflie address in `cfcli`. Then, to flash the built binary:

```bash
just bootload
```

You should see a progress bar of the flashing.

`just bootload` intentionally does **not** rebuild. If you changed source code, run `just build` first.

### Flashing with cfloader

If `cfcli` is not available, the deck can be flashed with `cfloader` from the [Crazyflie PC client](https://github.com/bitcraze/crazyflie-clients-python) instead:

```bash
cfloader flash build/build_out/camera_deck_firmware_qcc743.bin deck-bcCam:qcc-fw -w radio://0/80/2M/E7E7E7E7E7
```

Replace the URI with the address of your Crazyflie. This flashes via radio, which is slower than flashing via USB.

## LEDs

The red/green LED shows the WiFi link and the network, and the orange LED
shows streaming.
See [LEDs](docs/leds.md) for the patterns.

## Trouble shooting

The LEDs give you some indication of the status of the camera deck. However,
this only takes you so far if you have issues. Here is the recommended trouble
shooting process:

1. Connect the Crazyflie to the client and read the console of the camera deck.
1. When normal console output is insufficient, flash a debug build (`just
   build-debug`) and read the console again, as it gives you more information.

## Rev G UART connections

The deck controller selects which connector UART carries Camera Deck control
and console output, through UART_SEL (deck-ctrl PA0, QCC GPIO20). The firmware
samples it once at boot, with the QCC pull-down enabled:

| UART_SEL         | Connector UART   | QCC device | Deck TX | Deck RX |
|------------------|------------------|------------|---------|---------|
| LOW or undriven  | UART2 (default)  | `uart0`    | GPIO1   | GPIO0   |
| HIGH             | UART1            | `uart1`    | GPIO21  | GPIO22  |

The unselected connector UART stays passive: its pins are floating inputs and its
QCC UART is not clocked. Connector UART1 is also the QCC ROM bootloader UART, which
the Crazyflie uses to flash the deck while the QCC is held in bootloader mode. With
the default selection, the firmware never touches it.

There is no direct UART console output; all console output goes through the
`bitcraze.console` service.

Stdout capture is always enabled. The deck buffers startup and runtime messages
for the `bitcraze.console` service, even while the Crazyflie is
disconnected. New output replaces the oldest bytes if the buffer fills.
Reconnecting sends the remaining buffered output; restarting the deck clears it.
See [Console implementation](docs/console-implementation.md) for buffer sizes
and the send sequence.

## UDP smoke test

After flashing, reset/run the board normally and let a client join it to a WiFi network, see [WiFi network](#wifi-network). The firmware listens for a UDP registration packet on port `5005`; after a client sends a packet to the board, the board streams JPEG frame fragments back to that client address and port.

The packet format is currently defined in `src/mjpegstreamer.c`:

```c
typedef struct __attribute__((packed)) {
    uint32_t frame_nmbr;
    uint32_t packet_idx;
    uint32_t packet_nmbr;
    uint8_t  payload[1400];
} camera_deck_packet_t;
```

Use the existing camera deck UDP client to register and receive frames.

## Finding the deck on the network

The deck answers mDNS queries as `bccam-XXXXXX.local`, where `XXXXXX` is the
end of its WiFi MAC address, and announces its stream as a `_bccam._udp`
service on port `5005`:

```bash
avahi-browse -rt _bccam._udp        # Linux, from avahi-utils
dns-sd -B _bccam._udp               # macOS
ping bccam-XXXXXX.local
```

mDNS only reaches the local network segment, so the computer must be on the
same WiFi network as the deck, not one routed to it.

## SDK policy

- Use upstream CodeLinaro QCCSDK: <https://git.codelinaro.org/clo/qcc7xx/QCCSDK-QCC74x>
- Pinned SDK ref: `config/qccsdk_version`
- Use the project-local Camera Deck BSP in `bsp/camera_deck/` by default via QCCSDK `BOARD_DIR`.
- Do not patch SDK devboard BSPs for Camera Deck hardware differences.
- Keep OV3660 sensor register data in the project tree under `bsp/common/image_sensor/`.
- Keep the remaining SDK patch limited to registering OV3660 in the SDK common image-sensor scanner until the scanner can be configured from application-side code.
- Keep SDK changes as explicit patches in `patches/qccsdk/` when application-side code cannot avoid them.

## Useful commands

Run `just --list` to see the full command surface.

Common commands:

```bash
just init-project
just build
just bootload
just clean
```

## Troubleshooting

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
   Wifi channel.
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