[← Back to root](../README.md)

# docs

## Behaviour

These documents explain how to build the hardware, get the firmware onto the board, read what it prints, and change it. They cover one project end to end: a Pico 2 that turns three LED slots into switch ports and narrates MAC learning, VLANs, ARP and routing in a serial terminal.

## Responsibilities

Belongs in `docs/`:

- Task-oriented guides that span several folders (wiring, build and flash).
- The teaching walkthrough that follows one real session and explains the networking behind it.
- Architecture notes: layering, event flow, how to extend the code.

Belongs elsewhere:

- What a single module promises (function contracts, parameters, return values) is in the commented headers in [include](../include/README.md), not here.
- Why a particular line of code does what it does is in the code comments in [src](../src/README.md).
- What a single folder contains is in that folder's own README.
- How each test works is in [tests](../tests/README.md).

## Code reused

None - documentation only. Each document is derived from these source files:

| Document | Derived from |
| --- | --- |
| [wiring.md](wiring.md) | `src/hal/port_hal_pico.c`, `include/config.h`, the two datasheets |
| [build-and-flash.md](build-and-flash.md) | `CMakeLists.txt`, `src/hal/platform_pico.c`, `src/main.c`, the Pico SDK's getting-started documentation |
| [networking-walkthrough.md](networking-walkthrough.md) | `src/device/device.c`, `src/l2/mac_table.c`, `src/l2/switch_core.c`, `src/l3/router.c`, `src/sim/host.c`, `src/sim/netsim.c`, `src/ui/console.c`, and real output of the host build |
| [architecture.md](architecture.md) | `include/*.h`, `src/main.c`, `src/sim/netsim.c`, `src/ui/trace.c`, `src/ui/console.c`, `src/hal/*`, `CMakeLists.txt`, `tests/` |

## Contents

- [wiring.md](wiring.md) - build the three breadboard ports, parts list, pin map, and how to check the sensor readings.
- [build-and-flash.md](build-and-flash.md) - prerequisites, host and Pico builds, flashing, `screen`, first-session checklist, troubleshooting.
- [networking-walkthrough.md](networking-walkthrough.md) - one real session explained step by step: MAC addresses, VLANs, learning, flooding, ARP, routing.
- [architecture.md](architecture.md) - module layering, main loop, frame queue, platforms, memory, and how to add commands or ports.
- [← Back to root README](../README.md)

## Reader's journey

```mermaid
sequenceDiagram
    participant R as Reader
    participant W as wiring.md
    participant B as build-and-flash.md
    participant N as networking-walkthrough.md
    participant A as architecture.md
    participant C as Source code

    R->>W: build the three LED slots
    W-->>R: slots ready, adc readings checked
    R->>B: build the firmware and flash it
    B-->>R: terminal shows the banner
    R->>R: first session, plug LEDs or type plug 1
    R->>N: what did the terminal just print
    N-->>R: MAC, VLAN, learning, ARP, routing explained
    R->>R: try the exercises with the console commands
    R->>A: how do I change it
    A-->>R: layers, event flow, extension points
    R->>C: edit headers and sources
    C->>B: rebuild and run the tests
```
