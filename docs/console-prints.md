# Console prints

The Camera Deck console has two readers, in this order:

1. The end user, who reads it to understand what is wrong with their deck.
2. Bitcraze, who receives it from the end user to understand and reproduce the
   problem.

The console therefore states, in plain language, what the deck is doing and
what went wrong. It does not give advice on what the user should do.

How console output reaches the Crazyflie is described in
[Camera Deck console implementation](console-implementation.md).

## Example output

Normal start-up and streaming:

```text
[   0.012] Camera Deck firmware 2026.12 (a1b2c3d) built 2026-12-01
[   0.013] SYS    QCC743 rev 1, RAM 280 KB, PSRAM 4096 KB
[   0.410] CAM    Camera sensor OV3660, 640x480, quality 50
[   0.502] WIFI   Connecting to "LabNet"
[   2.871] WIFI   Connected, channel 6, signal -58 dBm, IP 192.168.1.42
[   2.880] NET    Reachable as cameradeck-3.local
[   2.881] STREAM Waiting for a client
[  15.204] STREAM Streaming to 192.168.1.10
[  20.000] API    Quality changed from 50 to 70
[  75.204] STATS  29.8 fps, signal -60 dBm, 120 KB memory free
```

Problems:

```text
[   0.402] CAM    ERROR Camera sensor not detected
[   4.113] WIFI   ERROR Authentication failed for "LabNet"
[  31.870] WIFI   WARN  Disconnected (access point not found)
[  31.871] STREAM Paused, WiFi disconnected
[ 140.531] STREAM WARN  Low frame rate: 8 fps, signal -82 dBm
[ 140.532] STREAM WARN  412 of 9000 packets not sent in the last 60 s
```

## Line format

Each line has the same structure:

```text
[  uptime] TAG    [SEVERITY] Message
```

- **Uptime** in seconds since start-up, e.g. `[   12.345]`, so the order and
  timing of events can be followed.
- **Module tag**, fixed width:

  | Tag | Covers |
  | --- | --- |
  | `SYS` | The deck itself: chip, memory |
  | `CAM` | The camera sensor and its settings |
  | `WIFI` | The WiFi connection |
  | `NET` | How the deck can be reached on the network |
  | `STREAM` | Streaming to a client |
  | `API` | Changes made through the API Service |
  | `UART` | The link to the Crazyflie |
  | `STATS` | The periodic status line |

- **Severity**, only when something is wrong: `WARN` or `ERROR` after the tag.
  Normal lines have no severity marker.

The first line, which identifies the firmware, has no tag.

## Contents

- **Firmware identity.** The first line gives the firmware version, whether
  the build has local changes, and the build date.
- **Hardware.** At start-up, the facts that matter for support: chip revision,
  available memory, and the detected camera sensor.
- **Configuration.** The configuration in use (resolution, quality, WiFi
  network) and every change to it, including changes made through the API
  Service. Bitcraze needs this to reproduce the user's setup.
- **Radio conditions.** Channel and signal strength when connecting, and
  signal strength in the periodic status line.
- **State changes.** One line when the deck changes state, e.g. WiFi connected
  or disconnected, client registered, stream paused or resumed. Progress
  messages such as "Initializing all modules..." or "Starting wifi..." are not
  printed.
- **Status codes** are translated into plain text. The number may follow in
  parentheses when it helps Bitcraze, e.g. the WiFi fail reason.
- **No secrets.** The WiFi password is never printed. The network name is.

## Language

- Plain language that an end user can follow without knowing the firmware's
  internals. Terms such as `netbuf`, `deadline`, `mDNS`, `DVP` or `PSRAM trim`
  are avoided.
- No hints or advice ("check the cable", "move closer"). The console reports
  facts; interpretation is left to the user and to Bitcraze.

## Volume

The console keeps a limited history and drops the oldest output when it is
full. Keeping the volume low means the start-up lines are still there when the
user opens the console.

- Events that can repeat at a high rate, such as a skipped frame, a packet that
  could not be sent, or a failed buffer allocation, are counted, not printed one
  by one. The counts are reported in a summary line at a low rate, e.g. every
  60 s, and only when non-zero.
- The periodic `STATS` line is printed at a low rate, e.g. every 60 s.

## Developer output

Low-level output that only helps firmware developers, such as register and
flash configuration dumps, SDK component versions and debug traces, is not
printed in release builds. It is available in debug builds.

## SDK and WiFi stack output

The SDK and the WiFi stack print their own lines, e.g. RF parameters at
start-up and each step of a WiFi connection. These lines reach the console
unchanged and are mixed with the deck's own lines. They do not follow the line
format above: they have no uptime, tag or severity.

This output is currently kept. Part of it comes from prebuilt libraries that
print directly, without a log level, so it cannot be turned off by a setting.
