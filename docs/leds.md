# LEDs

The camera deck has two LEDs. Each shows one thing, independently of the
other:

- **Orange**: the WiFi connection.
- **Red/green**: the system, from not ready to streaming, or an error.

Red and green share one pin, so they are never on at the same time.

All blink patterns run from one common time base, so patterns with the same
cycle are in phase on both LEDs.

## Startup

When the LED module is initialized, green and orange are turned on solid. They
show that the deck has power and is initializing.

When the scheduler starts, the LED task runs the startup sequence, which shows
that all LEDs emit light:

| Step | Duration | LEDs |
|---|---|---|
| 1 | 500 ms | Green |
| 2 | 500 ms | Orange |
| 3 | 500 ms | Red |
| 4 | 500 ms | All off |

The sequence does not block.

After the startup sequence, the LEDs either show according to "System init
failed" or "Normal operation".

## System init failed

If system init failed, the LEDs show the system init failure pattern, and keep
showing it until the deck is restarted. The console tells which module failed.

The system init failure pattern is red blinking, 250 ms on and 250 ms off,
with orange off. No other state blinks red. A failed init does not skip the
startup sequence, so the failure pattern starts 2 s after the scheduler.

The system init failure pattern covers only failures during initialization.
Problems found while running are shown by the normal states below and reported
on the console.

If the LED module itself fails to initialize, the failure is only reported on
the console. The LEDs stay off if the GPIO device is not found, and stay green
and orange if the LED task could not be created.


## Normal operation

If system init succeeds, normal operation starts. The LEDs show status
according to the following sub-sections.

### Orange: WiFi

| WiFi state | Orange |
|---|---|
| Idle (0) | Short flash every second (100 ms on, 900 ms off) |
| Connecting (1), connected while the network is not up (2), or failed (3) | Blinking (500 ms on, 500 ms off) |
| Connected (2), and the network up | On |

The WiFi states are those of `wifi.state`, see [WiFi](wifi.md#state), and the
network is up when `network.ipv4.state` is 2, see [Network](network.md). In AP
mode with a static or server address the network is up as soon as the AP is.

Orange blinks while the deck tries to join, and shows idle only when no link
is active.

### Red/green: system

The first matching row applies:

| System state | Red/green |
|---|---|
| Error, one of:<br>- WiFi is in state failed (3). In station mode the deck keeps trying, and it ends when the deck is connected again. An AP that could not start is not retried.<br>- No camera sensor was found at startup, for example the camera is not connected. Lasts until restart.<br>- The stream failed: the UDP socket could not be created or bound, or receiving the client registration failed. Lasts until restart. | Red, on |
| Streaming to a client | Green, on |
| Ready to stream: the camera is capturing, the deck has an IP address and waits for a client | Green, blinking (500 ms on, 500 ms off) |
| Not ready, for example the camera is not capturing yet or the deck has no IP address | Green, short flash every two seconds (100 ms on, 1900 ms off) |

Streaming starts when a client registers, see [UDP smoke test](../README.md#udp-smoke-test).
The stream is sent over UDP, so the deck cannot tell when a client goes away:
green stays on after the client has left. It goes back to a short flash only
when the deck itself loses the network, and is on again when the network is
back.
