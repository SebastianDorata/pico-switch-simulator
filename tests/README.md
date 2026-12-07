[← Back to root](../README.md)

# tests

## Behaviour

The tests run on macOS (the `host` platform) and check the portable core without any hardware. There are two kinds:

- **Unit tests**: nine small C programs, one per area. Each prints a line for every failed check and exits non-zero if anything failed. They use the tiny harness in [`test_util.h`](test_util.h), which provides `CHECK`, `CHECK_EQ_INT`, `CHECK_STR_EQ` and `TEST_SUMMARY`.
- **End-to-end sessions**: [`run_e2e.sh`](run_e2e.sh) pipes a script of console commands into the real `switchsim_host` program and checks the transcript for the lines that must appear. Two scripts are used, and the checks depend on the script's file name.

Each unit test links the portable core (`switchsim_core`) with `platform_host.c` and `port_hal_host.c`, so the simulated ports and the host clock are used. The Pico-only files are not built here, so the hardware path is not covered by these tests.

## Responsibilities

What this folder owns:

- Tests for every module in `src/`, in the same areas as the folders.
- The end-to-end scripts and the checks on their output.

What does **not** belong here:

- Code that runs on the device. The tests never link the Pico files.
- Hardware checks. A real LED cannot be tested here, so `test_port_hal.c` checks the contract that the simulated HAL follows.

## Running the tests

From the project root:

```sh
cmake -S . -B build/host -DSWITCHSIM_PLATFORM=host && cmake --build build/host && ctest --test-dir build/host --output-on-failure
```

- The `-DSWITCHSIM_PLATFORM=host` flag is required. The default is `pico`, which builds the firmware and not the tests.
- `build/` is ignored by git, so the build output can be deleted at any time.
- `ctest` runs 11 tests: the nine unit tests and the two end-to-end sessions.

## Code reused

- Every test includes headers from [`include/`](../include/README.md).
- Every test is compiled with `platform_host.c` and `port_hal_host.c` from [`src/hal/`](../src/hal/README.md).
- `test_util.h` is the only helper. I wrote it for this project.
- No code comes from my earlier practice programs.

## Contents

| File | What it covers |
| --- | --- |
| [test_util.h](test_util.h) | The check macros and the summary line used by every test |
| [test_net.c](test_net.c) | MAC and IPv4 parsing, formatting, classification, subnets, frame builders and `frame_describe` |
| [test_device.c](test_device.c) | Name building, hex form (including the small-buffer case), FNV-1a hash, MAC derivation, presets |
| [test_mac_table.c](test_mac_table.c) | Learning, lookup, refresh and move, the hash spread, static entries, table full, flush, aging, and deletion inside a probe cluster |
| [test_vlan.c](test_vlan.c) | VLAN defaults, creation and naming, moving ports, invalid ids, CPU membership, and reset |
| [test_switch_core.c](test_switch_core.c) | Flooding inside a VLAN, unknown unicast, filtering, link down, unknown VLAN, port moves, aging tick, and a NULL deliver callback |
| [test_l3.c](test_l3.c) | ARP cache eviction, router SVIs, ARP and echo to the router, routing and TTL, held packets, host behaviour and host ping |
| [test_netsim.c](test_netsim.c) | Plug-in addressing, pings (same VLAN, routed, unanswered, no route), unplug, identical names, VLAN moves, the activity hook, and re-initialising |
| [test_port_hal.c](test_port_hal.c) | Simulated HAL: events on force, repeated force, AUTO, out-of-range ports, queue overflow, reads and describe |
| [test_console.c](test_console.c) | Console commands through `console_execute`: parsing errors, plug, unplug, auto, VLAN, ping, settings, `demo`, escape sequences in the line editor (before, inside, after, split across feeds, over-long), and voltage formatting |
| [e2e_session.txt](e2e_session.txt) | The console script for the main session: three devices, pings, a VLAN move, an unplug, the MAC table |
| [e2e_prompts.txt](e2e_prompts.txt) | The console script for the identity prompts: one custom name, then an accepted default |
| [run_e2e.sh](run_e2e.sh) | Runs the program on a script and checks the transcript |

### What the two end-to-end sessions check

`run_e2e.sh` chooses its checks by the script's file name. It fails unless the program exits with status 0 and every expected line is present.

- **e2e_session.txt** (`autoname on`, three devices plugged in):
  - three ports report `link UP (simulated)`,
  - ping `1 2` (same VLAN) and ping `1 3` (routed) succeed, and `1 192.168.10.99` gets no reply,
  - the flood lines show that a VLAN 10 flood leaves port 3 out (`VLAN 20 is a different broadcast domain`), and a VLAN 20 flood leaves port 1 out,
  - the routed ping shows `TTL 64 -> 63`,
  - after `vlan 2 20`, port 2 moves to VLAN 20 and the ping `2 3` succeeds,
  - `unplug 1` flushes one learned entry and switches the link light off,
  - a line with raw arrow-key escape bytes around `ports` still runs `ports` and is never reported as an unknown command,
  - the last `mac` table no longer has the unplugged MAC, and still has the other two.
- **e2e_prompts.txt** (`autoname off`):
  - the manufacturer prompt accepts `Acme`, the product `Widget 9000`, and the device name is `Acme Widget 9000`,
  - port 2 answers both prompts with Enter, so the preset `Dell Latitude 7440` is used,
  - the `Attached hosts` table is printed.

[← Back to root](../README.md)

## Sequence diagram

What `ctest` does for each end-to-end session: it starts the script, the program runs on the script's commands, and the checks run over the saved transcript.

```mermaid
sequenceDiagram
    participant CT as ctest
    participant SC as run_e2e.sh
    participant PG as switchsim_host
    participant TS as transcript file
    CT->>SC: run with the binary and e2e_session.txt
    SC->>PG: run with the script on stdin
    PG-->>TS: narration and tables written to the file
    PG-->>SC: exit status
    SC->>TS: check each expected line is present
    TS-->>SC: found or missing
    SC->>TS: check the final MAC table has no unplugged MAC
    SC-->>CT: E2E OK, or exit 1 with the last 60 lines
```
