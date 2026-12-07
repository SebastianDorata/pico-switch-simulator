[← Back to root](../README.md)

# include

## Behaviour

This folder is the public interface of the project. Each header declares the types, constants and function prototypes that one `.c` file in `src/` implements, and that other modules and the tests use. A header does nothing on its own: it only becomes code when a `.c` file includes it.

The build adds `include/` to the search path of the `switchsim_core` library as `PUBLIC`, so every target that links the core can include these headers. The folder is flat (no subfolders). Every header has an include guard (an `#ifndef` line with a name ending in `_H`), so a header read twice in one file is harmless.

To learn what a module promises, read its header first. The matching `.c` file in `src/` shows how.

## Responsibilities

- Declare types (`mac_addr_t`, `eth_frame_t`, `host_t`, `svi_t` and others), enums and macros.
- Declare each module's functions, with a comment saying what they do, what they return and what they narrate.
- Hold `config.h`, the one place for numbers that more than one module uses: switch size, table sizes, timings and Pico pin numbers.

What does **not** belong here:

- Function bodies. Those go in the matching `.c` file under `src/`.
- Numbers used by only one `.c` file. Those stay in that file, for example `HASH_BASE` in `src/l2/mac_table.c` and `TRACE_LINE_MAX` in `src/ui/trace.c`.
- Test helpers. Those live in `tests/`.

## Code reused

Some headers grew out of small practice programs I wrote before this project (my early practice programs, not included in this repository). I wrote the rest for this project.

| Header | Carried over from |
| --- | --- |
| `config.h` | `SWITCH_SIZE` in my `HashMap.c` (the value changed from 4 to 3, one per LED slot) |
| `device.h` | my `device.h` and `NewDevice.c` (the `DeviceName` struct) |
| `mac_table.h` | my `HashMap.c` (`InstantiateSwitch` became `mac_table_init`, `print_table` became `mac_table_print`) |
| `mac_addr.h` | the upper-case, colon-separated hex style printed by my `convert.c` |

The other headers have no earlier version.

## Contents

| File | What it declares |
| --- | --- |
| [arp_cache.h](arp_cache.h) | The IPv4 to MAC cache (ARP table): 8 entries, linear search, oldest evicted |
| [config.h](config.h) | Every shared tunable number: switch size, table sizes, timings, Pico pins |
| [console.h](console.h) | The serial command line: `console_execute`, polling, the identity prompt |
| [device.h](device.h) | `DeviceName` and the functions that turn a device name into a MAC address |
| [frame.h](frame.h) | The Ethernet frame, ARP and ICMP payloads, their constructors and `frame_describe` |
| [host.h](host.h) | `host_t`, a simulated end device with a NIC, IP settings, ARP cache and ping |
| [ipv4_addr.h](ipv4_addr.h) | IPv4 helpers: the `IPV4(a,b,c,d)` macro, parse, format and subnet tests |
| [mac_addr.h](mac_addr.h) | MAC helpers: compare, broadcast and multicast tests, format, strict parse |
| [mac_table.h](mac_table.h) | The switch's MAC address table, a hash table keyed by (VLAN, MAC) |
| [net_types.h](net_types.h) | The shared small types: `mac_addr_t`, `ipv4_addr_t`, `port_id_t`, `vlan_id_t` |
| [netsim.h](netsim.h) | "The wire": plugging and unplugging devices, pings, VLAN moves, the frame queue |
| [platform.h](platform.h) | Time, sleeping, console input and whether a terminal is attached (`platform_terminal_connected`), implemented separately for Pico and host |
| [port_hal.h](port_hal.h) | The front-panel port hardware interface: link events, LEDs, forced link states |
| [router.h](router.h) | The routing engine: one SVI per VLAN, inter-VLAN routing, ARP for next hops |
| [switch_core.h](switch_core.h) | The forwarding engine: learn, flood, forward and filter |
| [trace.h](trace.h) | The narration channel: `trace_banner`, `trace_step` and `trace_detail` |
| [vlan.h](vlan.h) | The VLAN table and which access port belongs to which VLAN |

[← Back to root](../README.md)

## Sequence diagram

How the headers pull each other in, starting from `main.c`. Every header is included once per file thanks to its guard.

```mermaid
sequenceDiagram
    participant MC as main.c
    participant NS as netsim.h
    participant HO as host.h
    participant AC as arp_cache.h
    participant FR as frame.h
    participant CF as config.h
    participant NT as net_types.h
    MC->>NS: includes netsim.h
    NS->>HO: includes host.h
    NS->>NT: includes net_types.h
    HO->>AC: includes arp_cache.h
    HO->>FR: includes frame.h
    AC->>CF: includes config.h
    AC->>NT: includes net_types.h
    FR->>NT: includes net_types.h
    Note over NT,CF: each header is read once per file because of its guard
```
