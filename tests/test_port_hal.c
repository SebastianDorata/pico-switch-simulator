/*
 * test_port_hal.c - unit tests for the host (simulated) port HAL.
 *
 * The Pico implementation needs real pins and cannot run here; these tests
 * cover the contract in port_hal.h as the simulation honours it.
 */

#include "test_util.h"

#include "config.h"
#include "port_hal.h"

static int drain(void)
{
    port_event_t e;
    int n = 0;
    while (port_hal_poll(&e)) {
        n++;
    }
    return n;
}

int main(void)
{
    port_event_t e;

    /* No events at start; ports are down. */
    port_hal_init();
    port_hal_task();
    CHECK(!port_hal_poll(&e));

    /* Force up -> exactly one LINK_UP. */
    port_hal_force(0, PORT_FORCE_UP);
    CHECK(port_hal_poll(&e));
    CHECK_EQ_INT(e.type, PORT_EVENT_LINK_UP);
    CHECK_EQ_INT(e.port, 0);
    CHECK_EQ_INT(e.raw, 0);
    CHECK(!port_hal_poll(&e));

    /* Repeat force up -> nothing. */
    port_hal_force(0, PORT_FORCE_UP);
    CHECK(!port_hal_poll(&e));

    /* Force down -> LINK_DOWN; again -> nothing. */
    port_hal_force(0, PORT_FORCE_DOWN);
    CHECK(port_hal_poll(&e));
    CHECK_EQ_INT(e.type, PORT_EVENT_LINK_DOWN);
    CHECK_EQ_INT(e.port, 0);
    port_hal_force(0, PORT_FORCE_DOWN);
    CHECK(!port_hal_poll(&e));

    /* Auto behaves as down: from up it produces LINK_DOWN, from down nothing. */
    port_hal_force(1, PORT_FORCE_UP);
    CHECK_EQ_INT(drain(), 1);
    port_hal_force(1, PORT_FORCE_AUTO);
    CHECK(port_hal_poll(&e));
    CHECK_EQ_INT(e.type, PORT_EVENT_LINK_DOWN);
    CHECK_EQ_INT(e.port, 1);
    port_hal_force(1, PORT_FORCE_AUTO);
    CHECK(!port_hal_poll(&e));

    /* Out-of-range ports are ignored everywhere. */
    port_hal_force(SWITCH_SIZE, PORT_FORCE_UP);
    port_hal_force(PORT_NONE, PORT_FORCE_UP);
    port_hal_set_led(SWITCH_SIZE, true);
    port_hal_blink(SWITCH_SIZE);
    CHECK(!port_hal_poll(&e));

    /* LED calls and the task never queue events. */
    port_hal_set_led(0, true);
    port_hal_blink(0);
    port_hal_task();
    CHECK(!port_hal_poll(&e));

    /* Overflow drops the oldest: toggle port 0 more times than the ring
     * holds; the newest events survive, in order. */
    port_hal_init();
    int toggles = PORT_HAL_EVENT_QUEUE_SIZE + 3;      /* 11: up,down,...,up */
    for (int k = 0; k < toggles; k++) {
        port_hal_force(0, (k % 2 == 0) ? PORT_FORCE_UP : PORT_FORCE_DOWN);
    }
    for (int k = toggles - PORT_HAL_EVENT_QUEUE_SIZE; k < toggles; k++) {
        CHECK(port_hal_poll(&e));
        CHECK_EQ_INT(e.type, (k % 2 == 0) ? PORT_EVENT_LINK_UP : PORT_EVENT_LINK_DOWN);
    }
    CHECK(!port_hal_poll(&e));

    /* init clears the queue and the link state. */
    port_hal_force(2, PORT_FORCE_UP);
    port_hal_init();
    CHECK(!port_hal_poll(&e));
    port_hal_force(2, PORT_FORCE_DOWN);
    CHECK(!port_hal_poll(&e));

    /* read_raw: no sensor on the host. */
    uint16_t raw = 1234;
    CHECK(!port_hal_read_raw(0, &raw));
    CHECK_EQ_INT(raw, 1234);
    CHECK(!port_hal_read_raw(SWITCH_SIZE, &raw));

    /* describe. */
    CHECK_STR_EQ(port_hal_describe(0), "simulated");
    CHECK_STR_EQ(port_hal_describe(SWITCH_SIZE - 1), "simulated");
    CHECK_STR_EQ(port_hal_describe(SWITCH_SIZE), "?");
    CHECK_STR_EQ(port_hal_describe(PORT_NONE), "?");

    TEST_SUMMARY();
}
