/*
 * main.c - start-up, the event loop, and the plug-in story's front half.
 *
 * Everything the program does happens inside one endless loop that never
 * blocks (an "event loop", also called a "super loop" in embedded work):
 *
 *     sample the LEDs  ->  handle plug / unplug events  ->  read the keyboard
 *     ->  age the MAC table  ->  rest 1 ms  ->  repeat
 *
 * Why not threads or interrupts? The Pico has plenty of power for this, and a
 * single loop is easy to reason about: nothing can run "at the same time", so
 * no two pieces of code ever fight over the MAC table.
 *
 * handle_port_event() is where hardware meets networking. It is the ONE place
 * that turns "a link came up" into the story; the console's `demo` command
 * calls it too (through console_set_event_handler), so a real LED and a typed
 * `plug 1` take exactly the same path.
 */

#include "config.h"
#include "console.h"
#include "device.h"
#include "netsim.h"
#include "platform.h"
#include "port_hal.h"
#include "trace.h"

#include <stdio.h>

/* Physical header pins of the three sense GPIOs (Pico 2 pin-out), for the
 * banner. Port 1 = GP26, port 2 = GP27, port 3 = GP28. */
static const unsigned PHYSICAL_PIN[SWITCH_SIZE] = { 31, 32, 34 };
static const unsigned GPIO_PIN[SWITCH_SIZE]     = PORT_HAL_GPIO_PINS;

/* Which preset identity is offered next. Each plug-in advances it, so three
 * devices in a row get three different default names. */
static unsigned g_next_preset;

/* Runs while narration is pacing or a prompt is waiting. Keeps the LEDs
 * blinking and keeps plug events being detected, so waiting never freezes the
 * hardware. It only QUEUES events; handling them is the main loop's job. */
static void idle_housekeeping(void)
{
    port_hal_task();
}

/* netsim calls this whenever a frame touches a port: flash that port's LED. */
static void on_wire_activity(port_id_t port)
{
    port_hal_blink(port);
}

/* Asks for (or presets) the identity of the device that just appeared and
 * fills *out. Empty input, a timeout or end of input all mean "use the
 * default". */
static void choose_identity(port_id_t port, DeviceName *out)
{
    const DeviceName *preset = device_preset(g_next_preset++);
    char manufacturer[sizeof out->manufacturer];
    char product[sizeof out->productName];
    char prompt[96];

    if (console_autoname()) {
        trace_step(TRACE_DEV, "port %u: who is this device? autoname is on, so it is the preset %s %s",
                   (unsigned)port + 1u, preset->manufacturer, preset->productName);
        device_name_set(out, preset->manufacturer, preset->productName);
        return;
    }

    trace_step(TRACE_DEV, "port %u: who is this device? It needs a name before it can have a "
               "MAC address", (unsigned)port + 1u);
    trace_detail("press Enter to accept the [default], or wait %u s",
                 (unsigned)(DEVICE_PROMPT_TIMEOUT_MS / 1000u));

    snprintf(prompt, sizeof prompt, "  Manufacturer [%s]: ", preset->manufacturer);
    if (!console_read_line(prompt, manufacturer, sizeof manufacturer,
                           DEVICE_PROMPT_TIMEOUT_MS) || manufacturer[0] == '\0') {
        snprintf(manufacturer, sizeof manufacturer, "%s", preset->manufacturer);
    }
    snprintf(prompt, sizeof prompt, "  Product      [%s]: ", preset->productName);
    if (!console_read_line(prompt, product, sizeof product,
                           DEVICE_PROMPT_TIMEOUT_MS) || product[0] == '\0') {
        snprintf(product, sizeof product, "%s", preset->productName);
    }
    device_name_set(out, manufacturer, product);
}

static void handle_link_up(const port_event_t *ev)
{
    port_id_t p = ev->port;
    unsigned n = (unsigned)p + 1u;
    DeviceName name;

    trace_banner("Port %u: link detected", n);
    trace_step(TRACE_PHY, "port %u: link UP (%s)", n, port_hal_describe(p));
    if (ev->raw != 0) {
        char volts[CONSOLE_VOLTS_LEN];
        trace_detail("sensor reading: %u of 4095 = %s", (unsigned)ev->raw,
                     console_volts(ev->raw, volts));
        trace_detail("the LED clamps the pin to its forward voltage; an empty slot reads about 3.3 V");
    }
    port_hal_set_led(p, true);
    trace_step(TRACE_PHY, "link light for port %u switched on", n);

    choose_identity(p, &name);
    netsim_port_link_up(p, &name);   /* the rest of the story: MAC, IP, ARP, learning... */
}

static void handle_link_down(const port_event_t *ev)
{
    port_id_t p = ev->port;
    unsigned n = (unsigned)p + 1u;

    trace_banner("Port %u: link lost", n);
    trace_step(TRACE_PHY, "port %u: link DOWN", n);
    port_hal_set_led(p, false);
    trace_step(TRACE_PHY, "link light for port %u switched off", n);
    netsim_port_link_down(p);        /* narrates (and copes) if nothing was attached */
}

static void handle_port_event(const port_event_t *ev)
{
    if (ev->type == PORT_EVENT_LINK_UP) {
        handle_link_up(ev);
    } else {
        handle_link_down(ev);
    }
    printf("\n");                      /* a blank line, then the prompt again */
    console_reprompt();
}

/* Handles every queued event. Returns how many there were. */
static unsigned drain_events(void)
{
    port_event_t ev;
    unsigned n = 0;
    while (port_hal_poll(&ev)) {
        handle_port_event(&ev);
        n++;
    }
    return n;
}

static void print_banner(void)
{
    uint16_t raw;
    bool real_sensor = port_hal_read_raw(0, &raw);

    printf("\n=======================================================\n"
           "  Pico Switch Simulator\n"
           "  watch MAC addresses, switching, VLANs and routing\n"
           "=======================================================\n\n");
    if (real_sensor) {
        printf("Wiring (one LED per port):\n");
        for (unsigned p = 0; p < SWITCH_SIZE; p++) {
            printf("  Port %u = GP%u (physical pin %u)\n", p + 1u,
                   GPIO_PIN[p], PHYSICAL_PIN[p]);
        }
        printf("  each pin -> 220 ohm resistor -> LED long leg (anode)\n"
               "  LED short leg -> GND (for example pin 38, or AGND pin 33)\n\n"
               "Plug an LED into a port slot, or type 'help'.\n\n");
    } else {
        printf("This is the host build: the ports are simulated, there is no LED.\n"
               "Use 'plug <port>' to connect a device (for example 'plug 1'), or type 'help'.\n\n");
    }
}

int main(void)
{
    platform_init();

    trace_set_enabled(true);
    trace_set_color(true);
    trace_set_delay_ms(TRACE_DEFAULT_DELAY_MS);

    port_hal_init();
    /* netsim_init narrates how the router creates its first VLAN interfaces.
     * That is interesting, but before the banner it is just noise: keep it
     * quiet here ('vlans', 'routes' and 'mac' show the result any time). */
    trace_set_enabled(false);
    netsim_init();
    trace_set_enabled(true);

    trace_set_idle_hook(idle_housekeeping);
    console_set_idle_hook(idle_housekeeping);
    netsim_set_activity_hook(on_wire_activity);
    console_set_event_handler(handle_port_event);

    print_banner();
    console_init();

    /* platform_init has already waited for the first terminal, so we start
     * out connected. */
    bool terminal_was_connected = true;

    for (;;) {
        bool connected = platform_terminal_connected();

        port_hal_task();    /* sampling and debounce never stop */

        if (!connected) {
            /* Nobody is watching. Leave plug events QUEUED in the HAL instead
             * of handling them: the whole point is to watch the story, and
             * handling it now would print it to nowhere and then sit in the
             * identity prompt until its timeout. The honest consequence: an LED
             * plugged in while no terminal is attached does not light until a
             * terminal attaches (the same as at boot, where platform_init
             * waits for the terminal). The HAL queue holds only
             * PORT_HAL_EVENT_QUEUE_SIZE (8) events and drops the oldest. */
            terminal_was_connected = false;
            netsim_tick(platform_millis());
            platform_sleep_ms(1);
            continue;
        }

        if (!terminal_was_connected) {
            /* A terminal opened the port after we were already running (for
             * example `screen` started later). It missed the banner, so greet
             * it like a first connection and show where things stand. */
            terminal_was_connected = true;
            platform_sleep_ms(300);        /* let the host side settle, as at boot */
            console_discard_line();        /* leftovers of the previous terminal */
            print_banner();
            console_execute("ports");      /* the current state, same code as the command */
            console_reprompt();
        }

        unsigned handled = drain_events();

        /* Scripted runs: once stdin has ended and nothing is left to handle,
         * we are done. (A USB terminal never reaches end-of-input.) */
        if (platform_input_closed() && handled == 0) {
            printf("\n(end of input)\n");
            break;
        }

        console_poll();
        netsim_tick(platform_millis());
        platform_sleep_ms(1);
    }
    return 0;
}
