# Coding Standard

This document applies to application software.

## Naming

- Module names use lowercase letters only, no underscores (e.g. `mjpegstreamer`).
- Types use `snake_case_t`; functions use `snake_case`; macros and enum constants use `UPPER_SNAKE_CASE`.
- Variables use `snake_case`. File-scope statics are prefixed `s_`; globals are prefixed `g_`. Struct members use plain `snake_case`.
- Public functions follow `<module>_<verb>_<object>` (e.g. `camera_get_queue`, `camera_get_total_frames`). Use `get`/`set` for retrieval and configuration.
  - Initialization functions named `<module>_init` or `<module>_init_<qualifier>` are exempt from the verb-object suffix.
  - SDK callouts are exempt.

## Files

- In `.c` files, includes are ordered in four tiers, each separated by a blank line: (1) the module's own header, (2) standard library headers, (3) SDK/third-party headers, (4) other project headers.
- Headers use `#pragma once`.
- Headers are organised in this order: includes, macros, types, function declarations.

## Types

- Use fixed-width integer types (`uint8_t`, `int32_t`, etc. from `<stdint.h>`) for integer variables by default, with the exceptions below.
- Use `size_t` for object sizes, buffer capacities, lengths, and array indices.
- Use `bool` for boolean values.
- Use the types required by standard C and SDK interfaces, including SDK-defined types (e.g. `BaseType_t`, `QueueHandle_t`) and `uintptr_t` for saved interrupt state when required by the SDK.

## Formatting

- Indent with 4 spaces; no tabs.
- One blank line between function definitions.

## Braces

- Functions: opening brace on its own line.
- Control flow (`if`, `for`, `while`, `switch`): opening brace on the same line. Braces are always required, even for single-statement bodies.
- `switch`: intentional fall-through must be marked with `/* fall through */`; a `default` case is always required.
- `else` follows the closing brace on the same line: `} else {`.

## Constants

- Numeric literals used in more than one place must be extracted into a named constant (`#define` or `enum`).
  - The literal `0` used as a success return code is exempt.

## Variables

- Global variables may not be defined.

## Functions

- Functions declared in neither the module's public header nor one of its internal headers must be `static`. Functions shared by multiple units of the same module are declared in an internal header.

## Pointers

- Declare pointers with the star adjacent to the name: `int *p`.
- Use `const` on pointer parameters and local pointer variables when the pointed-to data is not modified.
- Use `NULL` for null pointer values and comparisons.

## Comments

- Use `/* */` for multi-line blocks.

## Error handling

In a module's `_init()` function, every call that can fail must be checked. A failure that prevents required firmware operation (task creation, queue creation, mutex creation, peripheral or SDK init, etc.) makes the function return a non-zero value. It must not halt. The task creation pattern extends to all critical init:
```c
if (xTaskCreate(my_task, "my_task", STACK_SIZE, NULL, TASK_PRIORITY_MY_MODULE, NULL) != pdPASS) {
    CONSOLE_ERROR(MODULE, "Failed to create my_task");
    return -1;
}
```

A console message explaining the failure is recommended, but not required.

A unit inside a module that has its own init function returns its error the same way, and the module's `_init()` passes it on.

An explicitly documented best-effort initialization may instead continue in its defined degraded mode. For example, if Console Service PSRAM promotion cannot allocate its larger spool, the service retains its functional 4 KiB on-chip spool.

Runtime error handling is TBD.

## Debug

Recommended: prefix `printf` calls with `[MODULE]`, one tag per module matching the module name (e.g. `[WIFI]`, `[CAMERA]`).
