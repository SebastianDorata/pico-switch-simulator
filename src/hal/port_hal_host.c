/*
 * port_hal_host.c - simulated front-panel ports for the native build.
 *
 * Layer of the network: Layer 1 (physical), but with nothing physical: there
 * is no LED and no ADC, so a "cable" is plugged or unplugged only when the
 * console calls port_hal_force (the "plug" / "unplug" commands). Every port
 * starts forced DOWN, and FORCE_AUTO means "follow the sensor", which here
 * does not exist, so it behaves exactly like DOWN.
 *
 * On the Pico the real HAL watches an LED through an ADC; see
 * port_hal_pico.c for the electronics, the debouncing and the hysteresis.
 * Nothing of that is needed here because a simulated cable never bounces.
 *
 * MEMORY: all state is in one static array (no malloc): on a small MCU the
 * worst-case memory use should be known at link time, and this file keeps the
 * same shape as the real one so the two stay easy to compare.
 */

#include "port_hal.h"

#include "config.h"
#include "platform.h"

typedef struct {
    bool     led_on;
    bool     blinking;
    uint32_t blink_start_ms;
    bool     link_up;           /* what we have told the rest of the program */
} port_state_t;

static port_state_t g_port[SWITCH_SIZE];

static port_event_t g_queue[PORT_HAL_EVENT_QUEUE_SIZE];
static unsigned     g_q_head;   /* index of the oldest event */
static unsigned     g_q_count;

static void queue_push(port_event_type_t type, port_id_t port)
{
    if (g_q_count == PORT_HAL_EVENT_QUEUE_SIZE) {
        /* Full: forget the oldest so the newest news always gets through. */
        g_q_head = (g_q_head + 1u) % PORT_HAL_EVENT_QUEUE_SIZE;
        g_q_count--;
    }
    unsigned tail = (g_q_head + g_q_count) % PORT_HAL_EVENT_QUEUE_SIZE;
    g_queue[tail].type = type;
    g_queue[tail].port = port;
    g_queue[tail].raw  = 0;     /* no sensor, so no reading */
    g_q_count++;
}

void port_hal_init(void)
{
    g_q_head  = 0;
    g_q_count = 0;
    for (port_id_t i = 0; i < SWITCH_SIZE; i++) {
        g_port[i] = (port_state_t){ .link_up = false };
    }
}

void port_hal_task(void)
{
    /* The only timed thing to finish is a blink; with no real LED it is
     * bookkeeping that mirrors the Pico implementation. */
    uint32_t now = platform_millis();
    for (port_id_t i = 0; i < SWITCH_SIZE; i++) {
        port_state_t *s = &g_port[i];
        if (s->blinking && (uint32_t)(now - s->blink_start_ms) >= PORT_HAL_BLINK_MS) {
            s->blinking = false;
        }
    }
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

void port_hal_set_led(port_id_t port, bool on)
{
    if (port >= SWITCH_SIZE) {
        return;
    }
    g_port[port].led_on   = on;
    g_port[port].blinking = false;
}

void port_hal_blink(port_id_t port)
{
    if (port >= SWITCH_SIZE) {
        return;
    }
    port_state_t *s = &g_port[port];
    if (s->led_on && !s->blinking) {
        s->blinking       = true;
        s->blink_start_ms = platform_millis();
    }
}

void port_hal_force(port_id_t port, port_force_t mode)
{
    if (port >= SWITCH_SIZE) {
        return;
    }
    /* UP is the only mode that means "link up"; AUTO has no sensor to follow
     * and so counts as DOWN. */
    bool up = (mode == PORT_FORCE_UP);
    port_state_t *s = &g_port[port];
    if (s->link_up != up) {
        s->link_up = up;
        queue_push(up ? PORT_EVENT_LINK_UP : PORT_EVENT_LINK_DOWN, port);
    }
}

bool port_hal_read_raw(port_id_t port, uint16_t *out_raw)
{
    (void)port;
    (void)out_raw;      /* no sensor on the host */
    return false;
}

const char *port_hal_describe(port_id_t port)
{
    return port < SWITCH_SIZE ? "simulated" : "?";
}
