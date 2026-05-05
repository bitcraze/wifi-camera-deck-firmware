# QCCSDK patches

Keep patches against upstream CodeLinaro QCCSDK here when Owl cannot avoid SDK-side changes.

The goal is to minimize these patches and upstream, replace, or eliminate them over time. They are intentionally split by topic so each one can be reviewed independently.

Patches are applied by `scripts/apply-sdk-patches.sh` after `scripts/fetch-sdk.sh` resets the ignored SDK checkout to the pinned upstream ref.

## Current patches

### `0001-owl-dvp-gpio-pins.patch`

Changes `bsp/board/qcc74xdk/board_gpio.c` so the SDK DVP helper uses the Owl hardware power/reset pins:

- camera power-down GPIO: `GPIO_PIN_18`
- camera reset GPIO: `GPIO_PIN_19`

This is hardware-specific and likely required for the Owl board.

### `0002-owl-camera-sensors.patch`

Updates the SDK camera sensor support used by the PoC:

- GC2145 resolution/pixel-clock changes
- OV3660 sensor definition
- OV5640 sensor definition
- `image_sensor.c` scan list updates to include the added sensors
- additional sensor scan debug output inherited from the oracle branch

This patch should be reviewed later to decide which sensor support is required for production and which parts should be upstreamed, rewritten, or dropped.

### `0003-optional-console-disable.patch`

Adds `CONFIG_DISABLE_CONSOLE` handling to `bsp/board/qcc74xdk/board.c` so console initialization and logging can be skipped while still initializing the heap.

This is an optimization/debugging convenience from the PoC and should be reviewed separately from hardware-critical camera changes.
