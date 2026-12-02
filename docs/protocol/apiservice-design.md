# API Service implementation design

This document describes how the [API Service](common/apiservice.md)
is implemented in the Camera Deck firmware, from an incoming Link unit to the
functions that a path refers to.

This document decides the implementation of the files in
[src/apiservice/](../../src/apiservice/). Make sure code and document are in sync.

Each contract (Schema Module) that the deck implements is declared next to
its paths with `APISERVICE_CONTRACT`, and listed to the client by
`meta.schema_module_count` and `meta.schema_module`, see
[Contract entries](#contract-entries).

The deck sends `NOTIFY` messages, see [Notification design](#notification-design).
`NOTIFY` is not part of version `0.0` of the
[API Service protocol](common/apiservice.md), which otherwise
describes what the deck implements. Everything else in this document is
version `0.0`. The protocol does not say what a `0.0` client does with a
`NOTIFY`. The Crazyflie firmware classifies every message with a kind of
`0xc0` or above as unsolicited and drops it after it has taken it from its
receive slot (`syslink2_apiservice.c`), so a `NOTIFY` does not disturb
its requests.

The deck handles `CMD`, see [CMD handler](#cmd-handler) and
[Command entries](#command-entries). `CMD` is added to version `0.0`; the version
is not changed.

## Definitions

**Component**:
A component is a subdirectory of `src`.

**State**:
A path that is read with `GET`, written with `SET` and reported with
`NOTIFY`, together with its value type.

**Command**:
A path that is invoked with `CMD`, together with its argument type and its
result type. States and commands are separate namespaces, see
[API Service Data Model](common/apiservice.md#api-service-data-model).

**Entry**:
One registered path of the API Service.

**Entry table**:
All entries of one kind, as one array.

**Registry**:
The part of the API Service that holds the entry tables and finds the entry
for a path.

**Registration macro**:
A macro that a programmer writes in application code to make a state or a
command available to the API Service.

**Entry macro**:
A macro that creates an entry in an entry table. Only the registration macros
use them.

## Overview

The API Service exposes values in the firmware to a client as paths, e.g.
`stream.mjpeg_quality`. A client reads a value with `GET`, writes it with
`SET` and runs a command with `CMD`. The deck tells the client that a value
changed with `NOTIFY`. The design has three parts:

- the request path, which every request passes
through at runtime,
- the notification path, which sends a `NOTIFY` when application code says
that a value changed, and
- registration, which builds the entry tables at
build time.

### Request path

A request arrives as a UART Link unit addressed to the API Service
handle. The UART runtime copies the payload, unparsed, to the API Service
with `apiservice_submit_request()` and returns at once. The API
Service handles the request in a task of its own, the API Service task. It
parses the operation, the request id and the path, and for a `SET` also
decodes the value, and for a `CMD` the argument, if there is one. The GET or
SET handler then asks the registry for the state entry of the path, checks that the
operation and the value type are allowed, and calls the get or set function
of the entry. The CMD handler asks the registry for the command entry of the path,
checks the argument and calls the command function. The result is written as a
`VALUE`, `OK` or `ERROR` response into a buffer, which the API Service task hands
back to the runtime through the response handler. `main.c` sets
`uartruntime_submit_apiservice_response()` as the response handler with
`apiservice_set_response_handler()`, so the API Service does not
depend on the runtime. The runtime sends the response on the same service
handle. See [Request design](#request-design)
for the details.

The get, set and command functions run in the API Service task, not in the
UART runtime. They are synchronous and may block, for example on an I2C
transfer, without delaying the UART Link. See
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions)
and [Guidelines for implementing command functions](#guidelines-for-implementing-command-functions).

### Notification path

Code that changes a value calls `apiservice_notify(path)`. It marks the state entry as changed and wakes the API Service task, and never blocks. Between
requests, the API Service task reads the current value with the get function of
the entry, builds a `NOTIFY` message and hands it to the runtime through the
notify handler. `main.c` sets `uartruntime_submit_apiservice_notify()` as the
notify handler with `apiservice_set_notify_handler()`. The runtime sends
the `NOTIFY` on the API Service handle when no request or response is in
progress. See [Notification design](#notification-design) for the details.

### Registration

A state or a command is registered in application code with one of the
registration macros. They expand to an entry macro, which creates one entry.
At compile time, each entry becomes an object in a section of its own in the
object file. A build step then checks that the paths are valid and unique.
At link time, the linker script collects the sections into the entry tables
in flash: the state entry table between the symbols
`g_apiservice_state_start` and `g_apiservice_state_end`, and the command
entry table between `g_apiservice_cmd_start` and `g_apiservice_cmd_end`. At
startup, `apiservice_init()` passes both tables to the registry, which the
GET and SET handlers use to find a state entry, and the CMD handler to find a
command entry. See
[Registration design](#registration-design) for the details.

#### Registering an entry

A developer picks one of the registration macros, see
[API for the API Service](#api-for-the-api-service)

## Architecture

These are the components that are involved in the API Service:

| Component | Part of the design |
| --- | --- |
| `uartlink`, `uartruntime` | [Link dispatch](#link-dispatch) and the sending of `NOTIFY` messages, see [Notification design](#notification-design). `uartruntime_core.c` calls `apiservice_submit_request()` and `apiservice_notify_handler_ready()`, builds the service descriptor of the API Service from `APISERVICE_CONTRACT_ID`, `APISERVICE_VERSION_MAJOR` and `APISERVICE_VERSION_MINOR`, opens `APISERVICE_RX_CREDIT` credit, and checks with a `_Static_assert` that `UARTRUNTIME_MAX_PAYLOAD_BYTES` is not larger than `APISERVICE_MAX_MESSAGE_BYTES`. `uartruntime.c` provides `uartruntime_submit_apiservice_response()`, which `main.c` sets as the response handler, and `uartruntime_submit_apiservice_notify()`, which `main.c` sets as the notify handler. The dependency goes one way: the runtime depends on the API Service, not the other way around. |
| `apiservice` | The request design, the notification design and the registration design: the API Service task, message parsing, value encoding and decoding, the registry, the handlers, the notification flags, the get and set functions for variables and the registration macros. |
| A component that owns a state or a command, e.g. `mjpegstreamer` | The registration line for the state or the command, next to the code that owns it, the command function, and the calls of `apiservice_notify()` where the value changes. |
| `main.c` | Calls `apiservice_init()`, see [Linking](#linking) and [The API Service task](#the-api-service-task). Wires the runtime to the API Service: sets `uartruntime_submit_apiservice_response()` as the response handler with `apiservice_set_response_handler()` and `uartruntime_submit_apiservice_notify()` as the notify handler with `apiservice_set_notify_handler()`, before `uartruntime_init()`, see [Link dispatch](#link-dispatch). |

Two parts of the [entry tables](#state-entry-table) are outside `src`: the
linker script `bsp/camera_deck/qcc743_flash.ld` collects the entries into the
tables,
and the build step `scripts/check-apiservice-paths.sh` checks the paths.

### apiservice component

The units of [src/apiservice/](../../src/apiservice/):

| Unit | Content |
| --- | --- |
| `apiservice` | The header is the public interface: the constants `APISERVICE_CONTRACT_ID`, `APISERVICE_CONTRACT_ID_LEN`, `APISERVICE_VERSION_MAJOR`, `APISERVICE_VERSION_MINOR`, `APISERVICE_RX_CREDIT` and `APISERVICE_MAX_MESSAGE_BYTES`, the seven registration macros of paths, `APISERVICE_TRUSTED_WRITE` and `APISERVICE_CONTRACT`, `apiservice_init()`, `apiservice_response_handler_t`, `apiservice_set_response_handler()`, `apiservice_submit_request()`, `apiservice_handle_request_message()`, `apiservice_error_detail()`, `apiservice_notify()`, `apiservice_notify_handler_t`, `apiservice_set_notify_handler()` and `apiservice_notify_handler_ready()`. At its end, the header has what the registration macros expand to: the entry macros `APISERVICE_STATE_ENTRY`, `APISERVICE_CMD_ENTRY` and `APISERVICE_CONTRACT_ENTRY`, the `_Generic` tables, `apiservice_range_t`, `apiservice_buffer_t` and the [get and set functions for variables](#get-and-set-functions-for-variables), which the `_Generic` tables and the string and bytes macros refer to. The source file has [message parsing](#api-service-message-parsing), the [GET handler](#get-handler), the [SET handler](#set-handler), the [CMD handler](#cmd-handler), `apiservice_init()`, which gives the state entry table, the command entry table and the contract entry table of the linker script to the registry, clears the notification flags and creates the API Service task, and [the API Service task](#the-api-service-task): `apiservice_set_response_handler()`, `apiservice_submit_request()`, `apiservice_set_notify_handler()`, `apiservice_notify_handler_ready()`, the request buffer, the `NOTIFY` message buffer and the task that calls `apiservice_handle_request_message()`, hands the response to the response handler and then hands pending `NOTIFY` messages to the notify handler. It also has `apiservice_error_detail()`, which passes the text on to `apiservice_error_detail_vset()` in `apiservice_error`, `apiservice_notify()`, which sets the flag with `apiservice_notify_set()` in `apiservice_notify` and wakes the task, and the get and set functions for variables. It and `apiservice_notify` are the units of the component that use FreeRTOS: this unit for the task and for critical sections around variables that cannot be copied in one access (the 64-bit, string and bytes functions, see [Locking](#locking)), `apiservice_notify` for critical sections around the flags. |
| `apiservice_protocol` | Header only. The operation codes and error codes of the [API Service protocol](common/apiservice.md), which is their source of truth. |
| `apiservice_value` | The value type codes, `apiservice_value_t` and [value encoding and decoding](#value-encoding-and-decoding). |
| `apiservice_entry` | Header only. The signatures of the get, set and command functions (`apiservice_get_fn_t`, `apiservice_set_fn_t` and `apiservice_cmd_fn_t`), `APISERVICE_CMD_NONE`, `apiservice_state_entry_t`, `apiservice_cmd_entry_t` and `apiservice_contract_entry_t`, see [State entries](#state-entries), [Command entries](#command-entries) and [Contract entries](#contract-entries). The registration macros, the registry and the handlers all use the entries, so they have a header of their own. |
| `apiservice_registry` | The registry: `apiservice_init_registry()`, `apiservice_find_state_entry()` and `apiservice_find_cmd_entry()`, and for the notification flags `apiservice_state_entry_count()`, `apiservice_state_entry_at()` and `apiservice_state_entry_index()`, which map between a state entry and its index in the state entry table, and for `meta.schema_module` `apiservice_contract_entry_count()` and `apiservice_contract_entry_at()`. The header is shared by the files of the component and the host tests. |
| `apiservice_meta` | The `meta.schema_module_count` state and the `meta.schema_module` command, which list the contract entry table, see [The `meta` entries](#the-meta-entries). The header is shared with the host tests. |
| `apiservice_notify` | The [notification](#notification-design) flags: `apiservice_notify_set()`, which `apiservice_notify()` in `apiservice.c` calls, and the functions the API Service task uses to take a flag and build the `NOTIFY` message: `apiservice_notify_reset()`, `apiservice_notify_take()`, `apiservice_notify_restore()` and `apiservice_notify_build()`, and the counters `apiservice_notify_get_ignored()` and `apiservice_notify_get_dropped()`. The header is shared by `apiservice.c` and the host tests. The unit does not include `apiservice.h` and calls nothing in `apiservice`. |
| `apiservice_error` | The [error detail](#error-detail) of the current request: `apiservice_error_detail_vset()`, which `apiservice_error_detail()` in `apiservice.c` calls, and the functions the handlers use to clear, read and cut it. It does not include `apiservice.h`. |

Commands are not built from variables, so `apiservice.c` has no
command functions. A command function is always written in the file that
registers the command.

### Compile dependencies

The units depend on each other at compile time as follows. An arrow from A to
B means that a file of A includes the header of B. A solid arrow is an include
in the header of A, so B is also visible to every file that includes the
header of A. A dashed arrow is an include in the source file of A, so B stays
private to A.

Every header compiles on its own and includes only the headers below it, so
the include order does not matter. `apiservice.h` includes
`apiservice_entry.h`, because the get and set functions of
`APISERVICE_STATE_FN` and the command functions of `APISERVICE_CMD` must
match the signatures in it, and the entry macros fill in its structs. `apiservice.h` includes
`apiservice_protocol.h`, because the get, set and command functions return
its error codes. What the registration macros expand to is in
`apiservice.h` itself, because the macros expand in the file that uses
them. `apiservice_registry.h` is not reachable from
`apiservice.h`, so the registry is not part of the public interface.
`apiservice_error.h` is not reachable from `apiservice.h` either: a get,
set or command function sets the [error detail](#error-detail) with
`apiservice_error_detail()`, which is declared in `apiservice.h` and
implemented in `apiservice.c` as a wrapper around
`apiservice_error_detail_vset()`, and only `apiservice.c` and the host
tests use `apiservice_error.h`. `apiservice_error.c` does not include
`apiservice.h`, so the two units do not depend on each other.
`apiservice_notify.h` is not reachable from `apiservice.h` either, in the
same way: application code calls `apiservice_notify()`, which is declared in
`apiservice.h` and implemented in `apiservice.c` as a wrapper that calls
`apiservice_notify_set()` and wakes the API Service task, and only
`apiservice.c` and the host tests use `apiservice_notify.h`.
`apiservice_notify.c` does not include `apiservice.h`, so the two units do
not depend on each other.

```mermaid
flowchart TB
    META["apiservice_meta"]
    CS["apiservice"]
    ERR["apiservice_error"]
    NOTIFY["apiservice_notify"]
    REG["apiservice_registry"]
    ENTRY["apiservice_entry"]
    VAL["apiservice_value"]
    PROTO["apiservice_protocol"]

    META -.-> CS
    META --> VAL
    CS --> ENTRY
    CS --> VAL
    CS --> PROTO
    NOTIFY -.-> REG
    CS -.-> REG
    CS -.-> ERR
    ERR -.-> VAL
    CS -.-> NOTIFY
    NOTIFY -.-> PROTO
    NOTIFY -.-> VAL
    REG --> ENTRY
    ENTRY --> VAL
```

### Flow chart

The units and components depend on each other and on the other components as follows. A
solid arrow is a function call by name. A dashed arrow is a dependency through
an entry: either a registration macro that places it in an entry table at
build time, or a call through the `get_fn`,
`set_fn` or `cmd_fn` pointer, or a call through the response handler or notify
handler pointer. A thick arrow is direct access to the tables: either through
the symbols of the linker script, or through a pointer to the table.

```mermaid
flowchart LR
    RT["uartruntime_core.c"]
    RTT["uartruntime.c"]
    MAIN["main.c"]

    subgraph apiservice
        CS["apiservice.c"]
        VAL["apiservice_value.c"]
        REG["apiservice_registry.c"]
        META["apiservice_meta.c"]
        ERR["apiservice_error.c"]
        NOTIFY["apiservice_notify.c"]
    end

    TABLE[("State, command and contract entry tables,<br/>collected by the linker script")]

    subgraph owner ["Component that owns a state or a command, e.g. mjpegstreamer"]
        OWN["File that registers the entry"]
    end

    RT -->|"apiservice_submit_request()"| CS
    RT -->|"apiservice_notify_handler_ready()"| CS
    CS -.->|"response handler<br/>(uartruntime_submit_apiservice_response)"| RTT
    CS -.->|"notify handler<br/>(uartruntime_submit_apiservice_notify)"| RTT
    MAIN -->|"apiservice_init()<br/>apiservice_set_response_handler()<br/>apiservice_set_notify_handler()"| CS

    CS -->|"apiservice_decode_value()<br/>apiservice_encode_value()<br/>apiservice_string_is_valid()"| VAL
    ERR -->|"apiservice_string_is_valid()"| VAL
    CS -->|"apiservice_find_state_entry()<br/>apiservice_find_cmd_entry()"| REG
    CS -->|"apiservice_init_registry()"| REG
    CS -->|"apiservice_error_detail_begin()<br/>apiservice_error_detail_end()<br/>apiservice_error_detail_get()<br/>apiservice_utf8_prefix_len()<br/>apiservice_error_detail_vset()"| ERR
    OWN -->|"apiservice_error_detail()"| CS
    OWN -->|"apiservice_notify()"| CS
    CS -->|"apiservice_notify_set()<br/>apiservice_notify_reset()<br/>apiservice_notify_take()<br/>apiservice_notify_restore()<br/>apiservice_notify_build()"| NOTIFY
    NOTIFY -->|"apiservice_find_state_entry()<br/>apiservice_state_entry_count()<br/>apiservice_state_entry_at()<br/>apiservice_state_entry_index()"| REG
    NOTIFY -->|"apiservice_encode_value()"| VAL
    CS ==>|"g_apiservice_state_start, g_apiservice_state_end<br/>g_apiservice_cmd_start, g_apiservice_cmd_end"| TABLE
    REG ==>|"finds the state entry<br/>or the command entry"| TABLE

    OWN -.->|"APISERVICE_VAR, APISERVICE_RANGE,<br/>APISERVICE_STATE_FN, APISERVICE_DEBUG,<br/>APISERVICE_CMD"| TABLE
    META -.->|"APISERVICE_STATE_FN<br/>APISERVICE_CMD"| TABLE
    META -->|"apiservice_contract_entry_count()<br/>apiservice_contract_entry_at()"| REG
    OWN -.->|"APISERVICE_CONTRACT"| TABLE

    CS -.->|"get_fn, set_fn<br/>(APISERVICE_STATE_FN)<br/>cmd_fn (APISERVICE_CMD)"| OWN
    CS -.->|"get_fn, cmd_fn<br/>(meta.schema_module_count,<br/>meta.schema_module)"| META
    NOTIFY -.->|"get_fn<br/>(for the NOTIFY value)"| OWN
    CS -.->|"get_fn, set_fn (APISERVICE_VAR, APISERVICE_RANGE):<br/>reads and writes the variable through ctx"| OWN
```

### Sequence diagram

The files call each other as follows for a request that succeeds, for an
entry registered with `APISERVICE_VAR` or `APISERVICE_RANGE`:

```mermaid
sequenceDiagram
    participant C as Client
    box uartruntime
        participant RT as uartruntime_core.c
    end
    box apiservice
        participant CS as apiservice.c
        participant VAL as apiservice_value.c
        participant REG as apiservice_registry.c
    end
    box Component that owns the value
        participant OWN as File that registers the entry
    end

    C->>RT: Link unit with the request
    RT->>CS: apiservice_submit_request()
    Note over CS: copies the request,<br/>notifies the API Service task
    CS-->>RT: accepted
    Note over RT: keeps the RX slot occupied
    Note over CS: API Service task wakes up
    CS->>CS: apiservice_handle_request_message()
    Note over CS: parses operation, request_id and path
    alt GET
        CS->>REG: apiservice_find_state_entry()
        REG-->>CS: state entry
        Note over CS: calls get_fn of the entry, a get function for variables in apiservice.c
        CS->>OWN: reads the variable through ctx
        CS->>VAL: apiservice_encode_value()
        VAL-->>CS: wire TLV
        Note over CS: writes the VALUE response
    else SET
        CS->>VAL: apiservice_decode_value()
        VAL-->>CS: apiservice_value_t
        CS->>REG: apiservice_find_state_entry()
        REG-->>CS: state entry
        Note over CS: calls set_fn of the entry, a set function for variables in apiservice.c,<br/>which checks the range, for APISERVICE_RANGE
        CS->>OWN: writes the variable through ctx
        Note over CS: writes the OK response
    end
    CS->>RT: response handler: uartruntime_submit_apiservice_response()
    Note over RT: stores the response as pending
    RT-->>C: Link unit with the response
    Note over RT: releases the RX slot<br/>after the TX ack
```

`apiservice_submit_request()` and the RX callback run in the UART
runtime. Everything from "API Service task wakes up" until the call of the
response handler, `uartruntime_submit_apiservice_response()`, runs in the API Service
task, without the runtime lock.

A step that fails ends the request with an ERROR response instead. For an
entry registered with `APISERVICE_STATE_FN`, the get and set functions are in the file
that registers the entry, and the get and set functions for variables in
`apiservice.c` are not involved.

A `CMD` that succeeds goes through the files as follows:

```mermaid
sequenceDiagram
    participant C as Client
    box uartruntime
        participant RT as uartruntime_core.c
    end
    box apiservice
        participant CS as apiservice.c
        participant VAL as apiservice_value.c
        participant REG as apiservice_registry.c
    end
    box Component that owns the command
        participant OWN as File that registers the command
    end

    C->>RT: Link unit with the request
    RT->>CS: apiservice_submit_request()
    Note over CS: API Service task wakes up
    CS->>CS: apiservice_handle_request_message()
    Note over CS: parses operation, request_id and path
    opt argument present
        CS->>VAL: apiservice_decode_value()
        VAL-->>CS: apiservice_value_t
    end
    CS->>REG: apiservice_find_cmd_entry()
    REG-->>CS: command entry
    Note over CS: checks the argument<br/>against arg_type
    CS->>OWN: cmd_fn of the command entry
    OWN-->>CS: no error
    alt result_type is APISERVICE_CMD_NONE
        Note over CS: writes the OK response
    else result_type is a value type
        CS->>VAL: apiservice_encode_value()
        VAL-->>CS: wire TLV
        Note over CS: writes the VALUE response
    end
    CS->>RT: response handler: uartruntime_submit_apiservice_response()
    RT-->>C: Link unit with the response
```

A `NOTIFY` goes through the files as follows, for a set function that changes
another path. The `NOTIFY` is handed over after the `OK`:

```mermaid
sequenceDiagram
    participant C as Client
    box uartruntime
        participant RT as uartruntime_core.c
        participant RTT as uartruntime.c
    end
    box apiservice
        participant CS as apiservice.c
        participant NOT as apiservice_notify.c
        participant REG as apiservice_registry.c
        participant VAL as apiservice_value.c
    end
    box Component that owns the value
        participant OWN as File that registers the entry
    end

    Note over CS: API Service task handles a SET
    CS->>OWN: set_fn of the entry
    OWN->>CS: apiservice_notify("other.path")
    CS->>NOT: apiservice_notify_set()
    NOT->>REG: apiservice_find_state_entry()
    REG-->>NOT: state entry
    Note over NOT: sets the pending flag of the entry
    NOT-->>CS: true (flag set)
    Note over CS: wakes the API Service task
    OWN-->>CS: no error
    CS->>RTT: response handler: uartruntime_submit_apiservice_response()
    Note over CS: no request in progress:<br/>send pending notifications
    CS->>NOT: apiservice_notify_take()
    NOT-->>CS: index of the entry, flag cleared
    CS->>NOT: apiservice_notify_build()
    NOT->>REG: apiservice_state_entry_at()
    NOT->>OWN: get_fn of the entry
    OWN-->>NOT: apiservice_value_t
    NOT->>VAL: apiservice_encode_value()
    NOT-->>CS: NOTIFY message
    CS->>RTT: notify handler: uartruntime_submit_apiservice_notify()
    RTT-->>CS: true (taken)
    Note over RT: sends the response first,<br/>then the NOTIFY when no<br/>response is owed
    RT-->>C: Link unit with the response
    RT-->>C: Link unit with the NOTIFY
    RT->>CS: apiservice_notify_handler_ready()<br/>after the TX ack of the NOTIFY
```

When the notify handler returns false, because the runtime still holds the
previous `NOTIFY`, the API Service task restores the flag with
`apiservice_notify_restore()` and waits. The runtime wakes it again with
`apiservice_notify_handler_ready()`.

## Request design

This is the overview of the request:

```text
UART Link unit
  → Link dispatch                      copies the payload, unparsed
  → API Service task                       picks up the request
  → message parsing                    operation, request_id, path, value
  → value decoding                     wire TLV → apiservice_value_t
  → GET, SET or CMD handler
      → registry lookup                path → state entry or command entry
      → get_fn or set_fn of the state entry, or cmd_fn of the command entry
  → value encoding                     apiservice_value_t → wire TLV
  → OK, VALUE or ERROR response
  → Link dispatch                      sends the response
```

- [Link dispatch](#link-dispatch) hands each Link unit for the API
  Service handle to the API Service and sends back the response.
- [The API Service task](#the-api-service-task) handles one request at a time, from
  message parsing to the response, outside the UART runtime. Between
  requests, it also sends the pending `NOTIFY` messages, see
  [Notification design](#notification-design).
- [Message parsing](#api-service-message-parsing) turns the bytes into
  an `(operation, request_id, path, value)` tuple and routes by operation. For
  `CMD` the value is the argument, which may be absent. It does not know which
  paths exist.
- [Value encoding and decoding](#value-encoding-and-decoding) converts
  between the wire format and `apiservice_value_t`, a typed C value.
- The state entry table has one [state entry](#state-entries) per state, and
  the registry finds the state entry for a path. A state entry holds the path, the value type, a get function, a set
  function and a context pointer. Which functions are present gives the
  access: read-only, write-only or read-write.
- The command entry table has one [command entry](#command-entries) per
  command, and the registry finds the command entry for a path. A command
  entry holds the path, the
  argument type, the result type, the command function and a context pointer.
- The [GET handler](#get-handler) and the [SET handler](#set-handler) look
  up the state entry, check that the operation and the value type are allowed, call
  the function of the entry and map the result to a response.
- The [CMD handler](#cmd-handler) looks up the command entry, checks the argument,
  calls the command function and maps the result to an `OK`, `VALUE` or
  `ERROR` response.

The handlers and the registry are generic. Everything that is specific to a
path is in its entry.

### Link dispatch

The UART Link (`uartlink`, `uartruntime`) delivers each normal-service Link
unit addressed to the API Service handle to the API Service RX callback in
`uartruntime_core.c`. The callback runs on the UART RX task with the runtime
lock held, and the payload is only borrowed for the call, see
[Service Catalog](uart-profile.md#service-catalog). The Link layer does not look inside the
payload.

The callback passes the payload to `apiservice_submit_request()`, which
copies it into the request buffer of the API Service, notifies the
API Service task and returns. It never blocks. The callback then returns
`UARTLINK_RX_RETAIN`, so the runtime keeps the single API Service RX slot while
the request is handled.

The API Service task does not call the runtime by name. `main.c` wires the two
together: it sets `uartruntime_submit_apiservice_response()` as the response
handler of the API Service with `apiservice_set_response_handler()`,
and `uartruntime_submit_apiservice_notify()` as the notify handler with
`apiservice_set_notify_handler()`, before `uartruntime_init()`:

```c
apiservice_set_response_handler(uartruntime_submit_apiservice_response);
apiservice_set_notify_handler(uartruntime_submit_apiservice_notify);
uartruntime_init();
```

The handlers are then set before the first request can arrive, so the handler
pointers need no lock. Until a response handler is set,
`apiservice_submit_request()` refuses every request. Until a notify
handler is set, notifications stay pending. Without
`CONFIG_ENABLE_UART_RUNTIME`, no handler is set, nothing submits requests and
no `NOTIFY` is sent.

When the API Service task has a response, it calls the response handler,
`uartruntime_submit_apiservice_response()`. That function takes the runtime lock
for a short time, copies the response into the pending API Service response of the
runtime and wakes the runtime task. From there, the runtime works as before:
it sends the pending response, and releases the RX slot, which gives the
client new credit, after the TX ack of the response. A response of length 0
is not sent; the RX slot is released at once, see
[The API Service task](#the-api-service-task).

With one RX slot, at most one API Service request exists in the deck at any time:
in the request buffer, in the API Service task, or as a pending response in the
runtime. The API Service therefore needs one request buffer, and the
runtime one pending response. For notifications, the API Service has one
`NOTIFY` message buffer and the runtime one pending `NOTIFY`, see
[Notification design](#notification-design).

`apiservice_submit_request()` refuses a request while the previous one is
still being handled. That cannot happen while the client respects its credit,
so a refusal is a fault of the runtime, not of the client. It also refuses a
request before the API Service task is created, before a response handler is
set, when the request is `NULL`, and when the request is longer than
`APISERVICE_MAX_MESSAGE_BYTES`.

The runtime passes the payload size that was negotiated for the Link as the
capacity of the response buffer, from `uartlink_get_negotiated_payload()`,
together with the request. It does not pass the size of its own buffer, which
is larger. A response that the API Service writes then always fits in one
Link unit, so the send is never refused because of its size.

The Crazyflie negotiates a payload of 85 bytes. A request or a response is
then at most 85 bytes.

The request buffer and the response buffer of the API Service are
`APISERVICE_MAX_MESSAGE_BYTES` (85) bytes. `apiservice_submit_request()`
limits the response capacity to that size. The runtime never negotiates a
payload larger than `UARTRUNTIME_MAX_PAYLOAD_BYTES`, and a `_Static_assert` in
`uartruntime_core.c` checks that this is not larger than
`APISERVICE_MAX_MESSAGE_BYTES`, so every request that the Link delivers fits
in the request buffer.

The API Service only sees a request, a buffer and a capacity. It does not
call `uartlink` and does not know about the negotiated payload.

#### Link re-established during a request

The Link can be established again while the API Service task is handling a
request. Today the runtime clears its API Service state when the session
generation changes, in `runtime_sync_link_session()`. With the API Service task,
the runtime also has to handle the request that is still in progress:

- When the callback hands a request over, the runtime records that an API Service
  request is in progress, and the session generation it belongs to.
- When `uartruntime_submit_apiservice_response()` is called for a request from an
  older session, the runtime drops the response. A `SET` that completed is
  still applied in the deck; only the answer is lost.
- The runtime opens API Service credit in the new session only when no request is
  in progress. The request buffer is then free before a new request can
  arrive.

The first API Service request in a new session therefore waits until the get or
set function of the old request has returned.

A new session also affects the `NOTIFY` that the runtime holds:

- A `NOTIFY` that is pending, not yet handed to the transport, is kept and
  sent in the new session. It is the current value of a path, whatever the
  session.
- A `NOTIFY` that was handed to the transport but not yet acknowledged is lost
  with the old session. The runtime calls
  `apiservice_notify_handler_ready()`, so the API Service task can hand over
  the next one. The value is not sent again until the path is notified again.

### The API Service task

The API Service task is owned by the `apiservice` component. Following
[Application Software Architecture](../application-software-architecture.md),
the component has one init function, `apiservice_init()`. It gives the entry
tables to the registry, see [Linking](#linking), clears the notification flags
and creates the API Service task. It returns `0`, or `-1` if the task cannot
be created.

`main.c` calls it, and sets the response handler and the notify handler,
before `uartruntime_init()`, so the task exists before the first request can
arrive.

The API Service task waits for a FreeRTOS task notification. Three functions wake
it:

- `apiservice_submit_request()`, when a request arrives
- `apiservice_notify()`, when a path is marked as changed
- `apiservice_notify_handler_ready()`, when the runtime can take the next
  `NOTIFY`

When it wakes up, the task first handles the request in progress, if there is
one: it calls `apiservice_handle_request_message()` with the request
buffer and hands the response to the response handler, see
[Link dispatch](#link-dispatch). It handles one request at a time. It then
sends the pending notifications, see
[Notification design](#notification-design), until none is pending, the
notify handler is busy, or a new request arrives. A new request stops the
loop, so a request never waits for more than one `NOTIFY` to be built.
Waking the task does nothing before the task is created, so
`apiservice_notify()` may be called before `apiservice_init()`; the
flag then stays set until the task runs.

The task clears the request-in-progress flag before it calls the response
handler, not after. Once the runtime has the response, it can send it and give
the client new credit, and the next request can then arrive before the
API Service task runs again; with the flag still set,
`apiservice_submit_request()` would refuse it. The request buffer and the
response buffer are free at that point: the runtime copies the response
before it sends it, so the next request cannot arrive while the buffers are
in use.

The task calls the response handler exactly once for every
request that `apiservice_submit_request()` accepted. A request that is
shorter than the message header has no `request_id`, so it cannot be
answered: `apiservice_handle_request_message()` writes no response. The
task then hands over a response of length 0. The runtime sends nothing and
only releases the RX slot, which gives the client new credit.

The task priority is `TASK_PRIORITY_APISERVICE` in `src/app_config.h`. The
API Service task runs the get and set functions, which may block. Its priority is
therefore:

- below the UART tasks, so that the Link keeps running while a function
  blocks
- above the streaming work (camera, MJPEG streamer and WiFi), so that requests
  are answered under streaming load

`tests/uart_link/test_app_config_priorities.c` checks this order at compile
time.

The stack size is  1024 words (4 KB). The stack must have room for the deepest
get, set or command function. Get functions also run when a `NOTIFY` is built,
from `apiservice_notify_build()`.

If the task cannot be created, `apiservice_init()` returns `-1`, without a
message of its own on the console. `main.c` reports the failed init, see
[Startup](../application-software-architecture.md#startup).

`apiservice_handle_request_message()` itself does not change. It is still
called with a request, a response buffer and a capacity, and the host tests
call it directly.

#### A function that does not return

A get or set function that never returns stops the API Service task. With one RX
slot, no further API Service request is answered, and establishing the Link again
does not help, because the runtime waits for the request in progress before it
opens credit. Only a reboot recovers.

The API Service does not detect this. A blocking function should therefore
use a timeout on each blocking call, see
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions).
The client needs a request timeout of its own, so that it does not wait
forever for a response.

### API Service message parsing

`apiservice_handle_request_message()` parses the message header:

```text
operation:u8
request_id:u8
```

and routes by `operation`:

- `GET` → path parsing → GET handler
- `SET` → path parsing, value parsing → SET handler
- `CMD` → path parsing, then either nothing or value parsing of one argument
  → CMD handler
- other → `ERROR unknown_operation`

A path is malformed when its length byte is missing or 0, when it is longer
than the rest of the message, or when it does not follow the path syntax
`segment("." segment)*`, with a segment `[A-Za-z0-9][A-Za-z0-9_]*`. The same
syntax is checked for the registered paths in the build step, see
[Checks](#checks).

A `GET` is malformed, and answered with `ERROR malformed_message`, when the
path is malformed or when bytes follow the path. A `SET` is malformed when the
path is malformed, when the value is not one valid value TLV, or when bytes
follow that TLV.

A `CMD` is malformed, and answered with `ERROR malformed_message`, when the
path is malformed, when the bytes after the path are not exactly one valid
value TLV, or when bytes follow that TLV. No bytes after the path means that
there is no argument; the CMD handler then gets no value.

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
} apiservice_value_t;

bool apiservice_decode_value(const uint8_t *msg, size_t msg_len,
                                 size_t *offset, apiservice_value_t *out);
bool apiservice_encode_value(const apiservice_value_t *value,
                                 uint8_t *buf, size_t capacity, size_t *len);
bool apiservice_string_is_valid(const uint8_t *data, size_t len);
```

Decoding validates the value as described in
[Value encoding](common/apiservice.md#value-encoding) and converts
little-endian integers. Encoding does the reverse. The GET and SET handlers
only work with `apiservice_value_t` and do not depend on specific types.

#### String validation

`apiservice_string_is_valid()` is the one check of string content. It returns
`true` if `data` is well-formed UTF-8 without a NUL byte. An empty string is
valid, and `data` that is `NULL` with a `len` above 0 is not. Well-formed
UTF-8 excludes:

- stray continuation bytes and truncated sequences,
- overlong encodings,
- the surrogates U+D800 to U+DFFF,
- code points above U+10FFFF.

The check is used in both directions:

| Where | On an invalid string |
| --- | --- |
| `apiservice_decode_value()`: `SET` value and `CMD` argument | `ERROR malformed_message`. The get, set or command function is not called. |
| `apiservice_encode_value()`, from `write_value()`: `VALUE` of `GET` and `CMD` | `ERROR internal_error` with the detail `string has NUL or invalid UTF-8`. |
| `apiservice_encode_value()`, from `apiservice_notify_build()`: `NOTIFY` | The notification is dropped, counted and printed on the console, see [Notification design](#notification-design). |
| `apiservice_error_detail()`: `ERROR.detail` | The detail is sent empty, see [Error detail](#error-detail). |

An invalid string on the way out is a fault in the firmware, since every
string that comes in has been checked. It is therefore `internal_error`, and
nothing that is not valid according to the protocol leaves the deck.

The encoder only returns `false`, and does not set the detail, so that
`apiservice_value` depends on no other unit. When encoding fails for a string,
`write_value()` calls `apiservice_string_is_valid()` to tell an invalid string
from one that does not fit, and sets the detail only for an invalid string.

`BYTES` values are opaque and are not checked.

#### Value type codes

The value type codes are plain constants in
[apiservice_value.h](../../src/apiservice/apiservice_value.h), one per type in
[Value encoding](common/apiservice.md#value-encoding).

#### Value types in version 0.0

| Value type | On the wire |
| --- | --- |
| `NULL` | Decoded and encoded |
| `BOOL` | Decoded and encoded |
| `U8` | Decoded and encoded |
| `I8` | Decoded and encoded |
| `U16` | Decoded and encoded |
| `I16` | Decoded and encoded |
| `U32` | Decoded and encoded |
| `I32` | Decoded and encoded |
| `U64` | Decoded and encoded |
| `I64` | Decoded and encoded |
| `STRING` | Decoded and encoded |
| `BYTES` | Decoded and encoded |

A state or command may declare `NULL`. It is then handled like any other type,
and is encoded as the two bytes `00 00` in `VALUE` and `NOTIFY`. A get or
command function has no value to write to `out` for `NULL`. A `NULL` result is
answered with `VALUE`, unlike a result type of `APISERVICE_CMD_NONE`, which is
answered with `OK`.

### GET handler

1. Look up the path with `apiservice_find_state_entry`. Not found → `ERROR unknown_path`.
2. `get_fn` is `NULL` → `ERROR operation_not_supported`. GET is not defined for
   write-only paths.
3. Set `out.type` to the entry's type and call `get_fn(entry->ctx, &out)`. A
   non-zero return is sent as `ERROR` with that code.
4. Encode the value. If it does not fit in the response buffer, or is a string
   that fails [string validation](#string-validation) → `ERROR internal_error`.
5. Send `VALUE`.

An `ERROR` response is 4 bytes, and the smallest payload that a Link can
negotiate is 31 bytes, so the `ERROR` response always fits. Every request with
a `request_id` therefore gets a response. This matters because the runtime
only gives the client new API Service credit after a response has been sent: a
response that could not be sent would block the API Service until the Link
is established again.

### SET handler

1. Look up the path with `apiservice_find_state_entry`. Not found → `ERROR unknown_path`.
2. `set_fn` is `NULL` → `ERROR operation_not_supported`.
3. The value's type must equal the entry's type exactly. Otherwise →
   `ERROR unsupported_value_type`, with the detail `expected <type>, got
   <type>`. No implicit widening or narrowing.
4. Call `set_fn(entry->ctx, &in)`. A non-zero return is sent as `ERROR` with
   that code.
5. Send `OK`.

### CMD handler

1. Look up the path with `apiservice_find_cmd_entry`. Not found → `ERROR unknown_path`.
2. Check the argument against `arg_type` of the command. On a mismatch →
   `ERROR unsupported_value_type`, with optional detail `expected <type>, got
   <type>`, where a missing argument, or a command without an argument, is
   written as `none`:
   - `arg_type` is `APISERVICE_CMD_NONE` and an argument was sent →
     (optional) `expected none, got <type>`
   - `arg_type` is a value type and no argument was sent →
     (optional) `expected <type>, got none`
   - both are value types and they differ → (optional) `expected <type>, got <type>`.
     No implicit widening or narrowing, as for SET.
3. If `result_type` is a value type, set `out.type` to it. Call
   `cmd_fn(arg, out)`, where `arg` is `NULL` when `arg_type` is
   `APISERVICE_CMD_NONE`, and `out` is `NULL` when `result_type` is
   `APISERVICE_CMD_NONE`. A non-zero return is sent as `ERROR` with that code.
4. If `result_type` is `APISERVICE_CMD_NONE`, send `OK`.
5. Otherwise, encode the value. If it does not fit in the response buffer, or
   is a string that fails [string validation](#string-validation) →
   `ERROR internal_error`. Send `VALUE`.

The CMD handler only looks in the command entry table, and the GET and SET
handlers only in the state entry table. States and commands are separate
namespaces, see [API Service Data Model](common/apiservice.md#api-service-data-model):

- `CMD` on a state → `ERROR unknown_path`.
- `GET` or `SET` on a command → `ERROR unknown_path`.
- A path may be registered both as a state and as a command. `CMD` then runs
  the command, and `GET`, `SET` and `NOTIFY` use the state.

The handlers therefore only send `operation_not_supported` for states: `GET`
on a write-only state and `SET` on a read-only state. A get or set function may
also return it, when the target lacks what the path needs, see
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions).

The response kind on success is given by the command entry, not chosen by the
command function: a command with a result type always answers `VALUE`, and a
command without one always answers `OK`.

The error codes used by the handlers are the v1 error codes defined in
[Error codes](common/apiservice.md#error-codes).

The handlers send the code that a get, set or command function returns
unchanged. They do not check that it is one of the codes a function is allowed
to return, see
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions)
and [Guidelines for implementing command functions](#guidelines-for-implementing-command-functions).

### Error detail

An `ERROR` response carries a UTF-8 `detail` that tells a person why the
request failed. A get, set or command function sets it by calling
`apiservice_error_detail(fmt, ...)` just before it returns an error code:

```c
if (streaming) {
    apiservice_error_detail("stop the stream before changing resolution");
    return APISERVICE_ERROR_COMMAND_REJECTED;
}
```

- The text is formatted like `printf()` into one buffer of
  `APISERVICE_ERROR_DETAIL_MAX_BYTES` (81) bytes, which is what fits in an
  `ERROR` with the 85-byte message limit. Longer text is cut, and never inside a
  UTF-8 character.
- After the cut, `apiservice_error_detail()` checks the text with
  [`apiservice_string_is_valid()`](#string-validation). Text that fails, for
  example from a `%s` of raw data, is discarded and the detail is sent empty,
  which the protocol allows. The error code is still sent.
- `apiservice_handle_request_message()` clears the detail before and after
  each request, so a detail is only sent with the request that set it.
- `write_error()` sends the detail with every `ERROR`, cut to the response
  capacity. A detail set by a function that returns `0` is not sent, and a
  call outside a get, set or command function does nothing.
- The SET handler sets `"expected <type>, got <type>"` on a value of the wrong
  type, and the CMD handler sets the same text on an argument that does not
  match, with `none` for a missing or unexpected argument, see
  [CMD handler](#cmd-handler). A type is written with the name the client
  libraries use, e.g. `u8` or `string`, and a type code that is not a value
  type as `unknown`.
- The detail never contains the value of the request, the `SET` value or the
  `CMD` argument, because a value may be secret, see
  [ERROR](common/apiservice.md#error). It may give the limits or form that the
  value must have, its length and type names.
- The range functions of `APISERVICE_RANGE` set `"below min <min>"` or
  `"above max <max>"`, without the value.
- The set functions of `APISERVICE_STRING` and `APISERVICE_BYTES` set
  `"length <len> > max <max>"` when the value does not fit, where `<max>` is
  the size of the array minus one for a string, and the size of the array for
  bytes.
- The get function of `APISERVICE_BYTES` sets
  `"length <len> > capacity <capacity>"` when the length variable is larger
  than the array.
- The detail is diagnostic text for people, not a stable API: clients must not
  parse it.
- Formatting the detail takes long compared with a critical section, so
  `apiservice_error_detail()` is not called inside one. The string and bytes
  functions of [Locking](#locking) copy the value inside the critical section
  and set the detail after it.

The buffer is in `apiservice_error.c` and needs no lock, because only the
API Service task handles requests.

## Notification design

A `NOTIFY` tells the client that the value of a path changed, without a
request. Code that changes a value calls `apiservice_notify(path)`:

```c
static uint8_t set_resolution(void *ctx, const apiservice_value_t *in)
{
    ...
    s_fps_max = fps_max_for(in->u8);
    apiservice_notify("stream.fps_max"); /* another path changed */
    return 0;
}
```

- `apiservice_notify()` can be called from any task, but not from an
  interrupt. It never blocks: it sets the pending flag of the state entry, in a
  critical section, and wakes the API Service task. An unknown path, a path
  without a get function and a path past `APISERVICE_NOTIFY_MAX_ENTRIES`
  (256) are ignored and counted.
- The flags are in `apiservice_notify.c`, one bit per entry of the state entry table.
  Several changes before the `NOTIFY` is sent give one `NOTIFY`.
- The API Service task sends pending notifications after it has handed over the
  response of the request in progress, and only while no request is in
  progress. It takes one flag, reads the value with the get function of the
  entry, encodes `[0xc0, path_len, path, value]` and hands it to the notify
  handler, `uartruntime_submit_apiservice_notify()`. The flags are taken in turn,
  starting after the last one taken, so a path that changes all the time
  cannot keep the others waiting.
- The flag is cleared before the value is read, so a change during the read
  sets it again and is not lost.
- A get function that fails, a value that does not fit in
  `APISERVICE_MAX_MESSAGE_BYTES`, or a string that fails
  [string validation](#string-validation) drops that notification. It is
  counted in `apiservice_notify_get_dropped()` and printed on the console,
  with a message that says the value could not be encoded. A get
  function that runs for a `NOTIFY` runs outside a request, so an
  [error detail](#error-detail) that it sets is discarded; only the error code
  is printed.
- A `NULL` path, an unknown path, a path without a get function and a path
  past `APISERVICE_NOTIFY_MAX_ENTRIES` are counted in
  `apiservice_notify_get_ignored()`. They are not printed.
- A `SET` does not notify its own path: its `OK` confirms the value. A set
  function that changes other paths, should notify.
- A `SET` that stores another value than was requested, may notify.
- A command function that changes states notifies them, as a set function
  does. Their `NOTIFY` messages are sent after the `OK` or `VALUE` of the
  `CMD`. A command is never notified: `apiservice_notify()` only looks in the
  state entry table, so for a path that is registered both as a state and as a
  command, it notifies the state.

The runtime holds one `NOTIFY` at a time. `uartruntime_submit_apiservice_notify()`
returns false while it holds one, and the API Service task then keeps the flag
set. The runtime sends the `NOTIFY` only while no request, response or credit
update is in progress and it has API Service credit, so that a `NOTIFY` never takes
the place of a response, as the protocol requires. The Crazyflie frees its
receive slot as soon as it has taken the frame, so a request that arrives
meanwhile waits for at most one frame. When the `NOTIFY` is with the
transport, the runtime calls `apiservice_notify_handler_ready()` and the
API Service task builds the next one. A `NOTIFY` that is held when a new Link
session starts is kept: it is the current value of a path, whatever the
session. A `NOTIFY` that was already with the transport is lost, see
[Link re-established during a request](#link-re-established-during-a-request).

The `NOTIFY` message is built in a buffer of
`APISERVICE_MAX_MESSAGE_BYTES`, not of the negotiated payload, because the
API Service does not know the negotiated payload. The runtime checks the
size when it sends: a `NOTIFY` that is longer than the negotiated payload is
dropped and counted in `apiservice_notify_dropped` of the runtime, without a
console message. The runtime then calls `apiservice_notify_handler_ready()`.
A `NOTIFY` is 4 bytes plus the path and the value, so it is longer than the
`VALUE` response of the same value by the length of the path, see
[Limits](#limits).

None of the three counters is available on the target, as a log variable or
a path. They are read by the host tests. The ignored counter is incremented
by `apiservice_notify_set()`, which `apiservice_notify()` calls, without a
lock, from any task, so on the target it
can miss a count when two tasks increment it at the same time.

Notifications have lower priority than requests. The API Service task only sends
them while no request is in progress, and the runtime only while no response
is owed. A client that always has a request in flight therefore delays every
`NOTIFY` until it pauses. The protocol leaves notification scheduling to the
implementation and only requires that a `NOTIFY` never delays a response.

The design relies on the Crazyflie to take a `NOTIFY` from its receive slot at
once. The Crazyflie firmware does that: it drops every unsolicited message as
soon as it has received it, which frees the slot and gives the deck the
API Service credit back for the next response.

The host tests cover both sides:

- `tests/uart_link/test_apiservice.c` runs the API Service task with the
  FreeRTOS fakes of `apiservice_task_fake.c`, whose notify handler saves
  the message and can be set busy. It records the order of responses and
  `NOTIFY` messages, so a test can check that the `OK` of a `SET` comes
  before the `NOTIFY` that the set function raised. The entry
  `test.u8_notify` in `apiservice_test_table.c` has a set function that
  notifies.
- `tests/uart_link/test_uartruntime_core.c` checks that the runtime sends a
  `NOTIFY` only with API Service credit and when no response is owed, one at a
  time, and drops one that is larger than the negotiated payload.

## Registration design

### State entries

The state entry table is a set of state entries, one per state. Each state
entry defines:

- **path**: the full ASCII path string, e.g. `"stream.mjpeg_quality"`
- **type**: the value type code, e.g. `APISERVICE_VALUE_TYPE_U8`, see
  [Value type codes](#value-type-codes)
- **get_fn**: a get function, or `NULL`
- **set_fn**: a set function, or `NULL`
- **ctx**: a context pointer that is passed to `get_fn` and `set_fn`, or `NULL`

```c
typedef uint8_t (*apiservice_get_fn_t)(const void *ctx, apiservice_value_t *out);
typedef uint8_t (*apiservice_set_fn_t)(void *ctx, const apiservice_value_t *in);

typedef struct {
    const char *path;
    size_t path_len;
    uint8_t type;
    apiservice_get_fn_t get_fn;  // NULL if not readable
    apiservice_set_fn_t set_fn;  // NULL if not writable
    void *ctx;                       // passed to get_fn and set_fn
} apiservice_state_entry_t;
```

The typedefs and the struct are in `apiservice_entry.h`, see
[Compile dependencies](#compile-dependencies).

A state entry is a path, not an operation. `get_fn` and `set_fn` are what can
be done with the path. A command has a [command entry](#command-entries),
with a struct and a table of its own.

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

#### The `meta` entries

`meta.*` paths are registered like any other path, backed by functions, in
`apiservice_meta.c`. They list the [contract entry table](#contract-entries):

- `meta.schema_module_count` is a read-only state of type `U8`, registered
  with `APISERVICE_STATE_FN`. It returns the number of contract entries.
- `meta.schema_module` is a command with a `U8` argument, the index, and a
  `BYTES` result, registered with `APISERVICE_CMD`. It returns the entry at
  the index in the format of the protocol: `namespace_len`, `namespace`,
  `contract_id_len`, `contract_id`, `major`, `minor`, `flags`. An index out
  of range answers `ERROR invalid_value` with the detail
  `index out of range`. The entry is built in a static buffer, since the
  handler copies the bytes after the function returns.

The Crazyflie firmware reads `meta.schema_module_count`, then every entry, as
its probe of the API Service after binding it.

### Command entries

The command entry table is a set of command entries, one per command. Each
command entry defines:

- **path**: the full ASCII path string, e.g. `"camera.capture"`
- **arg_type**: the value type code of the argument, or
  `APISERVICE_CMD_NONE` for a command without an argument
- **result_type**: the value type code of the result, or
  `APISERVICE_CMD_NONE` for a command that answers `OK`
- **cmd_fn**: the command function

```c
#define APISERVICE_CMD_NONE 0xffu

typedef uint8_t (*apiservice_cmd_fn_t)(const apiservice_value_t *arg,
                                       apiservice_value_t *out);

typedef struct {
    const char *path;
    size_t path_len;
    uint8_t arg_type;               // APISERVICE_CMD_NONE if no argument
    uint8_t result_type;            // APISERVICE_CMD_NONE if the answer is OK
    apiservice_cmd_fn_t cmd_fn;
} apiservice_cmd_entry_t;
```

The define, the typedef and the struct are in `apiservice_entry.h`, next to
those of the state entry, see [Compile dependencies](#compile-dependencies).

- `arg` is `NULL` when `arg_type` is `APISERVICE_CMD_NONE`. Otherwise it
  points to an argument that already has the type `arg_type`.
- `out` is `NULL` when `result_type` is `APISERVICE_CMD_NONE`. Otherwise
  `out->type` is already set to `result_type`, as for a get function, and the
  function fills in the value.
- There is no `ctx`, unlike for a state entry. A state entry needs it because
  the variable macros share their get and set functions between entries.
  Commands are only registered with `APISERVICE_CMD`, so each command function
  is written for one command and knows its own data.
- `arg_type` and `result_type` share one pointer-sized slot. The struct is
  four pointer-sized slots: 16 bytes on the target and 32 bytes on a 64-bit
  host.

A command entry is a struct of its own and not a state entry with a command
function, because it fits commands exactly: a state entry would use `type`
with another meaning, leave `get_fn` and `set_fn` unused, and have no field
for the result type. The cost is a second table, see
[Command entry table](#command-entry-table).

### State entry table

Entries are registered with section-based registration. Each entry is placed
in its own linker section, and the linker collects the sections into one
contiguous table per kind. This section describes the state entry table. The
command entry table is built the same way, see
[Command entry table](#command-entry-table).

#### From registration macro to registry

The state entry table is built in steps, from a registration macro in a
source file to the table that the registry searches. A thin arrow is a step that produces
the next thing. A thick arrow is direct access to the state entry table: either
through the symbols of the linker script, or through a pointer to the table.

```mermaid
flowchart TD
    subgraph compile ["Compile time, per source file"]
        REGM["Registration macro at file scope<br/>APISERVICE_VAR, APISERVICE_RANGE,<br/>APISERVICE_STATE_FN, APISERVICE_DEBUG"]
        ENTM["State entry macro APISERVICE_STATE_ENTRY"]
        OBJ["static const apiservice_state_entry_t<br/>in section .apiservice_state.&lt;path&gt;<br/>of the object file"]
        REGM -->|"expands to"| ENTM
        ENTM -->|"expands to"| OBJ
    end

    subgraph build ["Build step, before the link"]
        CHECK["check-apiservice-paths.sh<br/>path syntax and uniqueness"]
    end

    subgraph link ["Link time, qcc743_flash.ld"]
        COLLECT["KEEP(*(SORT_BY_NAME(.apiservice_state.*)))"]
        TABLE[("State entry table in flash<br/>g_apiservice_state_start ..<br/>g_apiservice_state_end")]
        COLLECT -->|"sorts by path and<br/>places contiguously"| TABLE
    end

    subgraph startup ["Startup"]
        MAIN["main.c"]
        INIT["apiservice_init()<br/>apiservice.c"]
        REG["apiservice_init_registry(table, count)<br/>apiservice_registry.c"]
        STATE["s_state_table, s_state_count"]
        MAIN -->|"calls, before<br/>uartruntime_init()"| INIT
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
  the [state entry macro](#state-entry-macro), which places one `const` entry in a section
  named after the path.
- **Build step**: `scripts/check-apiservice-paths.sh` reads the section names and
  stops the build before the link on a bad or duplicate path, see
  [Checks](#checks).
- **Link time**: the linker script sorts the sections by name and collects
  them into one table, between the symbols `g_apiservice_state_start` and
  `g_apiservice_state_end`, see [Linking](#linking).
- **Startup**: `main.c` calls `apiservice_init()`, which passes the table
  and the number of entries to the registry. This is the only point where the
  `apiservice` component is told where the table is.

Nothing is copied at startup. The registry stores a pointer to the table in
flash and the number of entries.

#### Why section-based registration

An entry is declared at file scope, next to the code that owns the state or
the command. No C file defines the entry tables. The linker builds them from
the entries of all modules, as `const` data in flash.

Two other ways to build the entry tables were considered:

| Alternative | How it works | Why it was not chosen |
| --- | --- | --- |
| A central table | One C file holds an array with all entries | Every new path means an edit in that file. The variables and functions of every module have to be reachable from it, so they cannot be `static`. |
| Registration at runtime | Each module calls a function at startup to add its entries | The table uses RAM, it needs a fixed maximum size or dynamic memory, and every module needs an init call that runs before the first request. |

What section-based registration gives:

- A path is registered in one line, in the file that owns the value. No other
  file is edited.
- The variables and the get, set and command functions can be `static`.
- Nothing is registered at runtime. The tables use no RAM and needs no init
  order between modules.
- `SORT_BY_NAME` sorts the entries by path, which allows binary search later.

What it costs:

- The linker script has to collect the sections, see [Linking](#linking).
- The C compiler cannot check that paths are valid and unique across files.
  A build step does that, see [Checks](#checks).
- A host build has no entry tables from the linker. The host tests are linked
  with a linker script fragment that adds them.
- The entry macros rely on GCC attributes (`section`, `used`, `aligned`).

The decision is hard to change later. The registration lines are spread over
every module that exposes a value, and a central table would need all of them
moved into one file.

#### State entry macro

`APISERVICE_STATE_ENTRY` is the entry macro for states. It creates one state
entry in the state entry table. It is the only macro that does, and it is only used by the
[registration macros](#registration-macros), not by application code.

An entry is created with a complete path. The macro does not build the
path from parts:

```c
APISERVICE_STATE_ENTRY("stream.mjpeg_quality", APISERVICE_VALUE_TYPE_U8,
                       get_fn, set_fn, ctx);
```

Arguments:

- **path**: the complete path as a string literal
- **type**: the value type code, written as the full constant, e.g.
  `APISERVICE_VALUE_TYPE_U8`
- **get**, **set**: the get and set functions, or `NULL`
- **ctx**: the context pointer passed to the functions, or `NULL`

Definition:

```c
#define APISERVICE_STATE_ENTRY(path_, type_, get, set, ctx)                        \
    APISERVICE_STATE_ENTRY_(path_, type_, get, set, ctx, __COUNTER__)

#define APISERVICE_STATE_ENTRY_(path_, type_, get, set, ctx, id)                   \
    APISERVICE_STATE_ENTRY__(path_, type_, get, set, ctx, id)

#define APISERVICE_STATE_ENTRY__(path_, type_, get, set, ctx_, id)                 \
    _Static_assert(sizeof(path_) > 1, "API Service path is empty");                \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "API Service path too long");   \
    static const apiservice_state_entry_t s_apiservice_state_entry_##id            \
        __attribute__((used, aligned(4), section(".apiservice_state." path_))) = { \
        .path     = path_,                                                         \
        .path_len = sizeof(path_) - 1,                                             \
        .type     = type_,                                                         \
        .get_fn   = get,                                                           \
        .set_fn   = set,                                                           \
        .ctx      = ctx_,                                                          \
    }
```

- The path must be a string literal. `".apiservice_state." path_` and
  `sizeof(path_)` both depend on it, so passing a `const char *` does not
  compile.
- An identifier cannot be created from a string literal, so the entry object
  is named with `__COUNTER__`. The extra macro levels make `__COUNTER__`
  expand before `##` pastes it. The object is `static`, so the name only has to
  be unique within one translation unit.
- The parameters are named `path_`, `type_` and `ctx_`, not `path`, `type`
  and `ctx`, because the preprocessor would otherwise also replace the field
  names in the designated initializers `.path = ...`, `.type = ...` and
  `.ctx = ...`.
- The `aligned(4)` attribute must stay. Without an explicit alignment, GCC on
  a 64-bit host pads large `static` structs to a wider boundary, which leaves
  gaps between the entries and breaks the table in the host test.
- Only the entry struct is placed in the named section. The path string stays
  in `.rodata`.
- The section name is the path, so a new path does not need any other change
  to be registered.
- A path built from parts, such as a namespace and a name, can be added later
  as a separate registration macro that builds the string literal and calls
  `APISERVICE_STATE_ENTRY`.

#### Linking

The linker script collects the sections of the states into the state entry
table:

```ld
. = ALIGN(4);
g_apiservice_state_start = .;
KEEP(*(SORT_BY_NAME(.apiservice_state.*)))
g_apiservice_state_end = .;
```

`KEEP` and the `used` attribute stop `--gc-sections` and LTO from removing
entries that nothing references.

The tables are only added to `qcc743_flash.ld`, which is the linker script that
the firmware is built with. The BSP has two more linker scripts,
`qcc743_chip_psram.ld` (selected by `CONFIG_PSRAM_COPY_CODE`) and
`qcc743_lp.ld` (selected by `CONFIG_LPAPP`). They do not have the tables. A
build with one of them fails at link time with an undefined reference to
`g_apiservice_state_start`. The tables then have to be added to that script too,
in a section that stays in flash.

The registry does not locate the tables itself. It is given the state entry
table and the [command entry table](#command-entry-table) once, at startup:

```c
void apiservice_init_registry(const apiservice_state_entry_t *state_table,
                              size_t state_count,
                              const apiservice_cmd_entry_t *cmd_table,
                              size_t cmd_count,
                              const apiservice_contract_entry_t *contract_table,
                              size_t contract_count);
```

The firmware passes the tables that the linker builds. A host test passes
arrays that it defines itself.

The firmware sees the tables as arrays and passes them to the registry at
startup. This is done by `apiservice_init()`, in
`src/apiservice/apiservice.c`:

```c
/* Symbols of the linker script, at the start and the end of the entry tables.
 * They are an accepted exception to the coding rule that global variables
 * may not be defined: the linker script defines them, and this file only
 * declares them. The host tests get them from a linker script fragment. */
extern const apiservice_state_entry_t g_apiservice_state_start[];
extern const apiservice_state_entry_t g_apiservice_state_end[];
extern const apiservice_cmd_entry_t g_apiservice_cmd_start[];
extern const apiservice_cmd_entry_t g_apiservice_cmd_end[];
extern const apiservice_contract_entry_t g_apiservice_contract_start[];
extern const apiservice_contract_entry_t g_apiservice_contract_end[];

int32_t apiservice_init(void)
{
    apiservice_init_registry(
        g_apiservice_state_start,
        (size_t)(g_apiservice_state_end - g_apiservice_state_start),
        g_apiservice_cmd_start,
        (size_t)(g_apiservice_cmd_end - g_apiservice_cmd_start),
        g_apiservice_contract_start,
        (size_t)(g_apiservice_contract_end - g_apiservice_contract_start));
    /* ... clears the notification flags and creates the task */
}
```

`main.c` calls `apiservice_init()` together with the init functions of the
other modules, before `uartruntime_init()`, so the tables are set before the
first request can arrive.

`apiservice.c` is the only file of the firmware that references the six
symbols. A host build has no linker script that defines them, so every host
test that links `apiservice.c` is linked with the fragment
`tests/uart_link/apiservice_table.ld`, which adds the three tables to the default
linker script of the host. Only the test of the registration macros uses those tables.
The other tests do not call `apiservice_init()`: they pass hand-written
tables to `apiservice_init_registry()`.

If `apiservice_init()` is not called, the registry has empty tables and
every path is answered with `ERROR unknown_path`.

This only works if the entries follow each other with no gaps. Every entry
of a table therefore has to have the same size and alignment, and `APISERVICE_STATE_ENTRY` must be
the only way to place an object in a `.apiservice_state.*` section.

`SORT_BY_NAME` sorts by section name, which is `.apiservice_state.` followed by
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
| Path is not empty | Compile time | `_Static_assert` in `APISERVICE_STATE_ENTRY` and `APISERVICE_CMD_ENTRY` |
| Path length fits in the one-byte length field of the message | Compile time | `_Static_assert` in `APISERVICE_STATE_ENTRY` and `APISERVICE_CMD_ENTRY` |
| Value type code exists | Compile time | A misspelled `APISERVICE_VALUE_TYPE_*` constant is an undefined identifier. Any other integer expression is accepted. |
| Get and set functions match the signatures | Compile time | Assignment to `apiservice_get_fn_t` / `apiservice_set_fn_t` fields |
| Variable passed to `APISERVICE_VAR` or `APISERVICE_RANGE` has a supported C type | Compile time | `_Generic` without `default` in `APISERVICE_TYPE_OF` and the function tables |
| No `uint64_t` variable is passed to `APISERVICE_RANGE` | Compile time | The range function tables have no `uint64_t` line |
| Buffer passed to `APISERVICE_STRING` or `APISERVICE_BYTES` is an array, not a pointer, of `char` or `uint8_t`, and fits the one-byte length field | Compile time | `_Static_assert` in the macro, see [`APISERVICE_STRING` and `APISERVICE_BYTES`](#apiservice_string-and-apiservice_bytes) |
| Length variable passed to `APISERVICE_BYTES` is a `uint8_t` | Compile time | `_Generic` in the macro |
| Access passed to `APISERVICE_STRING` or `APISERVICE_BYTES` is `R`, `W` or `RW` | Compile time | Same as for `APISERVICE_VAR` |
| Access passed to `APISERVICE_VAR` is `R`, `W` or `RW` | Compile time | Any other word is pasted into an identifier that does not exist |
| Range passed to `APISERVICE_RANGE` has `min` not greater than `max` | Compile time | `_Static_assert` in the macro |
| State entry size is a multiple of the section alignment, so there are no gaps | Compile time | `_Static_assert(sizeof(apiservice_state_entry_t) % 4 == 0)` in the registry |
| State entry is six pointer-sized fields, with `type`, `get_fn` and `set_fn` in the slots that the linker script and the TOC script assume | Compile time | `_Static_assert` on `sizeof` and `offsetof` in the registry |
| Command entry is four pointer-sized fields, with `arg_type`, `result_type` and `cmd_fn` in the places that the linker script and the TOC script assume | Compile time | `_Static_assert` on `sizeof` and `offsetof` in the registry |
| Command function matches the signature | Compile time | Assignment to the `apiservice_cmd_fn_t` field |
| Argument type and result type are a value type code or `APISERVICE_CMD_NONE` | Compile time | As for the value type of a state entry: a misspelled constant is an undefined identifier. Any other integer expression is accepted. |
| State entry table size is a multiple of the state entry size, and the command entry table size a multiple of the command entry size | Link time | `ASSERT` in the linker script, one per table |
| Path syntax: `segment("." segment)*`, segment `[A-Za-z0-9][A-Za-z0-9_]*` | Build step | A script lists the `.apiservice_state.*` and `.apiservice_cmd.*` section names in the compiled application code and validates each path |
| Paths are unique within each table | Build step | The same script fails if a path occurs more than once in one table. A path that is in both tables is allowed. |
| A path in both tables works as a state for `GET`, `SET` and `NOTIFY` and as a command for `CMD` | Host test | One path registered both ways |
| `CMD` parsing, each error of the CMD handler, a command with and without an argument, and `OK` and `VALUE` responses | Host test | Hand-written command entry tables |
| A value that does not fit in the response gives `ERROR internal_error` | Host test | A GET is handled with a response capacity that is smaller than the value |
| Lookup and handler logic | Host test | The registry is given a pointer and a count, so it can be tested with hand-written tables |
| Get and set functions for variables return only `0` or `invalid_value` | Host test | Each function is called with values inside and outside its range |
| Macros produce one sorted table per kind with no gaps | Host test | One test registers paths with the macros and is linked with a linker script fragment |
| Every request that the Link delivers fits in the request buffer | Compile time | `_Static_assert` in `uartruntime_core.c` that `UARTRUNTIME_MAX_PAYLOAD_BYTES` is not larger than `APISERVICE_MAX_MESSAGE_BYTES` |
| The longest error detail fills an `ERROR` response with the message limit | Compile time | `_Static_assert` in `apiservice.c` that `APISERVICE_ERROR_DETAIL_MAX_BYTES` is `APISERVICE_MAX_MESSAGE_BYTES` minus the four bytes before the detail |
| The [error detail](#error-detail) is sent with the error of a get or set function, is ignored on success and outside a request, and is cleared per request | Host test | Get and set functions that set a detail and return an error code or `0` |
| The error detail is cut to 81 bytes and to the response capacity, never inside a UTF-8 character | Host test | Long details, with multi-byte characters at the cut, and responses with a small capacity |
| The error detail of a value out of range gives the limit, never the value | Host test | Range functions with values below and above the range |
| [String validation](#string-validation) accepts well-formed UTF-8 and rejects NUL, stray and truncated sequences, overlong encodings, surrogates and code points above U+10FFFF | Host test | A table of valid and invalid byte sequences, including the boundary code points |
| An invalid string gives the specified result in each direction | Host test | `SET` value and `CMD` argument, `GET` and `CMD` result, `NOTIFY` and `ERROR.detail` |

The build step is a shell script, `scripts/check-apiservice-paths.sh`. It runs as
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

The script takes the `readelf` to use, the state entry size, the command
entry size and the files to read as arguments, so the host tests run it on
host-compiled object files. The firmware build passes 24 and 16, and the host
test passes 48 and 32 on a 64-bit host. The two tables are checked
separately: a path must be unique within its
table, and may be in both tables.

The sections of states and commands have different prefixes,
`.apiservice_state.` and `.apiservice_cmd.`. A path registered as both a
state and a command is therefore in two sections with different names, and
ends up once in each table.

Two entries with the same path in one source file share one section. The
script finds them by the size of the section, which is then larger than the
entry size. A section that is not a multiple of the entry size fails the
check, so a wrong entry size cannot hide duplicates.

There is no self-check of the table at startup. Lookup is a linear search, so
the faults that the build step cannot see do not give wrong answers:

- A state entry with both `get_fn` and `set_fn` set to `NULL` answers
  `ERROR operation_not_supported` to both GET and SET.
- A table that the target linker did not sort is searched the same way as a
  sorted one.

If lookup is changed to binary search, the order of the table on the target
has to be checked first, because an unsorted table would then make existing
paths answer `ERROR unknown_path`.

The linker `ASSERT` has to hard-code the state entry size, e.g. 24 bytes on the
32-bit target:

```ld
ASSERT((g_apiservice_state_end - g_apiservice_state_start) % 24 == 0,
       "apiservice state entry table is not a multiple of the entry size")
```

The linker `ASSERT`, the state entry size that `CMakeLists.txt` passes to the
build step, and the TOC script (see
[Table of contents build artifact](#table-of-contents-build-artifact)) depend
on the layout of `apiservice_state_entry_t`. The registry ties them to the
struct with `_Static_assert`s:

- `sizeof(apiservice_state_entry_t) == 6 * sizeof(void *)`, which is 24 bytes
  on the target and 48 bytes on a 64-bit host
- `type`, `get_fn` and `set_fn` are in pointer-sized slots 2, 3 and 4

The size is written as a multiple of the pointer size because the registry is
also compiled for the host tests. A change to the struct fails the build
until the linker script, `CMakeLists.txt`, the TOC script and these asserts
are updated together.

The build step works on `libapp.a` and the object file of `main.c`, not the
final ELF, because the linker merges the input sections into one output
section and their names are lost.

### Command entry table

The command entry table is built in the same steps as the state entry table, see
[From registration macro to registry](#from-registration-macro-to-registry),
with names of its own:

| | State entry table | Command entry table |
| --- | --- | --- |
| Registration macro | `APISERVICE_STATE_FN`, `APISERVICE_VAR`, ... | `APISERVICE_CMD` |
| Entry macro | `APISERVICE_STATE_ENTRY` | `APISERVICE_CMD_ENTRY` |
| Struct | `apiservice_state_entry_t`, six slots, 24 bytes on the target | `apiservice_cmd_entry_t`, four slots, 16 bytes on the target |
| Section of one object | `.apiservice_state.<path>` | `.apiservice_cmd.<path>` |
| Linker symbols | `g_apiservice_state_start`, `g_apiservice_state_end` | `g_apiservice_cmd_start`, `g_apiservice_cmd_end` |
| Lookup | `apiservice_find_state_entry()` | `apiservice_find_cmd_entry()` |
| Used by | GET handler, SET handler, notify | CMD handler |

The linker script collects the command entry table in flash next to the state
entry table:

```ld
. = ALIGN(4);
g_apiservice_cmd_start = .;
KEEP(*(SORT_BY_NAME(.apiservice_cmd.*)))
g_apiservice_cmd_end = .;
```

with an `ASSERT` of its own:

```ld
ASSERT((g_apiservice_cmd_end - g_apiservice_cmd_start) % 16 == 0,
       "apiservice command entry table is not a multiple of the entry size")
```

`APISERVICE_CMD_ENTRY`, the entry macro for commands, is built like the state
entry macro, with the same
`__COUNTER__` levels, `_Static_assert`s on the path and attributes:

```c
#define APISERVICE_CMD_ENTRY__(path_, arg_type_, result_type_, fn_, id)          \
    _Static_assert(sizeof(path_) > 1, "API Service path is empty");              \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "API Service path too long"); \
    static const apiservice_cmd_entry_t s_apiservice_cmd_entry_##id              \
        __attribute__((used, aligned(4),                                         \
                       section(".apiservice_cmd." path_))) = {                   \
        .path        = path_,                                                    \
        .path_len    = sizeof(path_) - 1,                                        \
        .arg_type    = arg_type_,                                                \
        .result_type = result_type_,                                             \
        .cmd_fn      = fn_,                                                      \
    }
```

The layout of `apiservice_cmd_entry_t` is tied to the linker `ASSERT`, the command
size that `CMakeLists.txt` passes to the build step and the TOC script by
`_Static_assert`s in the registry, as for the state entry:

- `sizeof(apiservice_cmd_entry_t) == 4 * sizeof(void *)`
- `arg_type` and `result_type` are the first two bytes of slot 2, and
  `cmd_fn` is in slot 3

The registry searches the command entry table the same way as the state entry
table, with
a linear search. Everything in [Linking](#linking) and [Checks](#checks) about
gaps, sorting and the absence of a startup self-check also holds for the
command entry table.

### Contract entries

A contract (Schema Module in the [API Service protocol](common/apiservice.md#schema-modules))
is declared once, in the file of its paths, with `APISERVICE_CONTRACT`:

```c
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, APISERVICE_TRUSTED_WRITE);
```

It says that the paths whose first segment is the namespace (`wifi.*`)
implement the contract `bitcraze.wifi`, version 0.1, and gives its flags. Path
entries do not name their contract: a path belongs to the contract whose
namespace is its first segment, the same rule the Crazyflie applies. A path
under no contract (`debug.*`) is open over any link.

`APISERVICE_TRUSTED_WRITE` (bit 0 of `flags`) makes the contract
trusted-write: the Crazyflie then refuses `SET` and `CMD` on its paths unless
they come over a trusted link, and answers `ERROR access_denied` itself. The
deck has no access check: every request it receives over its UART comes from
the Crazyflie, which already applied the rule. The other bits are reserved,
and the macro rejects them.

The contract entry table is built like the [command entry table](#command-entry-table):

| | Contract entry table |
| --- | --- |
| Registration macro | `APISERVICE_CONTRACT` |
| Entry macro | `APISERVICE_CONTRACT_ENTRY` |
| Struct | `apiservice_contract_entry_t`, five slots, 20 bytes on the target |
| Section of one object | `.apiservice_contract.<namespace>/<contract ID>` |
| Linker symbols | `g_apiservice_contract_start`, `g_apiservice_contract_end` |
| Lookup | `apiservice_contract_entry_count()`, `apiservice_contract_entry_at()` |
| Used by | `meta.schema_module_count`, `meta.schema_module` |

```c
typedef struct {
    const char *ns;
    size_t ns_len;
    const char *id;
    size_t id_len;
    uint8_t major;
    uint8_t minor;
    uint8_t flags;                  // APISERVICE_TRUSTED_WRITE or 0
} apiservice_contract_entry_t;
```

`major`, `minor` and `flags` are the first three bytes of slot 4, which
`_Static_assert`s in `apiservice_registry.c` check together with the size,
like for the other entries.

The section name holds the namespace and the contract ID, separated by `/`,
which neither of them can hold. `SORT_BY_NAME` then sorts the table by
namespace, since `/` sorts before every character of a segment, and the
order is the same in every build of the same sources.
`scripts/check-apiservice-paths.sh` reads both from the section name.

Checks:

| Check | Where | How |
| --- | --- | --- |
| Namespace and ID are not empty | Compile time | `_Static_assert` in `APISERVICE_CONTRACT_ENTRY` |
| The entry fits one `VALUE` response of `APISERVICE_MAX_MESSAGE_BYTES`: `ns_len + id_len + 5 <= 81` | Compile time | `_Static_assert` |
| `major` and `minor` fit a `u8` | Compile time | `_Static_assert` |
| No reserved bit of `flags` is set | Compile time | `_Static_assert` |
| The namespace is one path segment, the ID has the syntax of a contract ID | Build step, before linking | `scripts/check-apiservice-paths.sh` |
| A namespace is declared only once | Build step, before linking | `scripts/check-apiservice-paths.sh`: two sections with the same namespace, or a section of more than one entry |
| The table is a multiple of the entry size | Link time | `ASSERT` in `qcc743_flash.ld` |
| The table is sorted and matches the hand-written one | Host test | `tests/uart_link/test_apiservice_macros.c` |

### Registration macros

The registration macros are the macros that a programmer uses in application
code to register a state or a command. There are seven:

| Registration macro | Registers | Value types |
| --- | --- | --- |
| `APISERVICE_STATE_FN(path, type, get, set)` | Get and set functions that are written for this state | All except `NULL` |
| `APISERVICE_VAR(path, var, access)` | A plain variable | `BOOL`, `U8`, `I8`, `U16`, `I16`, `U32`, `I32`, `U64`, `I64` |
| `APISERVICE_RANGE(path, var, min, max)` | A variable with a range check on SET | `BOOL`, `U8`, `I8`, `U16`, `I16`, `U32`, `I32`, `I64` |
| `APISERVICE_STRING(path, buf, access)` | A `char` array that holds a NUL-terminated string | `STRING` |
| `APISERVICE_BYTES(path, buf, len, access)` | A `uint8_t` array and a `uint8_t` variable that holds the number of bytes in use | `BYTES` |
| `APISERVICE_DEBUG(var)` | A plain variable for development, under the path `debug.<var>` | Same as `APISERVICE_VAR` |
| `APISERVICE_CMD(path, arg_type, result_type, fn)` | A command, see [`APISERVICE_CMD`](#apiservice_cmd) | Argument and result: all except `NULL`, or `APISERVICE_CMD_NONE` |

Every value type except `NULL` can be registered from a variable. `U64` has
no range, see
[`APISERVICE_RANGE` - Variable with a range](#apiservice_range---variable-with-a-range).
A string or bytes value for debugging is registered with
`APISERVICE_STRING` or `APISERVICE_BYTES` and a path under `debug.`.

`APISERVICE_STATE_FN`, `APISERVICE_VAR`, `APISERVICE_RANGE`, `APISERVICE_STRING`
and `APISERVICE_BYTES` call the [state entry macro](#state-entry-macro) `APISERVICE_STATE_ENTRY` to
create the state entry. `APISERVICE_DEBUG` calls `APISERVICE_VAR`.
`APISERVICE_CMD` calls `APISERVICE_CMD_ENTRY`, the entry macro for commands,
to create the command entry. How a programmer uses them is described in
[API for the API Service](#api-for-the-api-service).

#### `APISERVICE_STATE_FN`

`APISERVICE_STATE_FN(path, type, get, set)` registers get and set functions that
are written for one state:

- The value type is an argument, since there is no variable to take it from.
- `NULL` is passed for a function that the entry does not have, which makes
  the path read-only or write-only.
- `ctx` is `NULL`. The functions know their own data.

#### `APISERVICE_CMD`

`APISERVICE_CMD(path, arg_type, result_type, fn)` registers a command
function:

- The argument type and the result type are arguments, written as the full
  constant, e.g. `APISERVICE_VALUE_TYPE_U16`, or `APISERVICE_CMD_NONE`.
- `fn` must name a function of type `apiservice_cmd_fn_t`. A command without a
  function has nothing to do, so `NULL` is not allowed. `NULL`, a function
  pointer variable or a function with another signature fails to compile, with
  a `_Static_assert` on `__builtin_types_compatible_p`. `cmd_fn` is therefore
  never `NULL`, and the CMD handler does not check it.
- It is the only registration macro for commands. A command does something,
  so there is no variable to build it from, and no variants like
  `APISERVICE_VAR` or `APISERVICE_RANGE`.

#### Get and set functions for variables

`APISERVICE_VAR` and `APISERVICE_RANGE` do not take functions as arguments.
Many entries only copy a variable, or copy it after a range check. These
entries do not get functions of their own. The API Service has one set of
get and set functions per value type, and each function finds its variable
through `ctx`.

The functions are written out by hand, one per value type. They are the same
apart from the type. No code is generated, so each function can be read and
stepped through in a debugger.

The supported value types are `BOOL` and the integer types. `STRING` and
`BYTES` have functions of their own, see
[`APISERVICE_STRING` and `APISERVICE_BYTES`](#apiservice_string-and-apiservice_bytes):

| Value type | C type | Suffix | Plain | With a range |
| --- | --- | --- | --- | --- |
| `BOOL` | `bool` | `bool` | Yes | Yes |
| `U8` | `uint8_t` | `u8` | Yes | Yes |
| `I8` | `int8_t` | `i8` | Yes | Yes |
| `U16` | `uint16_t` | `u16` | Yes | Yes |
| `I16` | `int16_t` | `i16` | Yes | Yes |
| `U32` | `uint32_t` | `u32` | Yes | Yes |
| `I32` | `int32_t` | `i32` | Yes | Yes |
| `U64` | `uint64_t` | `u64` | Yes, with a lock | No |
| `I64` | `int64_t` | `i64` | Yes, with a lock | Yes, with a lock |

The functions are named after the suffix, for example
`apiservice_get_var_u8()` and `apiservice_set_range_i16()`.

##### Locking

The API Service task reads and writes a variable while its owner may be
using it. On the 32-bit QCC743 an aligned value up to 32 bits is copied in
one access and needs no lock. A 64-bit value takes two accesses, and a string
or bytes value takes many, so the task could see half of an old value and half
of a new one.

The functions for these types copy the value inside a FreeRTOS critical
section. The lock only works when the owner also takes it: code that reads or
writes a registered 64-bit, string or bytes variable does so inside a
critical section, see
[Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions).

- A critical section has no storage and no extra macro argument, and it never
  times out, so the functions never return `APISERVICE_ERROR_BUSY`.
- It is held for at most a copy of 255 bytes, which takes a few microseconds.
  Interrupts and task switches wait for that long.
- The functions must not be called from an interrupt.
- A get function for a string or bytes value cannot hand out a pointer to the
  variable, since the owner could change it after the critical section. It
  copies the value into a buffer in `apiservice.c` and hands out a
  pointer to that. One buffer of 256 bytes serves all entries, because only
  the API Service task calls get functions, one at a time, and the handler
  copies the bytes into the message before the next call.

##### `APISERVICE_VAR` - Plain variable

- `ctx` points to the variable.
- GET copies the variable into the value, and SET copies the value into the
  variable. There is no check and no notification.
- For `U64` and `I64` the copy is done inside a critical section, see
  [Locking](#locking).

##### `APISERVICE_RANGE` - Variable with a range

- `ctx` points to a range descriptor, an `apiservice_range_t` in flash, that
  holds the variable and its limits `min` and `max`.
- GET is the same as for a plain variable.
- SET of a value below `min` or above `max` fails with
  `ERROR invalid_value` and leaves the variable unchanged. Other values are
  stored.
- The limits are stored as `int64_t`, so one descriptor type serves all value
  types. `int64_t` holds every value of every type up to 32 bits, signed or
  unsigned, and every `int64_t`. It cannot hold every `uint64_t`, which is why
  `U64` has no range.
- For `I64` the range check is done first, and only the store is inside a
  critical section, see [Locking](#locking).

##### `APISERVICE_STRING` and `APISERVICE_BYTES`

A string or bytes value is held in an array whose size is the capacity. The
type lookup in [Taking the type from the variable](#taking-the-type-from-the-variable)
cannot select on it, since every array size is a C type of its own. String
and bytes therefore have registration macros of their own, and one pair of
functions each, which take the capacity from `ctx`.

`ctx` points to a buffer descriptor, an `apiservice_buffer_t` in flash, that
holds the array, its capacity and, for bytes, the length variable.

String:

- The array is a `char` array that holds a NUL-terminated string. The NUL is
  only in RAM; on the wire a string has no terminator.
- GET sends the bytes before the first NUL, but at most the capacity.
- SET with a length up to the capacity minus one copies the data and writes a
  NUL after it. A longer value fails with `ERROR invalid_value` and leaves the
  array unchanged.
- The capacity is at most 256, so the longest string, 255 bytes, fits in the
  one-byte length field.
- The decoder has already checked a SET value, see
  [String validation](#string-validation), so the set function stores only
  valid strings.
- GET sends the bytes that the owner put in the array. If they are not valid
  UTF-8, the encoder refuses them and GET gives `ERROR internal_error`.

Bytes:

- The array is a `uint8_t` array, and the number of bytes in use is held in a
  separate `uint8_t` variable. `uint8_t` matches the one-byte length field.
- GET sends the first `len` bytes. A `len` greater than the capacity is a
  fault in the owner's code and gives `ERROR internal_error`.
- SET with a length up to the capacity copies the data and stores the length.
  A longer value fails with `ERROR invalid_value` and leaves the array and
  `len` unchanged.
- The capacity is at most 255.

Both get functions copy the value into the shared buffer and both set
functions copy into the array, inside a critical section, see
[Locking](#locking). For bytes the array and `len` are copied in the same
critical section, so they always match.

#### Taking the type from the variable

`APISERVICE_VAR` and `APISERVICE_RANGE` do not take a value type. The type
code and the get and set functions are selected from the C type of the
variable at compile time, with `_Generic`. There are five lookup tables in
`apiservice.h`, each with one line per supported C type:

- the value type code
- the get and the set function for a plain variable
- the get and the set function for a variable with a range. These have no
  line for `uint64_t`, so `APISERVICE_RANGE` with a `uint64_t` variable fails
  to compile.

Consequences:

- The value type and the C type cannot differ, since the value type is not
  written out.
- The lookup is done at compile time, so the entry is still a constant in
  flash.
- A variable with a C type that is not in the tables, such as a `float`, a
  struct, an array or a `char *`, fails to compile. So does a `const`
  variable, also with access `R`.
- Changing the C type of a variable changes the value type that the entry
  reports to clients, with no change at the registration line.
- An enum variable may fail to compile. The integer type an enum is compatible
  with is chosen by the compiler, and it is not always the type that
  `uint32_t` is defined as. Use a fixed-width integer variable instead.

#### `APISERVICE_VAR`

`APISERVICE_VAR(path, var, access)` registers a plain variable. The variable
is passed as `ctx`, and the value type and the functions come from the
[type lookup](#taking-the-type-from-the-variable). `access` selects which of
the two functions the entry gets:

| `access` | `get_fn` | `set_fn` | The path is |
| --- | --- | --- | --- |
| `R` | the get function | `NULL` | read-only |
| `W` | `NULL` | the set function | write-only |
| `RW` | the get function | the set function | read-write |

- Any other word than `R`, `W` or `RW`, such as `RO`, fails to compile.
- The argument is always required, so the access of a plain variable is
  visible at every registration line.

#### `APISERVICE_RANGE`

`APISERVICE_RANGE(path, var, min, max)` registers a variable with a range:

- Each entry gets its own range descriptor in flash, which holds the variable
  and the limits and is passed as `ctx`.
- The value type and the range functions come from the
  [type lookup](#taking-the-type-from-the-variable).
- The path is always read-write. There is no access argument.
- A `min` greater than `max` fails to compile.

#### `APISERVICE_STRING` and `APISERVICE_BYTES` macros

`APISERVICE_STRING(path, buf, access)` and
`APISERVICE_BYTES(path, buf, len, access)` are built like `APISERVICE_RANGE`:

- Each entry gets its own read-only descriptor, an `apiservice_buffer_t` in
  flash, which is passed as `ctx`. It holds the array, its capacity and, for
  bytes, the length variable. One pair of get and set functions per type
  then serves every string or bytes entry.
- The capacity is taken from the size of the array. The developer never
  writes it, so it cannot disagree with the array.
- The result is an ordinary state entry of type `STRING` or `BYTES` in the
  state entry table. The registry, the handlers, notifications and the table of contents
  need nothing specific to these macros.
- `access` selects the get and set functions as for `APISERVICE_VAR`.

Misuse fails to compile:

| Requirement | `APISERVICE_STRING` | `APISERVICE_BYTES` |
| --- | --- | --- |
| `buf` is an array, not a pointer | Yes | Yes |
| Element type of `buf`, not `const` | `char` | `uint8_t` |
| Size of `buf` | 1 to 256 bytes | 1 to 255 bytes |
| `len` is a `uint8_t`, not `const` | - | Yes |

- The array check protects the capacity: for a pointer, the size would be
  that of the pointer and not of the array.
- The descriptor is 12 bytes of flash on the 32-bit target.

#### `APISERVICE_DEBUG`

`APISERVICE_DEBUG(var)` registers a plain variable for development. It takes
only the variable. It is `APISERVICE_VAR` with access `RW` and a path that is
`debug.` followed by the name of the variable, which the preprocessor turns
into a string literal. A variable `s_fps_divider` gets the path
`debug.s_fps_divider`.

- Everything that holds for `APISERVICE_VAR` holds here: the supported C types,
  no range check, and no notification of the owner of the variable. A 64-bit
  variable is accepted and locked as described in [Locking](#locking). A
  string or bytes buffer is not accepted; it is registered with
  `APISERVICE_STRING` or `APISERVICE_BYTES` and a path under `debug.`.
- The name of the variable is used as it is written, including an `s_` prefix.
- The name has to be a valid path segment. A name that starts with an
  underscore, such as `_fps_divider`, fails the path syntax check in the
  build. Every other variable name is a valid segment, including one with
  upper-case letters.
- Two variables with the same name in different files give the same path,
  which fails the uniqueness check in the build. One of them is then
  registered with `APISERVICE_VAR` and a path of its own.

##### The `debug` namespace

Paths that only exist for development start with `debug.`:

- A value that is watched or changed while developing is registered under
  `debug.`, with `APISERVICE_DEBUG` or with another registration macro and a path
  that starts with `debug.`.
- A path under `debug.` is not part of what a client can rely on. It can be
  added, renamed or removed in any firmware version.
- A value that clients are meant to use gets a path in the namespace it
  belongs to, such as `stream.`, and not under `debug.`.

This is a naming convention. The API Service handles a `debug.` path like
any other path.

#### Adding a value type

A new scalar value type for variables needs:

1. its type code in `apiservice_value.h` and its field in `apiservice_value_t`
2. four functions: get and set, plain and with a range, defined in
   `apiservice.c` and declared in `apiservice.h`. A type that
   is wider than 32 bits copies inside a critical section, see
   [Locking](#locking), and has no range functions if `int64_t` cannot hold
   all its values.
3. one line in each of the five `_Generic` tables in `apiservice.h`,
   or only in the three plain tables when it has no range functions

A type that is missing from a table fails to compile at the first
registration of a variable with that type.

A value type whose size is not fixed by its C type, like `STRING` and
`BYTES`, gets a registration macro of its own that takes the capacity from
`sizeof`, see [`APISERVICE_STRING` and `APISERVICE_BYTES`](#apiservice_string-and-apiservice_bytes).

#### Limits

- The set functions for variables only store the value. When a new value must
  be acted on, for example by notifying the owning task, write functions for
  that entry and register them with `APISERVICE_STATE_FN`.
- 64-bit, string and bytes variables are only safe if their owner accesses
  them inside a critical section, see [Locking](#locking). The compiler cannot
  check this.
- A `U64` value with a range is registered with `APISERVICE_STATE_FN`.
- A range limit for an `I64` variable is an `int64_t` constant, so the full
  `int64_t` range can be used.
- A string or bytes get function holds the value in one shared 256-byte
  buffer in `apiservice.c`, see [Locking](#locking).
- A limit that does not fit the type of the variable, such as 300 for a
  `uint8_t`, is accepted. The range is then wider than the type can reach.
- A range struct is 24 bytes of flash on the 32-bit target.
- Each state entry is 4 bytes larger because of `ctx`, also for entries that do not
  use it.
- A message has to fit in the payload that is negotiated for the Link, see
  [Link dispatch](#link-dispatch). This limits what is worth registering:
  - A string or bytes value that does not fit in one `VALUE` response cannot
    be read. A `VALUE` response is 4 bytes plus the value, and a value that
    does not fit is answered with `ERROR internal_error`, see
    [GET handler](#get-handler).
  - A request that is longer than the negotiated payload does not arrive. The
    Link rejects it before the API Service sees it, so the API Service
    has nothing to handle. A GET request is 3 bytes plus the path, and a SET
    request is 5 bytes plus the path and the value. A path has to be short
    enough for both to fit. A CMD request is 3 bytes plus the path without an
    argument, and 5 bytes plus the path and the argument with one.
  - A command result that does not fit in one `VALUE` response is answered
    with `ERROR internal_error`, as for GET. The command has then already run.
  - A `NOTIFY` is 4 bytes plus the path and the value. A value that can be
    written with `SET` therefore also fits in a `NOTIFY`. A read-only value
    can fit in a `VALUE` response but not in a `NOTIFY`; that `NOTIFY` is
    dropped by the runtime, see [Notification design](#notification-design).
- Only the first `APISERVICE_NOTIFY_MAX_ENTRIES` (256) entries of the
  state entry table can be notified. The order of the table is the link order, so which
  entries are past the limit is not chosen by the developer. A
  `apiservice_notify()` for such an entry is ignored and counted.

### Table of contents build artifact

The build system should create a table of contents of
the API Service paths.

#### Requirements

The table of contents should be a YAML file. It should be called
`apiservice-toc.yaml` and placed in the same directory as the .elf file.

The first level should be `contracts`, then the operations (get, set, cmd). Under `contracts`, every contract of the [contract entry table](#contract-entries) is listed with its namespace, ID, version as `"major.minor"`, and `trusted_write` as `true` or `false`, sorted by namespace. Under `get` and `set`, all states should be listed which allow for that operation. Under `cmd`, all commands are listed.

Each state under `get` and `set` should carry this information: path, type (see [Value encoding](common/apiservice.md#value-encoding)). Each command under `cmd` should carry: path, arg, result, where arg and result are a type, or `"none"` for `APISERVICE_CMD_NONE`. Path values and type values should be in quotes.

Within each operation, the paths should be sorted in ASCII order from smallest to largest.

An operation with no paths should be written as an empty list.

Example:

```yaml
contracts:
  - namespace: "group"
    id: "bitcraze.group"
    version: "0.1"
    trusted_write: false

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

cmd:
  - path: "group.do_something"
    arg: "none"
    result: "none"
  - path: "group.do_with_value"
    arg: "u16"
    result: "u32"
```

The table of contents is the only way for a client to list the commands. A
listing at runtime, through `meta.*` paths, is not part of this design.

#### Design

The table of contents is created by a Python script that reads the entry
tables from the linked firmware ELF.

The script reads the state entries between the symbols `g_apiservice_state_start` and
`g_apiservice_state_end`. For each state entry it:

- follows the `path` pointer and reads the path string
- reads the `type` code
- lists the entry under `get` if `get_fn` is not `NULL`, and under `set` if
  `set_fn` is not `NULL`

It then reads the command entries between `g_apiservice_cmd_start` and
`g_apiservice_cmd_end`, and lists each one under `cmd` with its path,
`arg_type` and `result_type`, and the contract entries between
`g_apiservice_contract_start` and `g_apiservice_contract_end`, five
pointer-sized fields with `major`, `minor` and `flags` in slot 4, listed under
`contracts`.

The script treats each state entry as six pointer-sized fields and reads `path`,
`type`, `get_fn` and `set_fn` from fixed slots. It treats each command entry as four
pointer-sized fields and reads `path` from slot 0 and `arg_type` and
`result_type` from the first two bytes of slot 2. The pointer size and byte
order are taken from the ELF header. The layouts are checked at compile time,
see [Checks](#checks).

The script runs as the `just build-toc` recipe. `just build` runs
`just build-firmware` and then `just build-toc`. If the script fails, the
build fails. A build with plain `make`, or `just build-firmware`, does not
update the table of contents; run `just build-toc` afterwards.

The script uses only the Python standard library:

- The ELF is read with the `readelf` of the SDK toolchain, and the script
  parses its output.
- The script runs with the `python3` of the system.

## API for the API Service

This section covers how a developer should register states and commands for
use with the API Service.

Include `apiservice.h` in the source file that owns the state or the
command, and register the path at file scope with one of the macros below. No other file
needs to change. The linker adds the entry to its table. A bad or duplicate
path fails the build, see [Checks](#checks).

Available registration macros:

| Macro | Use |
| --- | --- |
| `APISERVICE_VAR(path, var, access)` | A plain variable. The value type is taken from the C type. `access` is `R`, `W` or `RW`. |
| `APISERVICE_RANGE(path, var, min, max)` | A variable with a range check on SET. The value type is taken from the C type. |
| `APISERVICE_STRING(path, buf, access)` | A `char` array that holds a string. |
| `APISERVICE_BYTES(path, buf, len, access)` | A `uint8_t` array and a `uint8_t` length variable. |
| `APISERVICE_STATE_FN(path, type, get, set)` | Get and set functions written for this state. |
| `APISERVICE_DEBUG(var)` | A variable to watch or change during development. The path is `debug.` followed by the name of the variable.
| `APISERVICE_CMD(path, arg_type, result_type, fn)` | A command function, invoked with `CMD`. |

The paths of a namespace that implement a contract are declared as such once,
in the file of the paths, see [APISERVICE_CONTRACT - Declaring a contract](#apiservice_contract---declaring-a-contract).

When the value of a registered path changes other than through a `SET` of the
same path, call `apiservice_notify(path)` so that the client gets a
`NOTIFY`, see [Telling the client that a value changed](#telling-the-client-that-a-value-changed).

### APISERVICE_CONTRACT - Declaring a contract

```c
APISERVICE_CONTRACT("wifi", "bitcraze.wifi", 0, 1, APISERVICE_TRUSTED_WRITE);
```

Declares that the paths under the namespace `wifi` implement the contract
`bitcraze.wifi`, version 0.1. Use it once per contract, at file scope, in the
file that registers the paths of the namespace. The contract's documentation
gives the ID, the version and whether it is trusted-write:

- `APISERVICE_TRUSTED_WRITE`: `SET` and `CMD` on the paths are accepted only
  over a trusted link (USB). Use it for settings that someone in radio range
  must not change, such as the WiFi credentials.
- `0`: every path is open over any link.

The flag covers the whole namespace. Paths that must stay open over the radio
go in a contract without the flag.

### APISERVICE_VAR - A plain variable

```c
static uint32_t frame_count;

APISERVICE_VAR("stream.frame_count", frame_count, R);
```

- The last argument is the access: `R` for read-only, `W` for write-only or
  `RW` for read-write.
- The variable must be `static` or global, and not `const`.
- Supported C types are `bool`, `uint8_t`, `int8_t`, `uint16_t`, `int16_t`,
  `uint32_t`, `int32_t`, `uint64_t` and `int64_t`.
- GET and SET read and write the variable directly. There is no range check,
  and the owner of the variable is not notified of a change.
- A `uint64_t` or `int64_t` variable should be read or written inside a
  critical section, also by its owner, to ensure correct values:

  ```c
  static uint64_t s_bytes_sent;

  APISERVICE_VAR("stream.bytes_sent", s_bytes_sent, R);

  static void count_sent(uint32_t n)
  {
      taskENTER_CRITICAL();
      s_bytes_sent += n;
      taskEXIT_CRITICAL();
  }
  ```

### APISERVICE_RANGE - A variable with a range

```c
static uint8_t s_max_mjpeg_quality = 60;

APISERVICE_RANGE("stream.max_mjpeg_quality", s_max_mjpeg_quality, 10, 100);
```

- The variable must be `static` or global, and not `const`.
- Supported C types are the same as for a plain variable, except `uint64_t`.
  A `uint64_t` value with a range is registered with `APISERVICE_STATE_FN`.
- An `int64_t` variable must only be read or written inside a critical
  section, also by its owner, as for a plain variable.
- The path is read-write. There is no access argument.
- SET with a value outside `min`..`max` fails with `ERROR invalid_value`.

### APISERVICE_STRING - A string

```c
static char s_ssid[33];

APISERVICE_STRING("wifi.ssid", s_ssid, RW);
```

- The buffer must be a `static` or global `char` array, not `const` and not
  a pointer. Its size is 1 to 256 bytes.
- The array holds a NUL-terminated string. GET sends the characters before
  the NUL. SET stores the value followed by a NUL, so the longest value is
  one byte shorter than the array. A longer value fails with
  `ERROR invalid_value`.
- `access` is `R`, `W` or `RW`, as for a plain variable.
- The owner reads or writes the array only inside a critical section, see
  [Locking](#locking).

### APISERVICE_BYTES - Bytes

```c
static uint8_t s_key[16];
static uint8_t s_key_len;

APISERVICE_BYTES("crypto.key", s_key, s_key_len, W);
```

- The buffer must be a `static` or global `uint8_t` array, not `const` and
  not a pointer. Its size is 1 to 255 bytes.
- The length variable is a `static` or global `uint8_t`, not `const`. It
  holds the number of bytes in use. GET sends that many bytes, SET stores the
  value and its length. A value longer than the array fails with
  `ERROR invalid_value`.
- `access` is `R`, `W` or `RW`, as for a plain variable.
- The owner reads or writes the array and the length variable only inside a
  critical section, and changes both in the same one, see
  [Locking](#locking).

### APISERVICE_DEBUG - A variable for debugging

Fast and easy way to register debug variables. Expect that these might
not be built into the release firmware - no functionality should depend
on getting or setting these.

```c
static uint8_t s_fps_divider = 1;

APISERVICE_DEBUG(s_fps_divider);
```

- The variable is exposed as `debug.s_fps_divider`, read-write.
- The same rules apply as for a plain variable.
- Use this for values that are watched or changed during development. Paths
  under `debug.` can change or disappear in any firmware version, see
  [The `debug` namespace](#the-debug-namespace).

### APISERVICE_STATE_FN - Functions written for one state

Write get and set functions for the state when a variable is not enough, for example
when the owner must act on a new value, the value is a `uint64_t` with a range,
the value is guarded by a lock other than a critical section, or the value is
computed.

1. Write a get function, a set function, or both, following the guidelines
   below. They can be `static`, and can ignore `ctx`.
2. Register the path with `APISERVICE_STATE_FN`. Pass `NULL` for a function that is
   not used.

Example: A computed value that can only be read. The set function is `NULL`:

```c
static uint8_t get_network_ready(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    out->b = network_get_ready();
    return 0;
}

APISERVICE_STATE_FN("example.network_ready", APISERVICE_VALUE_TYPE_BOOL,
           get_network_ready, NULL);
```

Example: A value where the set function checks the new value and then acts on it:

```c
#define AP_BLINK_PERIOD_MIN_MS 100u
#define AP_BLINK_PERIOD_MAX_MS 10000u

static uint16_t s_ap_blink_period_ms = 500u;

static uint8_t get_ap_blink_period(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    out->u16 = s_ap_blink_period_ms;
    return 0;
}

static uint8_t set_ap_blink_period(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (in->u16 < AP_BLINK_PERIOD_MIN_MS || in->u16 > AP_BLINK_PERIOD_MAX_MS) {
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    s_ap_blink_period_ms = in->u16;
    led_set_blink(LED_AP, s_ap_blink_period_ms); /* act on the new value */
    return 0;
}

APISERVICE_STATE_FN("led.ap_blink_period_ms", APISERVICE_VALUE_TYPE_U16,
           get_ap_blink_period, set_ap_blink_period);
```

`network_get_ready()` and `led_set_blink()` are existing functions in the
firmware. The two paths are examples and are not registered in version `0.0`.

#### Guidelines for implementing get and set functions

- The return value is `0` on success, otherwise one of these error codes. A
  function that fails can say why with `apiservice_error_detail()`, see
  [Error detail](#error-detail).

  | Error code | Get function | Set function | Use |
  | --- | --- | --- | --- |
  | `APISERVICE_ERROR_INVALID_VALUE` | No | Yes | The value is not acceptable for this path, for example out of range |
  | `APISERVICE_ERROR_COMMAND_REJECTED` | No | Yes | The current state forbids the write until something else changes, for example a manual exposure while auto exposure is on |
  | `APISERVICE_ERROR_OPERATION_NOT_SUPPORTED` | Yes | Yes | The target lacks what the path needs, for example no camera sensor was found |
  | `APISERVICE_ERROR_BUSY` | Yes | Yes | Only for a state that ends by itself, for example the camera starting: the same request sent again later is no longer answered busy but gets its real answer, possibly an error |
  | `APISERVICE_ERROR_INTERNAL_ERROR` | Yes | Yes | Something went wrong in the firmware |

  `busy` is transient only. The API storage of the Crazyflie retries a
  request answered `busy` unchanged, so a state that only another request can
  end is `APISERVICE_ERROR_COMMAND_REJECTED`, never `APISERVICE_ERROR_BUSY`.
  See [Error codes](common/apiservice.md#error-codes).

  A function must not return any other error code. The other codes describe
  faults in the request, which the handlers find before they call the function.
  The handlers send the returned code to the client unchanged.
- The get function receives `out` with `out->type` already set to the entry's
  type. It only fills in the value (and `len` for string and bytes). For
  string and bytes, `data` must point to storage that is still valid after the
  function returns, such as a `static` array. The handler copies the bytes into
  the response after the call.
- A string that a get function hands out must be UTF-8 without NUL bytes, and
  `len` must not include a terminator. Otherwise the client gets
  `ERROR internal_error`, see [String validation](#string-validation).
- The set function receives a value that already has the entry's type, and a
  string is already valid UTF-8 without NUL bytes. It only has to check the
  range and meaning.
- A function is synchronous: it returns when the operation is complete, and
  its return value is the result that is sent to the client. A set function
  that writes to a device, for example over I2C, returns `0` only when the
  write has succeeded.
- A function runs in the [API Service task](#the-api-service-task), not in the UART
  runtime, and may block, for example on a blocking I2C transfer, a mutex or
  a queue. A function that blocks should use a timeout on each blocking call.
  When it runs out, the function returns `APISERVICE_ERROR_BUSY` only if it
  waited for something that is released soon by itself, for example a lock
  that another task holds for a short time. A device that does not answer is
  `APISERVICE_ERROR_INTERNAL_ERROR`. The API Service
  does not enforce a time limit. A function that never returns stops the
  API Service, see [A function that does not return](#a-function-that-does-not-return).
- While a function runs, the client waits for the response, and no other
  API Service request can be handled. Keep functions as short as the operation
  allows.
- A get function is also called when a `NOTIFY` is built, outside a request.
  It must give the same result as for a `GET`. An error detail it sets is then
  discarded.
- A set function that changes another path, or stores another value than the
  one it received, calls `apiservice_notify()` for that path. It does not
  notify its own path for the value it received: the `OK` confirms it.
- A function may call `uartruntime_send_wait()` for another service, for
  example the Console. It must not send on the API Service handle; the
  response is sent by the API Service task.
- The value is read or written from the API Service task while its owner may be
  using it. On the 32-bit QCC743, aligned values up to 32 bits can be
  accessed directly; 64-bit, string and bytes values need a lock or another way
  to access them atomically. The functions of `APISERVICE_VAR`,
  `APISERVICE_STRING` and `APISERVICE_BYTES` use a critical section for
  these, and the owner of such a variable does too, see [Locking](#locking).
  A function written for `APISERVICE_STATE_FN` may use any lock that the owner
  also uses.
- Do not call `apiservice_error_detail()` inside a critical section. Leave the
  critical section first, see [Error detail](#error-detail).
- An error detail never contains the value that the set function received,
  because a value may be secret: write `"above max 100"`, not
  `"101 > max 100"`. Limits, lengths and the form the value must have are
  fine, see [Error detail](#error-detail).

### APISERVICE_CMD - A command

Register a command when the client asks the deck to do something, rather than
to read or write a value. If the command has state that the client should
see, expose that state as a separate state, not through the command.

1. Write a command function, following the guidelines below. It can be
   `static`.
2. Register the path with `APISERVICE_CMD`, with the argument type and the
   result type. Pass `APISERVICE_CMD_NONE` for a command without an argument,
   or for a command that answers `OK`.

The command function has the signature `apiservice_cmd_fn_t`, see
[Command entries](#command-entries):

```c
typedef uint8_t (*apiservice_cmd_fn_t)(const apiservice_value_t *arg,
                                       apiservice_value_t *out);
```

Example: A command without an argument that answers `OK`, and refuses while
the stream is running:

```c
static uint8_t cmd_capture(const apiservice_value_t *arg,
                           apiservice_value_t *out)
{
    (void)arg; (void)out;              /* arg and out are NULL */
    if (streaming) {
        apiservice_error_detail("stop the stream first");
        return APISERVICE_ERROR_COMMAND_REJECTED;
    }
    start_capture();
    return 0;                          /* → OK */
}

APISERVICE_CMD("camera.capture", APISERVICE_CMD_NONE, APISERVICE_CMD_NONE,
               cmd_capture);
```

Example: A command with a `u16` argument that answers `VALUE` with a `u32`:

```c
static uint8_t cmd_snapshot(const apiservice_value_t *arg,
                            apiservice_value_t *out)
{
    if (arg->u16 == 0u) {
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    out->u32 = take_snapshot(arg->u16); /* out->type is already U32 */
    return 0;                           /* → VALUE */
}

APISERVICE_CMD("camera.snapshot", APISERVICE_VALUE_TYPE_U16,
               APISERVICE_VALUE_TYPE_U32, cmd_snapshot);
```

`camera.capture` and `camera.snapshot` are examples. Which commands the deck
registers is decided separately.

#### Guidelines for implementing command functions

- The return value is `0` on success, otherwise one of these error codes. A
  function that fails can say why with `apiservice_error_detail()`, see
  [Error detail](#error-detail).

  | Error code | Use |
  | --- | --- |
  | `APISERVICE_ERROR_COMMAND_REJECTED` | The command cannot be run in the current state, for example while the stream is running |
  | `APISERVICE_ERROR_BUSY` | The command cannot be run yet, for a reason that ends by itself: the same command sent again later is no longer answered busy but gets its real answer, possibly an error |
  | `APISERVICE_ERROR_INVALID_VALUE` | The argument is not acceptable for this command, for example out of range |
  | `APISERVICE_ERROR_INTERNAL_ERROR` | Something went wrong in the firmware |

  A function must not return any other error code. The handler sends the
  returned code to the client unchanged.
- On success the handler sends `OK` when the result type is
  `APISERVICE_CMD_NONE`, and `VALUE` with `out` otherwise. The function cannot
  choose between them.
- `arg` already has the declared argument type; the function only checks its
  range and meaning. It is `NULL` for a command without an argument.
- An error detail never contains the argument, because it may be secret, see
  [Error detail](#error-detail).
- `out` already has `out->type` set to the result type, and the function only
  fills in the value, as a get function does. For string and bytes, `data`
  must point to storage that is still valid after the function returns. A
  string must be UTF-8 without NUL bytes, see
  [String validation](#string-validation). `out` is `NULL` for a command
  without a result.
- A command function is synchronous: it returns when the command is complete,
  or when it has been started if the command takes long. Any later outcome is
  exposed through states and `NOTIFY`.
- Everything else in
  [Guidelines for implementing get and set functions](#guidelines-for-implementing-get-and-set-functions)
  also holds for command functions: they run in the API Service task, may
  block with a timeout, must not send on the API Service handle, and call
  `apiservice_notify()` for the states they change.

### Telling the client that a value changed

The registration macros do not notify. A `SET` of a path is confirmed by its
`OK`, but the client does not learn about other changes unless the code that
makes them calls `apiservice_notify()`:

```c
#include "apiservice.h"

static uint8_t s_fps_max;
APISERVICE_VAR("stream.fps_max", s_fps_max, R);

static void apply_resolution(uint8_t resolution)
{
    s_fps_max = fps_max_for(resolution);
    apiservice_notify("stream.fps_max");
}
```

- Call it after the value has changed, from any task. Do not call it from an
  interrupt: it uses a FreeRTOS critical section and wakes the API Service task
  with a task notification.
- It never blocks and can be called often. Several changes before the
  `NOTIFY` is sent give one `NOTIFY` with the latest value.
- The path must be registered and readable. An unknown or write-only path is
  ignored and counted, without a message on the console.
- The value in the `NOTIFY` is read later, with the get function, so the
  value must still be readable then; it is not the value at the time of the
  call.
