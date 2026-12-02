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
git -C deps/QCCSDK-QCC74x diff "$(cat config/qccsdk_version)" > patches/qccsdk/0001-camera-deck-image-sensors.patch
```

Verify the updated patch from a clean SDK checkout with `just clean-sdk build`.

## Current patches

### `0001-camera-deck-image-sensors.patch`

Registers the project-local sensor configurations with the SDK common image-sensor scanner used by the firmware:

| Sensor | Configured mode | Register table |
| --- | --- | --- |
| OV3660 | 640x480 YUV422 YUYV, ~61 fps | `bsp/common/image_sensor/ov3660.h` |
| NT99141 | 1280x720 YUV422 YUYV, ~30 fps | `bsp/common/image_sensor/nt99141.h` |

The register tables live in the project tree and are exposed to the SDK build through the project include path, so the patch itself stays limited to the `#include` lines and the `sensor_list[]` entries. Board-specific Camera Deck GPIO configuration lives in the project-local BSP under `bsp/camera_deck/` and must not be patched into SDK devboard BSPs.

New sensors are appended to `sensor_list[]` so that probe order for already-supported sensors does not change.

The scanner writes `init_list` as one uninterrupted I2C burst and has no way to express a delay between register writes, so a sensor table added here must not require one.

### `0002-console-output-hook.patch`

Adds a weak byte-output hook to the SDK libc console path. The Camera Deck
overrides it to retain stdout independently of the optional connector UART2
mirror. The hook also works while no UART console device is configured.

### `0003-dhcp-client-hostname.patch`

Sets `LWIP_NETIF_HOSTNAME` in the lwIP options of the WiFi adapter, so that
the DHCP client sends the deck's hostname (`network.hostname`) as option 12.
It adds a `hostname` field to `struct netif`. The prebuilt WiFi libraries only
hold `net_al_if_t`, a pointer, and the netif storage and all lwIP code are
built from source, so the layout change stays inside the source build.

### `0004-dhcp-client-no-acd.patch`

Sets `LWIP_DHCP_DOES_ACD_CHECK` to 0 in the lwIP options of the WiFi adapter.
With the check, lwIP probes a leased address with ARP before using it
(RFC 5227: 3 probes and waits), which took about 7 s on every join in auto
mode. The deck now uses the address as soon as the DHCP server acknowledges
it. It removes the `acd` fields of `struct dhcp` and `struct netif`. No
prebuilt library references lwIP symbols: the WiFi libraries only reach
lwIP through the `net_al_*` functions, built from source.
