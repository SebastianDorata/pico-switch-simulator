/*
 * port_hal_pico.c - front-panel ports on a Raspberry Pi Pico 2 (RP2350).
 *
 * Layer of the network: Layer 1 (physical). "Is something plugged in?"
 *
 * THE CIRCUIT (one per port, GP26/27/28 = ADC0/1/2):
 *
 *     GPIO pin ---[ 220 ohm ]---|>|--- GND        (LED anode on the resistor
 *                                                  side, cathode to ground)
 *
 * The "cable" is the LED itself: pushing an LED into the breadboard slot
 * plugs it in; pulling it out unplugs it.
 *
 * Two modes share the one pin:
 *
 *   SENSE mode (LED dark): the pin is an input that drives nothing. The pad's
 *     internal pull-up (tens of kilohms) tries to pull the pin to 3.3 V.
 *       - Slot empty: nothing loads the pin, so it sits at about 3.3 V
 *         (raw ADC reading near 4095).
 *       - LED present: the pull-up pushes a few tens of microamps through the
 *         LED. A diode clamps whatever voltage it sees to its forward
 *         voltage, so the pin sits at roughly 1.5-1.8 V for a red/yellow/green
 *         LED, up to about 2.6 V for blue/white (raw about 1900-3200).
 *
 *   DRIVE mode (LED lit): the pin is a digital output driven high. About
 *     (3.3 V - 1.8 V) / 220 ohm = 7 mA flows through the LED.
 *
 * WHY AN ADC AND NOT A PLAIN DIGITAL READ? A digital input decides "1" or "0"
 * by comparing the voltage with fixed thresholds (roughly 0.8 V and 2.0 V on
 * these pads). The LED clamp voltage (1.5-2.6 V) lies right in the grey zone
 * between them, so a digital read could give either answer, and could change
 * with temperature or LED colour. The ADC measures the actual voltage, and
 * we pick our own thresholds (config.h) with plenty of margin.
 *
 * WHY THE PULL-UP? Without it an empty slot would be a floating wire: the
 * ADC would read whatever noise the pin picked up. With it, "nothing there"
 * is a definite 3.3 V and "an LED is there" is a definite clamp voltage.
 *
 * WHY IS THE DIGITAL INPUT BUFFER SWITCHED OFF? Every pad has a digital
 * receiver (the input buffer, "IE" bit). A CMOS gate held at an in-between
 * voltage has both its transistors partly on, so it draws extra current and
 * can add noise to the analog node. We keep IE cleared for the whole life of
 * the program (we never read the pin digitally). The Pico SDK's own
 * adc_gpio_init() does the same (hardware_adc/adc.h: NULL function, pulls
 * off, input enable off); we additionally want the pull-up on, so we do the
 * equivalent steps by hand.
 *
 * WHAT IF THE LED GOES IN BACKWARDS? A diode only conducts one way. Reversed,
 * it never conducts, so the pin stays at 3.3 V exactly as if the slot were
 * empty (and it would never light either). Nothing is detected; flip the LED.
 *
 * NOTICING REMOVAL WHILE LIT: with the pin driven high, an LED and an empty
 * slot are indistinguishable from the pin's point of view (the pin is just
 * at 3.3 V), so on every sampling tick we briefly release the pin back to
 * sense mode, wait PORT_HAL_SETTLE_US for the node to fall to the LED's
 * forward voltage, measure, and drive high again. The LED is dark for only
 * about 60 microseconds every 20 ms, far too short to see.
 *
 * REGISTER STATE IN EACH MODE (what the SDK calls leave behind):
 *
 *                      function  OE (dir)  out level  pull-up  IE   isolation
 *   after init/sense   SIO       0 (in)    0 or 1*    on       off  cleared
 *   drive              SIO       1 (out)   1          on       off  cleared
 *   (* the SIO output latch only matters while OE=1.)
 *
 * The pull-up is simply left on all the time: while driving high it is in
 * parallel with a 3.3 V output and does nothing, and leaving it alone means
 * the sense->drive and drive->sense switches are one register write each, so
 * there is no moment where the pin is left undefined.
 *
 * DEBOUNCING AND HYSTERESIS: contacts bounce and ADC readings jitter, so one
 * sample must never flip a link. Each reading is classified as "present"
 * (below PORT_HAL_ADC_PRESENT_BELOW), "absent" (above PORT_HAL_ADC_ABSENT_ABOVE)
 * or "in between". The gap between the two thresholds is the hysteresis band:
 * a reading that wobbles around a single threshold would otherwise flip back
 * and forth, so readings inside the band change nothing. The debounced state
 * flips only after PORT_HAL_DEBOUNCE_SAMPLES consecutive agreeing readings.
 *
 * MEMORY: all state is in one static array (no malloc): on a small MCU the
 * worst-case memory use should be known at link time, and there is no heap
 * fragmentation to worry about.
 */

#include "port_hal.h"

#include <stdio.h>

#include "config.h"
#include "platform.h"

#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "pico/time.h"

typedef struct {
    bool          led_on;       /* the caller wants the LED lit */
    bool          driven;       /* pin is currently in drive mode */
    bool          settle_next;  /* pin just left drive mode: wait before ADC */
    bool          blinking;     /* inside a blink's dark phase */
    uint32_t      blink_start_ms;
    port_force_t  force;
    bool          link_up;      /* what we have told the rest of the program */
    bool          sensed;       /* debounced sensor state (LED present) */
    uint8_t       present_run;  /* consecutive "present" classifications */
    uint8_t       absent_run;   /* consecutive "absent" classifications */
    uint16_t      raw;          /* latest 12-bit ADC reading */
} port_state_t;

static const uint8_t g_pins[SWITCH_SIZE] = PORT_HAL_GPIO_PINS;
static port_state_t  g_port[SWITCH_SIZE];

static port_event_t g_queue[PORT_HAL_EVENT_QUEUE_SIZE];
static unsigned     g_q_head;    /* index of the oldest event */
static unsigned     g_q_count;
static uint32_t     g_last_sample_ms;

/* ---- event ring ------------------------------------------------------- */

static void queue_push(port_event_type_t type, port_id_t port, uint16_t raw)
{
    if (g_q_count == PORT_HAL_EVENT_QUEUE_SIZE) {
        /* Full: forget the oldest so the newest news always gets through. */
        g_q_head = (g_q_head + 1u) % PORT_HAL_EVENT_QUEUE_SIZE;
        g_q_count--;
    }
    unsigned tail = (g_q_head + g_q_count) % PORT_HAL_EVENT_QUEUE_SIZE;
    g_queue[tail].type = type;
    g_queue[tail].port = port;
    g_queue[tail].raw  = raw;
    g_q_count++;
}

bool port_hal_poll(port_event_t *out)
{
    if (g_q_count == 0 || out == NULL) {
        return false;
    }
    *out = g_queue[g_q_head];
    g_q_head = (g_q_head + 1u) % PORT_HAL_EVENT_QUEUE_SIZE;
    g_q_count--;
    return true;
}

/* ---- pin modes -------------------------------------------------------- */

/* Sense -> drive. Order matters: set the output latch high FIRST (it has no
 * effect while OE=0, the pin keeps floating on its pull-up), then enable the
 * output driver, so the pin goes straight from "pulled up" to "driven high"
 * without a low glitch (gpio.h: gpio_put writes the SIO output latch;
 * gpio_set_dir writes the SIO output-enable). */
static void pin_drive(port_state_t *s, uint pin)
{
    gpio_put(pin, true);
    gpio_set_dir(pin, GPIO_OUT);
    s->driven = true;
}

/* Drive -> sense. Just release the output driver (OE=0). The pull-up is
 * still on, the input buffer is still off, the function is still SIO: the
 * pad is now high impedance and the ADC sees whatever the pull-up and the
 * LED make of it. */
static void pin_sense(port_state_t *s, uint pin)
{
    gpio_set_dir(pin, GPIO_IN);
    s->driven      = false;
    s->settle_next = true;     /* node still has to fall to the LED's Vf */
}

/* Takes one ADC reading of a port and leaves the pin as it found it
 * (driven if it was driven). The only place the HAL waits. */
static uint16_t sample_port(port_id_t i)
{
    port_state_t *s   = &g_port[i];
    uint          pin = g_pins[i];
    bool          was_driven = s->driven;

    if (was_driven) {
        pin_sense(s, pin);
    }
    if (s->settle_next) {
        /* The pin just left drive mode (this tick, or a blink began a moment
         * ago): give the node time to fall from 3.3 V to the LED's forward
         * voltage before measuring. */
        busy_wait_us(PORT_HAL_SETTLE_US);
        s->settle_next = false;
    }

    adc_select_input(pin - ADC_BASE_PIN);
    /* The ADC's sampling capacitor has just been connected to this pin
     * through a possibly high source impedance (the pull-up, about tens of
     * kilohms, when the slot is empty). Throw away the first conversion so
     * the second one starts from a charged capacitor. */
    (void)adc_read();
    s->raw = adc_read();

    if (was_driven) {
        pin_drive(s, pin);
    }
    return s->raw;
}

/* ---- init ------------------------------------------------------------- */

/* Configures one pin as described in the header comment. Steps:
 *  1. gpio_init(): direction input, output latch 0, function SIO. Inside,
 *     gpio_set_function() also sets the pad's input-enable bit and CLEARS the
 *     RP2350 pad isolation bit (gpio.c), which must be clear for the pad to
 *     be connected to the ADC and to the SIO output driver.
 *  2. gpio_set_input_enabled(false): switch the digital receiver off again.
 *  3. gpio_pull_up(): the sense current source.
 *  4. 8 mA drive strength: the LED needs about 7 mA; the default 4 mA setting
 *     would let the pin voltage sag and the LED glow dimmer. */
static void pin_configure(uint pin)
{
    gpio_init(pin);
    gpio_set_input_enabled(pin, false);
    gpio_pull_up(pin);
    gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_8MA);
}

void port_hal_init(void)
{
    g_q_head  = 0;
    g_q_count = 0;

    adc_init();   /* resets the ADC block, turns it on, waits until ready */

    for (port_id_t i = 0; i < SWITCH_SIZE; i++) {
        port_state_t *s = &g_port[i];
        *s = (port_state_t){ .force = PORT_FORCE_AUTO };
        pin_configure(g_pins[i]);
        s->settle_next = true;   /* the pull-up has only just been enabled */
    }

    /* One reading per port so port_hal_read_raw has something sensible
     * before the first sampling tick. It does not touch the debounce
     * counters: a port starts "down" and must earn its LINK_UP. */
    for (port_id_t i = 0; i < SWITCH_SIZE; i++) {
        (void)sample_port(i);
    }
    g_last_sample_ms = platform_millis();
}

/* ---- sampling and debounce -------------------------------------------- */

static void report(port_id_t i, bool up, uint16_t raw)
{
    port_state_t *s = &g_port[i];
    if (s->link_up != up) {
        s->link_up = up;
        queue_push(up ? PORT_EVENT_LINK_UP : PORT_EVENT_LINK_DOWN, i, raw);
    }
}

/* Feeds one reading into the debounce counters. */
static void debounce(port_id_t i, uint16_t raw)
{
    port_state_t *s = &g_port[i];

    if (raw < PORT_HAL_ADC_PRESENT_BELOW) {            /* clamped: LED there */
        s->absent_run = 0;
        if (!s->sensed && ++s->present_run >= PORT_HAL_DEBOUNCE_SAMPLES) {
            s->sensed      = true;
            s->present_run = 0;
            if (s->force == PORT_FORCE_AUTO) {
                report(i, true, raw);
            }
        }
    } else if (raw > PORT_HAL_ADC_ABSENT_ABOVE) {      /* near 3.3 V: empty */
        s->present_run = 0;
        if (s->sensed && ++s->absent_run >= PORT_HAL_DEBOUNCE_SAMPLES) {
            s->sensed     = false;
            s->absent_run = 0;
            if (s->force == PORT_FORCE_AUTO) {
                report(i, false, raw);
            }
        }
    }
    /* else: inside the hysteresis band, no vote either way. */
}

void port_hal_task(void)
{
    uint32_t now = platform_millis();

    /* Finish blinks: relight after the dark phase. */
    for (port_id_t i = 0; i < SWITCH_SIZE; i++) {
        port_state_t *s = &g_port[i];
        if (s->blinking && (uint32_t)(now - s->blink_start_ms) >= PORT_HAL_BLINK_MS) {
            s->blinking = false;
            if (s->led_on) {
                pin_drive(s, g_pins[i]);
            }
        }
    }

    /* Sample. Unsigned subtraction keeps this correct across the 32-bit
     * millisecond wrap. During a blink the pin is already in sense mode, so
     * sample_port just measures it (no extra dark time). */
    if ((uint32_t)(now - g_last_sample_ms) >= PORT_HAL_SAMPLE_PERIOD_MS) {
        g_last_sample_ms = now;
        for (port_id_t i = 0; i < SWITCH_SIZE; i++) {
            debounce(i, sample_port(i));
        }
    }
}

/* ---- LED -------------------------------------------------------------- */

void port_hal_set_led(port_id_t port, bool on)
{
    if (port >= SWITCH_SIZE) {
        return;
    }
    port_state_t *s = &g_port[port];
    s->led_on   = on;
    s->blinking = false;      /* an explicit command overrides a blink */
    if (on && !s->driven) {
        pin_drive(s, g_pins[port]);
    } else if (!on && s->driven) {
        pin_sense(s, g_pins[port]);
    }
}

void port_hal_blink(port_id_t port)
{
    if (port >= SWITCH_SIZE) {
        return;
    }
    port_state_t *s = &g_port[port];
    if (!s->led_on || s->blinking) {
        return;
    }
    pin_sense(s, g_pins[port]);        /* dark; the task relights it */
    s->blinking       = true;
    s->blink_start_ms = platform_millis();
}

/* ---- overrides and queries -------------------------------------------- */

void port_hal_force(port_id_t port, port_force_t mode)
{
    if (port >= SWITCH_SIZE) {
        return;
    }
    port_state_t *s = &g_port[port];
    s->force = mode;

    if (mode == PORT_FORCE_UP) {
        report(port, true, 0);
    } else if (mode == PORT_FORCE_DOWN) {
        report(port, false, 0);
    } else {
        /* Back to the sensor, with a clean slate: pretend the sensor agrees
         * with what we last reported and restart the counters. If reality
         * differs (forced up, no LED), the normal debounce then produces the
         * corrective event after PORT_HAL_DEBOUNCE_SAMPLES samples, instead
         * of a stale counter flipping the state at once. */
        s->sensed      = s->link_up;
        s->present_run = 0;
        s->absent_run  = 0;
    }
}

bool port_hal_read_raw(port_id_t port, uint16_t *out_raw)
{
    if (port >= SWITCH_SIZE || out_raw == NULL) {
        return false;
    }
    *out_raw = g_port[port].raw;
    return true;
}

const char *port_hal_describe(port_id_t port)
{
    /* Built on demand from the pin table; one small buffer per port so two
     * results can be alive at once. */
    static char text[SWITCH_SIZE][16];
    if (port >= SWITCH_SIZE) {
        return "?";
    }
    snprintf(text[port], sizeof text[port], "GP%u / ADC%u",
             (unsigned)g_pins[port], (unsigned)(g_pins[port] - ADC_BASE_PIN));
    return text[port];
}
