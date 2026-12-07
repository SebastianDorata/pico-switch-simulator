/* test_console.c - console commands, driven through console_execute (no stdin). */
#include "test_util.h"

#include "config.h"
#include "console.h"
#include "device.h"
#include "ipv4_addr.h"
#include "netsim.h"
#include "port_hal.h"
#include "trace.h"
#include "vlan.h"

/* Stand-in for main.c's event handler: same job, minus the LEDs and prompts. */
static unsigned g_handled;
static void test_handler(const port_event_t *ev)
{
    static unsigned preset;
    g_handled++;
    if (ev->type == PORT_EVENT_LINK_UP) {
        netsim_port_link_up(ev->port, device_preset(preset++));
    } else {
        netsim_port_link_down(ev->port);
    }
}

/* Delivers every queued port event to the handler, like the main loop does. */
static unsigned drain(void)
{
    port_event_t ev;
    unsigned n = 0;
    while (port_hal_poll(&ev)) {
        test_handler(&ev);
        n++;
    }
    return n;
}

static void fresh(void)
{
    /* Silence narration BEFORE netsim_init: it narrates, and each step would
     * otherwise pause for the default pacing delay. */
    trace_set_enabled(false);
    trace_set_delay_ms(0);
    port_hal_init();
    netsim_init();
    console_init();
    console_set_event_handler(test_handler);
}

static void test_basic_and_unknown(void)
{
    fresh();
    CHECK(console_execute(""));
    CHECK(console_execute("   \t  "));
    CHECK(console_execute(NULL));
    CHECK(!console_execute("frobnicate"));
    CHECK(!console_execute("plug1"));
    CHECK(console_execute("HELP"));
    CHECK(console_execute("  Help  "));
    CHECK(!console_execute("ping 1 2 3 4 5 6"));   /* too many words */
    CHECK(console_execute("ports"));
    CHECK(console_execute("hosts"));
    CHECK(console_execute("mac"));
    CHECK(console_execute("vlans"));
    CHECK(console_execute("arp"));
    CHECK(console_execute("routes"));
    CHECK(console_execute("show"));
    CHECK(console_execute("adc"));        /* host: prints "no sensor", still ok */
}

static void test_plug_unplug_auto(void)
{
    fresh();
    CHECK(console_execute("plug 1"));
    CHECK(netsim_host(0) == NULL);        /* only queued, story not run yet */
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(0) != NULL);
    CHECK(console_execute("PLUG   2"));
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(1) != NULL);

    CHECK(console_execute("plug 1"));     /* already up: no new event */
    CHECK_EQ_INT(drain(), 0);

    CHECK(console_execute("unplug 1"));
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(0) == NULL);
    CHECK(netsim_host(1) != NULL);

    CHECK(console_execute("auto 2"));     /* host build: auto behaves as down */
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(1) == NULL);

    CHECK(!console_execute("plug"));
    CHECK(!console_execute("plug 0"));
    CHECK(!console_execute("plug 4"));
    CHECK(!console_execute("plug 2abc"));
    CHECK(!console_execute("plug -1"));
    CHECK(!console_execute("plug 1 2"));
    CHECK(!console_execute("unplug x"));
    CHECK(!console_execute("auto"));
    CHECK_EQ_INT(drain(), 0);
}

static void test_vlan(void)
{
    fresh();
    CHECK(console_execute("plug 1"));
    CHECK(console_execute("plug 2"));
    drain();
    CHECK_EQ_INT(vlan_get_port(1), 10);
    CHECK(console_execute("vlan 2 20"));
    CHECK_EQ_INT(vlan_get_port(1), 20);
    CHECK_EQ_INT(netsim_host(1)->ip, IPV4(192, 168, 20, 12));
    CHECK(console_execute("vlan 2 10"));
    CHECK_EQ_INT(vlan_get_port(1), 10);
    CHECK(console_execute("vlan 3 30"));          /* creates VLAN 30 on demand */
    CHECK_EQ_INT(vlan_get_port(2), 30);

    CHECK(!console_execute("vlan"));
    CHECK(!console_execute("vlan 1"));
    CHECK(!console_execute("vlan 9 20"));
    CHECK(!console_execute("vlan 1 0"));
    CHECK(!console_execute("vlan 1 255"));
    CHECK(!console_execute("vlan 1 20x"));
    CHECK(!console_execute("vlan 1 -5"));
    CHECK_EQ_INT(vlan_get_port(0), 10);
}

static void test_vlan_table_full(void)
{
    fresh();
    /* Defaults use two of the VLAN_TABLE_SIZE slots; fill the rest. */
    CHECK(console_execute("vlan 1 30"));
    CHECK(console_execute("vlan 2 40"));
    CHECK(!console_execute("vlan 3 50"));         /* no slot left */
    CHECK_EQ_INT(vlan_get_port(2), 20);
}

static void test_ping(void)
{
    fresh();
    CHECK(!console_execute("ping 1 2"));          /* nothing plugged in */
    CHECK(console_execute("plug 1"));
    CHECK(console_execute("plug 2"));
    CHECK(console_execute("plug 3"));
    drain();

    CHECK(console_execute("ping 1 2"));           /* by port */
    CHECK(console_execute("ping 1 3"));           /* routed */
    CHECK(console_execute("ping 1 192.168.10.12"));/* by address */
    CHECK(console_execute("ping 1 192.168.10.99"));/* valid command, no reply */
    CHECK(!console_execute("ping"));
    CHECK(!console_execute("ping 1"));
    CHECK(!console_execute("ping 1 1"));          /* itself */
    CHECK(!console_execute("ping 0 2"));
    CHECK(!console_execute("ping 4 2"));
    CHECK(!console_execute("ping 1 9"));
    CHECK(!console_execute("ping 1 2abc"));
    CHECK(!console_execute("ping 1 192.168.10"));
    CHECK(!console_execute("ping 1 300.1.1.1"));

    CHECK(console_execute("unplug 2"));
    drain();
    CHECK(!console_execute("ping 1 2"));          /* no device on 2 any more */
    CHECK(!console_execute("ping 2 1"));          /* no source */
}

static void test_settings(void)
{
    fresh();
    CHECK(!console_autoname());
    CHECK(console_execute("autoname on"));
    CHECK(console_autoname());
    CHECK(console_execute("autoname OFF"));
    CHECK(!console_autoname());
    CHECK(!console_execute("autoname"));
    CHECK(!console_execute("autoname maybe"));
    CHECK(!console_autoname());

    CHECK(console_execute("delay 250"));
    CHECK_EQ_INT(trace_get_delay_ms(), 250);
    CHECK(console_execute("delay 0"));
    CHECK_EQ_INT(trace_get_delay_ms(), 0);
    CHECK(console_execute("delay 5000"));
    CHECK_EQ_INT(trace_get_delay_ms(), 5000);
    CHECK(!console_execute("delay 5001"));
    CHECK_EQ_INT(trace_get_delay_ms(), 5000);
    CHECK(!console_execute("delay -1"));
    CHECK(!console_execute("delay 10ms"));
    CHECK(!console_execute("delay"));
    CHECK(console_execute("delay 0"));

    CHECK(console_execute("color off"));
    CHECK(console_execute("color on"));
    CHECK(console_execute("color off"));
    CHECK(!console_execute("color"));
    CHECK(!console_execute("color blue"));
}

static void test_demo(void)
{
    fresh();
    CHECK(console_execute("autoname off"));
    CHECK(console_execute("demo"));
    CHECK(netsim_host(0) && netsim_host(1) && netsim_host(2));
    CHECK(!console_autoname());           /* demo restores the setting */
    CHECK(console_execute("demo"));       /* repeatable */
    CHECK(netsim_host(0) && netsim_host(1) && netsim_host(2));
}

/* Types a string byte by byte through the same path console_poll uses.
 * Returns the result of the last completed line (-1 if none completed). */
static int type(const char *text)
{
    int r = -1;
    for (; *text != '\0'; text++) {
        int x = console_feed_byte((unsigned char)*text);
        if (x >= 0) r = x;
    }
    return r;
}

static void test_escape_sequences(void)
{
    char longcsi[200];
    unsigned n;

    fresh();
    /* before: up arrow = ESC [ A */
    CHECK_EQ_INT(type("\x1b[A" "plug 1\r"), 1);
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(0) != NULL);

    /* inside the command, and after it */
    CHECK_EQ_INT(type("pl\x1b[B" "ug\x1b[1;5C 2\x1b[H\x1bOP\r"), 1);
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(1) != NULL);

    /* only escape sequences, then Enter: empty line, nothing runs, no error */
    CHECK_EQ_INT(type("\x1b[A\x1b[B\x1b[3~\x1bOH\x1bx\r"), 1);
    CHECK_EQ_INT(drain(), 0);

    /* a sequence split across two feeds still works */
    CHECK_EQ_INT(type("plug 3\x1b"), -1);
    CHECK_EQ_INT(type("[1;"), -1);
    CHECK_EQ_INT(type("5A\r"), 1);
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(2) != NULL);

    /* an over-long CSI does not touch the buffer (and cannot overflow it) */
    longcsi[0] = '\x1b'; longcsi[1] = '[';
    for (n = 2; n < sizeof longcsi - 1; n++) longcsi[n] = '0';
    longcsi[sizeof longcsi - 1] = '\0';
    CHECK_EQ_INT(type(longcsi), -1);
    CHECK_EQ_INT(type("m" "unplug 1\r"), 1);
    CHECK_EQ_INT(drain(), 1);
    CHECK(netsim_host(0) == NULL);

    /* a lone ESC followed by Enter must not swallow the Enter */
    CHECK_EQ_INT(type("\x1b\r"), 1);
    /* an unknown command is still reported as such */
    CHECK_EQ_INT(type("bogus\r"), 0);
    /* discard drops a half-typed line and a half sequence */
    CHECK_EQ_INT(type("plug"), -1);
    console_discard_line();
    CHECK_EQ_INT(type(" 1\r"), 0);   /* " 1" alone is not a command */
}

static void test_volts(void)
{
    char buf[CONSOLE_VOLTS_LEN];
    CHECK_STR_EQ(console_volts(0, buf), "0.00 V");
    CHECK_STR_EQ(console_volts(4095, buf), "3.30 V");
    CHECK_STR_EQ(console_volts(2048, buf), "1.65 V");
}

int main(void)
{
    test_basic_and_unknown();
    test_plug_unplug_auto();
    test_vlan();
    test_vlan_table_full();
    test_ping();
    test_settings();
    test_demo();
    test_escape_sequences();
    test_volts();
    TEST_SUMMARY();
}
