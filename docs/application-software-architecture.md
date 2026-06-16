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

## Inter-module dependencies

1. A unit must not include internal headers of another module.

## Naming conventions

### Modules

The module name must contain only lower-case letters (e.g. `mjpegstreamer`, but not `mjpeg_streamer`).

### Files and directories

A module's directory must be named after the module (e.g. `src/camera/`).

The public header and its accompanying `.c` file are named after the module (e.g. `camera.h`, `camera.c`).

### Types

Type names must use `snake_case_t` (e.g. `frame_info_t`).

### Functions

Function names must use `snake_case`.

### Public functions

Public functions follow the pattern `<module>_<verb>_<object>`, where `<object>` is one or more words describing what is acted upon (e.g. `camera_get_queue`, `camera_get_total_frames`).

Two lifecycle functions are exempt from the verb-noun suffix (see Module interface rules for when these are required):

- `<module>_init` — initializes the module (sets up resources, queues, etc.)
- `<module>_start` — starts the module's FreeRTOS task

For retrieval and configuration, `get` and `set` must be used.

SDK callouts — functions whose names are fixed by the SDK — are exempt from this naming convention.
