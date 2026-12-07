[← Back to root](../README.md)

# src

## Behaviour

This folder holds the implementation: the `.c` files that do what the headers in [`include/`](../include/README.md) promise. Most of them implement the header with the same base name, for example `src/l2/mac_table.c` implements `include/mac_table.h`. Two pairs differ: `platform_host.c` and `platform_pico.c` both implement `platform.h`, and `port_hal_host.c` and `port_hal_pico.c` both implement `port_hal.h`. The code is grouped by area into subfolders, one per part of the network or the device.

The only source file directly in `src/` is `main.c`. It is the program's entry point and its event loop. Every pass of the loop does the same six things, in order:

1. sample the port hardware (`port_hal_task`),
2. handle plug and unplug events,
3. read keyboard input (`console_poll`),
4. age the MAC table (`netsim_tick`),
5. rest for 1 ms,
6. repeat.

On the Pico, while no terminal is attached (`platform_terminal_connected` is false), the loop only samples the ports and ages the table, and leaves plug events queued until a terminal connects. Scripted runs on the host stop when standard input ends.

Nothing runs in parallel. Because only one piece of code touches the MAC table at a time, there are no locks.

The build lists every source file by name in `CMakeLists.txt` (no wildcards). A new `.c` file must be added there as well.

## Responsibilities

`main.c` owns:

- start-up and the banner,
- `handle_port_event`, which turns "a link came up" into the plug-in story,
- `choose_identity`, which asks for a device name or uses a preset.

What does **not** belong here:

- Protocol logic. That is in [`net/`](net/README.md), [`device/`](device/README.md), [`l2/`](l2/README.md), [`l3/`](l3/README.md) and [`sim/`](sim/README.md).
- Pin, ADC and LED handling. That is in [`hal/`](hal/README.md).
- Command parsing and narration output. That is in [`ui/`](ui/README.md).

## Code reused

`main.c` uses the public functions of these headers:

- `netsim.h`: `netsim_init`, `netsim_port_link_up`, `netsim_port_link_down`, `netsim_tick`, `netsim_set_activity_hook`.
- `port_hal.h`: `port_hal_init`, `port_hal_task`, `port_hal_poll`, `port_hal_set_led`, `port_hal_blink`, `port_hal_read_raw`, `port_hal_describe`.
- `console.h`: `console_init`, `console_poll`, `console_read_line`, `console_set_idle_hook`, `console_set_event_handler`, `console_execute`, `console_reprompt`, `console_autoname`, `console_volts`, `console_feed_byte`, `console_discard_line`.
- `device.h`: `device_preset`, `device_name_set`.
- `trace.h` and `platform.h`: the narration switches, the clock and the input checks.

It has no earlier version among my practice programs.

## Contents

| File or folder | What it holds |
| --- | --- |
| [main.c](main.c) | Start-up, the event loop, the plug-in front half and the identity prompt choice |
| [net/](net/README.md) | Address helpers and Ethernet frame construction |
| [device/](device/README.md) | Device name to MAC address, with the hashing steps narrated |
| [l2/](l2/README.md) | Layer 2: MAC table, switching decisions and VLANs |
| [l3/](l3/README.md) | Layer 3: ARP cache and inter-VLAN routing |
| [sim/](sim/README.md) | Simulated hosts and the wire that connects everything |
| [hal/](hal/README.md) | Hardware abstraction for ports, and platform services for Pico and host |
| [ui/](ui/README.md) | The serial console and the narration channel |

[← Back to root](../README.md)

## Sequence diagram

One pass of the main loop when a device is plugged into port 1 and the user then types a command. The identity prompts are skipped when `autoname` is on.

```mermaid
sequenceDiagram
    participant L as main loop
    participant H as port_hal
    participant C as console
    participant N as netsim
    L->>H: port_hal_task samples the ports
    L->>H: port_hal_poll asks for the next event
    H-->>L: LINK_UP for port 1
    L->>C: console_read_line asks for manufacturer and product
    Note over L,C: skipped when autoname is on
    C-->>L: the name typed, or the preset
    L->>N: netsim_port_link_up(port, name)
    N-->>L: host attached and tables printed
    L->>C: console_poll reads what the user types
    C->>N: console_execute runs a command such as ping
    N-->>C: result printed
    Note over L: then netsim_tick, a 1 ms rest, and the loop repeats
```
