# Control Service implementation design

This document describes how the [Control Service](common/control-service.md)
is implemented in the Camera Deck firmware, from an incoming Link unit to the
functions that a path refers to.

Schema Modules are out of scope for now. The only exception is that
`meta.schema_modules` is provided and returns an empty table, see
[Path registry and lookup](#4-path-registry-and-lookup).

## Overview

The Control Service exposes values in the firmware to a client as paths, e.g.
`stream.mjpeg_quality`. A client reads a value with `GET` and writes it with
`SET`. The design has two parts: the request path, which every request passes
through at runtime, and registration, which builds the table of paths at
build time.

### Request path

```text
UART Link unit
  → Link dispatch                 (1)  passes the payload on, unparsed
  → message parsing               (2)  operation, request_id, path, value
  → value decoding                (3)  wire TLV → controlservice_value_t
  → GET or SET handler            (5, 6)
      → registry lookup           (4)  path → entry
      → get_fn or set_fn of the entry
  → value encoding                (3)  controlservice_value_t → wire TLV
  → OK, VALUE or ERROR response
```

- [Link dispatch](#1-link-dispatch) hands each Link unit for the Control
  Service handle to the Control Service and sends back the response.
- [Message parsing](#2-control-service-message-parsing) turns the bytes into
  an `(operation, request_id, path, value)` tuple and routes by operation. It
  does not know which paths exist.
- [Value encoding and decoding](#3-value-encoding-and-decoding) converts
  between the wire format and `controlservice_value_t`, a typed C value.
- The [path registry](#4-path-registry-and-lookup) is a table with one entry
  per path. An entry holds the path, the value type, a get function, a set
  function and a context pointer. Which functions are present gives the
  access: read-only, write-only or read-write.
- The [GET handler](#5-get-handler) and the [SET handler](#6-set-handler) look
  up the entry, check that the operation and the value type are allowed, call
  the function of the entry and map the result to a response. `CMD` is not
  part of version `0.0` and is answered with `ERROR unknown_operation`.

The handlers and the registry are generic. Everything that is specific to a
path is in its entry.

### Registration

- Registration is section-based, see [Entry table](#7-entry-table). A macro at file scope,
  next to the code that owns the value, places a `const` entry in a linker
  section named after the path. The linker sorts the sections and collects
  them into one contiguous table in flash. Nothing is registered at runtime,
  and no central list of paths has to be edited.
- `SL_CONTROL` is the entry macro. It is the only macro that creates an
  entry. Programmers do not use it directly. They use the three
  [registration macros](#8-registration-macros), which call it.
- What the C compiler cannot check is checked later. The checks are spread
  over compile time, a build step, link time and host tests. The build step
  covers path syntax and uniqueness, so a bad or duplicate path fails the
  build. The firmware does not check the table at startup.
- [Get and set functions for variables](#get-and-set-functions-for-variables)
  serve the entries that only copy a variable, with or without a range check.
  There is one plain function per value type. They find the variable through
  the context pointer, so no functions are written per entry, and the
  registration macro picks the functions from the C type of the variable.
  Functions written for one entry are used when a new value must be acted on,
  needs a lock or is computed.

### Layers

The implementation has four layers. Each layer only knows the interface to the
next one:

| Layer | What it does | Interface to the next layer |
| --- | --- | --- |
| 1. Wire | Parses requests and encodes responses | `controlservice_value_t` |
| 2. Handlers and registry | Looks up the path, checks the access and the value type, and calls the entry | `controlservice_entry_t` with `get_fn`, `set_fn` and `ctx`, created by the entry macro `SL_CONTROL` |
| 3. Get and set functions | Read or write one value | The `controlservice_get_fn` and `controlservice_set_fn` signatures |
| 4. Registration macros | Create the entry for a value | `SL_CONTROL_VAR`, `SL_CONTROL_RANGE` and `SL_CONTROL_FN` |

Layers 3 and 4 are written to be easy to read, not to be generic: the
functions for variables are written out once per value type. They can be
replaced by something more compact later without a change to layers 1 and 2 or
to any registration line.

### Registering an entry

A developer picks one of the three registration macros, see
[API for the control service](#api-for-the-control-service):

| Macro | Use |
| --- | --- |
| `SL_CONTROL_VAR(path, var, access)` | A plain variable. The value type is taken from the C type. `access` is `R`, `W` or `RW`. |
| `SL_CONTROL_RANGE(path, var, min, max)` | A variable with a range check on SET. The value type is taken from the C type. |
| `SL_CONTROL_FN(path, type, get, set)` | Get and set functions written for this entry. |

## 1. Link dispatch

The UART Link (`uartlink`, `uartruntime`) delivers each normal-service Link
unit addressed to the Control Service handle to
`controlservice_handle_request_message()`. The Link layer does not look inside
the payload. The Control Service fills in a response buffer, and the runtime
sends it back on the same service handle.

## 2. Control Service message parsing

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

## 3. Value encoding and decoding

Values are converted between the wire Type Length Value (TLV) format and a typed C value:

```c
typedef struct {
    uint8_t type;
    uint8_t len;             // for string and bytes
    union {
        bool b;
        uint8_t u8;   int8_t i8;
        uint16_t u16; int16_t i16;
        uint32_t u32; int32_t i32;
        uint64_t u64; int64_t i64;
        uint8_t ipv4[4];
        const uint8_t *data; // string and bytes; SET: points into the message
    };
} controlservice_value_t;

bool controlservice_value_decode(const uint8_t *msg, uint16_t msg_len,
                                 uint16_t *offset, controlservice_value_t *out);
bool controlservice_value_encode(const controlservice_value_t *value,
                                 uint8_t *buf, size_t capacity, uint16_t *len);
```

Decoding validates the value as described in
[Value encoding](common/control-service.md#value-encoding) and converts
little-endian integers. Encoding does the reverse. The GET and SET handlers
only work with `controlservice_value_t` and do not depend on specific types.

### Value type codes

The value type codes are plain constants in
[value.h](../../src/controlservice/value.h), one per type in
[Value encoding](common/control-service.md#value-encoding):

```c
#define CONTROLSERVICE_VALUE_TYPE_NULL 0x00u
#define CONTROLSERVICE_VALUE_TYPE_BOOL 0x01u

#define CONTROLSERVICE_VALUE_TYPE_U8 0x10u
#define CONTROLSERVICE_VALUE_TYPE_I8 0x11u
#define CONTROLSERVICE_VALUE_TYPE_U16 0x12u
#define CONTROLSERVICE_VALUE_TYPE_I16 0x13u
#define CONTROLSERVICE_VALUE_TYPE_U32 0x14u
#define CONTROLSERVICE_VALUE_TYPE_I32 0x15u
#define CONTROLSERVICE_VALUE_TYPE_U64 0x16u
#define CONTROLSERVICE_VALUE_TYPE_I64 0x17u

#define CONTROLSERVICE_VALUE_TYPE_STRING 0x20u
#define CONTROLSERVICE_VALUE_TYPE_BYTES 0x21u
#define CONTROLSERVICE_VALUE_TYPE_IPV4 0x22u
```

### Value types in version 0.0

| Value type | `SL_CONTROL_VAR`, `SL_CONTROL_RANGE` | `SL_CONTROL_FN` | On the wire |
| --- | --- | --- | --- |
| `BOOL`, `U8`, `I8`, `U16`, `I16`, `U32`, `I32` | Yes | Yes | Decoded and encoded |
| `U64`, `I64` | No, compile error | Yes, the functions handle the locking | Decoded and encoded |
| `STRING`, `BYTES`, `IPV4` | No, compile error | Yes | Decoded and encoded |
| `NULL` | No | No | Decoded only |

`NULL` is not the type of any entry. It is still decoded, so a SET with a
`NULL` value is answered with `ERROR unsupported_value_type` and not with
`ERROR malformed_message`.

## 4. Path registry and lookup

The registry is a set of entries, one per exposed path. Each entry defines:

- **path**: the full ASCII path string, e.g. `"stream.mjpeg_quality"`
- **type**: the value type code, e.g. `CONTROLSERVICE_VALUE_TYPE_U8`, see
  [Value type codes](#value-type-codes)
- **get_fn**: a get function, or `NULL`
- **set_fn**: a set function, or `NULL`
- **ctx**: a context pointer that is passed to `get_fn` and `set_fn`, or `NULL`

```c
typedef uint8_t (*controlservice_get_fn)(void *ctx, controlservice_value_t *out);
typedef uint8_t (*controlservice_set_fn)(void *ctx, const controlservice_value_t *in);

typedef struct {
    const char *path;
    uint8_t path_len;
    uint8_t type;
    controlservice_get_fn get_fn;  // NULL if not readable
    controlservice_set_fn set_fn;  // NULL if not writable
    void *ctx;                     // passed to get_fn and set_fn
} controlservice_entry_t; //NOTE: Only applies to get and set - different name?
```

Access is given by which functions are present: `get_fn` only is read-only,
`set_fn` only is write-only, and both is read-write.

`ctx` lets one function serve many entries. The registry never reads what
`ctx` points to. The handlers only pass it on. A function for variables uses
it to find its data: the variable to copy, or a struct with the variable and
its allowed range (see
[Get and set functions for variables](#get-and-set-functions-for-variables)).
Functions written for a single entry ignore it, and the entry stores `NULL`.

`ctx` is set by the registration macro in the entry's static initializer. The
address of a static variable is a link-time constant, so the entry stays in
flash as `const` data and nothing is set at runtime. `ctx` must therefore point
to an object with static storage duration.

The function pointer types are given names with `typedef` instead of being
written out in the struct:

- the struct fields are easier to read than the raw function pointer syntax
- the signature is defined in one place, and can be used elsewhere
- the compiler checks that each registered function matches the signature

The registry does not locate the table itself. It is given the table once, at
startup:

```c
void controlservice_registry_init(const controlservice_entry_t *table,
                                  size_t count);
```

The firmware passes the table that the linker builds, see
[Linking](#linking). A host test passes an array that it defines itself. 
Lookup and the handlers work on the table that was passed in.

Lookup:

```c
const controlservice_entry_t *controlservice_registry_find(const uint8_t *path,
                                                           uint8_t path_len);
```

It returns `NULL` if the path is not registered, which the handlers map to
`ERROR unknown_path`. A linear search is enough for the expected number of
paths. The entries are sorted by path, so binary search is possible later,
see [Checks](#checks) for what that requires.

`meta.*` paths are registered like any other entry, backed by functions.

`meta.schema_modules` is provided in version `0.0`. It is a read-only entry of
type `BYTES`, registered with `SL_CONTROL_FN`, and returns an empty schema
module table (`count = 0`). The Crazyflie firmware sends
`GET meta.schema_modules` as its probe of the Control Service after binding
it, and only accepts a `VALUE` response with a well-formed table.

## 5. GET handler

1. Look up the path. Not found → `ERROR unknown_path`.
2. `get_fn` is `NULL` → `ERROR operation_not_supported`. GET is not defined for
   write-only paths.
3. Set `out.type` to the entry's type and call `get_fn(entry->ctx, &out)`. A
   non-zero return is sent as `ERROR` with that code.
4. Encode the value and send `VALUE`.

## 6. SET handler

1. Look up the path. Not found → `ERROR unknown_path`.
2. `set_fn` is `NULL` → `ERROR operation_not_supported`.
3. The value's type must equal the entry's type exactly. Otherwise →
   `ERROR unsupported_value_type`. No implicit widening or narrowing.
4. Call `set_fn(entry->ctx, &in)`. A non-zero return is sent as `ERROR` with
   that code.
5. Send `OK`.

The error codes used by the handlers are the v1 error codes defined in
[Error codes](common/control-service.md#error-codes).

## 7. Entry table

Entries are registered with section-based registration. Each entry is placed
in its own linker section, and the linker collects the sections into one
contiguous table.

- entries are declared next to the code they expose, and the get and set
  functions can be `static`
- `SORT_BY_NAME` sorts the entries by path, which allows binary search
- requires a change to `bsp/camera_deck/qcc743_flash.ld`
- the table is created by the linker, so a host build needs either its own
  table or a linker script fragment

### Entry macro

`SL_CONTROL` is the entry macro. It creates one entry in the table. It is the
only macro that does, and it is only used by the
[registration macros](#8-registration-macros), not by application code.

An entry is created with a complete path. The macro does not build the
path from parts:

```c
SL_CONTROL("stream.mjpeg_quality", CONTROLSERVICE_VALUE_TYPE_U8, get_fn, set_fn,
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
#define SL_CONTROL(path_, type_, get, set, ctx)                                \
    SL_CONTROL_(path_, type_, get, set, ctx, __COUNTER__)

#define SL_CONTROL_(path_, type_, get, set, ctx, id)                           \
    SL_CONTROL__(path_, type_, get, set, ctx, id)

#define SL_CONTROL__(path_, type_, get, set, ctx_, id)                         \
    _Static_assert(sizeof(path_) > 1, "control path is empty");                \
    _Static_assert(sizeof(path_) - 1 <= UINT8_MAX, "control path too long");   \
    static const controlservice_entry_t controlservice_entry_##id              \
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
  `SL_CONTROL`.

### Linking

The linker script collects the sections into one table:

```ld
. = ALIGN(4);
__controlservice_start = .;
KEEP(*(SORT_BY_NAME(.controlservice.*)))
__controlservice_end = .;
```

`KEEP` and the `used` attribute stop `--gc-sections` and LTO from removing
entries that nothing references.

The firmware sees the table as an array and passes it to the registry at
startup:

```c
extern const controlservice_entry_t __controlservice_start[];
extern const controlservice_entry_t __controlservice_end[];

controlservice_registry_init(__controlservice_start,
                             (size_t)(__controlservice_end - __controlservice_start));
```

The two symbols are only referenced by the firmware code that makes this call.
The registry and the handlers do not reference them, so they
link on the host without a linker script. This makes testing easier.

This only works if the entries follow each other with no gaps. Every entry
therefore has to have the same size and alignment, and `SL_CONTROL` must be
the only way to place an object in a `.controlservice.*` section.

`SORT_BY_NAME` sorts by section name, which is `.controlservice.` followed by
the path. The table is therefore in the byte order of the paths, which is the
order a `memcmp`-based binary search needs. If two translation units register
the same path, both sections have the same name and end up next to each other
after sorting.

TODO: Two entries with the same path is not allowed.

### Checks

Path syntax, uniqueness and table layout cannot be fully checked by the C
compiler. The checks are spread over compile time, a build step, link time
and host tests:

| Check | Where | How |
| --- | --- | --- |
| Path is a string literal | Compile time | String concatenation in `section()` and `sizeof(path_)` fail otherwise |
| Path is not empty | Compile time | `_Static_assert` in `SL_CONTROL` |
| Path length fits in `path_len` (`u8`) | Compile time | `_Static_assert` in `SL_CONTROL` |
| Type code exists | Compile time | A misspelled `CONTROLSERVICE_VALUE_TYPE_*` constant is an undefined identifier. Any other integer expression is accepted. |
| Get and set functions match the signatures | Compile time | Assignment to `controlservice_get_fn` / `controlservice_set_fn` fields |
| Variable passed to `SL_CONTROL_VAR` or `SL_CONTROL_RANGE` has a supported C type | Compile time | `_Generic` without `default` in `CONTROLSERVICE_TYPE_OF` |
| Access passed to `SL_CONTROL_VAR` is `R`, `W` or `RW` | Compile time | Any other word is pasted into an identifier that does not exist |
| Range passed to `SL_CONTROL_RANGE` has `min` not greater than `max` | Compile time | `_Static_assert` in the macro |
| Entry size is a multiple of the section alignment, so there are no gaps | Compile time | `_Static_assert(sizeof(controlservice_entry_t) % 4 == 0)` in the registry |
| Table size is a multiple of the entry size | Link time | `ASSERT` in the linker script |
| Path syntax: `segment("." segment)*`, segment `[a-z0-9][a-z0-9_]*` | Build step | A script lists the `.controlservice.*` section names in the object files and validates each path |
| Paths are unique | Build step | The same script fails if a path occurs more than once |
| Lookup and handler logic | Host test | The registry is given a pointer and a count, so it can be tested with hand-written tables |
| Macros produce one sorted table with no gaps | Host test | One test registers paths with the macros and is linked with a linker script fragment |

The build step runs as part of the firmware build, not only in `just ci`, so
it cannot be skipped. A failure fails the build. How the script is hooked into
the SDK build is not decided.

There is no self-check of the table at startup. Lookup is a linear search, so
the faults that the build step cannot see do not give wrong answers:

- An entry with both `get_fn` and `set_fn` set to `NULL` answers
  `ERROR operation_not_supported` to both GET and SET.
- A table that the target linker did not sort is searched the same way as a
  sorted one.

If lookup is changed to binary search, the order of the table on the target
has to be checked first, because an unsorted table would then make existing
paths answer `ERROR unknown_path`.

The linker `ASSERT` has to hard-code the entry size, e.g. 20 bytes on the
32-bit target:

```ld
ASSERT((__controlservice_end - __controlservice_start) % 20 == 0,
       "controlservice table is not a multiple of the entry size")
```

The build step works on the object files, not the final ELF, because
the linker merges the input sections into one output section and their names
are lost.

## 8. Registration macros

The registration macros are the macros that a programmer uses in application
code to register a path. There are three:

| Registration macro | Registers |
| --- | --- |
| `SL_CONTROL_FN(path, type, get, set)` | Get and set functions that are written for this entry |
| `SL_CONTROL_VAR(path, var, access)` | A plain variable |
| `SL_CONTROL_RANGE(path, var, min, max)` | A variable with a range check on SET |

Each of them calls the [entry macro](#entry-macro) `SL_CONTROL` to create the
entry. How a programmer uses them is described in
[API for the control service](#api-for-the-control-service).

### `SL_CONTROL_FN`

`SL_CONTROL_FN` registers get and set functions that are written for one
entry. It takes the value type as an argument and sets `ctx` to `NULL`:

```c
#define SL_CONTROL_FN(path_, type_, get, set)                                  \
    SL_CONTROL(path_, type_, get, set, NULL)
```

`NULL` is passed for a function that the entry does not have.

### Get and set functions for variables

`SL_CONTROL_VAR` and `SL_CONTROL_RANGE` do not take functions as arguments.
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

#### Plain variable

`ctx` points to the variable. The functions for `U8`:

```c
uint8_t controlservice_var_get_u8(void *ctx, controlservice_value_t *out)
{
    const uint8_t *var = ctx;

    out->u8 = *var;
    return 0;
}

uint8_t controlservice_var_set_u8(void *ctx, const controlservice_value_t *in)
{
    uint8_t *var = ctx;

    *var = in->u8;
    return 0;
}
```

The other types have the same two functions with their own suffix, C type and
`controlservice_value_t` field, e.g. `controlservice_var_get_i16()`.

#### Variable with a range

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
uint8_t controlservice_range_get_u8(void *ctx, controlservice_value_t *out)
{
    const controlservice_range_t *range = ctx;
    const uint8_t *var = range->var;

    out->u8 = *var;
    return 0;
}

uint8_t controlservice_range_set_u8(void *ctx, const controlservice_value_t *in)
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

### Taking the type from the variable

`SL_CONTROL_VAR` and `SL_CONTROL_RANGE` do not take a value type. The type code and the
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
    bool *:     controlservice_var_get_bool,                                   \
    uint8_t *:  controlservice_var_get_u8,                                     \
    int8_t *:   controlservice_var_get_i8,                                     \
    uint16_t *: controlservice_var_get_u16,                                    \
    int16_t *:  controlservice_var_get_i16,                                    \
    uint32_t *: controlservice_var_get_u32,                                    \
    int32_t *:  controlservice_var_get_i32)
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
- Each C type gives exactly one value type. A `uint32_t` is always `U32`. An
  `IPV4` entry is registered with `SL_CONTROL_FN`.
- Changing the C type of a variable changes the value type that the entry
  reports to clients, with no change at the registration line.
- An enum variable may fail to compile. The integer type an enum is compatible
  with is chosen by the compiler, and it is not always the type that
  `uint32_t` is defined as. Use a fixed-width integer variable instead.

### `SL_CONTROL_VAR`

`SL_CONTROL_VAR(path, var, access)` registers a plain variable. It passes
`&(var)` as `ctx`:

```c
#define CONTROLSERVICE_GET_IF_R(fn)  fn
#define CONTROLSERVICE_GET_IF_W(fn)  NULL
#define CONTROLSERVICE_GET_IF_RW(fn) fn

#define CONTROLSERVICE_SET_IF_R(fn)  NULL
#define CONTROLSERVICE_SET_IF_W(fn)  fn
#define CONTROLSERVICE_SET_IF_RW(fn) fn

#define SL_CONTROL_VAR(path_, var_, access_)                                   \
    SL_CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                            \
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

### `SL_CONTROL_RANGE`

`SL_CONTROL_RANGE(path, var, min, max)` registers a variable with a range. It
creates the range struct next to the entry. The path is always read-write:

```c
#define SL_CONTROL_RANGE(path_, var_, min_, max_)                              \
    SL_CONTROL_RANGE_(path_, var_, min_, max_, __COUNTER__)

#define SL_CONTROL_RANGE_(path_, var_, min_, max_, id)                         \
    SL_CONTROL_RANGE__(path_, var_, min_, max_, id)

#define SL_CONTROL_RANGE__(path_, var_, min_, max_, id)                        \
    _Static_assert((min_) <= (max_), "range min is greater than max");         \
    static const controlservice_range_t controlservice_range_##id = {          \
        .var = &(var_), .min = (min_), .max = (max_),                          \
    };                                                                         \
    SL_CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_),                            \
               CONTROLSERVICE_RANGE_GET_FN_OF(var_),                           \
               CONTROLSERVICE_RANGE_SET_FN_OF(var_),                           \
               (void *)&controlservice_range_##id)
```

The range struct is `const` and stays in flash. The cast to `void *` only
removes `const` for passing it through `ctx`; the range functions never write
to the struct.

### Adding a value type

A new value type for variables needs:

1. its type code in `value.h` and its field in `controlservice_value_t`
2. four functions: get and set, plain and with a range
3. one line in each of the five `_Generic` tables

A type that is missing from a table fails to compile at the first
registration of a variable with that type.

### Limits

- The set functions for variables only store the value. When a new value must
  be acted on, for example by notifying the owning task, write functions for
  that entry and register them with `SL_CONTROL_FN`.
- The concurrency rule in the guidelines applies: direct access is only safe
  for aligned values up to 32 bits. `U64` and `I64` variables need a
  lock, so `SL_CONTROL_VAR` and `SL_CONTROL_RANGE` do not accept them. They
  are registered with `SL_CONTROL_FN`.
- A limit that does not fit the type of the variable, such as 300 for a
  `uint8_t`, is accepted. The range is then wider than the type can reach.
- A range struct is 24 bytes of flash on the 32-bit target.
- Each entry is 4 bytes larger because of `ctx`, also for entries that do not
  use it.

## API for the control service

This section covers how a developer should register entries for use
with the control service.

### How to register an entry

Include `controlservice.h` in the source file that owns the value, and
register the path at file scope with one of the macros below. No other file
needs to change. The linker adds the entry to the table. A bad or duplicate
path fails the build, see [Checks](#checks).

#### A plain variable

```c
static uint32_t frame_count;

SL_CONTROL_VAR("stream.frame_count", frame_count, R);
```

- The last argument is the access: `R` for read-only, `W` for write-only or
  `RW` for read-write.
- The variable must be `static` or global, and not `const`.
- Supported value types are `BOOL` and the integer types up to 32 bits.
- GET and SET read and write the variable directly. There is no range check,
  and the owner of the variable is not notified of a change.

#### A variable with a range

```c
static uint8_t max_mjpeg_quality = 60;

SL_CONTROL_RANGE("stream.max_mjpeg_quality", max_mjpeg_quality, 10, 100);
```

- The variable must be `static` or global, and not `const`.
- Supported value types are the same as for a plain variable.
- The path is read-write. There is no access argument.
- SET with a value outside `min`..`max` fails with `ERROR invalid_value`.

#### Functions written for one entry

Write get and set functions for the entry when a variable is not enough, for example
when the owner must act on a new value, the value is 64 bits and needs a lock,
or the value is computed.

1. Write a get function, a set function, or both, following the guidelines
   below. They can be `static`, and can ignore `ctx`.
2. Register the path with `SL_CONTROL_FN`. Pass `NULL` for a function that is
   not used.

```c
static uint8_t mjpeg_quality = 80;

static uint8_t get_mjpeg_quality(void *ctx, controlservice_value_t *out)
{
    (void)ctx;
    out->u8 = mjpeg_quality;
    return 0;
}

static uint8_t set_mjpeg_quality(void *ctx, const controlservice_value_t *in)
{
    (void)ctx;
    if (in->u8 < 1 || in->u8 > 100) {
        return CONTROLSERVICE_ERROR_INVALID_VALUE;
    }
    mjpeg_quality = in->u8;
    camera_request_quality_change(); // hypothetical: act on the new value
    return 0;
}

SL_CONTROL_FN("stream.mjpeg_quality", CONTROLSERVICE_VALUE_TYPE_U8,
              get_mjpeg_quality, set_mjpeg_quality);
```

##### Guidelines for implementing get and set functions

- The return value is `0` on success, otherwise a `CONTROLSERVICE_ERROR_*`
  code.
- The get function receives `out` with `out->type` already set to the entry's
  type. It only fills in the value (and `len` for string and bytes). For
  string and bytes, `data` must point to storage that is still valid after the
  function returns, such as a `static` array. The handler copies the bytes into
  the response after the call.
- The set function receives a value that already has the entry's type. It only
  has to check the range and meaning.
- Functions run in the UART runtime's receive context while the runtime lock
  is held. They must be short and non-blocking, and must not call
  `uartruntime_send_wait()` or anything else that waits for the UART runtime.
  Work that takes time is handed over to the owning task, for example by
  storing the new value atomically or posting it to a queue.
- The value is read or written from the runtime context while its owner may
  be using it. On the 32-bit QCC743, Aligned values up to 32 bits can be 
  accessed directly; 64-bit, string and bytes values need a lock or another way
  to access them atomically.

## Open questions

- How can a developer quickly add parameters to watch or set, e.g. a debug
  namespace?

  ```c
  SL_DEBUG static uint8_t current_mjpeg_quality;
  // exposed as camera.current_mjpeg_quality, where "camera" comes from the
  // translation unit
  ```
