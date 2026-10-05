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

### Value type list

The scalar value types are defined once, in
[value.h](../../src/controlservice/value.h), as a list with the name, the type
code, the C type and the `controlservice_value_t` field of each type:

```c
// name, type code, C type, value field
#define CONTROLSERVICE_SCALAR_TYPES(X)                                         \
    X(BOOL, 0x01u, bool,     b)                                                \
    X(U8,   0x10u, uint8_t,  u8)                                               \
    X(I8,   0x11u, int8_t,   i8)                                               \
    X(U16,  0x12u, uint16_t, u16)                                              \
    X(I16,  0x13u, int16_t,  i16)                                              \
    X(U32,  0x14u, uint32_t, u32)                                              \
    X(I32,  0x15u, int32_t,  i32)                                              \
    X(U64,  0x16u, uint64_t, u64)                                              \
    X(I64,  0x17u, int64_t,  i64)
```

`X` is a macro that is applied to every line of the list. The type codes are
generated this way:

```c
#define CONTROLSERVICE_ENUM_ENTRY_(name, code, ctype, field)                   \
    CONTROLSERVICE_VALUE_TYPE_##name = code,

enum {
    CONTROLSERVICE_VALUE_TYPE_NULL   = 0x00u,
    CONTROLSERVICE_SCALAR_TYPES(CONTROLSERVICE_ENUM_ENTRY_)
    CONTROLSERVICE_VALUE_TYPE_STRING = 0x20u,
    CONTROLSERVICE_VALUE_TYPE_BYTES  = 0x21u,
    CONTROLSERVICE_VALUE_TYPE_IPV4   = 0x22u,
};
```

The same list generates the lookup from a C type to its type code and the
`case` lines of the generic get and set functions, see
[Generic get and set functions](#8-generic-get-and-set-functions). A new
scalar type is one new line in the list.

- A macro cannot create `#define`s, so the type codes are enum constants. They
  work in `case` labels and static initializers, but not in `#if`.
- `NULL`, `STRING`, `BYTES` and `IPV4` are not in the list, because they do not
  have a C type of their own. `IPV4` is stored in four bytes, the same as
  `U32`, so a C type cannot tell them apart.

## 4. Path registry and lookup

The registry is a set of entries, one per exposed path. Each entry defines:

- **path**: the full ASCII path string, e.g. `"stream.mjpeg_quality"`
- **type**: the value type code, e.g. `CONTROLSERVICE_VALUE_TYPE_U8`, see
  [Value type list](#value-type-list)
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
`ctx` points to. The handlers only pass it on. A generic function uses it to
find its data, for example the variable to copy or a struct with the variable
and its allowed range (see [Generic get and set functions](#8-generic-get-and-set-functions)).
Hand-written functions for a single entry ignore it, and the entry stores
`NULL`.

`ctx` is set by the registration macro in the entry's static initializer. The
address of a static variable is a link-time constant, so the entry stays in
flash as `const` data and nothing is set at runtime. `ctx` must therefore point
to an object with static storage duration.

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
SL_CONTROL("stream.mjpeg_quality", CONTROLSERVICE_VALUE_TYPE_U8, get_fn, set_fn,
           ctx);
```

Arguments:

- **path**: the complete path as a string literal
- **type**: the value type code, written as the full constant, e.g.
  `CONTROLSERVICE_VALUE_TYPE_U8`
- **get**, **set**: the get and set functions, or `NULL`
- **ctx**: the context pointer passed to the functions, or `NULL`

`SL_CONTROL` is the only macro that creates an entry. The other registration
macros call it:

- `SL_CONTROL_FN(path, type, get, set)` registers hand-written functions and
  sets `ctx` to `NULL`
- `SL_CONTROL_VAR` and `SL_CONTROL_U8_RANGE` register generic functions, see
  [Generic get and set functions](#8-generic-get-and-set-functions)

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

#define SL_CONTROL_FN(path_, type_, get, set)                                  \
    SL_CONTROL(path_, type_, get, set, NULL)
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
- Only the entry struct is placed in the named section. The path string stays
  in `.rodata`.
- The section name is the path, so a new path does not need any other change
  to be registered.
- A path built from parts, such as a namespace and a name, can be added later
  as a separate macro that builds the string literal and calls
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

The registry sees the table as an array:

```c
extern const controlservice_entry_t __controlservice_start[];
extern const controlservice_entry_t __controlservice_end[];
```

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
compiler. The checks are spread over compile time, link time, startup and
host tests:

| Check | Where | How |
| --- | --- | --- |
| Path is a string literal | Compile time | String concatenation in `section()` and `sizeof(path_)` fail otherwise |
| Path is not empty | Compile time | `_Static_assert` in `SL_CONTROL` |
| Path length fits in `path_len` (`u8`) | Compile time | `_Static_assert` in `SL_CONTROL` |
| Type code exists | Compile time | A misspelled `CONTROLSERVICE_VALUE_TYPE_*` constant is an undefined identifier. Any other integer expression is accepted. |
| Get and set functions match the signatures | Compile time | Assignment to `controlservice_get_fn` / `controlservice_set_fn` fields |
| Variable passed to `SL_CONTROL_VAR` has a C type from the value type list | Compile time | `_Generic` without `default` in `CONTROLSERVICE_TYPE_OF` |
| Variable passed to `SL_CONTROL_U8_RANGE` is a `uint8_t` | Compile time | `_Generic` check in the macro |
| Entry size is a multiple of the section alignment, so there are no gaps | Compile time | `_Static_assert(sizeof(controlservice_entry_t) % 4 == 0)` in the registry |
| Table size is a multiple of the entry size | Link time | `ASSERT` in the linker script |
| Path syntax: `segment("." segment)*`, segment `[a-z0-9][a-z0-9_]*` | Startup | Self-check over the table |
| At least one of `get_fn` and `set_fn` is set | Startup | Self-check over the table |
| Paths are unique and sorted | Startup | Self-check compares each entry with the previous one; both hold if every path is strictly greater |
| Self-check logic | Host test | The self-check takes a pointer and a count, so it can be tested with hand-written tables |
| Path syntax and uniqueness before flashing | Build step (optional) | A script lists the `.controlservice.*` section names in the object files and validates them |

The startup self-check halts on the first failing entry and reports its path.
It runs once, before the Control Service accepts requests.

The linker `ASSERT` has to hard-code the entry size, e.g. 20 bytes on the
32-bit target:

```ld
ASSERT((__controlservice_end - __controlservice_start) % 20 == 0,
       "controlservice table is not a multiple of the entry size")
```

The optional build step works on the object files, not the final ELF, because
the linker merges the input sections into one output section and their names
are lost.

## 8. Generic get and set functions

Many entries only copy a variable, or copy it after a range check. Instead of
a pair of hand-written functions per entry, generic functions are written
once and find their data through `ctx`.

### Plain variable

`ctx` points to the variable. The functions use the value type to know its C
type. The `case` lines are generated from the
[value type list](#value-type-list):

```c
#define CONTROLSERVICE_VAR_GET_CASE_(name, code, ctype, field)                 \
    case CONTROLSERVICE_VALUE_TYPE_##name: out->field = *(ctype *)ctx; break;

uint8_t controlservice_var_get(void *ctx, controlservice_value_t *out)
{
    switch (out->type) {
    CONTROLSERVICE_SCALAR_TYPES(CONTROLSERVICE_VAR_GET_CASE_)
    default: return CONTROLSERVICE_ERROR_UNSUPPORTED_VALUE_TYPE;
    }
    return 0;
}

// controlservice_var_set() is the same, copying in the other direction
```

`SL_CONTROL_VAR(path, var)` passes `&(var)` as `ctx`. It does not take a value
type. The type code is looked up from the C type of the variable, with a
`_Generic` that is also generated from the value type list:

```c
#define CONTROLSERVICE_GENERIC_CASE_(name, code, ctype, field)                 \
    , ctype *: CONTROLSERVICE_VALUE_TYPE_##name

#define CONTROLSERVICE_TYPE_OF(var_)                                           \
    _Generic(&(var_) CONTROLSERVICE_SCALAR_TYPES(CONTROLSERVICE_GENERIC_CASE_))

#define SL_CONTROL_VAR(path_, var_)                                            \
    SL_CONTROL(path_, CONTROLSERVICE_TYPE_OF(var_), controlservice_var_get,    \
               controlservice_var_set, &(var_))
```

- The value type and the C type cannot differ, since the value type is not
  written out.
- `_Generic` selects a constant, so the result is a constant expression and
  can be used in the static initializer of the entry.
- There is no `default` case. A variable with a C type that is not in the
  list, such as a struct or a `char *`, fails to compile. So does a `const`
  variable, since `const uint8_t *` does not match `uint8_t *` and the set
  function writes to the variable.
- Each C type gives exactly one value type. A `uint32_t` is always `U32`. An
  `IPV4` entry is registered with `SL_CONTROL_FN` or `SL_CONTROL`.
- Changing the C type of a variable changes the value type that the entry
  reports to clients, with no change at the registration line.
- An enum variable may fail to compile. The integer type an enum is compatible
  with is chosen by the compiler, and it is not always the type that
  `uint32_t` is defined as. Use a fixed-width integer variable instead.

Read-only and write-only variants pass `NULL` for the unused function.

### Variable with a range

`ctx` points to a struct that holds the variable and its limits:

```c
typedef struct {
    uint8_t *var;
    uint8_t min;
    uint8_t max;
} controlservice_u8_range_t;

uint8_t controlservice_u8_range_get(void *ctx, controlservice_value_t *out)
{
    const controlservice_u8_range_t *r = ctx;
    out->u8 = *r->var;
    return 0;
}

uint8_t controlservice_u8_range_set(void *ctx, const controlservice_value_t *in)
{
    const controlservice_u8_range_t *r = ctx;
    if (in->u8 < r->min || in->u8 > r->max) {
        return CONTROLSERVICE_ERROR_INVALID_VALUE;
    }
    *r->var = in->u8;
    return 0;
}
```

TODO: do we have to define a set of functions for each type? (Like here u8)

`SL_CONTROL_U8_RANGE(path, var, min, max)` creates the range struct next to
the entry:

```c
#define SL_CONTROL_U8_RANGE(path_, var_, min_, max_)                           \
    SL_CONTROL_U8_RANGE_(path_, var_, min_, max_, __COUNTER__)

#define SL_CONTROL_U8_RANGE_(path_, var_, min_, max_, id)                      \
    SL_CONTROL_U8_RANGE__(path_, var_, min_, max_, id)

#define SL_CONTROL_U8_RANGE__(path_, var_, min_, max_, id)                     \
    _Static_assert(_Generic(&(var_), uint8_t *: 1, default: 0),                \
                   "variable type is not uint8_t");                            \
    _Static_assert((min_) <= (max_), "range min is greater than max");         \
    static const controlservice_u8_range_t controlservice_range_##id = {       \
        .var = &(var_), .min = (min_), .max = (max_),                          \
    };                                                                         \
    SL_CONTROL(path_, CONTROLSERVICE_VALUE_TYPE_U8,                            \
               controlservice_u8_range_get, controlservice_u8_range_set,       \
               (void *)&controlservice_range_##id)
```

The range struct is `const` and stays in flash. The cast to `void *` only
removes `const` for passing it through `ctx`; the range functions never write
to the struct. Range variants for other integer types follow the same
pattern.

### Limits

- The generic set functions only store the value. When a new value must be
  acted on, for example by notifying the owning task, write the functions by
  hand.
- The concurrency rule in the guidelines applies: direct access is only safe
  for aligned values up to 32 bits. `U64` and `I64` variables need a
  lock, so `SL_CONTROL_VAR` is not suitable for them unless the generic
  functions take one.
- Each entry is 4 bytes larger because of `ctx`, also for entries that do not
  use it.

## API for the control service

This section covers how a developer should register entries for use
with the control service.

### How to register an entry

Include `controlservice.h` in the source file that owns the value, and
register the path at file scope with one of the macros below. No other file
needs to change. The linker adds the entry to the table, and the startup
self-check reports a bad or duplicate path.

#### A plain variable

```c
static uint32_t frame_count;

SL_CONTROL_VAR("stream.frame_count", frame_count);
```

- The variable must be `static` or global, and not `const`.
- Supported value types are `BOOL` and the integer types up to 32 bits.
- GET and SET read and write the variable directly. There is no range check,
  and the owner of the variable is not notified of a change.

#### A variable with a range

```c
static uint8_t mjpeg_quality = 80;

SL_CONTROL_U8_RANGE("stream.mjpeg_quality", mjpeg_quality, 1, 100);
```

- The same rules apply as for a plain variable.
- SET with a value outside `min`..`max` fails with `ERROR invalid_value`.
- Only `U8` is available so far.

#### Hand-written functions

Write the functions by hand when a plain variable is not enough, for example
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

## Open questions

- How can a developer quickly add parameters to watch or set, e.g. a debug
  namespace?

  ```c
  SL_DEBUG static uint8_t current_mjpeg_quality;
  // exposed as camera.current_mjpeg_quality, where "camera" comes from the
  // translation unit
  ```
