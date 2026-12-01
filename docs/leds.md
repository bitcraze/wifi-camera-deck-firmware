# LEDs

The camera deck has two LEDs. Each shows one thing, independently of the
other:

- **Red/green**: the WiFi connection.
- **Orange**: streaming, from the camera capturing to streaming to a client.

Red and green share one pin, so they are never on at the same time.

## Startup

At power on, the LEDs run a startup sequence of about 3 seconds: red, green,
then orange, each on for 250 ms with 250 ms off in between, twice. After that
the LEDs show the states below.

## Red/green: WiFi

| WiFi state | Red/green |
|---|---|
| Disconnected | Green, short flash every second (100 ms on, 900 ms off) |
| Connecting, or connected without an IP address | Green, blinking (500 ms on, 500 ms off) |
| Connected with an IP address | Green, on |
| Failed to join | Red, on |

The WiFi states are those of `wifi.state`, see [WiFi connection](wifi-connection.md).

## Orange: streaming

The first matching row applies:

| State | Orange |
|---|---|
| The stream failed: the UDP socket could not be created or bound, or receiving the client registration failed. The deck must be restarted. | Off |
| Streaming to a client | On |
| Ready to stream: the camera is capturing and the deck waits for a client | Blinking (500 ms on, 500 ms off) |
| Not ready, for example the camera is not capturing yet or the deck has no network | Short flash every second (100 ms on, 900 ms off) |

Streaming starts when a client registers, see [UDP smoke test](../README.md#udp-smoke-test).
The stream is sent over UDP, so the deck cannot tell when a client goes away:
the LED stays on after the client has left. It goes back to a short flash only
when the deck itself loses the network, and is on again when the network is
back.
