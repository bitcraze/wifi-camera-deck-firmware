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
1. A module that owns or starts a FreeRTOS task must expose exactly one init function, and no start function.
   - `_init()` — initializes data structures, creates RTOS objects and tasks, and registers interrupts.
   - `_init()` returns `int32_t`: `0` on success, non-zero on failure. See [Error handling](coding-standard.md#error-handling).

A hardware module may own separate TX and RX tasks behind that lifecycle
interface. For example, the UART transport (`uarttransport`) is a unit of the
`uartruntime` module: `uartruntime_init()` calls `uarttransport_init()`, which
creates the TX and RX tasks, and passes its error on. Interrupt-driven tasks block on queues or notifications and must not
use a shared periodic polling loop.

The UART runtime serializes Link state internally. Other tasks submit complete
service payloads through blocking or nonblocking functions; they do not access
the Link endpoint, UART queue, peripheral, or interrupt state directly.
Blocking submitters reserve UART queue capacity before entering serialized Link
state. RX dispatch and TX-capacity callbacks use only nonblocking queue
admission, leaving protocol packets pending until the TX task reports capacity.

## Startup

1. `main()` calls the init function of each module, in dependency order.
1. `main()` checks the result of each init function. A failed init does not stop the startup: `main()` continues with the remaining modules and always starts the scheduler, so that the failure can be shown on the LEDs and reported on the console.
1. For each failed init function, `main()` prints `CONSOLE_ERROR(SYS, "<Module> init failed")`. This is printed even if the module printed its own error message, so the console always tells which module failed.
1. If any init function failed, `main()` prints `CONSOLE_ERROR(SYS, "System init failed")` after all init functions.
1. After all init functions, and before starting the scheduler, `main()` calls `led_set_system_init_result()` with whether all of them succeeded. See [LEDs](leds.md#startup).
1. Nothing runs until `vTaskStartScheduler()` is called. Tasks created by init functions start running then.
1. Interrupts are masked from the first FreeRTOS call that enters a critical section (for example `xTaskCreate()` or `xQueueCreateStatic()`) until the scheduler starts. This is FreeRTOS behaviour: the critical nesting count starts at a non-zero value and is reset by `vTaskStartScheduler()`. An interrupt registered and enabled in an init function therefore does not fire before the scheduler has started.

## Inter-module dependencies

1. A unit must not include internal headers of another module.

## Naming

Naming must follow naming conventions in [coding-standard.md](coding-standard.md#naming).
