#ifndef PORT_HAL_H
#define PORT_HAL_H

/*
 * port_hal.h - hardware abstraction for the switch's front-panel ports.
 *
 * Layer of the network: Layer 1 (physical). "Is something plugged in?" and
 * "is the link light on?".
 *
 * Two implementations, selected at build time:
 *   port_hal_pico.c - three ADC pins (GP26/27/28 = ADC0/1/2). Per port:
 *     GPIO -> 220 ohm -> LED anode, LED cathode -> GND. Sensing: pin as ADC
 *     input with the internal pull-up on; an open slot reads near 3.3 V, an
 *     LED clamps it to its forward voltage (about 1.6-2.6 V). Lighting: the
 *     same pin driven high as a digital output; while lit, the HAL briefly
 *     returns to sense mode every so often to notice removal. A digital read
 *     cannot do this reliably (the clamp voltage lies between the logic
 *     thresholds), hence ADC.
 *   port_hal_host.c - simulated: no sensor; ports change state only through
 *     port_hal_force (the console's "plug"/"unplug" commands). Starts with
 *     every port FORCE_DOWN.
 *
 * Debouncing (PORT_HAL_DEBOUNCE_SAMPLES consecutive agreeing samples taken
 * every PORT_HAL_SAMPLE_PERIOD_MS) turns noisy readings into clean link
 * events; thresholds PORT_HAL_ADC_PRESENT_BELOW / _ABSENT_ABOVE form a
 * hysteresis band (readings in between change nothing).
 */

#include "net_types.h"

typedef enum {
    PORT_EVENT_LINK_UP,
    PORT_EVENT_LINK_DOWN
} port_event_type_t;

typedef struct {
    port_event_type_t type;
    port_id_t         port;
    uint16_t          raw;   /* ADC reading that caused it; 0 if none */
} port_event_t;

typedef enum {
    PORT_FORCE_AUTO,   /* follow the sensor (pico) / behave as down (host) */
    PORT_FORCE_UP,     /* report link up regardless of the sensor */
    PORT_FORCE_DOWN    /* report link down regardless of the sensor */
} port_force_t;

/* Resets all state and event queue; configures pins (pico). All ports start
 * "down" (no events are emitted for the initial state). */
void port_hal_init(void);

/* Call very often (every main-loop pass): sampling, debounce, blink timers.
 * Queues LINK_UP / LINK_DOWN events when a debounced state changes. Never
 * blocks. */
void port_hal_task(void);

/* Pops the oldest queued event into *out. Returns false when none. The
 * queue is a small fixed ring; on overflow the oldest events are dropped. */
bool port_hal_poll(port_event_t *out);

/* Turns a port's LED on or off (pico: drive the pin; host: no-op/bookkeeping).
 * The link-up logic calls this with true after reporting LINK_UP. */
void port_hal_set_led(port_id_t port, bool on);

/* Briefly (PORT_HAL_BLINK_MS) inverts a lit LED to show traffic. Ignored when
 * the LED is not on. Non-blocking: finished by port_hal_task. */
void port_hal_blink(port_id_t port);

/* Overrides the sensor for a port and queues the matching event if the link
 * state changes (FORCE_UP while down -> LINK_UP, FORCE_DOWN while up ->
 * LINK_DOWN, raw = 0). FORCE_AUTO returns control to the sensor (on host:
 * equivalent to FORCE_DOWN). Out-of-range port: ignored. */
void port_hal_force(port_id_t port, port_force_t mode);

/* Latest raw 12-bit ADC reading for the port. Returns false (and leaves *out
 * untouched) if the platform has no sensor (host) or port is out of range. */
bool port_hal_read_raw(port_id_t port, uint16_t *out_raw);

/* Static description such as "GP26 / ADC0" (pico) or "simulated" (host).
 * Never NULL ("?" for out-of-range ports). */
const char *port_hal_describe(port_id_t port);

#endif /* PORT_HAL_H */
