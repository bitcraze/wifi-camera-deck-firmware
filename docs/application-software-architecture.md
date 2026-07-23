# Application software architecture

This document defines the software architecture for the application layer.

This document can also be used by coding agents.

## Terminology

**Unit** — a single translation unit: one `.c` / `.h` pair. The atomic building block of the firmware.

**Module** — a cohesive group of related responsibilities with a defined public interface. A module is composed of one or more units. A module may own one or more FreeRTOS tasks. Unless otherwise stated, "module" in this document refers to an application layer module, not external SDK or library modules.

**Internal header** — any header in a module's directory other than the module's public header.

**Shared file** — a header-only file (`.h`, no accompanying `.c`) containing constants, types, or configuration used by two or more modules that does not belong to any single module's responsibility.

## File structure rules

1. Source code files live in folder `src/`, referred to as "root" in this document.
1. Only `main.c` and shared files live in the root.
1. Each module lives in its own directory, a direct subdirectory to `src/`.
1. A module's all units must live in the directory of the module.
1. A module directory must not contain another module subdirectory.

## Module interface rules

1. A module exposes exactly one public header, with an accompanying `.c` file.
1. A module that owns a FreeRTOS task must expose exactly one init function and one start function.
   - `_init()` — initializes data structures; no RTOS resources created. Must be independent of other modules.
   - `_start()` — creates tasks and enables interrupts.

A hardware module may own separate TX and RX tasks behind that lifecycle
interface. Interrupt-driven tasks block on queues or notifications and must not
use a shared periodic polling loop.

The UART runtime serializes Link state internally. Other tasks submit complete
service payloads through blocking or nonblocking functions; they do not access
the Link endpoint, UART queue, peripheral, or interrupt state directly.
Blocking submitters reserve UART queue capacity before entering serialized Link
state. RX dispatch and TX-capacity callbacks use only nonblocking queue
admission, leaving protocol packets pending until the TX task reports capacity.

## Inter-module dependencies

1. A unit must not include internal headers of another module.

## Naming

Naming must follow naming conventions in [coding-standard.md](coding-standard.md#naming).
