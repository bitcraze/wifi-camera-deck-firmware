# QCCSDK patches

Keep patches against upstream CodeLinaro QCCSDK here when camera deck cannot avoid SDK-side changes.

The goal is to minimize these patches and upstream, replace, or eliminate them over time.

Patches are applied by `scripts/apply-sdk-patches.sh` after `scripts/fetch-sdk.sh` resets the ignored SDK checkout to the pinned upstream ref.

## Current patches

### `0001-ov3660-image-sensor.patch`

Adds OV3660 support to the SDK common image-sensor scanner used by the firmware.

Board-specific Camera Deck GPIO configuration lives in the project-local BSP under `bsp/camera_deck/` and must not be patched into SDK devboard BSPs.
