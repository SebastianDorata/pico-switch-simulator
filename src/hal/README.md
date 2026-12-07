[← Back to root](../../README.md)

# hal

## Behaviour

HAL means hardware abstraction layer. This folder is the only place that knows whether the program runs on a Raspberry Pi Pico 2 or on macOS. Two kinds of file exist, and each build uses one of each:

| Build | Port file | Platform file |
| --- | --- | --- |
| Pico 2 firmware | [`port_hal_pico.c`](port_hal_pico.c) | [`platform_pico.c`](platform_pico.c) |
| Host (macOS) and tests | [`port_hal_host.c`](port_hal_host.c) | [`platform_host.c`](platform_host.c) |

**Port files** (`port_hal.h`) answer "is something plugged in?" and "is the link light on?":

- On the Pico, each of the three ports is a GPIO pin (GP26, GP27, GP28) connected through a 220 ohm resistor to an LED. The pin is read with the ADC. An empty slot reads near 3.3 V, and an LED pulls the pin down to its forward voltage. Readings below 3500 mean "LED present" and readings above 3650 mean "empty". The gap between them is a hysteresis band where nothing changes. A state change needs 5 agreeing samples taken every 20 ms, which filters contact bounce. While an LED is lit, the pin is briefly switched back to sensing on each sample to notice removal. Wiring is in [`docs/wiring.md`](../../docs/wiring.md).
- On the host there is no sensor. A port changes state only when `port_hal_force` is called, which is what the console's `plug` and `unplug` commands do. Every port starts down.
- Both builds queue link events (up or down) in a small ring of 8 entries. `port_hal_poll` takes them out, and `main.c` handles them.

**Platform files** (`platform.h`) provide the clock (`platform_millis`), sleeping, non-blocking character input and the echo rule:

- On the Pico, `platform_init` waits for a USB terminal to connect, then sleeps 500 ms. `platform_terminal_connected` wraps `stdio_usb_connected()`, which is the USB serial DTR line: true while a program has the port open. The main loop uses it to greet terminals that connect later. On the host it is always true. Input is `getchar_timeout_us(0)`, and the console always echoes because a serial terminal does not.
- On the host, the clock is `clock_gettime` and input is `poll` on stdin. The console echoes only when stdin is not a terminal, so a piped script looks like a typed session. End of input is reported by `platform_input_closed`, which is how scripted runs finish.

## Responsibilities

What this folder owns:

- Pin modes, ADC reads, the LED, blinking, debouncing and hysteresis (Pico).
- Simulated plugging and unplugging (host).
- Time, sleep and non-blocking input for each platform.

What does **not** belong here:

- Deciding what a link event means. That is in [`main.c`](../main.c) and [`sim/netsim.c`](../sim/netsim.c).
- Parsing the commands that force a port up or down. That is in [`ui/console.c`](../ui/console.c).
- Narration. The HAL does not call `trace_step`. The steps that the user reads ("link UP", "link light switched on") are printed by `main.c`.

## Code reused

- `port_hal.h` defines the event types and the functions both port files implement.
- `platform.h` is implemented by both platform files.
- `config.h` supplies the PORT_HAL numbers (thresholds, sample period, debounce count, blink time, queue size) and `PORT_HAL_GPIO_PINS`. Only the Pico file uses the thresholds and the pin list.
- `net_types.h` supplies `port_id_t`.
- The Pico files use the Pico SDK: `hardware/adc.h`, `hardware/gpio.h`, `pico/time.h`, `pico/stdlib.h` and `pico/stdio_usb.h`.
- No code comes from my earlier practice programs.

## Contents

| File | What it does |
| --- | --- |
| [platform_host.c](platform_host.c) | Host clock, sleep, stdin polling, echo rule, end of input |
| [platform_pico.c](platform_pico.c) | Pico start-up, USB wait, terminal-connected check, clock, non-blocking input |
| [port_hal_host.c](port_hal_host.c) | Simulated ports: link state set by `port_hal_force`, queued events |
| [port_hal_pico.c](port_hal_pico.c) | ADC sensing, LED drive, blink, debounce, hysteresis, removal check while lit |

Headers: [port_hal.h](../../include/port_hal.h) and [platform.h](../../include/platform.h).

[← Back to root](../../README.md)

## Sequence diagram

One sampling tick on the Pico. The HAL samples the pin, debounces the reading, and queues a link-up event that the main loop picks up on its next pass.

```mermaid
sequenceDiagram
    participant MN as main loop
    participant PH as port_hal_pico.c
    participant PN as GPIO and ADC
    participant EQ as event ring
    MN->>PH: port_hal_task, sample time reached
    PH->>PN: pin_sense if the LED is lit, then wait the settle time
    PN-->>PH: ADC reading, first conversion thrown away
    PH->>PH: debounce counts the agreeing readings
    Note over PH: 5 agreeing present samples flip the state
    PH->>EQ: queue LINK_UP with the raw reading
    MN->>EQ: port_hal_poll takes the oldest event
    EQ-->>MN: LINK_UP for port 1
    MN->>PH: port_hal_set_led on, pin driven high
    PH->>PN: gpio_put and gpio_set_dir drive the pin
```

Note: the diagram is the Pico path. On the host, `port_hal_force` queues the same event type directly and no pin is read.
