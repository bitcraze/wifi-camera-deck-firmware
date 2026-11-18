# Control Service implementation design

This document describes how the [Control Service](common/control-service.md)
is implemented in the Camera Deck firmware, from an incoming Link unit to the
functions that a path refers to.

Schema Modules are out of scope for now. The only exception is that
`meta.schema_modules` is provided and returns an empty table, see
[The `meta.schema_modules` entry](#the-metaschema_modules-entry).

The deck sends `NOTIFY` messages, see [Notification design](#notification-design).
`NOTIFY` is not part of version `0.0` of the
[Control Service protocol](common/control-service.md), which otherwise
describes what the deck implements. Everything else in this document is
version `0.0`. The protocol does not say what a `0.0` client does with a
`NOTIFY`. The Crazyflie firmware classifies every message with a kind of
`0xc0` or above as unsolicited and drops it after it has taken it from its
receive slot (`syslink2_control_service.c`), so a `NOTIFY` does not disturb
its requests.

## Definitions

**Component**:
A component is a subdirectory of `src`.

**Entry**:
One registered path of the Control Service, with its value type and what can
be done with it.

**Entry table**:
All entries, as one array.

**Registry**:
The part of the Control Service that holds the entry table and finds the entry
for a path.

**Registration macro**:
A macro that a programmer writes in application code to make a value available
as a path of the Control Service.

**Entry macro**:
The one macro that creates an entry in the entry table. Only the
registration macros use it.

## Overview

The Control Service exposes values in the firmware to a client as paths, e.g.
`stream.mjpeg_quality`. A client reads a value with `GET` and writes it with
`SET`. The deck tells the client that a value changed with `NOTIFY`. The
design has three parts:

- the request path, which every request passes
through at runtime,
- the notification path, which sends a `NOTIFY` when application code says
that a value changed, and
- registration, which builds the entry table at
build time.

### Request path

A request arrives as a UART Link unit addressed to the Control Service
handle. The UART runtime copies the payload, unparsed, to the Control Service
with `controlservice_submit_request()` and returns at once. The Control
Service handles the request in a task of its own, the control task. It
parses the operation, the request id and the path, and for a `SET` also
decodes the value. The GET or SET handler then asks the registry for the
entry of the path, checks that the operation and the value type are allowed,
and calls the get or set function of the entry. The result is written as a
`VALUE`, `OK` or `ERROR` response into a buffer, which the control task hands
back to the runtime through the response handler. `main.c` sets
`uartruntime_submit_control_response()` as the response handler with
`controlservice_set_response_handler()`, so the Control Service does not
depend on the runtime. The runtime sends the response on the same service
handle. See [Request design](#request-design)
for the details.

The get and set functions run in the control task, not in the UART runtime.
They are synchronous and may block, for example on an I2C transfer, without
delaying the UART Link. See
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions).

### Notification path

Code that changes a value calls `controlservice_notify(path)`. It marks the
entry as changed and wakes the control task, and never blocks. Between
requests, the control task reads the current value with the get function of
the entry, builds a `NOTIFY` message and hands it to the runtime through the
notify handler. `main.c` sets `uartruntime_submit_control_notify()` as the
notify handler with `controlservice_set_notify_handler()`. The runtime sends
the `NOTIFY` on the Control Service handle when no request or response is in
progress. See [Notification design](#notification-design) for the details.

### Registration

A path is registered in application code with one of the registration
macros. They expand to the entry macro, which creates one entry. At compile
time, each entry becomes an object in a section of its own in the
object file. A build step then checks that the paths are valid and unique.
At link time, the linker script collects the sections into the entry table
in flash, between the symbols `g_controlservice_start` and
`g_controlservice_end`. At startup, `controlservice_init()` passes the table
to the registry, which the GET and SET handlers use to find an entry. See
[Registration design](#registration-design) for the details.

#### Registering an entry

A developer picks one of the registration macros, see
[API for the control service](#api-for-the-control-service)

## Architecture

These are the components that are involved in the control service:

| Component | Part of the design |
| --- | --- |
| `uartlink`, `uartruntime` | [Link dispatch](#link-dispatch) and the sending of `NOTIFY` messages, see [Notification design](#notification-design). `uartruntime_core.c` calls `controlservice_submit_request()` and `controlservice_notify_handler_ready()`. `uartruntime.c` provides `uartruntime_submit_control_response()`, which `main.c` sets as the response handler, and `uartruntime_submit_control_notify()`, which `main.c` sets as the notify handler. The dependency goes one way: the runtime depends on the Control Service, not the other way around. |
| `controlservice` | The request design, the notification design and the registration design: the control task, message parsing, value encoding and decoding, the registry, the handlers, the notification flags, the get and set functions for variables and the registration macros. |
| A component that owns a value, e.g. `mjpegstreamer` | The registration line for the value, next to the code that owns it, and the calls of `controlservice_notify()` where the value changes. |
| `main.c` | Calls `controlservice_init()` and `controlservice_start()`, see [Linking](#linking) and [The control task](#the-control-task). Wires the runtime to the Control Service: sets `uartruntime_submit_control_response()` as the response handler with `controlservice_set_response_handler()` and `uartruntime_submit_control_notify()` as the notify handler with `controlservice_set_notify_handler()`, before `uartruntime_start()`, see [Link dispatch](#link-dispatch). |

Two parts of the [entry table](#entry-table) are outside `src`: the linker
script `bsp/camera_deck/qcc743_flash.ld` collects the entries into the table,
and the build step `scripts/check-control-paths.sh` checks the paths.

### controlservice component

The units of [src/controlservice/](../../src/controlservice/):

| Unit | Content |
| --- | --- |
| `controlservice` | The header is the public interface: the four registration macros, `controlservice_init()`, `controlservice_start()`, `controlservice_response_handler_t`, `controlservice_set_response_handler()`, `controlservice_submit_request()`, `controlservice_handle_request_message()`, `controlservice_error_detail()`, `controlservice_notify()`, `controlservice_notify_handler_t`, `controlservice_set_notify_handler()` and `controlservice_notify_handler_ready()`. The source file has [message parsing](#control-service-message-parsing), the [GET handler](#get-handler), the [SET handler](#set-handler), `controlservice_init()`, which gives the entry table of the linker script to the registry and clears the notification flags, and [the control task](#the-control-task): `controlservice_start()`, `controlservice_set_response_handler()`, `controlservice_submit_request()`, `controlservice_set_notify_handler()`, `controlservice_notify_handler_ready()`, `controlservice_wake_task()`, the request buffer, the `NOTIFY` message buffer and the task that calls `controlservice_handle_request_message()`, hands the response to the response handler and then hands pending `NOTIFY` messages to the notify handler. It and `controlservice_notify` are the units of the component that use FreeRTOS: this unit for the task, `controlservice_notify` for critical sections around the flags. |
| `controlservice_protocol` | Header only. The operation codes and error codes of the [Control Service protocol](common/control-service.md), which is their source of truth. |
| `controlservice_value` | The value type codes, `controlservice_value_t` and [value encoding and decoding](#value-encoding-and-decoding). |
| `controlservice_entry` | Header only. The signatures of the get and set functions (`controlservice_get_fn_t` and `controlservice_set_fn_t`) and `controlservice_entry_t`, see [Entries](#entries). The registration macros, the registry and the GET and SET handlers all use the entry, so it has a header of its own. |
| `controlservice_registry` | The [registry](#registry): `controlservice_init_registry()` and `controlservice_find_entry()`, and for the notification flags `controlservice_entry_count()`, `controlservice_entry_at()` and `controlservice_entry_index()`, which map between an entry and its index in the table. The header is shared by the files of the component and the host tests. |
| `controlservice_helpers` | The header has what the registration macros expand to: the entry macro `CONTROL`, the `_Generic` tables, `controlservice_range_t` and the [get and set functions for variables](#get-and-set-functions-for-variables), which the `_Generic` tables refer to. |
| `controlservice_meta` | The `meta.schema_modules` entry and its get function. The header is shared with the host tests. |
| `controlservice_notify` | The [notification](#notification-design) flags: `controlservice_notify()`, declared in `controlservice.h`, and the functions the control task uses to take a flag and build the `NOTIFY` message: `controlservice_notify_reset()`, `controlservice_notify_take()`, `controlservice_notify_restore()` and `controlservice_notify_build()`, and the counters `controlservice_notify_get_ignored()` and `controlservice_notify_get_dropped()`. The header also declares `controlservice_wake_task()`, which `controlservice.c` implements. The header is shared by `controlservice.c` and the host tests. |
| `controlservice_error` | The [error detail](#error-detail) of the current request: `controlservice_error_detail()`, declared in `controlservice.h`, and the functions the handlers use to clear, read and cut it. |

### Compile dependencies

The units depend on each other at compile time as follows. An arrow from A to
B means that a file of A includes the header of B. A solid arrow is an include
in the header of A, so B is also visible to every file that includes the
header of A. A dashed arrow is an include in the source file of A, so B stays
private to A.

Every header compiles on its own and includes only the headers below it, so
the include order does not matter. `controlservice.h` includes
`controlservice_entry.h` directly, although it also gets it through
`controlservice_helpers.h`, because the get and set functions of `CONTROL_FN`
must match the signatures in it. `controlservice.h` includes
`controlservice_protocol.h`, because the get and set functions of `CONTROL_FN`
return its error codes. `controlservice_helpers.h` must be reachable
from `controlservice.h`, because the registration macros expand in the file
that uses them. `controlservice_registry.h` is not reachable from
`controlservice.h`, so the registry is not part of the public interface.
`controlservice_error.h` is not reachable from `controlservice.h` either: a get
or set function sets the [error detail](#error-detail) with
`controlservice_error_detail()`, which is declared in `controlservice.h`, and
only `controlservice.c` uses the functions that clear, read and cut it.
`controlservice_notify.h` is not reachable from `controlservice.h` either:
application code calls `controlservice_notify()`, which is declared in
`controlservice.h`, and only `controlservice.c` and the host tests use the
functions that take, restore and build a notification.

```mermaid
flowchart TB
    META["controlservice_meta"]
    CS["controlservice"]
    ERR["controlservice_error"]
    NOTIFY["controlservice_notify"]
    REG["controlservice_registry"]
    HELP["controlservice_helpers"]
    ENTRY["controlservice_entry"]
    VAL["controlservice_value"]
    PROTO["controlservice_protocol"]

    META -.-> CS
    META --> VAL
    CS --> HELP
    HELP --> ENTRY
    CS --> ENTRY
    CS --> VAL
    CS --> PROTO
    CS -.-> REG
    CS -.-> ERR
    ERR -.-> CS
    CS -.-> NOTIFY
    NOTIFY -.-> CS
    NOTIFY -.-> REG
    REG --> ENTRY
    HELP -.-> CS
    HELP -.-> PROTO
    HELP --> VAL
    ENTRY --> VAL
```

### Flow chart

The units and components depend on each other and on the other components as follows. A
solid arrow is a function call by name. A dashed arrow is a dependency through
an entry: either a registration macro that places the entry in the entry table
at build time, or a call through the `get_fn` or `set_fn` pointer of the
entry, or a call through the response handler or notify handler pointer. A thick arrow is
direct access to the entry table: either through the
symbols of the linker script, or through a pointer to the table.

```mermaid
flowchart LR
    RT["uartruntime_core.c"]
    RTT["uartruntime.c"]
    MAIN["main.c"]

    subgraph controlservice
        CS["controlservice.c"]
        VAL["controlservice_value.c"]
        REG["controlservice_registry.c"]
        VAR["controlservice_helpers.c"]
        META["controlservice_meta.c"]
        ERR["controlservice_error.c"]
        NOTIFY["controlservice_notify.c"]
    end

    TABLE[("Entry table,<br/>collected by the linker script")]

    subgraph owner ["Component that owns a value, e.g. mjpegstreamer"]
        OWN["File that registers the entry"]
    end

    RT -->|"controlservice_submit_request()"| CS
    RT -->|"controlservice_notify_handler_ready()"| CS
    CS -.->|"response handler<br/>(uartruntime_submit_control_response)"| RTT
    CS -.->|"notify handler<br/>(uartruntime_submit_control_notify)"| RTT
    MAIN -->|"controlservice_init()<br/>controlservice_start()<br/>controlservice_set_response_handler()<br/>controlservice_set_notify_handler()"| CS

    CS -->|"controlservice_decode_value()<br/>controlservice_encode_value()"| VAL
    CS -->|"controlservice_find_entry()"| REG
    CS -->|"controlservice_init_registry()"| REG
    CS -->|"controlservice_error_detail_begin()<br/>controlservice_error_detail_end()<br/>controlservice_error_detail_get()<br/>controlservice_utf8_prefix_len()<br/>controlservice_error_detail()"| ERR
    VAR -->|"controlservice_error_detail()"| ERR
    OWN -->|"controlservice_error_detail()"| ERR
    OWN -->|"controlservice_notify()"| NOTIFY
    NOTIFY -->|"controlservice_wake_task()"| CS
    CS -->|"controlservice_notify_reset()<br/>controlservice_notify_take()<br/>controlservice_notify_restore()<br/>controlservice_notify_build()"| NOTIFY
    NOTIFY -->|"controlservice_find_entry()<br/>controlservice_entry_count()<br/>controlservice_entry_at()<br/>controlservice_entry_index()"| REG
    NOTIFY -->|"controlservice_encode_value()"| VAL
    CS ==>|"g_controlservice_start<br/>g_controlservice_end"| TABLE
    REG ==>|"finds the entry"| TABLE

    OWN -.->|"CONTROL_VAR, CONTROL_RANGE,<br/>CONTROL_FN, CONTROL_DEBUG"| TABLE
    META -.->|"CONTROL_FN"| TABLE

    CS -.->|"get_fn, set_fn<br/>(CONTROL_VAR, CONTROL_RANGE)"| VAR
    CS -.->|"get_fn, set_fn<br/>(CONTROL_FN)"| OWN
    CS -.->|"get_fn<br/>(meta.schema_modules)"| META
    NOTIFY -.->|"get_fn<br/>(for the NOTIFY value)"| OWN
    VAR -.->|"reads and writes the variable<br/>through ctx"| OWN
```

### Sequence diagram

The files call each other as follows for a request that succeeds, for an
entry registered with `CONTROL_VAR` or `CONTROL_RANGE`:

```mermaid
sequenceDiagram
    participant C as Client
    box uartruntime
        participant RT as uartruntime_core.c
    end
    box controlservice
        participant CS as controlservice.c
        participant VAL as controlservice_value.c
        participant REG as controlservice_registry.c
        participant VAR as controlservice_helpers.c
    end
    box Component that owns the value
        participant OWN as File that registers the entry
    end

    C->>RT: Link unit with the request
    RT->>CS: controlservice_submit_request()
    Note over CS: copies the request,<br/>notifies the control task
    CS-->>RT: accepted
    Note over RT: keeps the RX slot occupied
    Note over CS: control task wakes up
    CS->>CS: controlservice_handle_request_message()
    Note over CS: parses operation, request_id and path
    alt GET
        CS->>REG: controlservice_find_entry()
        REG-->>CS: entry
        CS->>VAR: get_fn of the entry
        VAR->>OWN: reads the variable through ctx
        VAR-->>CS: controlservice_value_t
        CS->>VAL: controlservice_encode_value()
        VAL-->>CS: wire TLV
        Note over CS: writes the VALUE response
    else SET
        CS->>VAL: controlservice_decode_value()
        VAL-->>CS: controlservice_value_t
        CS->>REG: controlservice_find_entry()
        REG-->>CS: entry
        CS->>VAR: set_fn of the entry
        Note over VAR: checks the range, for CONTROL_RANGE
        VAR->>OWN: writes the variable through ctx
        VAR-->>CS: no error
        Note over CS: writes the OK response
    end
    CS->>RT: response handler: uartruntime_submit_control_response()
    Note over RT: stores the response as pending
    RT-->>C: Link unit with the response
    Note over RT: releases the RX slot<br/>after the TX ack
```

`controlservice_submit_request()` and the RX callback run in the UART
runtime. Everything from "control task wakes up" until the call of the
response handler, `uartruntime_submit_control_response()`, runs in the control
task, without the runtime lock.

A step that fails ends the request with an ERROR response instead. For an
entry registered with `CONTROL_FN`, the get and set functions are in the file
that registers the entry, and `controlservice_helpers.c` is not involved.

A `NOTIFY` goes through the files as follows, for a set function that changes
another path. The `NOTIFY` is handed over after the `OK`:

```mermaid
sequenceDiagram
    participant C as Client
    box uartruntime
        participant RT as uartruntime_core.c
        participant RTT as uartruntime.c
    end
    box controlservice
        participant CS as controlservice.c
        participant NOT as controlservice_notify.c
        participant REG as controlservice_registry.c
        participant VAL as controlservice_value.c
    end
    box Component that owns the value
        participant OWN as File that registers the entry
    end

    Note over CS: control task handles a SET
    CS->>OWN: set_fn of the entry
    OWN->>NOT: controlservice_notify("other.path")
    NOT->>REG: controlservice_find_entry()
    REG-->>NOT: entry
    Note over NOT: sets the pending flag of the entry
    NOT->>CS: controlservice_wake_task()
    OWN-->>CS: no error
    CS->>RTT: response handler: uartruntime_submit_control_response()
    Note over CS: no request in progress:<br/>send pending notifications
    CS->>NOT: controlservice_notify_take()
    NOT-->>CS: index of the entry, flag cleared
    CS->>NOT: controlservice_notify_build()
    NOT->>REG: controlservice_entry_at()
    NOT->>OWN: get_fn of the entry
    OWN-->>NOT: controlservice_value_t
    NOT->>VAL: controlservice_encode_value()
    NOT-->>CS: NOTIFY message
    CS->>RTT: notify handler: uartruntime_submit_control_notify()
    RTT-->>CS: true (taken)
    Note over RT: sends the response first,<br/>then the NOTIFY when no<br/>response is owed
    RT-->>C: Link unit with the response
    RT-->>C: Link unit with the NOTIFY
    RT->>CS: controlservice_notify_handler_ready()<br/>after the TX ack of the NOTIFY
```

When the notify handler returns false, because the runtime still holds the
previous `NOTIFY`, the control task restores the flag with
`controlservice_notify_restore()` and waits. The runtime wakes it again with
`controlservice_notify_handler_ready()`.

## Request design

This is the overview of the request:

```text
UART Link unit
  → Link dispatch                      copies the payload, unparsed
  → control task                       picks up the request
  → message parsing                    operation, request_id, path, value
  → value decoding                     wire TLV → controlservice_value_t
  → GET or SET handler
      → registry lookup                path → entry
      → get_fn or set_fn of the entry
  → value encoding                     controlservice_value_t → wire TLV
  → OK, VALUE or ERROR response
  → Link dispatch                      sends the response
```

- [Link dispatch](#link-dispatch) hands each Link unit for the Control
  Service handle to the Control Service and sends back the response.
- [The control task](#the-control-task) handles one request at a time, from
  message parsing to the response, outside the UART runtime. Between
  requests, it also sends the pending `NOTIFY` messages, see
  [Notification design](#notification-design).
- [Message parsing](#control-service-message-parsing) turns the bytes into
  an `(operation, request_id, path, value)` tuple and routes by operation. It
  does not know which paths exist.
- [Value encoding and decoding](#value-encoding-and-decoding) converts
  between the wire format and `controlservice_value_t`, a typed C value.
- The entry table has one [entry](#entries) per path, and
  the [registry](#registry) finds the entry for a path. An entry holds the path, the value type, a get function, a set
  function and a context pointer. Which functions are present gives the
  access: read-only, write-only or read-write.
- The [GET handler](#get-handler) and the [SET handler](#set-handler) look
  up the entry, check that the operation and the value type are allowed, call
  the function of the entry and map the result to a response. `CMD` is not
  part of version `0.0` and is answered with `ERROR unknown_operation`.

The handlers and the registry are generic. Everything that is specific to a
path is in its entry.

### Link dispatch

The UART Link (`uartlink`, `uartruntime`) delivers each normal-service Link
unit addressed to the Control Service handle to the Control RX callback in
`uartruntime_core.c`. The callback runs on the UART RX task with the runtime
lock held, and the payload is only borrowed for the call, see
[Service Catalog](uart-profile.md#service-catalog). The Link layer does not look inside the
payload.

The callback passes the payload to `controlservice_submit_request()`, which
copies it into the request buffer of the Control Service, notifies the
control task and returns. It never blocks. The callback then returns
`UARTLINK_RX_RETAIN`, so the runtime keeps the single Control RX slot while
the request is handled.

The control task does not call the runtime by name. `main.c` wires the two
together: it sets `uartruntime_submit_control_response()` as the response
handler of the Control Service with `controlservice_set_response_handler()`,
and `uartruntime_submit_control_notify()` as the notify handler with
`controlservice_set_notify_handler()`, after `uartruntime_init()` and before
`uartruntime_start()`:

```c
controlservice_set_response_handler(uartruntime_submit_control_response);
controlservice_set_notify_handler(uartruntime_submit_control_notify);
uartruntime_start();
```

The handlers are then set before the first request can arrive, so the handler
pointers need no lock. Until a response handler is set,
`controlservice_submit_request()` refuses every request. Until a notify
handler is set, notifications stay pending. Without
`CONFIG_ENABLE_UART_RUNTIME`, no handler is set, nothing submits requests and
no `NOTIFY` is sent.

When the control task has a response, it calls the response handler,
`uartruntime_submit_control_response()`. That function takes the runtime lock
for a short time, copies the response into the pending Control response of the
runtime and wakes the runtime task. From there, the runtime works as before:
it sends the pending response, and releases the RX slot, which gives the
client new credit, after the TX ack of the response. A response of length 0
is not sent; the RX slot is released at once, see
[The control task](#the-control-task).

With one RX slot, at most one Control request exists in the deck at any time:
in the request buffer, in the control task, or as a pending response in the
runtime. The Control Service therefore needs one request buffer, and the
runtime one pending response. For notifications, the Control Service has one
`NOTIFY` message buffer and the runtime one pending `NOTIFY`, see
[Notification design](#notification-design).

`controlservice_submit_request()` refuses a request while the previous one is
still being handled. That cannot happen while the client respects its credit,
so a refusal is a fault of the runtime, not of the client.

The runtime passes the payload size that was negotiated for the Link as the
capacity of the response buffer, from `uartlink_get_negotiated_payload()`,
together with the request. It does not pass the size of its own buffer, which
is larger. A response that the Control Service writes then always fits in one
Link unit, so the send is never refused because of its size.

The Crazyflie negotiates a payload of 64 bytes. A request or a response is
then at most 64 bytes.

The Control Service only sees a request, a buffer and a capacity. It does not
call `uartlink` and does not know about the negotiated payload.

#### Link re-established during a request

The Link can be established again while the control task is handling a
request. Today the runtime clears its Control state when the session
generation changes, in `runtime_sync_link_session()`. With the control task,
the runtime also has to handle the request that is still in progress:

- When the callback hands a request over, the runtime records that a Control
  request is in progress, and the session generation it belongs to.
- When `uartruntime_submit_control_response()` is called for a request from an
  older session, the runtime drops the response. A `SET` that completed is
  still applied in the deck; only the answer is lost.
- The runtime opens Control credit in the new session only when no request is
  in progress. The request buffer is then free before a new request can
  arrive.

The first Control request in a new session therefore waits until the get or
set function of the old request has returned.

A new session also affects the `NOTIFY` that the runtime holds:

- A `NOTIFY` that is pending, not yet handed to the transport, is kept and
  sent in the new session. It is the current value of a path, whatever the
  session.
- A `NOTIFY` that was handed to the transport but not yet acknowledged is lost
  with the old session. The runtime calls
  `controlservice_notify_handler_ready()`, so the control task can hand over
  the next one. The value is not sent again until the path is notified again.

### The control task

The control task is owned by the `controlservice` component. Following
[Application Software Architecture](../application-software-architecture.md),
the component has one init function and one start function:

- `controlservice_init()` gives the entry table to the registry, see
  [Linking](#linking).
- `controlservice_start()` creates the control task.

`controlservice_init()` also clears the notification flags.

`main.c` calls both, and sets the response handler and the notify handler,
before `uartruntime_start()`, so the task exists before the first request can
arrive.

The control task waits for a FreeRTOS task notification. Three functions wake
it:

- `controlservice_submit_request()`, when a request arrives
- `controlservice_notify()`, when a path is marked as changed
- `controlservice_notify_handler_ready()`, when the runtime can take the next
  `NOTIFY`

When it wakes up, the task first handles the request in progress, if there is
one: it calls `controlservice_handle_request_message()` with the request
buffer and hands the response to the response handler, see
[Link dispatch](#link-dispatch). It handles one request at a time. It then
sends the pending notifications, see
[Notification design](#notification-design), until none is pending, the
notify handler is busy, or a new request arrives. A new request stops the
loop, so a request never waits for more than one `NOTIFY` to be built.
`controlservice_wake_task()` does nothing before the task is created, so
`controlservice_notify()` may be called before `controlservice_start()`; the
flag then stays set until the task runs.

The task calls the response handler exactly once for every
request that `controlservice_submit_request()` accepted. A request that is
shorter than the message header has no `request_id`, so it cannot be
answered: `controlservice_handle_request_message()` writes no response. The
task then hands over a response of length 0. The runtime sends nothing and
only releases the RX slot, which gives the client new credit.

The task priority is `TASK_PRIORITY_CONTROL` in `src/app_config.h`. The
control task runs the get and set functions, which may block. Its priority is
therefore:

- below the UART tasks, so that the Link keeps running while a function
  blocks
- above the streaming work (camera, MJPEG streamer and WiFi), so that requests
  are answered under streaming load

`tests/uart_link/test_app_config_priorities.c` checks this order at compile
time.

The stack size is decided in the implementation. The stack must have room for
the deepest get or set function. Get functions also run when a `NOTIFY` is
built, from `controlservice_notify_build()`.

`controlservice_handle_request_message()` itself does not change. It is still
called with a request, a response buffer and a capacity, and the host tests
call it directly.

#### A function that does not return

A get or set function that never returns stops the control task. With one RX
slot, no further Control request is answered, and establishing the Link again
does not help, because the runtime waits for the request in progress before it
opens credit. Only a reboot recovers.

The Control Service does not detect this. A blocking function should therefore
use a timeout on each blocking call, see
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions).
The client needs a request timeout of its own, so that it does not wait
forever for a response.

### Control Service message parsing

`controlservice_handle_request_message()` parses the message header:

```text
operation:u8
request_id:u8
```

and routes by `operation`:

- `GET` → path parsing → GET handler
- `SET` → path parsing, value parsing → SET handler
- other, including `CMD` → `ERROR unknown_operation`

`CMD` is not part of version `0.0`. The rest of a `CMD` message is not parsed,
so the answer is the same whatever follows the `request_id`. The route, the
entry field and the handler for commands are added together when commands are
designed.

This layer knows nothing about which paths exist. It only turns bytes into a
`(operation, request_id, path, value)` tuple and turns handler results into
`OK`, `VALUE` or `ERROR` responses.

### Value encoding and decoding

Values are converted between the wire Type Length Value (TLV) format and a typed C value:

```c
typedef struct {
    uint8_t type;
    size_t len;              // for string and bytes
    union {
        bool b;
        uint8_t u8;   int8_t i8;
        uint16_t u16; int16_t i16;
        uint32_t u32; int32_t i32;
        uint64_t u64; int64_t i64;
        const uint8_t *data; // string and bytes; SET: points into the message
    };
} controlservice_value_t;

bool controlservice_decode_value(const uint8_t *msg, size_t msg_len,
                                 size_t *offset, controlservice_value_t *out);
bool controlservice_encode_value(const controlservice_value_t *value,
                                 uint8_t *buf, size_t capacity, size_t *len);
```

Decoding validates the value as described in
[Value encoding](common/control-service.md#value-encoding) and converts
little-endian integers. Encoding does the reverse. The GET and SET handlers
only work with `controlservice_value_t` and do not depend on specific types.

#### Value type codes

The value type codes are plain constants in
[controlservice_value.h](../../src/controlservice/controlservice_value.h), one per type in
[Value encoding](common/control-service.md#value-encoding).

#### Value types in version 0.0

| Value type | `CONTROL_VAR`, `CONTROL_RANGE` | `CONTROL_FN` | On the wire |
| --- | --- | --- | --- |
| `BOOL`, `U8`, `I8`, `U16`, `I16`, `U32`, `I32` | Yes | Yes | Decoded and encoded |
| `U64`, `I64` | No, compile error | Yes, the functions handle the locking | Decoded and encoded |
| `STRING`, `BYTES` | No, compile error | Yes | Decoded and encoded |
| `NULL` | No | No | Decoded only |

`NULL` is not the type of any entry. It is still decoded, so a SET with a
`NULL` value is answered with `ERROR unsupported_value_type` and not with
`ERROR malformed_message`.

### GET handler

1. Look up the path with `controlservice_find_entry`. Not found → `ERROR unknown_path`.
2. `get_fn` is `NULL` → `ERROR operation_not_supported`. GET is not defined for
   write-only paths.
3. Set `out.type` to the entry's type and call `get_fn(entry->ctx, &out)`. A
   non-zero return is sent as `ERROR` with that code.
4. Encode the value. If it does not fit in the response buffer →
   `ERROR internal_error`.
5. Send `VALUE`.

An `ERROR` response is 4 bytes, and the smallest payload that a Link can
negotiate is 31 bytes, so the `ERROR` response always fits. Every request with
a `request_id` therefore gets a response. This matters because the runtime
only gives the client new control credit after a response has been sent: a
response that could not be sent would block the Control Service until the Link
is established again.

### SET handler

1. Look up the path with `controlservice_find_entry`. Not found → `ERROR unknown_path`.
2. `set_fn` is `NULL` → `ERROR operation_not_supported`.
3. The value's type must equal the entry's type exactly. Otherwise →
   `ERROR unsupported_value_type`, with the detail `expected <type>, got
   <type>`. No implicit widening or narrowing.
4. Call `set_fn(entry->ctx, &in)`. A non-zero return is sent as `ERROR` with
   that code.
5. Send `OK`.

The error codes used by the handlers are the v1 error codes defined in
[Error codes](common/control-service.md#error-codes).

The handlers send the code that a get or set function returns unchanged. They
do not check that it is one of the codes a function is allowed to return, see
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions).

### Error detail

An `ERROR` response carries a UTF-8 `detail` that tells a person why the
request failed. A get or set function sets it by calling
`controlservice_error_detail(fmt, ...)` just before it returns an error code:

```c
if (streaming) {
    controlservice_error_detail("stop the stream before changing resolution");
    return CONTROLSERVICE_ERROR_BUSY;
}
```

- The text is formatted like `printf()` into one buffer of
  `CONTROLSERVICE_ERROR_DETAIL_MAX_BYTES` (60) bytes, which is what fits in an
  `ERROR` with the 64-byte message limit. Longer text is cut, and never inside a
  UTF-8 character.
- `controlservice_handle_request_message()` clears the detail before and after
  each request, so a detail is only sent with the request that set it.
- `write_error()` sends the detail with every `ERROR`, cut to the response
  capacity. A detail set by a function that returns `0` is not sent, and a
  call outside a get or set function does nothing.
- The range functions of `CONTROL_RANGE` set `"<value> < min <min>"` or
  `"<value> > max <max>"`.
- The detail is diagnostic text for people, not a stable API: clients must not
  parse it.

The buffer is in `controlservice_error.c` and needs no lock, because only the
control task handles requests.

## Notification design

A `NOTIFY` tells the client that the value of a path changed, without a
request. Code that changes a value calls `controlservice_notify(path)`:

```c
static uint8_t set_resolution(void *ctx, const controlservice_value_t *in)
{
    ...
    s_fps_max = fps_max_for(in->u8);
    controlservice_notify("stream.fps_max"); /* another path changed */
    return 0;
}
```

- `controlservice_notify()` can be called from any task, but not from an
  interrupt. It never blocks: it sets the pending flag of the entry, in a
  critical section, and wakes the control task. An unknown path, a path
  without a get function and a path past `CONTROLSERVICE_NOTIFY_MAX_ENTRIES`
  (256) are ignored and counted.
- The flags are in `controlservice_notify.c`, one bit per entry of the table.
  Several changes before the `NOTIFY` is sent give one `NOTIFY`.
- The control task sends pending notifications after it has handed over the
  response of the request in progress, and only while no request is in
  progress. It takes one flag, reads the value with the get function of the
  entry, encodes `[0xc0, path_len, path, value]` and hands it to the notify
  handler, `uartruntime_submit_control_notify()`. The flags are taken in turn,
  starting after the last one taken, so a path that changes all the time
  cannot keep the others waiting.
- The flag is cleared before the value is read, so a change during the read
  sets it again and is not lost.
- A get function that fails, or a value that does not fit in
  `CONTROLSERVICE_MAX_MESSAGE_BYTES`, drops that notification. It is counted
  in `controlservice_notify_get_dropped()` and printed on the console. A get
  function that runs for a `NOTIFY` runs outside a request, so an
  [error detail](#error-detail) that it sets is discarded; only the error code
  is printed.
- An unknown path, a path without a get function and a path past
  `CONTROLSERVICE_NOTIFY_MAX_ENTRIES` are counted in
  `controlservice_notify_get_ignored()`. They are not printed.
- A `SET` does not notify its own path: its `OK` confirms the value. A set
  function that changes other paths, or stores another value than the one it
  received, notifies them. Their `NOTIFY` messages are sent after the `OK`.

The runtime holds one `NOTIFY` at a time. `uartruntime_submit_control_notify()`
returns false while it holds one, and the control task then keeps the flag
set. The runtime sends the `NOTIFY` only while no request, response or credit
update is in progress and it has Control credit, so that a `NOTIFY` never takes
the place of a response, as the protocol requires. The Crazyflie frees its
receive slot as soon as it has taken the frame, so a request that arrives
meanwhile waits for at most one frame. When the `NOTIFY` is with the
transport, the runtime calls `controlservice_notify_handler_ready()` and the
control task builds the next one. A `NOTIFY` that is held when a new Link
session starts is kept: it is the current value of a path, whatever the
session. A `NOTIFY` that was already with the transport is lost, see
[Link re-established during a request](#link-re-established-during-a-request).

The `NOTIFY` message is built in a buffer of
`CONTROLSERVICE_MAX_MESSAGE_BYTES`, not of the negotiated payload, because the
Control Service does not know the negotiated payload. The runtime checks the
size when it sends: a `NOTIFY` that is longer than the negotiated payload is
dropped and counted in `control_notify_dropped` of the runtime, without a
console message. The runtime then calls `controlservice_notify_handler_ready()`.
A `NOTIFY` is 4 bytes plus the path and the value, so it is longer than the
`VALUE` response of the same value by the length of the path, see
[Limits](#limits).

None of the three counters is available on the target, as a log variable or
a path. They are read by the host tests.

Notifications have lower priority than requests. The control task only sends
them while no request is in progress, and the runtime only while no response
is owed. A client that always has a request in flight therefore delays every
`NOTIFY` until it pauses. The protocol leaves notification scheduling to the
implementation and only requires that a `NOTIFY` never delays a response.

The design relies on the Crazyflie to take a `NOTIFY` from its receive slot at
once. The Crazyflie firmware does that: it drops every unsolicited message as
soon as it has received it, which frees the slot and gives the deck the
Control credit back for the next response.

The host tests cover both sides:

- `tests/uart_link/test_control_service.c` runs the control task with the
  FreeRTOS fakes of `controlservice_task_fake.c`, whose notify handler saves
  the message and can be set busy. It records the order of responses and
  `NOTIFY` messages, so a test can check that the `OK` of a `SET` comes
  before the `NOTIFY` that the set function raised. The entry
  `test.u8_notify` in `control_test_table.c` has a set function that
  notifies.
- `tests/uart_link/test_uartruntime_core.c` checks that the runtime sends a
  `NOTIFY` only with Control credit and when no response is owed, one at a
  time, and drops one that is larger than the negotiated payload.

## Registration design

### Entries

The entry table is a set of entries, one per exposed path. Each entry defines:

- **path**: the full ASCII path string, e.g. `"stream.mjpeg_quality"`
- **type**: the value type code, e.g. `CONTROLSERVICE_VALUE_TYPE_U8`, see
  [Value type codes](#value-type-codes)
- **get_fn**: a get function, or `NULL`
- **set_fn**: a set function, or `NULL`
- **ctx**: a context pointer that is passed to `get_fn` and `set_fn`, or `NULL`

```c
typedef uint8_t (*controlservice_get_fn_t)(const void *ctx, controlservice_value_t *out);
typedef uint8_t (*controlservice_set_fn_t)(void *ctx, const controlservice_value_t *in);

typedef struct {
    const char *path;
    size_t path_len;
    uint8_t type;
    controlservice_get_fn_t get_fn;  // NULL if not readable
    controlservice_set_fn_t set_fn;  // NULL if not writable
    void *ctx;                       // passed to get_fn and set_fn
} controlservice_entry_t;
```

The typedefs and the struct are in `controlservice_entry.h`, see
[Compile dependencies](#compile-dependencies).

An entry is a path, not an operation. `get_fn` and `set_fn` are what can be
done with the path. Commands will add a function field to the same struct, see
[Control Service message parsing](#control-service-message-parsing).

Access is given by which functions are present: `get_fn` only is read-only,
`set_fn` only is write-only, and both is read-write.

`ctx` lets one function serve many entries. The registry never reads what
`ctx` points to. The handlers only pass it on. A function for variables uses
it to find its data: the variable to copy, or a struct with the variable and
its allowed range (see
[Get and set functions for variables](#get-and-set-functions-for-variables)).
Functions written for a single entry ignore it, and the entry stores `NULL`.

A get function takes `ctx` as `const void *`, because it only reads through
it. A set function takes `void *`, because the set functions for plain
variables write the variable through it. The entry has one `ctx` for both, so
it stores `void *`.

`ctx` is set by the registration macro in the entry's static initializer. The
address of a static variable is a link-time constant, so the entry stays in
flash as `const` data and nothing is set at runtime. `ctx` must therefore point
to an object with static storage duration.

The function pointer types are given names with `typedef` instead of being
written out in the struct:

- the struct fields are easier to read than the raw function pointer syntax
- the signature is defined in one place, and can be used elsewhere
- the compiler checks that each registered function matches the signature

#### The `meta.schema_modules` entry

`meta.*` paths are registered like any other entry, backed by functions.

`meta.schema_modules` is provided in version `0.0`. It is a read-only entry of
type `BYTES`, registered with `CONTROL_FN`, and returns an empty schema
module table (`count = 0`). The Crazyflie firmware sends
`GET meta.schema_modules` as its probe of the Control Service after binding
it, and only accepts a `VALUE` response with a well-formed table.

### Entry table

Entries are registered with section-based registration. Each entry is placed
in its own linker section, and the linker collects the sections into one
contiguous table.

#### From registration macro to registry

The entry table is built in steps, from a registration macro in a source file
to the table that the registry searches. A thin arrow is a step that produces
the next thing. A thick arrow is direct access to the entry table: either
through the symbols of the linker script, or through a pointer to the table.

```mermaid
flowchart TD
    subgraph compile ["Compile time, per source file"]
        REGM["Registration macro at file scope<br/>CONTROL_VAR, CONTROL_RANGE,<br/>CONTROL_FN, CONTROL_DEBUG"]
        ENTM["Entry macro CONTROL"]
        OBJ["static const controlservice_entry_t<br/>in section .controlservice.&lt;path&gt;<br/>of the object file"]
        REGM -->|"expands to"| ENTM
        ENTM -->|"expands to"| OBJ
    end

    subgraph build ["Build step, before the link"]
        CHECK["check-control-paths.sh<br/>path syntax and uniqueness"]
    end

    subgraph link ["Link time, qcc743_flash.ld"]
        COLLECT["KEEP(*(SORT_BY_NAME(.controlservice.*)))"]
        TABLE[("Entry table in flash<br/>g_controlservice_start ..<br/>g_controlservice_end")]
        COLLECT -->|"sorts by path and<br/>places contiguously"| TABLE
    end

    subgraph startup ["Startup"]
        MAIN["main.c"]
        INIT["controlservice_init()<br/>controlservice.c"]
        REG["controlservice_init_registry(table, count)<br/>controlservice_registry.c"]
        STATE["s_table, s_count"]
        MAIN -->|"calls, before<br/>uartruntime_start()"| INIT
        INIT -->|"start symbol and<br/>(end - start) as count"| REG
        REG -->|"stores"| STATE
    end

    OBJ -->|"section names read<br/>with readelf"| CHECK
    CHECK -->|"fails the build on<br/>a bad or duplicate path"| COLLECT
    OBJ -->|"input sections"| COLLECT
    TABLE ==>|"linker symbols"| INIT
    STATE ==>|"points to"| TABLE
```

- **Compile time**: a [registration macro](#registration-macros) expands to
  the [entry macro](#entry-macro), which places one `const` entry in a section
  named after the path.
- **Build step**: `scripts/check-control-paths.sh` reads the section names and
  stops the build before the link on a bad or duplicate path, see
  [Checks](#checks).
- **Link time**: the linker script sorts the sections by name and collects
  them into one table, between the symbols `g_controlservice_start` and
  `g_controlservice_end`, see [Linking](#linking).
- **Startup**: `main.c` calls `controlservice_init()`, which passes the table
  and the number of entries to the registry. This is the only point where the
  `controlservice` component is told where the table is.

Nothing is copied at startup. The registry stores a pointer to the table in
flash and the number of entries.

#### Why section-based registration

An entry is declared at file scope, next to the code that owns the value. No C
file defines the entry table. The linker builds it from the entries of all
modules, as `const` data in flash.

Two other ways to build the entry table were considered:

| Alternative | How it works | Why it was not chosen |
| --- | --- | --- |
| A central table | One C file holds an array with all entries | Every new path means an edit in that file. The variables and functions of every module have to be reachable from it, so they cannot be `static`. |
| Registration at runtime | Each module calls a function at startup to add its entries | The table uses RAM, it needs a fixed maximum size or dynamic memory, and every module needs an init call that runs before the first request. |

What section-based registration gives:

- A path is registered in one line, in the file that owns the value. No other
  file is edited.
- The variables and the get and set functions can be `static`.
- Nothing is registered at runtime. The table uses no RAM and needs no init
  order between modules.
- `SORT_BY_NAME` sorts the entries by path, which allows binary search later.

What it costs:

- The linker script has to collect the sections, see [Linking](#linking).
- The C compiler cannot check that paths are valid and unique across files.
  A build step does that, see [Checks](#checks).
- A host build has no entry table from the linker. The host tests are linked
  with a linker script fragment that adds it.
- The entry macro relies on GCC attributes (`section`, `used`, `aligned`).

The decision is hard to change later. The registration lines are spread over
every module that exposes a value, and a central table would need all of them
moved into one file.

#### Entry macro

`CONTROL` is the entry macro. It creates one entry in the table. It is the
only macro that does, and it is only used by the
[registration macros](#registration-macros), not by application code.

An entry is created with a complete path. The macro does not build the
path from parts:

```c
CONTROL("stream.mjpeg_quality", CONTROLSERVICE_VALUE_TYPE_U8, get_fn, set_fn,
           ctx);
```

Arguments:

- **path**: the complete path as a string literal
- **type**: the value type code, written as the full constant, e.g.
  `CONTROLSERVICE_VALUE_TYPE_U8`
- **get**, **set**: the get and set functions, or `NULL`
- **ctx**: the context pointer passed to the functions, or `NULL`

Definition:

```c
#define CONTROL(path_, type_, get, set, ctx)                                   \
    CONTROL_(path_, type_, get, set, ctx, __COUNTER__)

#define CONTROL_(path_, type_, get, set, ctx, id)                              \
    CONTROL__(path_, type_, get, set, ctx, id)

#define CONTROL__(path_, type_, get, set, ctx_, id)                            \
    _Static_assert(sizeof(path_) > 1, "control path is empty");                \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "control path too long");   \
    static const controlservice_entry_t s_controlservice_entry_##id            \
        __attribute__((used, aligned(4), section(".controlservice." path_))) = { \
        .path     = path_,                                                     \
        .path_len = sizeof(path_) - 1,                                         \
        .type     = type_,                                                     \
        .get_fn   = get,                                                       \
        .set_fn   = set,                                                       \
        .ctx      = ctx_,                                                      \
    }
```

- The path must be a string literal. `".controlservice." path_` and
  `sizeof(path_)` both depend on it, so passing a `const char *` does not
  compile.
- An identifier cannot be created from a string literal, so the entry object
  is named with `__COUNTER__`. The extra macro levels make `__COUNTER__`
  expand before `##` pastes it. The object is `static`, so the name only has to
  be unique within one translation unit.
- The parameters are named `path_` and `var_`, not `path` and `var`, because
  the preprocessor would otherwise also replace the field names in the
  designated initializers `.path = ...` and `.var = ...`.
- The `aligned(4)` attribute must stay. Without an explicit alignment, GCC on
  a 64-bit host pads large `static` structs to a wider boundary, which leaves
  gaps between the entries and breaks the table in the host test.
- Only the entry struct is placed in the named section. The path string stays
  in `.rodata`.
- The section name is the path, so a new path does not need any other change
  to be registered.
- A path built from parts, such as a namespace and a name, can be added later
  as a separate registration macro that builds the string literal and calls
  `CONTROL`.

#### Linking

The linker script collects the sections into one table:

```ld
. = ALIGN(4);
g_controlservice_start = .;
KEEP(*(SORT_BY_NAME(.controlservice.*)))
g_controlservice_end = .;
```

`KEEP` and the `used` attribute stop `--gc-sections` and LTO from removing
entries that nothing references.

The table is only added to `qcc743_flash.ld`, which is the linker script that
the firmware is built with. The BSP has two more linker scripts,
`qcc743_chip_psram.ld` (selected by `CONFIG_PSRAM_COPY_CODE`) and
`qcc743_lp.ld` (selected by `CONFIG_LPAPP`). They do not have the table. A
build with one of them fails at link time with an undefined reference to
`g_controlservice_start`. The table then has to be added to that script too,
in a section that stays in flash.

The registry does not locate the table itself. It is given the table once, at
startup:

```c
void controlservice_init_registry(const controlservice_entry_t *table,
                                  size_t count);
```

The firmware passes the table that the linker builds. A host test passes an
array that it defines itself.

The firmware sees the table as an array and passes it to the registry at
startup. This is done by `controlservice_init()`, in
`src/controlservice/controlservice.c`:

```c
/* Symbols of the linker script, at the start and the end of the entry table.
 * They are an accepted exception to the coding rule that global variables
 * may not be defined: the linker script defines them, and this file only
 * declares them. The host tests get them from a linker script fragment. */
extern const controlservice_entry_t g_controlservice_start[];
extern const controlservice_entry_t g_controlservice_end[];

void controlservice_init(void)
{
    controlservice_init_registry(
        g_controlservice_start,
        (size_t)(g_controlservice_end - g_controlservice_start));
}
```

`main.c` calls `controlservice_init()` together with the init functions of the
other modules, before `uartruntime_start()`, so the table is set before the
first request can arrive.

`controlservice.c` is the only file of the firmware that references the two
symbols. A host build has no linker script that defines them, so every host
test that links `controlservice.c` is linked with the fragment
`tests/uart_link/control_table.ld`, which adds the table to the default linker
script of the host. Only the test of the registration macros uses that table.
The other tests do not call `controlservice_init()`: they pass a hand-written
table to `controlservice_init_registry()`.

If `controlservice_init()` is not called, the registry has an empty table and
every path is answered with `ERROR unknown_path`.

This only works if the entries follow each other with no gaps. Every entry
therefore has to have the same size and alignment, and `CONTROL` must be
the only way to place an object in a `.controlservice.*` section.

`SORT_BY_NAME` sorts by section name, which is `.controlservice.` followed by
the path. The table is therefore in the byte order of the paths, which is the
order a `memcmp`-based binary search needs. If two translation units register
the same path, both sections have the same name and end up next to each other
after sorting.

#### Checks

Path syntax, uniqueness and table layout cannot be fully checked by the C
compiler. The checks are spread over compile time, a build step, link time
and host tests:

| Check | Where | How |
| --- | --- | --- |
| Path is a string literal | Compile time | String concatenation in `section()` and `sizeof(path_)` fail otherwise |
| Path is not empty | Compile time | `_Static_assert` in `CONTROL` |
| Path length fits in the one-byte length field of the message | Compile time | `_Static_assert` in `CONTROL` |
| Type code exists | Compile time | A misspelled `CONTROLSERVICE_VALUE_TYPE_*` constant is an undefined identifier. Any other integer expression is accepted. |
| Get and set functions match the signatures | Compile time | Assignment to `controlservice_get_fn_t` / `controlservice_set_fn_t` fields |
| Variable passed to `CONTROL_VAR` or `CONTROL_RANGE` has a supported C type | Compile time | `_Generic` without `default` in `CONTROLSERVICE_TYPE_OF` |
| Access passed to `CONTROL_VAR` is `R`, `W` or `RW` | Compile time | Any other word is pasted into an identifier that does not exist |
| Range passed to `CONTROL_RANGE` has `min` not greater than `max` | Compile time | `_Static_assert` in the macro |
| Entry size is a multiple of the section alignment, so there are no gaps | Compile time | `_Static_assert(sizeof(controlservice_entry_t) % 4 == 0)` in the registry |
| Entry is six pointer-sized fields, with `type`, `get_fn` and `set_fn` in the slots that the linker script and the TOC script assume | Compile time | `_Static_assert` on `sizeof` and `offsetof` in the registry |
| Table size is a multiple of the entry size | Link time | `ASSERT` in the linker script |
| Path syntax: `segment("." segment)*`, segment `[A-Za-z0-9][A-Za-z0-9_]*` | Build step | A script lists the `.controlservice.*` section names in the compiled application code and validates each path |
| Paths are unique | Build step | The same script fails if a path occurs more than once |
| A value that does not fit in the response gives `ERROR internal_error` | Host test | A GET is handled with a response capacity that is smaller than the value |
| Lookup and handler logic | Host test | The registry is given a pointer and a count, so it can be tested with hand-written tables |
| Get and set functions for variables return only `0` or `invalid_value` | Host test | Each function is called with values inside and outside its range |
| Macros produce one sorted table with no gaps | Host test | One test registers paths with the macros and is linked with a linker script fragment |
| The longest error detail fills an `ERROR` response with the message limit | Compile time | `_Static_assert` in `controlservice.c` that `CONTROLSERVICE_ERROR_DETAIL_MAX_BYTES` is `CONTROLSERVICE_MAX_MESSAGE_BYTES` minus the four bytes before the detail |
| The [error detail](#error-detail) is sent with the error of a get or set function, is ignored on success and outside a request, and is cleared per request | Host test | Get and set functions that set a detail and return an error code or `0` |
| The error detail is cut to 60 bytes and to the response capacity, never inside a UTF-8 character | Host test | Long details, with multi-byte characters at the cut, and responses with a small capacity |

The build step is a shell script, `scripts/check-control-paths.sh`. It runs as
a pre-link command in the project's `CMakeLists.txt`, just before the firmware
ELF is linked:

- It runs for every firmware build, with `just build` and with plain `make`,
  so it cannot be skipped.
- On a failure the link does not run. No ELF and no `.bin` file are produced,
  so there is no image that `just flash` or `just bootload` could use.
- The script reads the section names with the `readelf` of the SDK toolchain.
  It needs no other tools than the shell.

The script reads two sets of files, which together hold all application code:

- `libapp.a`, the static library that all application sources except
  `src/main.c` are built into. It is passed as `$<TARGET_FILE:app>`.
- The object files of the ELF target itself, passed as
  `$<TARGET_OBJECTS:${proj_name}.elf>`. The SDK compiles `src/main.c`
  directly into the ELF, so its object file is not part of `libapp.a`.

A pre-link command runs after the sources of its own target are compiled, so
the object file of `main.c` exists when the script runs. A path registered in
both `main.c` and another source file is reported as a duplicate, because the
script compares the paths of all files it is given.

The script takes the `readelf` to use, the entry size and the files to read
as arguments, so the host tests run it on host-compiled object files. The
firmware build passes 24, and the host test passes 48 on a 64-bit host.

Two entries with the same path in one source file share one section. The
script finds them by the size of the section, which is then larger than the
entry size. A section that is not a multiple of the entry size fails the
check, so a wrong entry size cannot hide duplicates.

There is no self-check of the table at startup. Lookup is a linear search, so
the faults that the build step cannot see do not give wrong answers:

- An entry with both `get_fn` and `set_fn` set to `NULL` answers
  `ERROR operation_not_supported` to both GET and SET.
- A table that the target linker did not sort is searched the same way as a
  sorted one.

If lookup is changed to binary search, the order of the table on the target
has to be checked first, because an unsorted table would then make existing
paths answer `ERROR unknown_path`.

The linker `ASSERT` has to hard-code the entry size, e.g. 24 bytes on the
32-bit target:

```ld
ASSERT((g_controlservice_end - g_controlservice_start) % 24 == 0,
       "controlservice table is not a multiple of the entry size")
```

The linker `ASSERT`, the entry size that `CMakeLists.txt` passes to the
build step, and the TOC script (see
[Table of contents build artifact](#table-of-contents-build-artifact)) depend
on the layout of `controlservice_entry_t`. The registry ties them to the
struct with `_Static_assert`s:

- `sizeof(controlservice_entry_t) == 6 * sizeof(void *)`, which is 24 bytes
  on the target and 48 bytes on a 64-bit host
- `type`, `get_fn` and `set_fn` are in pointer-sized slots 2, 3 and 4

The size is written as a multiple of the pointer size because the registry is
also compiled for the host tests. A change to the struct fails the build
until the linker script, `CMakeLists.txt`, the TOC script and these asserts
are updated together.

The build step works on `libapp.a` and the object file of `main.c`, not the
final ELF, because the linker merges the input sections into one output
section and their names are lost.

### Registration macros

The registration macros are the macros that a programmer uses in application
code to register a path. There are four:

| Registration macro | Registers |
| --- | --- |
| `CONTROL_FN(path, type, get, set)` | Get and set functions that are written for this entry |
| `CONTROL_VAR(path, var, access)` | A plain variable |
| `CONTROL_RANGE(path, var, min, max)` | A variable with a range check on SET |
| `CONTROL_DEBUG(var)` | A plain variable for development, under the path `debug.<var>` |

`CONTROL_FN`, `CONTROL_VAR` and `CONTROL_RANGE` call the
[entry macro](#entry-macro) `CONTROL` to create the entry. `CONTROL_DEBUG`
calls `CONTROL_VAR`. How a programmer uses them is described in
[API for the control service](#api-for-the-control-service).

#### `CONTROL_FN`

`CONTROL_FN` registers get and set functions that are written for one
entry. It takes the value type as an argument and sets `ctx` to `NULL`:

```c
#define CONTROL_FN(path_, type_, get, set)                                     \
    CONTROL(path_, type_, get, set, NULL)
```

`NULL` is passed for a function that the entry does not have.

#### Get and set functions for variables

`CONTROL_VAR` and `CONTROL_RANGE` do not take functions as arguments.
Many entries only copy a variable, or copy it after a range check. These
entries do not get functions of their own. The Control Service has one set of
get and set functions per value type, and each function finds its variable
through `ctx`.

The functions are written out by hand, one per value type. They are the same
apart from the type. No code is generated, so each function can be read and
stepped through in a debugger.

The supported value types are `BOOL` and the integer types up to 32 bits:

| Value type | C type | Suffix |
| --- | --- | --- |
| `BOOL` | `bool` | `bool` |
| `U8` | `uint8_t` | `u8` |
| `I8` | `int8_t` | `i8` |
| `U16` | `uint16_t` | `u16` |
| `I16` | `int16_t` | `i16` |
| `U32` | `uint32_t` | `u32` |
| `I32` | `int32_t` | `i32` |

##### `CONTROL_VAR` - Plain variable

`ctx` points to the variable. The functions for `U8`:

```c
uint8_t controlservice_get_var_u8(const void *ctx, controlservice_value_t *out)
{
    const uint8_t *var = ctx;

    out->u8 = *var;
    return 0;
}

uint8_t controlservice_set_var_u8(void *ctx, const controlservice_value_t *in)
{
    uint8_t *var = ctx;

    *var = in->u8;
    return 0;
}
```

The other types have the same two functions with their own suffix, C type and
`controlservice_value_t` field, e.g. `controlservice_get_var_i16()`.

##### `CONTROL_RANGE` - Variable with a range

When requesting SET on this variable, a range check is applied. If the requested
value is greater than max, or less than min, an error is thrown. The variable
automatically gets read and write access.

`ctx` points to a struct that holds the variable and its limits. One struct
serves all value types:

```c
typedef struct {
    void *var;
    int64_t min;
    int64_t max;
} controlservice_range_t;
```

`int64_t` holds every value of every supported type, signed or unsigned. The
functions for `U8`:

```c
uint8_t controlservice_get_range_u8(const void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const uint8_t *var = range->var;

    out->u8 = *var;
    return 0;
}

uint8_t controlservice_set_range_u8(void *ctx, const controlservice_value_t *in)
{
    const controlservice_range_t *range = ctx;
    uint8_t *var = range->var;

    if (in->u8 < range->min || in->u8 > range->max) {
        return CONTROLSERVICE_ERROR_INVALID_VALUE;
    }
    *var = in->u8;
    return 0;
}
```

The other types have the same two functions with their own suffix, C type and
field. In total there are 28 functions: get and set, plain and with a range,
for seven value types.

#### Taking the type from the variable

`CONTROL_VAR` and `CONTROL_RANGE` do not take a value type. The type code and the
functions are looked up from the C type of the variable with `_Generic`. Each
lookup is a table with one line per type:

```c
#define CONTROLSERVICE_TYPE_OF(var_) _Generic(&(var_),                         \
    bool *:     CONTROLSERVICE_VALUE_TYPE_BOOL,                                \
    uint8_t *:  CONTROLSERVICE_VALUE_TYPE_U8,                                  \
    int8_t *:   CONTROLSERVICE_VALUE_TYPE_I8,                                  \
    uint16_t *: CONTROLSERVICE_VALUE_TYPE_U16,                                 \
    int16_t *:  CONTROLSERVICE_VALUE_TYPE_I16,                                 \
    uint32_t *: CONTROLSERVICE_VALUE_TYPE_U32,                                 \
    int32_t *:  CONTROLSERVICE_VALUE_TYPE_I32)

#define CONTROLSERVICE_VAR_GET_FN_OF(var_) _Generic(&(var_),                   \
    bool *:     controlservice_get_var_bool,                                   \
    uint8_t *:  controlservice_get_var_u8,                                     \
    int8_t *:   controlservice_get_var_i8,                                     \
    uint16_t *: controlservice_get_var_u16,                                    \
    int16_t *:  controlservice_get_var_i16,                                    \
    uint32_t *: controlservice_get_var_u32,                                    \
    int32_t *:  controlservice_get_var_i32)
```

There are five tables: `CONTROLSERVICE_TYPE_OF`, `CONTROLSERVICE_VAR_GET_FN_OF`,
`CONTROLSERVICE_VAR_SET_FN_OF`, `CONTROLSERVICE_RANGE_GET_FN_OF` and
`CONTROLSERVICE_RANGE_SET_FN_OF`. The last three look like
`CONTROLSERVICE_VAR_GET_FN_OF` with other function names.

- The value type and the C type cannot differ, since the value type is not
  written out.
- `_Generic` selects a constant or a function, so the result can be used in
  the static initializer of the entry.
- There is no `default` case. A variable with a C type that is not in the
  tables, such as a `uint64_t`, a struct or a `char *`, fails to compile. So
  does a `const` variable, also with access `R`, since `const uint8_t *` does
  not match `uint8_t *`.
- Changing the C type of a variable changes the value type that the entry
  reports to clients, with no change at the registration line.
- An enum variable may fail to compile. The integer type an enum is compatible
  with is chosen by the compiler, and it is not always the type that
  `uint32_t` is defined as. Use a fixed-width integer variable instead.

#### `CONTROL_VAR`

`CONTROL_VAR(path, var, access)` registers a plain variable. It passes
`&(var)` as `ctx`:

```c
#define CONTROLSERVICE_GET_IF_R(fn)  fn
#define CONTROLSERVICE_GET_IF_W(fn)  NULL
#define CONTROLSERVICE_GET_IF_RW(fn) fn

#define CONTROLSERVICE_SET_IF_R(fn)  NULL
#define CONTROLSERVICE_SET_IF_W(fn)  fn
#define CONTROLSERVICE_SET_IF_RW(fn) fn

#define CONTROL_VAR(path_, var_, access_)                                      \
    CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                               \
               CONTROLSERVICE_GET_IF_##access_(CONTROLSERVICE_VAR_GET_FN_OF(var_)), \
               CONTROLSERVICE_SET_IF_##access_(CONTROLSERVICE_VAR_SET_FN_OF(var_)), \
               &(var_))
```

`access` selects which of the two functions the entry gets:

| `access` | `get_fn` | `set_fn` | The path is |
| --- | --- | --- | --- |
| `R` | the get function | `NULL` | read-only |
| `W` | `NULL` | the set function | write-only |
| `RW` | the get function | the set function | read-write |

`access` is pasted onto `CONTROLSERVICE_GET_IF_` and `CONTROLSERVICE_SET_IF_`
with `##`. Any other word, such as `RO`, gives an identifier that does not
exist and fails to compile. The argument is always required, so the access of
a plain variable is visible at every registration line.

#### `CONTROL_RANGE`

`CONTROL_RANGE(path, var, min, max)` registers a variable with a range. It
creates the range struct next to the entry. The path is always read-write:

```c
#define CONTROL_RANGE(path_, var_, min_, max_)                                 \
    CONTROL_RANGE_(path_, var_, min_, max_, __COUNTER__)

#define CONTROL_RANGE_(path_, var_, min_, max_, id)                            \
    CONTROL_RANGE__(path_, var_, min_, max_, id)

#define CONTROL_RANGE__(path_, var_, min_, max_, id)                           \
    _Static_assert((min_) <= (max_), "range min is greater than max");         \
    static const controlservice_range_t s_controlservice_range_##id = {        \
        .var = &(var_), .min = (min_), .max = (max_),                          \
    };                                                                         \
    CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                               \
               CONTROLSERVICE_RANGE_GET_FN_OF(var_),                           \
               CONTROLSERVICE_RANGE_SET_FN_OF(var_),                           \
               (void *)&s_controlservice_range_##id)
```

The range struct is `const` and stays in flash. The cast to `void *` only
removes `const` for passing it through `ctx`; the range functions never write
to the struct.

#### `CONTROL_DEBUG`

`CONTROL_DEBUG(var)` registers a plain variable for development. It takes only
the variable. The path is `debug.` followed by the name of the variable, and
the access is read-write:

```c
#define CONTROL_DEBUG(var_) CONTROL_VAR("debug." #var_, var_, RW)
```

`#var_` turns the name of the variable into a string literal, and the compiler
joins it with `"debug."`. The result is still a string literal, so it can be
used as the path of the entry.

```c
static uint8_t s_fps_divider = 1;

CONTROL_DEBUG(s_fps_divider);   // registers the path debug.s_fps_divider
```

- Everything that holds for `CONTROL_VAR` holds here: the supported C types,
  no range check, and no notification of the owner of the variable.
- The name of the variable is used as it is written, including an `s_` prefix.
- The name has to be a valid path segment. A name that starts with an
  underscore, such as `_fps_divider`, fails the path syntax check in the
  build. Every other variable name is a valid segment, including one with
  upper-case letters.
- Two variables with the same name in different files give the same path,
  which fails the uniqueness check in the build. One of them is then
  registered with `CONTROL_VAR` and a path of its own.

##### The `debug` namespace

Paths that only exist for development start with `debug.`:

- A value that is watched or changed while developing is registered under
  `debug.`, with `CONTROL_DEBUG` or with another registration macro and a path
  that starts with `debug.`.
- A path under `debug.` is not part of what a client can rely on. It can be
  added, renamed or removed in any firmware version.
- A value that clients are meant to use gets a path in the namespace it
  belongs to, such as `stream.`, and not under `debug.`.

This is a naming convention. The Control Service handles a `debug.` path like
any other path.

#### Adding a value type

A new value type for variables needs:

1. its type code in `controlservice_value.h` and its field in `controlservice_value_t`
2. four functions: get and set, plain and with a range, defined in
   `controlservice_helpers.c` and declared in `controlservice_helpers.h`
3. one line in each of the five `_Generic` tables in `controlservice_helpers.h`

A type that is missing from a table fails to compile at the first
registration of a variable with that type.

#### Limits

- The set functions for variables only store the value. When a new value must
  be acted on, for example by notifying the owning task, write functions for
  that entry and register them with `CONTROL_FN`.
- The concurrency rule in the guidelines applies: direct access is only safe
  for aligned values up to 32 bits. `U64` and `I64` variables need a
  lock, so `CONTROL_VAR` and `CONTROL_RANGE` do not accept them. They
  are registered with `CONTROL_FN`.
- A limit that does not fit the type of the variable, such as 300 for a
  `uint8_t`, is accepted. The range is then wider than the type can reach.
- A range struct is 24 bytes of flash on the 32-bit target.
- Each entry is 4 bytes larger because of `ctx`, also for entries that do not
  use it.
- A message has to fit in the payload that is negotiated for the Link, see
  [Link dispatch](#link-dispatch). This limits what is worth registering:
  - A string or bytes value that does not fit in one `VALUE` response cannot
    be read. A `VALUE` response is 4 bytes plus the value, and a value that
    does not fit is answered with `ERROR internal_error`, see
    [GET handler](#get-handler).
  - A request that is longer than the negotiated payload does not arrive. The
    Link rejects it before the Control Service sees it, so the Control Service
    has nothing to handle. A GET request is 3 bytes plus the path, and a SET
    request is 5 bytes plus the path and the value. A path has to be short
    enough for both to fit.
  - A `NOTIFY` is 4 bytes plus the path and the value. A value that can be
    written with `SET` therefore also fits in a `NOTIFY`. A read-only value
    can fit in a `VALUE` response but not in a `NOTIFY`; that `NOTIFY` is
    dropped by the runtime, see [Notification design](#notification-design).
- Only the first `CONTROLSERVICE_NOTIFY_MAX_ENTRIES` (256) entries of the
  table can be notified. The order of the table is the link order, so which
  entries are past the limit is not chosen by the developer. A
  `controlservice_notify()` for such an entry is ignored and counted.

### Table of contents build artifact

The build system should create a table of contents of
the control service paths.

#### Requirements

The table of contents should be a YAML file. It should be called
`control-service-toc.yaml` and placed in the same directory as the .elf file.

The first level should be operation (get, set). For each operation, all entries should be listed which allow for that operation.

Each entry should carry this information: path, type (see [Value encoding](common/control-service.md#value-encoding)). Path values and type values should be in quotes.

Within each operation, the paths should be sorted in ASCII order from smallest to largest.

An operation with no entries should be written as an empty list.

Example:

```yaml
get:
  - path: "group.read_only_value"
    type: "u32"
  - path: "group.read_write_value"
    type: "u8"
  - path: "group.subgroup.text_value"
    type: "string"

set:
  - path: "group.read_write_value"
    type: "u8"
  - path: "group.write_only_value"
    type: "bool"
```

#### Design

The table of contents is created by a Python script that reads the entry
table from the linked firmware ELF.

The script reads the entries between the symbols `g_controlservice_start` and
`g_controlservice_end`. For each entry it:

- follows the `path` pointer and reads the path string
- reads the `type` code
- lists the entry under `get` if `get_fn` is not `NULL`, and under `set` if
  `set_fn` is not `NULL`

The script treats each entry as six pointer-sized fields and reads `path`,
`type`, `get_fn` and `set_fn` from fixed slots. The pointer size and byte
order are taken from the ELF header. The layout is checked at compile time,
see [Checks](#checks).

The script runs as the `just build-toc` recipe. `just build` runs
`just build-firmware` and then `just build-toc`. If the script fails, the
build fails. A build with plain `make`, or `just build-firmware`, does not
update the table of contents; run `just build-toc` afterwards.

The script uses only the Python standard library:

- The ELF is read with the `readelf` of the SDK toolchain, and the script
  parses its output.
- The script runs with the `python3` of the system.

## API for the control service

This section covers how a developer should register entries for use
with the control service.

Include `controlservice.h` in the source file that owns the value, and
register the path at file scope with one of the macros below. No other file
needs to change. The linker adds the entry to the table. A bad or duplicate
path fails the build, see [Checks](#checks).

Available registration macros:

| Macro | Use |
| --- | --- |
| `CONTROL_VAR(path, var, access)` | A plain variable. The value type is taken from the C type. `access` is `R`, `W` or `RW`. |
| `CONTROL_RANGE(path, var, min, max)` | A variable with a range check on SET. The value type is taken from the C type. |
| `CONTROL_FN(path, type, get, set)` | Get and set functions written for this entry. |
| `CONTROL_DEBUG(var)` | A variable to watch or change during development. The path is `debug.` followed by the name of the variable.

When the value of a registered path changes other than through a `SET` of the
same path, call `controlservice_notify(path)` so that the client gets a
`NOTIFY`, see [Telling the client that a value changed](#telling-the-client-that-a-value-changed).

### CONTROL_VAR - A plain variable

```c
static uint32_t frame_count;

CONTROL_VAR("stream.frame_count", frame_count, R);
```

- The last argument is the access: `R` for read-only, `W` for write-only or
  `RW` for read-write.
- The variable must be `static` or global, and not `const`.
- Supported value types are `BOOL` and the integer types up to 32 bits.
- GET and SET read and write the variable directly. There is no range check,
  and the owner of the variable is not notified of a change.

### CONTROL_RANGE - A variable with a range

```c
static uint8_t s_max_mjpeg_quality = 60;

CONTROL_RANGE("stream.max_mjpeg_quality", s_max_mjpeg_quality, 10, 100);
```

- The variable must be `static` or global, and not `const`.
- Supported value types are the same as for a plain variable.
- The path is read-write. There is no access argument.
- SET with a value outside `min`..`max` fails with `ERROR invalid_value`.

### CONTROL_DEBUG - A variable for debugging

Fast and easy way to register debug variables. Expect that these might
not be built into the release firmware - no functionality should depend
on getting or setting these.

```c
static uint8_t s_fps_divider = 1;

CONTROL_DEBUG(s_fps_divider);
```

- The variable is exposed as `debug.s_fps_divider`, read-write.
- The same rules apply as for a plain variable.
- Use this for values that are watched or changed during development. Paths
  under `debug.` can change or disappear in any firmware version, see
  [The `debug` namespace](#the-debug-namespace).

### CONTROL_FN - Functions written for one entry

Write get and set functions for the entry when a variable is not enough, for example
when the owner must act on a new value, the value is 64 bits and needs a lock,
or the value is computed.

1. Write a get function, a set function, or both, following the guidelines
   below. They can be `static`, and can ignore `ctx`.
2. Register the path with `CONTROL_FN`. Pass `NULL` for a function that is
   not used.

Example: A computed value that can only be read. The set function is `NULL`:

```c
static uint8_t get_wifi_connected(const void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    out->b = wifi_get_connected();
    return 0;
}

CONTROL_FN("wifi.connected", CONTROLSERVICE_VALUE_TYPE_BOOL,
           get_wifi_connected, NULL);
```

Example: A value where the set function checks the new value and then acts on it:

```c
#define AP_BLINK_PERIOD_MIN_MS 100u
#define AP_BLINK_PERIOD_MAX_MS 10000u

static uint16_t s_ap_blink_period_ms = 500u;

static uint8_t get_ap_blink_period(const void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    out->u16 = s_ap_blink_period_ms;
    return 0;
}

static uint8_t set_ap_blink_period(void *ctx, const controlservice_value_t *in)
{
    (void)ctx;
    if (in->u16 < AP_BLINK_PERIOD_MIN_MS || in->u16 > AP_BLINK_PERIOD_MAX_MS) {
        return CONTROLSERVICE_ERROR_INVALID_VALUE;
    }
    s_ap_blink_period_ms = in->u16;
    led_set_blink(LED_AP, s_ap_blink_period_ms); /* act on the new value */
    return 0;
}

CONTROL_FN("led.ap_blink_period_ms", CONTROLSERVICE_VALUE_TYPE_U16,
           get_ap_blink_period, set_ap_blink_period);
```

`wifi_get_connected()` and `led_set_blink()` are existing functions in the
firmware. The two paths are examples and are not registered in version `0.0`.

#### Guidelines for implementing get and set functions

- The return value is `0` on success, otherwise one of these error codes. A
  function that fails can say why with `controlservice_error_detail()`, see
  [Error detail](#error-detail).

  | Error code | Get function | Set function | Use |
  | --- | --- | --- | --- |
  | `CONTROLSERVICE_ERROR_INVALID_VALUE` | No | Yes | The value is not acceptable for this path, for example out of range |
  | `CONTROLSERVICE_ERROR_BUSY` | Yes | Yes | The value cannot be read or written right now |
  | `CONTROLSERVICE_ERROR_INTERNAL_ERROR` | Yes | Yes | Something went wrong in the firmware |

  A function must not return any other error code. The other codes describe
  faults in the request, which the handlers find before they call the function.
  The handlers send the returned code to the client unchanged.
- The get function receives `out` with `out->type` already set to the entry's
  type. It only fills in the value (and `len` for string and bytes). For
  string and bytes, `data` must point to storage that is still valid after the
  function returns, such as a `static` array. The handler copies the bytes into
  the response after the call.
- The set function receives a value that already has the entry's type. It only
  has to check the range and meaning.
- A function is synchronous: it returns when the operation is complete, and
  its return value is the result that is sent to the client. A set function
  that writes to a device, for example over I2C, returns `0` only when the
  write has succeeded.
- A function runs in the [control task](#the-control-task), not in the UART
  runtime, and may block, for example on a blocking I2C transfer, a mutex or
  a queue. A function that blocks should use a timeout on each blocking call
  and return `CONTROLSERVICE_ERROR_BUSY` or
  `CONTROLSERVICE_ERROR_INTERNAL_ERROR` when it runs out. The Control Service
  does not enforce a time limit. A function that never returns stops the
  Control Service, see [A function that does not return](#a-function-that-does-not-return).
- While a function runs, the client waits for the response, and no other
  Control request can be handled. Keep functions as short as the operation
  allows.
- A get function is also called when a `NOTIFY` is built, outside a request.
  It must give the same result as for a `GET`. An error detail it sets is then
  discarded.
- A set function that changes another path, or stores another value than the
  one it received, calls `controlservice_notify()` for that path. It does not
  notify its own path for the value it received: the `OK` confirms it.
- A function may call `uartruntime_send_wait()` for another service, for
  example the Console. It must not send on the Control Service handle; the
  response is sent by the control task.
- The value is read or written from the control task while its owner may be
  using it. On the 32-bit QCC743, aligned values up to 32 bits can be
  accessed directly; 64-bit, string and bytes values need a lock or another way
  to access them atomically.

### Telling the client that a value changed

The registration macros do not notify. A `SET` of a path is confirmed by its
`OK`, but the client does not learn about other changes unless the code that
makes them calls `controlservice_notify()`:

```c
#include "controlservice.h"

static uint8_t s_fps_max;
CONTROL_VAR("stream.fps_max", s_fps_max, R);

static void apply_resolution(uint8_t resolution)
{
    s_fps_max = fps_max_for(resolution);
    controlservice_notify("stream.fps_max");
}
```

- Call it after the value has changed, from any task. Do not call it from an
  interrupt: it uses a FreeRTOS critical section and wakes the control task
  with a task notification.
- It never blocks and can be called often. Several changes before the
  `NOTIFY` is sent give one `NOTIFY` with the latest value.
- The path must be registered and readable. An unknown or write-only path is
  ignored and counted, without a message on the console.
- The value in the `NOTIFY` is read later, with the get function, so the
  value must still be readable then; it is not the value at the time of the
  call.
