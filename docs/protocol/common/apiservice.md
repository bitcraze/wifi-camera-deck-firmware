# API Service

> **Status: Draft.** This protocol is outside the UART Link readiness change.
> Its service-specific MTU, fragmentation, and chunking rules are intentionally
> not designed by that change.

The API Service is the machine-readable service used for device or
application configuration, commands, status reads, responses, and unsolicited
API Service data notifications. It is carried as a normal service over the
[Common Link protocol](link.md), including when that Link uses the
[UART binding](uart-binding.md).

The API Service is intentionally separate from Link Management. Link
Management makes the point-to-point Link active and safe; the API
Service describes and manipulates device or application state.

The API Service is described in the Service Catalog using the canonical
Service Contract `bitcraze.api`. Its numeric service ID is an opaque local
handle for the Active session. Numeric handle assignment is Target
implementation-dependent; Initiators discover and bind it through the Service
Descriptor for each Link session.

The proposed v1 wire contract described in this draft is `bitcraze.api`
version `1.0`. Stable Service Contracts use `major >= 1`. Version `0.0` is a
pre-contract implementation marker used during bring-up. A peer must not treat
`0.0` as compatible with the stable `bitcraze.api` 1.0 contract.

## Current bring-up subset

The current Camera Deck firmware advertises `bitcraze.api` as version `0.0`
while it implements only a bring-up subset of this document. In particular, a
`0.0` implementation is not required to provide all stable v1 behavior such as
the complete stable error taxonomy, notifications, or full path/value
validation. Strings are an exception: `0.0` validates them in full, as UTF-8
without NUL bytes.

Scope of `bitcraze.api` version `0.0`:

IT request operations:

```text
GET      read a path
SET      update a writable path
CMD      invoke a command path
```

TI response kinds:

```text
OK        operation completed without a returned value
VALUE     operation completed with a returned value
ERROR     operation failed
```

TI unsolicited message kinds:

```text
NOTIFY    unsolicited path/value change
```

Paths:

- Only full paths are supported. A request must name the complete path to a
  single variable or command.
- `meta.schema_module_count` and `meta.schema_module` are provided, see
  [Schema Modules](#schema-modules). An Initiator reads them to probe the API
  Service.
- No table of contents is put on the wire; paths cannot be enumerated or
  discovered through the API Service.
- There are no opaque handles to paths; paths are always identified by their
  ASCII path string.

`meta.schema_module_count` and `meta.schema_module` replaced
`meta.schema_modules` in `0.0` without a version change, together with the
error code `access_denied`. A `0.0` Target from before that change answers
`GET meta.schema_module_count` with `ERROR unknown_path`, and an Initiator
treats it as incompatible.

This document preserves the intended stable `bitcraze.api` 1.0 direction;
features not implemented by a `0.0` peer are future/stable-contract behavior,
not guarantees of the pre-contract implementation.

## Scope

The API Service owns:

- API Service Data Model paths,
- API Service Operations,
- typed values,
- request/response correlation,
- unsolicited notifications for API Service Data Model changes,
- API Service Metadata under `meta.*`.

The API Service does not own:

- transport-binding packet parsing,
- Link discovery or session establishment,
- frame-slot credit enforcement,
- console/log streaming,
- routed CPX/CRTP/IP payloads.

## API Service Data Model

The API Service Data Model is the named set of configuration, command targets,
status values, and observable state exposed through the API
Service. Product-specific namespaces and paths are defined by Schema Modules,
not by the generic `bitcraze.api` Service Contract.

Each path has a schema-defined role. V1 keeps command targets separate from
readable or writable state paths:

```text
GET reads status or configuration paths
SET updates writable configuration paths
CMD invokes command paths
```

If a command has observable state, that state is exposed through separate status
paths, not by reading the command path itself.

State paths and command paths are separate namespaces. A `CMD` request only
addresses command paths, and a `GET` or `SET` request only addresses state
paths. A path that is not a path of the requested kind is unknown to that
request, also when a path of the other kind has the same name.

Path fields are encoded as:

```text
path_len:u8
path:path_len bytes
```

Rules:

- `path_len` must be greater than `0`.
- `path` is ASCII and is not NUL-terminated.
- Embedded NUL bytes are invalid.
- Valid path syntax is `segment("." segment)*`.
- A segment matches `[A-Za-z0-9][A-Za-z0-9_]*`.

A request may also identify a path by an
opaque handle retrieved from a table of contents, instead of by its ASCII path
string. The path field itself encodes the path type, that is, whether it
carries a path string or a handle.

> **TBD:** How the path field encodes the path type is not decided. One
> suggestion is to use `path_len = 0`, which is invalid for a path string, to
> mark a handle.

## API Service Metadata

API Service Metadata lives under `meta.*`. It is not part of the API Service
Data Model and belongs to no Schema Module.

V1 metadata includes:

```text
meta.schema_module_count   GET  u8
meta.schema_module         CMD  u8 index -> bytes
```

API Service protocol compatibility is determined from the `bitcraze.api`
Service Contract version returned by its Service Descriptor.
Application-specific API Service Data Model compatibility is determined from
the Schema Modules that the Target lists with these paths.

`meta.schema_module_count` is mandatory and is the probe of the API Service:
it returns the number of Schema Modules that the Target implements. A Target
with no Schema Module returns `0`; this still proves API Service metadata
availability.

`meta.schema_module` is mandatory and returns the Schema Module at an index,
from `0` to `meta.schema_module_count - 1`. An index out of range answers
`ERROR invalid_value`. Each Schema Module is read with its own request, so
that any number of them can be listed, whatever the maximum message size of
the Link.

## Schema Modules

A Schema Module is a versioned contract for one API Service Data Model
namespace, the first segment of a path. This allows devices to share reusable
namespace contracts without sharing one monolithic device schema. A path
belongs to the Schema Module whose namespace is its first segment. A path
whose first segment is the namespace of no Schema Module belongs to none.

Rules:

- `id` identifies the reusable schema contract.
- `major` changes for incompatible schema changes.
- `minor` changes for backwards-compatible additions.
- Firmware version is separate from schema module identity.
- Full path-by-path introspection is not part of `0.0`.
- A Target implements at most one Schema Module per namespace.

`meta.schema_module` returns one entry as a `bytes` value:

```text
entry:
  namespace_len:u8
  namespace:namespace_len ASCII bytes
  contract_id_len:u8
  contract_id:contract_id_len ASCII bytes
  major:u8
  minor:u8
  flags:u8
```

Entry field rules:

- `namespace` uses one path segment: `[A-Za-z0-9][A-Za-z0-9_]*`.
- `contract_id` uses Service Contract ID syntax: `segment("." segment)*`.
- `namespace_len` and `contract_id_len` must be greater than `0`.
- Strings are not NUL-terminated and must not contain embedded NUL bytes.
- The entry is malformed if a string extends past the bytes value, or if
  bytes remain after `flags`.
- The entries come in the same order for every request to one Target
  firmware.

`flags`:

```text
bit 0     trusted-write
bits 1-7  reserved: 0 when sent, ignored when read
```

**Trusted-write.** An Initiator that routes requests accepts a `SET` or a
`CMD` on a path of a trusted-write Schema Module only from a trusted link, a
link that cannot be reached over the air without authentication, and answers
the others itself with `ERROR access_denied`. `GET` is never refused. A Target
that only takes requests from such an Initiator, over a wired link, trusts
every request it gets and does not check the flag. Which links are trusted is
decided by the Initiator. The flag covers the whole namespace: a Schema Module
whose changes must stay open over any link is not trusted-write.

**Version rule.** A Schema Module serves a request for `id@major.minor` when
it has the same `id` and the same `major`, and:

- for `major >= 1`, a `minor` at least the one requested;
- for `major = 0`, exactly the `minor` requested.

A minor change of a `major >= 1` Schema Module only adds: new paths, enum
values that clients already accept, optional behaviour. Anything else
changes `major`. `major = 0` is in development: any change may break it.

## API Service Operations

API Service Operations are protocol-native; they do not try to mimic REST or CoAP.

Each API Service message starts with a one-byte message kind. In v1, bit 7
is a direction invariant:

```text
bit 7 = 0  Initiator-to-Target (IT)
bit 7 = 1  Target-to-Initiator (TI)
```

Initial IT request operations:

```text
GET      read a path
SET      update a writable path
CMD      invoke a command path
```

Initial TI response kinds:

```text
OK        operation completed without a returned value
VALUE     operation completed with a returned value
ERROR     operation failed
```

Initial TI unsolicited message kinds:

```text
NOTIFY    unsolicited path/value change
```

`NOTIFY` is TI-only in v1 because the Target owns and exposes the API Service Data
Model. If a future contract needs Initiator-originated observable state, that
contract must define it explicitly.

V1 message-kind allocation:

```text
0x01  GET
0x02  SET
0x03  CMD

0x80  OK
0x81  VALUE
0x82  ERROR

0xc0  NOTIFY

0x04..0x3f  reserved for future IT requests
0x40..0x7f  reserved for future IT message kinds
0x83..0xbf  reserved for future TI responses
0xc1..0xff  reserved for future TI unsolicited messages
```

V1 message shapes use at most one encoded API Service value. A generic
encoded value is exactly one TLV; concatenated TLVs are not implicitly a value
list.

```text
SET     carries exactly one value TLV
VALUE   carries exactly one value TLV
NOTIFY  carries exactly one value TLV
CMD     carries zero or one argument value TLV
```

If a v1 command needs multiple inputs, prefer setting command-related
configuration paths before invoking the command. A schema may alternatively
define a command-specific `bytes` argument payload. V1 does not define implicit
multi-argument commands by concatenating value TLVs.

V1 message bodies are fixed field sequences. There is no API Service level
message length field; the enclosing UART frame payload length defines the end of
the API Service message.

### GET

```text
GET:
  operation:u8 = 0x01
  request_id:u8
  path
```

```text
+------+------------+----------+--------+
| 0x01 | request_id | path_len | path   |
+------+------------+----------+--------+
```

Example, reading `meta.schema_module_count` with Request ID `0x07`:

```text
01    07          18        6d 65 74 61 2e 73 63 ... 6e 74
GET   request_id  path_len  "meta.schema_module_count" (24 bytes)
```

### SET

```text
SET:
  operation:u8 = 0x02
  request_id:u8
  path
  value
```

```text
+------+------------+----------+--------+------+-----+------+
| 0x02 | request_id | path_len | path   | type | len | data |
+------+------------+----------+--------+------+-----+------+
```

### CMD

```text
CMD:
  operation:u8 = 0x03
  request_id:u8
  path
  [argument_value]
```

```text
+------+------------+----------+--------+ - - -+- - -+- - - +
| 0x03 | request_id | path_len | path   | type | len | data |
+------+------------+----------+--------+ - - -+- - -+- - - +
                                          optional argument
```

For `CMD`, bytes remaining after `path` are either absent or exactly one valid
argument value TLV. Other trailing bytes are malformed.

### OK

```text
OK:
  kind:u8 = 0x80
  request_id:u8
```

```text
+------+------------+
| 0x80 | request_id |
+------+------------+
```

### VALUE

```text
VALUE:
  kind:u8 = 0x81
  request_id:u8
  value
```

```text
+------+------------+------+-----+------+
| 0x81 | request_id | type | len | data |
+------+------------+------+-----+------+
```

Example, answering the `GET` example above from a Target with no Schema
Modules:

```text
81     07          21     01   00
VALUE  request_id  bytes  len  count = 0
```

### ERROR

```text
ERROR:
  kind:u8 = 0x82
  request_id:u8
  error_code:u8
  detail_len:u8
  detail:detail_len bytes
```

```text
+------+------------+------------+------------+--------+
| 0x82 | request_id | error_code | detail_len | detail |
+------+------------+------------+------------+--------+
```

`ERROR.detail` is UTF-8 diagnostic text without a NUL terminator. It is not a
stable machine-readable API and may be empty.

`ERROR.detail` never contains the value of the request, that is the `SET`
value or the `CMD` argument. A value may be secret, for example a Wi-Fi
password that the Crazyflie stores and sends again, and the detail may be read
by anyone who sees the error. The detail may give the limits or the form that
the value must have, e.g. `above max 100`, and lengths and type names.

#### Error codes

V1 error codes:

```text
0x01  malformed_message
0x02  unknown_operation
0x03  unknown_path
0x04  unsupported_value_type
0x05  invalid_value
0x06  operation_not_supported
0x07  command_rejected
0x08  busy
0x09  internal_error
0x0a  access_denied
```

`unknown_operation` means the operation byte is not a known IT request
operation. `unknown_path` means the path does not exist in the namespace of
the requested operation, including `CMD` on a state path and `GET` or `SET` on
a command path. `operation_not_supported` means the state path exists but does
not support the requested operation, for example `SET` on a read-only path or
`GET` on a write-only path. It is also the answer when the target lacks what
the path needs, for example a camera path when no camera sensor was found.

`command_rejected` means the request is well formed and the path supports the
operation, but the current state of the target forbids it, for example a `SET`
of the exposure while auto exposure is on. It answers `SET` and `CMD`. The same
request gets the same answer until that state changes, so a client changes the
state first, or gives up; it does not retry the request unchanged.

`access_denied` means the request is well formed and the path supports the
operation, but the link it came from may not make it, see trusted-write in
[Schema Modules](#schema-modules). The same request from the same link gets
the same answer. It is produced by an Initiator that routes requests, for the
requests of its own clients; a Target behind it never needs to produce it.

`busy` is transient only: the target cannot handle the request yet, for a
reason that ends by itself, for example while the target is still starting.
Once it has ended, the same request sent again unchanged is no longer answered
`busy` but gets its real answer, which may be another error, for example
`invalid_value`. A client may retry a request answered `busy` unchanged. A
target never answers `busy` for a state that only another request can end:
that is `command_rejected`.

### NOTIFY

```text
NOTIFY:
  kind:u8 = 0xc0
  path
  value
```

```text
+------+----------+--------+------+-----+------+
| 0xc0 | path_len | path   | type | len | data |
+------+----------+--------+------+-----+------+
```

## Request ID

API Service request/response correlation uses an API Service-owned Request ID. It is not a UART frame sequence number and does not imply reliable ordered delivery for other services.

The v1 Request ID is an unsigned 8-bit value. Every IT request carries a
Request ID, and every TI response copies the Request ID from the request it
answers. TI `NOTIFY` messages do not carry a Request ID because they are not
correlated with a request.

A sender must not reuse a Request ID while a request with that ID is in flight
on the same API Service binding. Responses may arrive out of order.

Each request produces exactly one terminal response: `OK`, `VALUE`, or `ERROR`.
`NOTIFY` is never required to complete request/response correlation. Any
asynchronous application meaning of a successful command belongs to the command
schema and later state observations through `GET` or `NOTIFY`.

A peer must send a request only when it has provisioned opposite-direction
API Service receive capacity for the corresponding terminal response. The
lower link layer enforces per-service, per-direction Frame-Slot Credit, but the
API Service owns its own request/response deadlock avoidance within that
credit model. Queue sizes, request windows, and notification scheduling are
implementation policy.

An API Service implementation must not consume response-provisioned capacity
with unsolicited `NOTIFY` messages. `NOTIFY` traffic must not prevent delivery
of terminal responses for accepted requests.

## Notifications

Unsolicited API Service Data Model changes are sent as `NOTIFY` operations inside
the API Service. There is no separate Event Service for API Service data
changes.

Notifications are machine-readable API Service Data Model updates. Human-readable
console/log output belongs to the [Console Service](console-service.md).

## Value encoding

API Service v1 uses a small bespoke TLV encoding for values. Values are
generically parseable without consulting the path schema, while path schemas
still define which value types are valid for each path, accepted ranges,
writability, and path-specific meaning.

Each value is encoded as:

```text
type:u8
len:u8
data[len]
```

Rules:

- `len` is present for every type, including fixed-size scalar types.
- `len` does not imply fragmentation. A v1 API Service message fits in one
  normal-service UART frame unless a future API Service extension explicitly
  defines chunking.
- Known fixed-size types must validate their exact expected length.
- Unknown value types are API Service errors, not Link Faults, if the TLV
  envelope fits inside the enclosing message.

V1 type codes:

```text
0x00  null
0x01  bool

0x10  u8
0x11  i8
0x12  u16
0x13  i16
0x14  u32
0x15  i32
0x16  u64
0x17  i64

0x20  string
0x21  bytes

0x30..0x3f  future numeric types, such as f32 or f64
0x40..0x7f  future simple or structured core types
0x80..0xff  reserved for future extension; unsupported in v1
```

Scalar type rules:

```text
null: len = 0

bool:
  len = 1
  data = 0x00 for false
       = 0x01 for true
  all other bool byte values are malformed

u8/i8:   len = 1
u16/i16: len = 2, little-endian
u32/i32: len = 4, little-endian
u64/i64: len = 8, little-endian
```

Signed integers use two's-complement byte representations.

String and bytes rules:

```text
string:
  len = byte length
  data = UTF-8 bytes
  embedded NUL bytes are invalid
  no NUL terminator

bytes:
  len = byte length
  data = opaque bytes
```

Protocol identifiers and API Service Data Model paths are ASCII-only separately.
`bytes` exists for opaque non-text data.

Floating-point value types are reserved but not defined in stable
`bitcraze.api` 1.0.

Malformed values include:

- `len` extending past the enclosing message,
- known fixed-size type with the wrong length,
- `bool` with a value other than `0x00` or `0x01`,
- `string` containing malformed UTF-8,
- `string` containing an embedded NUL byte,
- any other invalid representation defined by the value type.

## Error boundary

Errors inside an advertised service payload are API Service errors, not Link
Faults. Examples:

- unknown API Service Data Model path,
- unsupported value type,
- invalid value for path,
- unknown API Service Operation.

If a malformed IT message contains at least a message kind and Request ID, the
Target must respond with `ERROR` using that Request ID. If the Request ID
cannot be parsed, the Target must not invent one; it does not send a API
Service response, keeps the link Active, and may update service-level malformed
message diagnostics.

All IT message kinds reserve byte 1 as `request_id`. An unknown IT message kind
with at least two bytes receives `ERROR unknown_operation` using that Request ID.

Link Faults are reserved for link-contract violations such as corrupted frames,
oversized frames, service handles absent from the Active Service Catalog, or
malformed Link Management traffic.
