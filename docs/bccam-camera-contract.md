# bcCam.camera contract

> **Status: Draft, version 0.3.** Paths and values may still change. See
> [API Service contracts][contracts] for the conventions and the version rule.

`bcCam.camera` holds the settings of the picture and the video stream of the
Crazyflie® WiFi Camera Deck, and the frame counters of the stream. The WiFi
link and the network have their own contracts, see [WiFi](wifi.md) and
[Network](network.md).

| | |
|---|---|
| Contract ID | `bcCam.camera` |
| Version | 0.3 |
| Trusted-write | No: `SET` works over any link |

The deck mounts the contract at the namespace `camera` of its endpoint
`deck:bcCam` (`APISERVICE_CONTRACT` in `src/camera/camera_api.c`). The paths
below are relative to that namespace: `framing` is the path `camera.framing`.

[contracts]: https://github.com/bitcraze/crazyflie-firmware/blob/master/docs/functional-areas/apiservice-contracts/index.md

## Settings apply at once

Every `SET` takes effect at once:

- A `SET` checks the value, alone and against the other settings as they are
  at that moment, and applies it before it answers.
- A `SET` that answers `invalid_value` or `command_rejected` changes nothing.
- A `GET` on a setting returns the value in use. For `exposure` and
  `gain_analog` that is the value after rounding, which can differ from the
  value that was set.
- A `SET` of `framing`, `mirror` or `flip` restarts the video. It answers
  once the sensor has the new setting; the video runs again after about
  0.35 s, or longer with long frames (1.7 s at an exposure of 800 ms, 1.1 s
  at a `max_frame_rate` of 2). Until then a `SET` of `framing`, `mirror`,
  `flip`, `color`, `jpeg_quality`, `exposure` or `max_frame_rate` answers
  `busy`.

After boot every setting has its default. The deck stores nothing.

No path of this contract sends `NOTIFY`.

## Paths

### Picture

| Path | Op | Type | Default | Meaning |
|---|---|---|---|---|
| `framing` | GET SET | `bytes` 14 | the full view | Crop, skip, binning and scale, see [Framing](#framing) |
| `mirror` | GET SET | `bool` | false | Mirror the picture left to right |
| `flip` | GET SET | `bool` | false | Flip the picture top to bottom |
| `color` | GET SET | `bool` | true | Color picture. False gives a gray picture. |
| `jpeg_quality` | GET SET | `u8` 1 to 100 | 40 | JPEG quality of the stream. Higher gives a better picture and larger frames. |

### Frame rate

| Path | Op | Type | Default | Meaning |
|---|---|---|---|---|
| `max_frame_rate` | GET SET | `u16` 2 to 65535 | 65535 | Ceiling on the frame rate, in frames per second. The sensor runs slower when the framing or the exposure does not allow that rate. |
| `frame_rate` | GET | `u16` | - | Frame rate the sensor runs at, to the nearest frame per second |

### Exposure and gain

| Path | Op | Type | Default | Meaning |
|---|---|---|---|---|
| `auto_exposure` | GET SET | `bool` | true | Auto exposure: the sensor sets `exposure`, `gain_analog` and `gain_digital` itself |
| `exposure` | GET SET | `u32` 0 to 800000 | set by auto exposure | Exposure time in microseconds. Rounded to whole rows of the sensor, at least one. |
| `gain_analog` | GET SET | `u16` 17 to 256 | set by auto exposure | Analog gain in sixteenths: 16 is 1x, so 1.06x to 16x. Rounded to the nearest gain the sensor has. |
| `gain_digital` | GET SET | `u8` 1, 2 or 4 | set by auto exposure | Digital gain, as a factor |
| `auto_exposure_target` | GET SET | `u8` | 64 | Brightness that auto exposure steers to |
| `auto_exposure_detect_range` | GET SET | `u8` 0 to 127 | 8 | Auto exposure starts to adjust when the brightness is further than this from `auto_exposure_target` |
| `auto_exposure_converge_range` | GET SET | `u8` 0 to 127 | 4 | Auto exposure stops adjusting when the brightness is within this of `auto_exposure_target` |
| `auto_exposure_speed` | GET SET | `u8` 0 to 15 | 8 | How fast auto exposure adjusts. Higher is faster. |
| `auto_exposure_zone_weights` | GET SET | `bytes` 16 | all 1 | Weight of each zone of the picture in the measured brightness, see [Zone weights](#zone-weights) |
| `auto_exposure_max_periods` | GET SET | `u8` 1 to 32 | 16 | Longest exposure that auto exposure uses, in flicker periods of `mains_frequency` |
| `auto_exposure_brightness` | GET | `u8` | - | Brightness that the sensor measures, on the scale of `auto_exposure_target` |
| `anti_flicker` | GET SET | `bool` | true | Auto exposure only uses exposures of whole flicker periods of `mains_frequency` |
| `mains_frequency` | GET SET | `u8` 50 or 60 | 50 | Mains frequency in Hz. It gives the flicker period: 10 ms at 50, 8.3 ms at 60. |
| `anti_flicker_force_min` | GET SET | `bool` | false | With `anti_flicker` on: auto exposure uses at least one flicker period of `mains_frequency` |

### White balance and color

| Path | Op | Type | Default | Meaning |
|---|---|---|---|---|
| `auto_white_balance` | GET SET | `bool` | true | Auto white balance: the sensor sets `white_balance_red_gain` and `white_balance_blue_gain` itself |
| `white_balance_red_gain` | GET SET | `u16` 0 to 1023 | set by auto white balance | Gain of red against green, as the sensor's own value. 256 is the sensor's reset value. |
| `white_balance_blue_gain` | GET SET | `u16` 0 to 1023 | set by auto white balance | Gain of blue against green, as the sensor's own value. 256 is the sensor's reset value. |
| `auto_white_balance_speed` | GET SET | `u8` | 120 | Step of auto white balance while the picture is far from balanced. Higher is faster. |
| `auto_white_balance_fine_speed` | GET SET | `u8` 0 to 7 | 2 | Step of auto white balance while the picture is close to balanced. Higher is faster. |
| `auto_white_balance_tolerance` | GET SET | `u8` 0 to 15 | 0 | How far from balanced the picture may be before auto white balance adjusts |
| `auto_white_balance_min_brightness` | GET SET | `u8` 0 to 31 | 5 | Darker pixels do not count for auto white balance and `auto_white_balance_scene_color` |
| `auto_white_balance_max_brightness` | GET SET | `u8` | 208 | Brighter pixels do not count for auto white balance and `auto_white_balance_scene_color` |
| `auto_white_balance_scene_color` | GET | `bytes` 3 | - | Average red, green and blue that auto white balance measures, one byte each |
| `color_matrix` | GET SET | `bytes` 18 | see [Color matrix](#color-matrix) | Matrix from red, green and blue to brightness and two color differences |
| `saturation` | GET SET | `u8` | 128 | Color strength after `color_matrix`, as a factor: 128 is 1x, 0 is gray |

### Image processing

| Path | Op | Type | Default | Meaning |
|---|---|---|---|---|
| `sharpness` | GET SET | `u16` 0 to 1023 | 128 | Sharpening. 0 is none. |
| `noise_reduction` | GET SET | `bool` | true | Noise reduction |
| `noise_reduction_strength` | GET SET | `u8` 0 to 63 | 18 | Strength of the noise reduction. 0 still smooths a little. |
| `gamma` | GET SET | `bytes` 15 | see [Gamma](#gamma) | Brightness curve |
| `lens_shading` | GET SET | `bool` | false | Lens shading correction |
| `lens_shading_gains` | GET SET | `bytes` 16 | all 0 | Gains of the lens shading correction, see [Lens shading gains](#lens-shading-gains) |

### Stream counters

| Path | Op | Type | Default | Meaning |
|---|---|---|---|---|
| `frames_encoded` | GET | `u32` | - | Frames that the JPEG encoder finished |
| `frames_sent` | GET | `u32` | - | Frames sent to the viewer |
| `frames_dropped_link_stalled` | GET | `u32` | - | Frames given up because the WiFi link took no packet for 1 s |
| `frames_dropped_no_memory` | GET | `u32` | - | Frames given up for lack of memory for a packet |
| `frames_dropped_send_error` | GET | `u32` | - | Frames given up because the network refused a packet |
| `frames_dropped_invalid` | GET | `u32` | - | Frames that were empty or larger than 1 MB |

The counters count from boot, are never reset, and wrap around.

Not every encoded frame is sent or dropped: the stream can also skip a frame,
and no counter counts those. Skipped frames are `frames_encoded` minus
`frames_sent` minus the four `frames_dropped_*` counters.

## Framing

`framing` sets which part of the sensor's 1280 × 720 view is read, and how it
is reduced. It is one value of ten fields, because the fields are only valid
together:

```text
crop_x:u16       left edge of the crop in the view, 0 is the left
crop_y:u16       top edge of the crop in the view, 0 is the top
crop_width:u16
crop_height:u16
skip_x:u8        read every nth column
skip_y:u8        read every nth row
binning_x:u8     average n columns into one
binning_y:u8
scale_x:u8       scale down by n
scale_y:u8
```

The picture is crop_width / (skip_x × binning_x × scale_x) pixels wide and
crop_height / (skip_y × binning_y × scale_y) pixels high. The default is
`0, 0, 1280, 720` with every factor 1. The crop is in the picture after
`mirror` and `flip`. With skip or scale, the picture can sit up to about one
output pixel from the crop, by the same amount at every crop position.

A `SET` that breaks a rule answers `invalid_value`, and the detail text of the
error says which rule, the first one if it breaks several. The rules:

- `skip_x` and `skip_y` are 1 to 4,
- `binning_x` is 1 or 2, and `binning_y` is 1,
- `skip_x` and `skip_y` are 1 when `binning_x` is 2,
- `scale_x` and `scale_y` are 1 to 4,
- `crop_x` is a multiple of 16 when `binning_x` is 2 and `scale_x` is 4,
- `crop_x`, `crop_y`, `crop_width` and `crop_height` are even,
- the crop is not empty and lies within the view,
- `crop_width` is a multiple of 16 × skip_x × binning_x × scale_x, and
  `crop_height` a multiple of 8 × skip_y × binning_y × scale_y: the picture
  is a whole number of blocks of 16 × 8 pixels.

So the smallest picture is 16 × 8 pixels, at any skip, binning and scale.

## Manual values and the auto modes

A manual value is refused while the auto mode that sets it is on:

| `SET` | Answers `command_rejected` while |
|---|---|
| `exposure`, `gain_analog`, `gain_digital` | `auto_exposure` is true |
| `white_balance_red_gain`, `white_balance_blue_gain` | `auto_white_balance` is true |

A `GET` on these returns the value the auto mode uses now. Turning the auto
mode off keeps that value.

No other setting is refused because of another one.

A `SET` of `framing` can shift a manual `exposure` a little, by less than one
row of the sensor. The exposure is rounded to whole rows, and the time one row
takes changes with the framing.

## Bytes values

### Zone weights

`auto_exposure_zone_weights` is 16 bytes, one weight of 0 to 3 for each zone
of a 4 × 4 grid, row by row from the top left. The grid lies over the lines
that the sensor sends, which are wider than the picture for a narrow crop. A
`SET` with every weight 0 answers `invalid_value`.

### Color matrix

`color_matrix` is nine `i16`, each -1024 to 1023, where 256 is 1: three rows
of three, for brightness (Y), the blue difference (Cb) and the red difference
(Cr), each from red, green and blue. The default is:

```text
Y     77   150    29
Cb  -129  -255   384
Cr   384  -321   -63
```

### Gamma

`gamma` is 15 bytes: the output brightness for the sensor values 0, 16, 32,
64, 96, 128, 192, 256, 320, 384, 512, 640, 768, 896 and 1023. The default is
`00 1f 2d 3f 4e 5a 6e 7e 8e 9c b4 c9 dd ee ff`.

### Lens shading gains

`lens_shading_gains` is 16 bytes, each 0 to 127: four gains for each of the
sensor's colors R, Gr, Gb and B, in that order. The four are the quadrants of
the view: top left, top right, bottom right and bottom left, with `mirror`
and `flip` off. `mirror` and `flip` do not move them.

## Message size

An endpoint that implements `bcCam.camera` 0.1 at a namespace of n bytes
needs a `max_request` of at least 48 + n bytes, and a `max_response` of at
least 22 bytes:

- The longest request is `SET auto_exposure_zone_weights`, with 16 bytes of
  data: 5 + (n + 27) + 16 = 48 + n bytes.
- The longest response is the `VALUE` of `GET color_matrix`, with 18 bytes of
  data: 22 bytes.

## Errors

| Error | Cause |
|---|---|
| `invalid_value` | `SET` of a value outside its range, or of a `bytes` value of another length. A `framing` that breaks one of its [rules](#framing). Zone weights that are all 0. |
| `command_rejected` | `SET` of a manual value while its auto mode is on, see [Manual values and the auto modes](#manual-values-and-the-auto-modes). |
| `busy` | Any path but the counters, while the camera starts after boot. `SET` of `framing`, `mirror`, `flip`, `color`, `jpeg_quality`, `exposure` or `max_frame_rate` while the video restarts after a `SET` of `framing`, `mirror` or `flip`. |
| `operation_not_supported` | `SET` on `frame_rate`, `auto_exposure_brightness`, `auto_white_balance_scene_color` or a counter. A path that needs the sensor, when the deck found no camera sensor or one other than the NT99141. |
| `internal_error` | The sensor did not answer. |
