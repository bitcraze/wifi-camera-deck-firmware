# Camera Deck Firmware

Independent firmware project for the Bitcraze WiFi Camera Deck.

This repository contains camera deck application code and project tooling only. The Qualcomm/CodeLinaro QCC74x SDK is fetched into `deps/QCCSDK-QCC74x` and is ignored by git.

## Prerequisites

Install the host tools used by the project:

- [`just`](https://github.com/casey/just)
- [`uv`](https://docs.astral.sh/uv/)
- `git`

The QCC74x SDK toolchain is provided by the fetched SDK; it does not need to be installed globally.

## Quick start

```bash
just
just init-project
```

The default `just` target prints the available development commands.

`just init-project`:

1. fetches upstream CodeLinaro QCCSDK `2.0.97` into ignored `deps/QCCSDK-QCC74x`,
2. applies camera deck SDK patches from `patches/qccsdk/`,
3. installs Python tooling with `uv sync`.

## WiFi credentials

Create an ignored local credentials file before building an image you want to run on hardware:

```bash
cp /dev/null config/wifi_credentials.h
$EDITOR config/wifi_credentials.h
```

Use this content:

```c
#pragma once
#define CAMERA_DECK_WIFI_SSID "your-ssid"
#define CAMERA_DECK_WIFI_PASSWORD "your-password"
```

`config/wifi_credentials.h` is ignored by git. If it is missing, the firmware builds with dummy development defaults from `config/wifi_config.h`.

## Build, flash, and monitor

Build the firmware:

```bash
just build
```

The main output is:

```text
build/build_out/camera_deck_firmware_qcc743.bin
```

Put the board in bootloader mode, then flash the existing built image:

```bash
just flash /dev/ttyUSB0
```

`just flash` intentionally does **not** rebuild. If you changed credentials or source code, run `just build` first.

Monitor serial output at 2 Mbaud:

```bash
just monitor /dev/ttyUSB0
```

Python-based project tools are managed with `uv`; `just monitor` uses the project virtual environment so `pyserial` does not need to be installed globally.

## UDP smoke test

After flashing, reset/run the board normally and wait for it to connect to WiFi. The firmware listens for a UDP registration packet on port `5005`; after a client sends a packet to the board, the board streams JPEG frame fragments back to that client address and port.

The packet format is currently defined in `src/udp_server.c`:

```c
typedef struct __attribute__((packed)) {
    uint32_t frame_nmbr;
    uint32_t packet_idx;
    uint32_t packet_nmbr;
    uint8_t  payload[1400];
} camera_deck_packet_t;
```

Use the existing camera deck UDP client to register and receive frames.

## SDK policy

- Use upstream CodeLinaro QCCSDK: <https://git.codelinaro.org/clo/qcc7xx/QCCSDK-QCC74x>
- Initial pinned SDK ref: `2.0.97`
- Do not depend on Bitcraze's historical QCCSDK fork.
- Treat the fork only as a read-only oracle while extracting the PoC functionality.
- Keep SDK changes as explicit patches in `patches/qccsdk/` when application-side code cannot avoid them.

## Useful commands

Run `just --list` to see the full command surface.

Common commands:

```bash
just init-project
just build
just flash /dev/ttyUSB0
just monitor /dev/ttyUSB0
just clean
just check
```
