# Camera settings guide

The camera has many settings, but only a few make a big difference. This guide
tells you which ones to start with and what each change costs, with a simplified
explanation of how the camera works. All the settings are in the
[camera contract](bccam-camera-contract.md).

| I want | Do this | Why |
|---|---|---|
| More frames per second | Shorten the exposure, crop or skip pixels | [Frame rate](#frame-rate) |
| A brighter picture | Add light or lengthen the exposure | [Exposure](#exposure) |
| Less motion blur | Shorten the exposure | [Exposure](#exposure) |
| No flicker from lamps | Set the mains frequency of your country | [Exposure](#exposure) |
| Less skew when moving | Skip pixels | [Reading the sensor](#reading-the-sensor) |
| Smooth video over slow WiFi | Lower the frame rate, JPEG quality or resolution | [Slow WiFi](#slow-wifi) |
| The same picture every time | Set the exposure, gain and white balance yourself | [Adapting to the scene](#adapting-to-the-scene) |

## Frame rate

`frame_rate` tells you how many frames per second the camera captures. If you
receive fewer than that, the WiFi cannot keep up, see [Slow WiFi](#slow-wifi).

For each frame the camera does two things, and the slower one decides the frame
rate:

- **Collecting light.** The darker the scene, the longer this takes. See
  [Exposure](#exposure).
- **Reading the sensor.** The more of the sensor it reads, the longer this
  takes. See [Reading the sensor](#reading-the-sensor).

Settings: `frame_rate` (read only), see
[Frame rate](bccam-camera-contract.md#frame-rate).

## Exposure

The exposure is how long the camera collects light for each frame. A longer
exposure gives a brighter picture, but also more motion blur, and it can lower
the frame rate.

By default auto exposure keeps the picture at a target brightness: the less
light there is, the longer the exposure, up to a maximum exposure. If that is
not enough, the picture gets darker. You can change the target brightness or the
maximum exposure, or turn auto exposure off and set a fixed exposure. The
brightness of the picture then changes with the light.

Many lamps flicker with the mains. The picture can then flicker too, or show
bands. Auto exposure avoids that if the mains frequency is set right. The
default is 50 Hz.

Settings: `auto_exposure_target` (target brightness),
`auto_exposure_max_periods` (maximum exposure), `auto_exposure`, `exposure` and
`mains_frequency`, see
[Exposure and gain](bccam-camera-contract.md#exposure-and-gain).

## Reading the sensor

Reading less of the sensor takes less time. There are two ways:

- Crop: you keep the detail, but see less of the scene.
- Skip pixels: you keep the full view, but lose detail.

Binning and scaling also give a smaller picture, but not a higher frame rate.

The rows are read one after another, so fast movement looks skewed (rolling
shutter). Skipping pixels reduces that.

Settings: `framing`, see [Framing](bccam-camera-contract.md#framing).

## Slow WiFi

When the WiFi cannot keep up, you receive fewer frames than the camera captures.
Sending less data helps:

- Capture fewer frames, by setting a maximum frame rate.
- Make each frame smaller, by lowering the JPEG quality or the resolution.

Settings: `max_frame_rate`, see
[Frame rate](bccam-camera-contract.md#frame-rate), `jpeg_quality`, see
[Picture](bccam-camera-contract.md#picture), and `framing`, see
[Framing](bccam-camera-contract.md#framing).

## Adapting to the scene

By default auto exposure sets the exposure and gain, and auto white balance sets
the balance of the colors. You can turn each of them off and set the values
yourself:

- Auto: the camera adapts to the scene, but the same scene can look different
  each time.
- Manual: with the same values, the same scene in the same light looks the same
  each time, also in a later session, but the camera does not adapt when the
  light changes.

When you turn an auto mode off, the camera keeps the last values until you set
others or the deck restarts.

Settings: `auto_exposure`, `exposure`, `gain_analog` and `gain_digital`, see
[Exposure and gain](bccam-camera-contract.md#exposure-and-gain), and
`auto_white_balance`, `white_balance_red_gain` and `white_balance_blue_gain`,
see [White balance and color](bccam-camera-contract.md#white-balance-and-color).
