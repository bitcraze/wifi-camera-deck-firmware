# Console Service

The Console Service carries human-readable console or log output over a common
UART link normal-service frame. It is intended primarily for development.

Console output is not machine-readable Control Data Model state and must not be mixed into the Control Service. Control paths may enable, disable, or configure console behavior in the future, but the console bytes themselves travel through this service.

The Console Service is described by a Service Descriptor using the canonical Service Contract `bitcraze.console`. Its numeric service ID is an opaque local handle for the Active session.

## Scope

The Console Service owns:

- human-readable console/log byte chunks,
- optional stream direction rules,
- optional development-time console controls that are specific to this stream.

The Console Service does not own:

- Control Data Model paths,
- machine-readable status or events,
- Link Management,
- CPX/CRTP/IP routing.

## Initial model

For MVP documentation purposes, the Console Service is a simple unstructured stream split into UART frames:

```text
Console Service payload = console bytes
```

The service does not define `meta.*`, schema modules, or path/value metadata. The `meta.*` convention applies only to the Control Service.

## Backpressure

Console frames are normal-service frames and consume Frame-Slot Credit. If there is no credit, the Console Service must not send.

Because console output is development-oriented and potentially high-volume, the implementation must decide where to apply throttling or dropping before it consumes link capacity. The link layer itself must not silently drop accepted frames.

Recommended MVP behavior:

- console disabled unless explicitly enabled for development, or enabled only in development builds,
- bounded producer-side buffer,
- drop or truncate console output before creating a Console Service frame if the producer buffer overflows,
- expose any console drop counter through Control Service status if useful.

Dropping console text is a Console Service/application policy decision. It is not a link-layer packet drop.

## Direction

Initial expected direction:

```text
Target -> Initiator: console/log output
```

A future interactive console could add Initiator-to-Target input, but this is
not part of the MVP.

## Open details

- Whether console is enabled by default in development builds.
- Whether console output is line-oriented or arbitrary bytes.
- Maximum console frame payload policy.
- Drop/truncation counters and where to expose them.
- Whether future interactive input is needed.
