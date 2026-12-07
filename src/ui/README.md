[← Back to root](../../README.md)

# ui

## Behaviour

This folder is what the user sees and types. It has two files:

- [`console.c`](console.c) is the serial command line. It reads input without blocking: each pass of the main loop takes whatever bytes are waiting, builds a line, and runs the line when Enter arrives. Backspace works, and escape sequences (arrow keys, Home, End, function keys) are consumed silently by a small state machine instead of being typed into the line. `console_feed_byte` feeds one byte through the same path (used by tests), and `console_discard_line` drops a half-typed line when a new terminal connects. Words are split on spaces, the command word is case-insensitive, and at most three arguments are allowed. Numbers are checked strictly, so `ping 2abc 3` is rejected instead of quietly reading the 2. A table maps each command word to its function. The commands are `help`, `ports`, `hosts`, `mac`, `vlans`, `arp`, `routes`, `show`, `adc`, `ping`, `vlan`, `plug`, `unplug`, `auto`, `autoname`, `delay`, `color` and `demo`. The `plug`, `unplug` and `auto` commands only change the port's forced state in the HAL. The main loop then runs the plug-in story, the same way a real LED would. `demo` runs the plug events itself, so the tour shows the story at once. The module also has the blocking identity prompt used when a device joins, with a default in brackets and a 20 second timeout.
- [`trace.c`](trace.c) is the narration channel. Everything the simulator says about the network goes through `trace_banner` (a heading), `trace_step` (a numbered step with a layer tag, then a pause) or `trace_detail` (an indented line with no pause). The layer tags are `SYS`, `PHY`, `DEV`, `HOST`, `L2` and `L3`, each with its own colour. The pause is 350 ms by default and is spent in 5 ms slices, so the LEDs keep blinking and input keeps being read while the output is paced.

Commands are described in the `help` output, which is the authoritative list.

## Responsibilities

What this folder owns:

- Line editing, command parsing and the command table.
- The `demo` tour and the identity prompt.
- The narration format, colours, pacing and on/off switches.

What does **not** belong here:

- Protocol behaviour. The commands call into [`sim/netsim.c`](../sim/netsim.c), [`l2/mac_table.c`](../l2/mac_table.c), [`l2/vlan.c`](../l2/vlan.c) and [`l3/router.c`](../l3/router.c) to do the work.
- Reading the hardware. That is in [`hal/`](../hal/README.md).
- Deciding what a plug event means. The story is started by `main.c`, not by the console.

## Code reused

- `console.c` uses `netsim.h` (`netsim_host`, `netsim_ping`, `netsim_set_port_vlan`, `netsim_print_hosts`, `netsim_print_host_arp`), `mac_table.h` (`mac_table_print`), `vlan.h` (`vlan_print`, `vlan_get_port`), `router.h` (`router_print_routes`), `switch_core.h` (`switch_link_is_up`), `port_hal.h` (`port_hal_force`, `port_hal_read_raw`, `port_hal_describe`, `port_hal_poll`, `port_hal_task`), `ipv4_addr.h`, `mac_addr.h`, `config.h`, `platform.h` (`platform_getchar_nonblocking`, `platform_needs_echo`, `platform_input_closed`, `platform_millis`, `platform_sleep_ms`) and `trace.h`.
- `trace.c` uses `config.h` (`TRACE_DEFAULT_DELAY_MS`) and `platform.h` (`platform_sleep_ms`).
- From my earlier practice programs (my early practice programs, not included in this repository): the identity prompts in `NewDevice.c` used `fgets` on stdin. They now go through `console_read_line`, which is called from `main.c`, and it can time out. Nothing else is shared.

## Contents

| File | What it does |
| --- | --- |
| [console.c](console.c) | Line editor, strict number parsing, the command table, `demo`, the identity prompt |
| [trace.c](trace.c) | Narration: banner, step and detail lines, layer tags and colours, pacing |

Headers: [console.h](../../include/console.h) and [trace.h](../../include/trace.h).

[← Back to root](../../README.md)

## Sequence diagram

The user types `ping 1 3` and presses Enter. The console parses the line, the simulator runs the ping, and the trace paces the output.

```mermaid
sequenceDiagram
    participant US as user
    participant CO as console.c
    participant NS as netsim.c
    participant TR as trace.c
    US->>CO: types ping 1 3 and presses Enter
    Note over CO: editor_feed builds the line, and Enter runs it
    Note over CO: console_execute splits the words and finds the ping command
    CO->>NS: netsim_ping from port 1 to the address of port 3
    NS->>TR: trace_banner for the ping
    NS->>TR: trace_step lines as the frames move
    TR-->>NS: pause of 350 ms in 5 ms slices
    NS->>TR: trace_step result ping succeeded or got NO reply
    NS-->>CO: true or false
    CO-->>US: blank line, then the next prompt
```
