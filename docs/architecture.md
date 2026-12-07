[← Back to docs](README.md) · [← Back to root](../README.md)

# Architecture

For someone about to change the code. Read [networking-walkthrough.md](networking-walkthrough.md) first if you want to see what the program does; this document is about how it is put together. The exact contract of each module is in its header in [include](../include/README.md).

## 1. Layers and dependency directions

Modules are layered, and calls only go downward. The arrows below mean "calls / includes".

```mermaid
flowchart TD
    main[main.c: event loop and plug-in story]
    console[console: commands and prompts]
    netsim[netsim: the wire, frame queue, orchestration]
    host[host: simulated end device]
    router[router: Layer 3]
    arp[arp_cache]
    router --> arp
    switchcore[switch_core: learn, flood, forward, filter]
    mactable[mac_table: hash table]
    vlan[vlan: access-port membership]
    device[device: name to MAC]
    frame[frame, mac_addr, ipv4_addr, net_types]
    trace[trace: narration and pacing]
    hal[port_hal: pico or host]
    plat[platform: pico or host]
    config[config.h: tunable numbers]

    main --> console
    main --> netsim
    main --> device
    main --> hal
    console --> netsim
    console --> hal
    console --> mactable
    console --> vlan
    console --> router
    netsim --> host
    netsim --> router
    netsim --> switchcore
    host --> frame
    router --> mactable
    router --> vlan
    switchcore --> mactable
    switchcore --> vlan
    device --> trace
    host --> arp
    mactable --> trace
    switchcore --> trace
    host --> trace
    router --> trace
    trace --> plat
    hal --> plat
```

Rules that keep it clean:

- The switch (`switch_core`) knows nothing about hosts or the router. It delivers frames through a callback; `netsim` installs the callback and hands the frame to `host_receive` or `router_receive`. (Note that `router` also calls into `mac_table` and `vlan` to install its static entry and VLAN membership, as documented in `include/router.h`.)
- Hosts and the router know nothing about the switch either: they only *enqueue* frames through a transmit callback, and `netsim` feeds the queue to the switch.
- `console` never knows about `main.c`: the plug-in story is registered as an event handler (`console_set_event_handler`), so a typed `plug 1` and a real LED take the same path.
- Everything that prints narration goes through `trace`, never straight to `printf`. (The table printers such as `mac`, `vlan`, `arp`, `routes` do use plain `printf`, so they show even when narration is off.)
- Every number that more than one module shares is in `include/config.h`.

Source layout mirrors the layers: `src/net` (address and frame helpers), `src/device`, `src/l2`, `src/l3`, `src/sim` (hosts and netsim), `src/hal` (platform and port HAL), `src/ui` (console and trace), plus `src/main.c`.

## 2. The main loop and the event flow

`main()` initialises the platform, the port HAL and the network model, wires the callbacks, prints the banner, and then loops forever without ever blocking. Each pass first asks `platform_terminal_connected()`. With no terminal attached it only runs `port_hal_task` and `netsim_tick`, leaving plug events queued in the HAL (otherwise the story would print to nowhere and the identity prompt would wait out its timeout). When a terminal appears after start-up, the loop discards any half-typed line, reprints the banner and the `ports` table, and shows the prompt; only then are queued events handled:

```text
port_hal_task()      sample the LEDs, debounce, queue link events
drain_events()       handle each queued port event (plug / unplug story)
console_poll()       read typed characters, run a command when Enter arrives
netsim_tick(now)     age the MAC table
platform_sleep_ms(1)
```

There are no threads or interrupts, so nothing can run at the same time and no two pieces of code ever fight over the MAC table. Scripted runs on the host stop when stdin reaches end of file and no events are left (the host is always "connected").

The console's line editor also swallows escape sequences (arrow keys, Home, End, function keys) with a small state machine, so they never end up as text in the line.

The event flow for a plug-in:

1. `port_hal_task` sees a debounced change and queues a `PORT_EVENT_LINK_UP` (on the Pico from the ADC, on the host from `port_hal_force`, which the `plug` command calls).
2. `drain_events` pops it and calls `handle_port_event`. That prints the link-up lines, turns the LED on, asks for or presets the identity (`choose_identity`), and calls `netsim_port_link_up`.
3. `netsim_port_link_up` derives the MAC, configures the host, sets the link up in the switch, announces with a gratuitous ARP, runs the wire, pings the gateway and prints the summary tables.
4. After the story, `console_reprompt` asks for the prompt to be shown again. The prompt is printed on the next `console_poll`, so it appears after any narration that is still running.

The `demo` command calls the same handler through `dispatch_pending_events`, so there is only one copy of the plug-in story.

## 3. The frame queue: why queue-driven, no recursion

If a host called the switch directly, and the switch called the router, and the router replied by calling the switch again, a single ping would become a deep chain of nested calls. That is hard to read in a debugger, hard to narrate in order, and risky on a small microcontroller stack.

Instead `netsim` owns a first-in-first-out queue (`FRAME_QUEUE_SIZE`, 16 entries). Hosts and the router only *enqueue* a frame (each entry remembers where it entered: a front-panel port, or the router with its VLAN). `netsim_run` takes one frame at a time and gives it to `switch_ingress` or `switch_ingress_cpu`. The switch's delivery callback may cause replies, but those go to the back of the queue. So frames are processed strictly in order, and the call stack stays shallow. Frames are copied by value (a copy is taken before the handlers run), so a receiver can never alter the sender's frame.

Consequences you should know about:

- A full queue drops the new frame and narrates it.
- `RUN_FRAME_LIMIT` (500 in `netsim.c`) stops a run that processes too many frames, as a guard against a forwarding loop.
- When the queue drains, `netsim_run` reports pending ARP requests that never got an answer (hosts and router), which is where "ARP timeout, ping abandoned" comes from.

## 4. Narration, pacing and the idle hook

`trace_step(layer, ...)` prints one tagged line (`[L2  ]`, `[L3  ]`, ...) and then waits `trace_delay_ms` (default 350 ms) so a human can read. `trace_detail` prints an indented continuation line with no delay, and `trace_banner` prints a heading.

The wait is not one long sleep. It is spent in slices of about 5 ms through `platform_sleep_ms`, and between slices the **idle hook** runs. `main.c` registers `idle_housekeeping`, which calls `port_hal_task`. That keeps LEDs being sampled and blinking while the narration is paced, and the same hook is used while `console_read_line` waits for a name to be typed. The hook only *queues* events; handling them is the main loop's job, which keeps the story from being re-entered while it is running.

`delay 0` turns pacing off, `trace_set_enabled(false)` silences everything (used for the quiet network setup before the banner, and in tests), and `color off` removes the ANSI colour codes.

LED blinking on traffic: `netsim` calls an activity hook whenever a frame touches a port, and `main.c` points it at `port_hal_blink`.

## 5. The two platforms

One source tree, two builds, chosen at configure time by `-DSWITCHSIM_PLATFORM=pico|host`. Everything in the `switchsim_core` library is shared. Only two interfaces have two implementations:

| Interface | Pico (`src/hal/*_pico.c`) | Host (`src/hal/*_host.c`) |
| --- | --- | --- |
| `platform.h` | USB stdio, blocks until a terminal connects (`platform_terminal_connected` reports the USB serial DTR line afterwards), `sleep_ms`, time since boot, always echoes typed characters | Unbuffered stdout, `nanosleep`, reads stdin without blocking, reports end of input, echoes only when stdin is piped |
| `port_hal.h` | ADC sampling of GP26/27/28 with pull-up, debounce and hysteresis, drives the LED, real sensor readings | No sensor: ports change only through `port_hal_force`; `adc` says there is no sensor |

Other differences: the Pico build links `pico_stdlib` and `hardware_adc`, enables USB stdio and disables UART stdio, and produces a `.uf2`; the host build compiles with strict ISO C11 (`CMAKE_C_EXTENSIONS OFF`), and is the only build that defines the tests. The `-Wall -Wextra` warnings are set only on this project's targets, never on the SDK.

Keep new code portable: no Pico SDK headers outside `src/hal/*_pico.c`, no POSIX outside `src/hal/*_host.c`.

## 6. Memory model

No heap. Every table is a static array sized by a constant in `config.h`: the MAC table (31 entries), VLAN table (4), ARP caches (8 entries each, one per host and per router interface), the frame queue (16), the event ring in the HAL (8), and the host array in `netsim` (one per port). Strings are formatted into fixed buffers (trace output is limited to a few hundred characters per call). This keeps memory use deterministic on a small microcontroller and means there are no allocation failures to handle. When a table is full the code says so in the narration (for example `TABLE FULL` or `the VLAN table is full`), rather than growing.

## 7. How to add a console command

All of it lives in `src/ui/console.c`.

1. Write a handler with the signature `static bool cmd_name(int argc, char **argv)`. `argv[0]` is the command word, already lower-cased; the line is split into at most `CONSOLE_MAX_ARGS` (4) words and at most `CONSOLE_LINE_MAX` (80) characters are kept.
2. Validate the arguments with the existing helpers: `parse_port` (user-facing number 1..`SWITCH_SIZE` to a 0-based `port_id_t`), `bad_port`, `usage("name <arg>")`, `parse_on_off`. Return `true` when the command was valid and `false` after printing a one-line usage or error message. The return value is what `console_execute` reports to tests.
3. Do the work by calling the module functions (`netsim_*`, `mac_table_*`, `vlan_*`, `router_*`, `trace_*`). Do not add game rules here.
4. Add `{ "name", cmd_name }` to the `COMMANDS[]` table.
5. Add a line to the text printed by `cmd_help`, in the right group.
6. Add a test in `tests/test_console.c` that calls `console_execute("name 1")` and checks the result and any state.

If the command changes state shown in a table, remember to keep the table printers (`mac`, `ports`, ...) in sync.

## 8. Changing the number of ports or the pins

**Pins only (same number of ports).** Edit `PORT_HAL_GPIO_PINS` in `include/config.h`. The Pico HAL derives the ADC channel from the pin number, so a pin must be one the ADC can read. On this board that means **only GP26, GP27 and GP28 are usable** (ADC0, ADC1, ADC2); other pins cannot be used for the LED sensing as designed. Also update the physical pin numbers `PHYSICAL_PIN` in `src/main.c`, which are only used for the banner, and the wiring in [wiring.md](wiring.md).

**Fewer ports.** Lower `SWITCH_SIZE` in `config.h`, shorten `PORT_HAL_GPIO_PINS` and `PHYSICAL_PIN`. The console, HAL, switch and VLAN tables are sized from `SWITCH_SIZE`.

**More ports.** Because only three pins are ADC-capable, more than three ports cannot use this sensing method on the Pico as it stands. The host build has no such limit, so you can raise `SWITCH_SIZE` there for experiments, but check the places that assume three:

- `vlan_init` in `src/l2/vlan.c` assigns default VLANs to ports 0, 1 and 2 only; extra ports start as `VLAN_NONE` until you give them a VLAN, and `netsim_port_link_up` refuses a port whose VLAN has no router interface.
- `PHYSICAL_PIN` and `PORT_HAL_GPIO_PINS` need one entry per port.
- The addressing rule is `192.168.v.(11 + port)`, so ports keep unique addresses within a VLAN as long as `11 + port` stays below 255.
- The unit tests and end-to-end scripts assume three ports.

**Other constants.** `MAC_TABLE_SIZE` (keep it prime), `MAC_AGING_MS`, `VLAN_TABLE_SIZE`, `ARP_CACHE_SIZE`, `FRAME_QUEUE_SIZE`, the ADC thresholds and debounce settings are all in `config.h`; changing any of them needs a rebuild and re-flash.

## 9. How the tests are organised

- **Unit tests** live in `tests/test_*.c`, one program per module group: `test_net`, `test_device`, `test_mac_table`, `test_vlan`, `test_switch_core`, `test_l3`, `test_netsim`, `test_port_hal`, `test_console`. Each uses the tiny header-only harness in `tests/test_util.h` (`CHECK`, `CHECK_EQ_INT`, `CHECK_STR_EQ`, and `TEST_SUMMARY()` as the last statement). A failing check prints `file:line` and the expression and the test keeps going, so one run shows every failure; a non-zero exit code makes CTest report failure.
- Each unit test links the portable core library plus the host platform and host port HAL, so it exercises the real modules, including narration, which tests usually turn off with `trace_set_enabled(false)`.
- **End-to-end tests** (`e2e_session`, `e2e_prompts`) pipe a script of console commands (`tests/e2e_session.txt`, `tests/e2e_prompts.txt`) into the real `switchsim_host` binary through `tests/run_e2e.sh`, then grep the transcript for expected markers (for example `TTL 64 -> 63` and the flushed MAC after an unplug). The script name selects which checks apply. `e2e_prompts` runs with `autoname` off and answers the identity prompts from the script.
- Everything is registered in `CMakeLists.txt`: add a program name to the `SWITCHSIM_TESTS` list and create `tests/<name>.c`, then re-run the configure step (see [build-and-flash.md](build-and-flash.md)). Run all 11 with `ctest --test-dir build/host --output-on-failure`.
- Not covered by tests: anything that needs real hardware. I checked the Pico port HAL and platform by hand on my own board: boot and console, empty-slot readings, LED detection on all three ports, switched and routed pings between real LEDs, link loss when an LED is pulled out, events queued while no terminal is attached playing on connect, and the activity blink on traffic. Use the first-use check in [wiring.md](wiring.md) to repeat the sensor part on your own board.
