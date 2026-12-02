# LEDs

The camera deck has two LEDs. Each shows one thing, independently of the
other:

- **Orange**: the WiFi connection.
- **Red/green**: the system, from not ready to streaming, or an error.

Red and green share one pin, so they are never on at the same time.

All blink patterns run from one common time base, so patterns with the same
cycle are in phase on both LEDs.

## Startup

There is no startup sequence. The LEDs are off during init, which takes about
1 s, because no task runs and interrupts are masked until the scheduler starts.

Before the scheduler starts, `main()` tells the LED module whether all
modules initialized successfully, with `led_set_system_init_result()`. From
the first run of the LED task:

- **All modules initialized**: the LEDs show the states below.
- **A module failed to initialize**: the LEDs show the system init failure
  pattern, and keep showing it until the deck is restarted. The console tells
  which module failed.

The system init failure pattern is red blinking, 250 ms on and 250 ms off,
with orange off. No other state blinks red.

The system init failure pattern covers only failures during initialization.
Problems found while running are shown by the normal states below and reported
on the console.

If the LED module itself fails to initialize, the LEDs show nothing; the
failure is only reported on the console.

## Orange: WiFi

| WiFi state | Orange |
|---|---|
| Disconnected (0) | Short flash every second (100 ms on, 900 ms off) |
| Connecting (1), connected without an IP address (2), or failed, trying to reconnect (4) | Blinking (500 ms on, 500 ms off) |
| Connected with an IP address (3) | On |

The WiFi states are those of `wifi.state`, see [WiFi](wifi.md#state-machine).

Orange shows connecting while the deck tries to connect, and disconnected only
when no join is active.

A wrong password is shown as connecting. The reason is reported on the console
and in `wifi.fail_reason`, see [Fail reasons](wifi.md#fail-reasons).

## Red/green: system

The first matching row applies:

| System state | Red/green |
|---|---|
| Error, one of:<br>- WiFi is in state "failed, trying to reconnect" (4). Ends when the deck reconnects.<br>- No camera sensor was found at startup, for example the camera is not connected. Lasts until restart.<br>- The stream failed: the UDP socket could not be created or bound, or receiving the client registration failed. Lasts until restart. | Red, on |
| Streaming to a client | Green, on |
| Ready to stream: the camera is capturing, the deck has an IP address and waits for a client | Green, blinking (500 ms on, 500 ms off) |
| Not ready, for example the camera is not capturing yet or the deck has no IP address | Green, short flash every two seconds (100 ms on, 1900 ms off) |

Streaming starts when a client registers, see [UDP smoke test](../README.md#udp-smoke-test).
The stream is sent over UDP, so the deck cannot tell when a client goes away:
green stays on after the client has left. It goes back to a short flash only
when the deck itself loses the network, and is on again when the network is
back.
