# Control Service implementation design

This document describes how the [Control Service](common/control-service.md)
is implemented in the Camera Deck firmware, from an incoming Link unit to the
functions that a path refers to.

Schema Modules are out of scope for now.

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
- `CMD` → path parsing, optional value parsing → CMD handler
- other → `ERROR unknown_operation`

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
        const uint8_t *data; // string and bytes, points into the message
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

## 4. Path registry and lookup

The registry is a set of entries, one per exposed path. Each entry defines:

- **path**: the full ASCII path string, e.g. `"stream.mjpeg_quality"`
- **type**: the value type code, e.g. `CONTROLSERVICE_VALUE_TYPE_U8`
- **get_fn**: a get function, or `NULL`
- **set_fn**: a set function, or `NULL`

```c
typedef uint8_t (*controlservice_get_fn)(controlservice_value_t *out);
typedef uint8_t (*controlservice_set_fn)(const controlservice_value_t *in);

typedef struct {
    const char *path;
    uint8_t path_len;
    uint8_t type;
    controlservice_get_fn get_fn;  // NULL if not readable
    controlservice_set_fn set_fn;  // NULL if not writable
} controlservice_entry_t; //NOTE: Only applies to get and set - different name?
```

Access is given by which functions are present: `get_fn` only is read-only,
`set_fn` only is write-only, and both is read-write.

The function pointer types are given names with `typedef` instead of being
written out in the struct:

- the struct fields are easier to read than the raw function pointer syntax
- the signature is defined in one place, and can be used elsewhere
- the compiler checks that each registered function matches the signature

Lookup:

```c
const controlservice_entry_t *controlservice_registry_find(const uint8_t *path,
                                                           uint8_t path_len);
```

It returns `NULL` if the path is not registered, which the handlers map to
`ERROR unknown_path`. A linear search is enough for the expected number of
paths. If entries are sorted by path, binary search is possible later.

`meta.*` paths such as `meta.schema_modules` are registered like any other
entry, backed by functions.

## 5. GET handler

1. Look up the path. Not found → `ERROR unknown_path`.
2. `get_fn` is `NULL` → `ERROR operation_not_supported`. GET is not defined for
   write-only or command paths.
3. Set `out.type` to the entry's type and call `get_fn`. A non-zero return is sent
   as `ERROR` with that code.
4. Encode the value and send `VALUE`.

## 6. SET handler

1. Look up the path. Not found → `ERROR unknown_path`.
2. `set_fn` is `NULL` → `ERROR operation_not_supported`.
3. The value's type must equal the entry's type exactly. Otherwise →
   `ERROR unsupported_value_type`. No implicit widening or narrowing.
4. Call `set_fn`. A non-zero return is sent as `ERROR` with that code.
5. Send `OK`.

The error codes used by the handlers are the v1 error codes defined in
[Error codes](common/control-service.md#error-codes).

## 7. Registration

Entries are registered with section-based registration. Each entry is placed
in its own linker section, and the linker collects the sections into one
contiguous table.

- entries are declared next to the code they expose, and the get and set
  functions can be `static`
- `SORT_BY_NAME` sorts the entries by path, which allows binary search
- requires a change to `bsp/camera_deck/qcc743_flash.ld`
- harder to test on the host, since the table is created by the linker

### Registration macro

An entry is registered with a complete path. The macro does not build the
path from parts:

```c
SL_CONTROL_FN("stream.mjpeg_quality", U8, get_mjpeg_quality, set_mjpeg_quality);
```

Arguments:

- **path**: the complete path as a string literal
- **type**: the suffix of a `CONTROLSERVICE_VALUE_TYPE_*` constant, e.g. `U8`.
  The preprocessor cannot change case, so the suffix is written exactly as in
  the constant name.
- **get**, **set**: the get and set functions, or `NULL`

Definition:

```c
#define SL_CONTROL_FN(path, type_, get, set)                                   \
    SL_CONTROL_FN_(path, type_, get, set, __COUNTER__)

#define SL_CONTROL_FN_(path, type_, get, set, id)                              \
    SL_CONTROL_FN__(path, type_, get, set, id)

#define SL_CONTROL_FN__(path, type_, get, set, id)                             \
    _Static_assert(sizeof(path) > 1, "control path is empty");                 \
    _Static_assert(sizeof(path) - 1 <= UINT8_MAX, "control path too long");    \
    static const controlservice_entry_t controlservice_entry_##id              \
        __attribute__((used, aligned(4), section(".controlservice." path))) = { \
        .path     = path,                                                      \
        .path_len = sizeof(path) - 1,                                          \
        .type     = CONTROLSERVICE_VALUE_TYPE_##type_,                         \
        .get_fn   = get,                                                       \
        .set_fn   = set,                                                       \
    }
```

- The path must be a string literal. `".controlservice." path` and
  `sizeof(path)` both depend on it, so passing a `const char *` does not
  compile.
- An identifier cannot be created from a string literal, so the entry object
  is named with `__COUNTER__`. The extra macro levels make `__COUNTER__`
  expand before `##` pastes it. The object is `static`, so the name only has to
  be unique within one translation unit.
- Only the entry struct is placed in the named section. The path string stays
  in `.rodata`.
- The section name is the path, so a new path does not need any other change
  to be registered.
- A path built from parts, such as a namespace and a name, can be added later
  as a separate macro that builds the string literal and calls
  `SL_CONTROL_FN`.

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

The registry sees the table as an array:

```c
extern const controlservice_entry_t __controlservice_start[];
extern const controlservice_entry_t __controlservice_end[];
```

This only works if the entries follow each other with no gaps. Every entry
therefore has to have the same size and alignment, and `SL_CONTROL_FN` must be
the only way to place an object in a `.controlservice.*` section.

`SORT_BY_NAME` sorts by section name, which is `.controlservice.` followed by
the path. The table is therefore in the byte order of the paths, which is the
order a `memcmp`-based binary search needs. If two translation units register
the same path, both sections have the same name and end up next to each other
after sorting.

### Checks

Path syntax, uniqueness and table layout cannot be fully checked by the C
compiler. The checks are spread over compile time, link time, startup and
host tests:

| Check | Where | How |
| --- | --- | --- |
| Path is a string literal | Compile time | String concatenation in `section()` and `sizeof(path)` fail otherwise |
| Path is not empty | Compile time | `_Static_assert` in `SL_CONTROL_FN` |
| Path length fits in `path_len` (`u8`) | Compile time | `_Static_assert` in `SL_CONTROL_FN` |
| Type code exists | Compile time | `CONTROLSERVICE_VALUE_TYPE_##type_` is an undefined identifier otherwise |
| Get and set functions match the signatures | Compile time | Assignment to `controlservice_get_fn` / `controlservice_set_fn` fields |
| Entry size is a multiple of the section alignment, so there are no gaps | Compile time | `_Static_assert(sizeof(controlservice_entry_t) % 4 == 0)` in the registry |
| Table size is a multiple of the entry size | Link time | `ASSERT` in the linker script |
| Path syntax: `segment("." segment)*`, segment `[a-z0-9][a-z0-9_]*` | Startup | Self-check over the table |
| At least one of `get_fn` and `set_fn` is set | Startup | Self-check over the table |
| Paths are unique and sorted | Startup | Self-check compares each entry with the previous one; both hold if every path is strictly greater |
| Self-check logic | Host test | The self-check takes a pointer and a count, so it can be tested with hand-written tables |
| Path syntax and uniqueness before flashing | Build step (optional) | A script lists the `.controlservice.*` section names in the object files and validates them |

The startup self-check halts on the first failing entry and reports its path.
It runs once, before the Control Service accepts requests.

The linker `ASSERT` has to hard-code the entry size, e.g. 16 bytes on the
32-bit target:

```ld
ASSERT((__controlservice_end - __controlservice_start) % 16 == 0,
       "controlservice table is not a multiple of the entry size")
```

The optional build step works on the object files, not the final ELF, because
the linker merges the input sections into one output section and their names
are lost.

## API for the control service

This section covers how a developer should register entries for use
with the control service.

### How to register an entry

1. Include `controlservice.h` in the source file that owns the value.
2. Write a get function, a set function, or both, following the guidelines
   below. They can be `static`.
3. Register the path with `SL_CONTROL_FN` at file scope. Pass `NULL` for a
   function that is not used.

```c
#include "controlservice.h"

static uint8_t mjpeg_quality = 80;

static uint8_t get_mjpeg_quality(controlservice_value_t *out)
{
    out->u8 = mjpeg_quality;
    return 0;
}

static uint8_t set_mjpeg_quality(const controlservice_value_t *in)
{
    if (in->u8 < 1 || in->u8 > 100) {
        return CONTROLSERVICE_ERROR_INVALID_VALUE;
    }
    mjpeg_quality = in->u8;
    return 0;
}

SL_CONTROL_FN("stream.mjpeg_quality", U8, get_mjpeg_quality, set_mjpeg_quality);
```

No other file needs to change. The linker adds the entry to the table, and
the startup self-check reports a bad or duplicate path.

### Guidelines for implementing get and set functions

This section is not the design of the control service, but 

All entries are backed by functions, also when reading or writing a value is
only a memory copy. This gives the handlers a single code path, and leaves
concurrency to the module that owns the value. For example, changing a value
might have no effect unless it is acted on - this is something that the
set function could do or queue.

Rules:

- The return value is `0` on success, otherwise a `CONTROLSERVICE_ERROR_*`
  code.
- The get function receives `out` with `out->type` already set to the entry's
  type. It only fills in the value (and `len` for string and bytes).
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

## Future improvements

### Generic function

Can we find a generic function for set and get, so that it is easy to
register a static variable?

### Variable convenience macro

Exposing a plain variable requires writing a get and a set function that only
copy the value. A macro can generate them:

```c
SL_CONTROL_VAR("stream.mjpeg_quality", U8, current_mjpeg_quality);
// generates static get/set functions that copy current_mjpeg_quality,
// and an entry for stream.mjpeg_quality that points to them
```

The registry and handlers are unchanged, since they only see functions. The
generated set function does no range checking, and the concurrency rule in §7
still applies: the macro is only suitable for aligned values up to 32 bits
unless it also takes a lock. Read-only and write-only variants can be made by
generating only one of the functions.

## Open questions

- How can a developer quickly add parameters to watch or set, e.g. a debug
  namespace?

  ```c
  SL_DEBUG static uint8_t current_mjpeg_quality;
  // exposed as camera.current_mjpeg_quality, where "camera" comes from the
  // translation unit
  ```
