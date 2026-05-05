# Owl Firmware

Independent firmware project for the Bitcraze Owl WiFi Camera Deck.

This repository is intended to contain Owl application code and project tooling only. The Qualcomm/CodeLinaro QCC74x SDK is fetched into `deps/QCCSDK-QCC74x` and is ignored by git.

## Quick start

```bash
just
just init-project
```

The default `just` target prints the available development commands.

## SDK policy

- Use upstream CodeLinaro QCCSDK: <https://git.codelinaro.org/clo/qcc7xx/QCCSDK-QCC74x>
- Initial pinned SDK ref: `2.0.97`
- Do not depend on Bitcraze's historical QCCSDK fork.
- Treat the fork only as a read-only oracle while extracting the PoC functionality.
- Keep local SDK changes as explicit patches in `patches/qccsdk/` when application-side code cannot avoid them.

## Command surface

Run `just --list` to see commands. The intended common flow is:

```bash
just init-project
just build
just flash /dev/ttyUSB0
just monitor /dev/ttyUSB0
```

`build` compiles the extracted UDP PoC firmware against the fetched upstream SDK.

Python-based project tools are managed with `uv`. `just init-project` runs `uv sync`, and `just monitor` uses the project virtual environment so `pyserial` does not need to be installed globally.

For local WiFi credentials, create ignored `config/wifi_credentials.h`:

```c
#pragma once
#define OWL_WIFI_SSID "your-ssid"
#define OWL_WIFI_PASSWORD "your-password"
```
