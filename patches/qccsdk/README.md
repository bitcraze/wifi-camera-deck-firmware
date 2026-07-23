# QCCSDK patches

Keep patches against upstream CodeLinaro QCCSDK here when camera deck cannot avoid SDK-side changes.

The goal is to minimize these patches and upstream, replace, or eliminate them over time.

Patches are applied by `scripts/apply-sdk-patches.sh` after `scripts/fetch-sdk.sh` resets the ignored SDK checkout to the pinned upstream ref.

## Updating patches

The normal SDK workflow is managed: project patches are applied and committed as a local detached commit inside `deps/QCCSDK-QCC74x`. This keeps the SDK checkout clean after setup and lets `just build` detect unexpected local SDK changes.

To update or create SDK patches, use SDK development mode so the tooling leaves the SDK checkout untouched:

```bash
just clean-sdk
# edit files under deps/QCCSDK-QCC74x
SDK_DEV_MODE=1 just build
git -C deps/QCCSDK-QCC74x diff "$(cat config/qccsdk_version)" > patches/qccsdk/0001-ov3660-image-sensor.patch
```

Verify the updated patch from a clean SDK checkout with `just clean-sdk build`.

## Current patches

### `0001-ov3660-image-sensor.patch`

Registers the project-local OV3660 sensor configuration with the SDK common image-sensor scanner used by the firmware.

The OV3660 register table lives in `bsp/common/image_sensor/ov3660.h` and is exposed to the SDK build through the project include path. Board-specific Camera Deck GPIO configuration lives in the project-local BSP under `bsp/camera_deck/` and must not be patched into SDK devboard BSPs.

### `0002-console-output-hook.patch`

Adds a weak byte-output hook to the SDK libc console path. The Camera Deck
overrides it to retain stdout independently of the optional connector UART2
mirror. The hook also works while no UART console device is configured.
