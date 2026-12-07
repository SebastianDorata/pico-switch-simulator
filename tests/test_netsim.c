/* test_netsim.c - the whole thing end to end: hosts, switch, router, wire. */
#include "test_util.h"

#include "config.h"
#include "device.h"
#include "ipv4_addr.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "netsim.h"
#include "router.h"
#include "trace.h"
#include "vlan.h"

static unsigned hook_count[SWITCH_SIZE];
static void hook(port_id_t port) { if (port < SWITCH_SIZE) hook_count[port]++; }

static void plug3(void)
{
    DeviceName a, b, c;
    device_name_set(&a, "Apple", "iPhone 14");
    device_name_set(&b, "Dell", "Latitude");
    device_name_set(&c, "Supermicro", "Server X");
    netsim_init();
    CHECK(netsim_port_link_up(0, &a));
    CHECK(netsim_port_link_up(1, &b));
    CHECK(netsim_port_link_up(2, &c));
}

static void test_plug_and_addressing(void)
{
    const host_t *h0, *h1, *h2;
    plug3();
    h0 = netsim_host(0); h1 = netsim_host(1); h2 = netsim_host(2);
    CHECK(h0 && h1 && h2);
    CHECK(netsim_host(SWITCH_SIZE) == NULL);
    CHECK_EQ_INT(h0->ip, IPV4(192, 168, 10, 11));
    CHECK_EQ_INT(h1->ip, IPV4(192, 168, 10, 12));
    CHECK_EQ_INT(h2->ip, IPV4(192, 168, 20, 13));
    CHECK_EQ_INT(h0->gateway, IPV4(192, 168, 10, 1));
    CHECK_EQ_INT(h2->gateway, IPV4(192, 168, 20, 1));
    CHECK(!mac_equal(&h0->mac, &h1->mac));
    CHECK(!mac_equal(&h0->mac, &h2->mac));
    CHECK(!mac_equal(&h1->mac, &h2->mac));
    CHECK(!mac_equal(&h0->mac, router_mac()));
    /* each host was learned on its own port by its gratuitous ARP */
    {
        port_id_t p = PORT_NONE;
        CHECK(mac_table_lookup(10, &h0->mac, &p)); CHECK_EQ_INT(p, 0);
        CHECK(mac_table_lookup(10, &h1->mac, &p)); CHECK_EQ_INT(p, 1);
        CHECK(mac_table_lookup(20, &h2->mac, &p)); CHECK_EQ_INT(p, 2);
    }
    /* bad arguments */
    {
        DeviceName d;
        device_name_set(&d, "X", "Y");
        CHECK(!netsim_port_link_up(SWITCH_SIZE, &d));
        CHECK(!netsim_port_link_up(0, NULL));
    }
    netsim_print_hosts();
    netsim_print_host_arp();
}

static void test_pings(void)
{
    plug3();
    CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));     /* same VLAN */
    CHECK(netsim_ping(1, IPV4(192, 168, 10, 11)));
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 13)));     /* inter-VLAN */
    CHECK(netsim_ping(2, IPV4(192, 168, 10, 11)));
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 13)));     /* again, caches warm */
    CHECK(netsim_ping(0, IPV4(192, 168, 10, 1)));      /* gateway */
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 1)));      /* the other SVI */

    /* nobody owns these: false, and we return (no hang) */
    CHECK(!netsim_ping(0, IPV4(192, 168, 10, 99)));    /* same subnet, ARP unanswered */
    CHECK(!netsim_ping(0, IPV4(192, 168, 20, 99)));    /* routed, ARP on egress VLAN unanswered */
    CHECK(!netsim_ping(0, IPV4(10, 1, 1, 1)));         /* no route */
    CHECK(!netsim_ping(1, IPV4(172, 16, 0, 5)));

    /* the failures did not poison later pings */
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 13)));
    CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));

    /* no host on the source port */
    netsim_port_link_down(1);
    CHECK(!netsim_ping(1, IPV4(192, 168, 10, 11)));
    CHECK(!netsim_ping(SWITCH_SIZE, IPV4(192, 168, 10, 11)));
}

static void test_unplug(void)
{
    mac_addr_t mac1;
    plug3();
    mac1 = netsim_host(1)->mac;
    CHECK(mac_table_lookup(10, &mac1, NULL));
    netsim_port_link_down(1);
    CHECK(netsim_host(1) == NULL);
    CHECK(!mac_table_lookup(10, &mac1, NULL));
    CHECK(netsim_host(0) != NULL);                     /* others untouched */
    CHECK(!netsim_ping(0, IPV4(192, 168, 10, 12)));    /* nobody home any more */
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 13)));
    netsim_port_link_down(1);                          /* no-op, must not crash */

    /* plug it back in, even a different device: works again */
    {
        DeviceName d;
        device_name_set(&d, "Lenovo", "ThinkPad");
        CHECK(netsim_port_link_up(1, &d));
        CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));
        CHECK(netsim_ping(1, IPV4(192, 168, 20, 13)));
    }
    /* plugging into an occupied port replaces the host */
    {
        DeviceName d;
        device_name_set(&d, "Sony", "Console");
        CHECK(netsim_port_link_up(1, &d));
        CHECK_STR_EQ(netsim_host(1)->name.productName, "Console");
        CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));
    }
}

static void test_identical_names(void)
{
    DeviceName a, b;
    netsim_init();
    device_name_set(&a, "Apple", "iPhone 14");
    device_name_set(&b, "Apple", "iPhone 14");
    CHECK(netsim_port_link_up(0, &a));
    CHECK(netsim_port_link_up(1, &b));
    CHECK(!mac_equal(&netsim_host(0)->mac, &netsim_host(1)->mac));
    CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));
    CHECK(netsim_ping(1, IPV4(192, 168, 10, 11)));

    /* three identical devices on the three ports */
    netsim_init();
    CHECK(netsim_port_link_up(0, &a));
    CHECK(netsim_port_link_up(1, &a));
    CHECK(netsim_port_link_up(2, &a));
    CHECK(!mac_equal(&netsim_host(0)->mac, &netsim_host(1)->mac));
    CHECK(!mac_equal(&netsim_host(0)->mac, &netsim_host(2)->mac));
    CHECK(!mac_equal(&netsim_host(1)->mac, &netsim_host(2)->mac));
}

static void test_vlan_move(void)
{
    mac_addr_t old_mac;
    plug3();
    old_mac = netsim_host(1)->mac;

    CHECK(netsim_set_port_vlan(1, 20));
    CHECK_EQ_INT(vlan_get_port(1), 20);
    CHECK(!mac_table_lookup(10, &old_mac, NULL));             /* old VLAN entry flushed */
    CHECK_EQ_INT(netsim_host(1)->ip, IPV4(192, 168, 20, 12));
    CHECK_EQ_INT(netsim_host(1)->gateway, IPV4(192, 168, 20, 1));
    CHECK(mac_equal(&netsim_host(1)->mac, &old_mac));         /* MAC kept */

    CHECK(netsim_ping(1, IPV4(192, 168, 20, 13)));            /* now same VLAN as port 3 */
    CHECK(netsim_ping(1, IPV4(192, 168, 10, 11)));            /* now inter-VLAN to port 1 */
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 12)));
    CHECK(!netsim_ping(0, IPV4(192, 168, 10, 12)));           /* old address is gone */

    /* new VLAN created on demand, with its SVI */
    CHECK(netsim_set_port_vlan(0, 30));
    CHECK(vlan_exists(30));
    CHECK_STR_EQ(vlan_name(30), "VLAN30");
    CHECK(router_svi_for_vlan(30) != NULL);
    CHECK_EQ_INT(netsim_host(0)->ip, IPV4(192, 168, 30, 11));
    CHECK(netsim_ping(0, IPV4(192, 168, 20, 13)));
    CHECK(netsim_ping(2, IPV4(192, 168, 30, 11)));

    /* moving to the VLAN it is already in is fine */
    CHECK(netsim_set_port_vlan(0, 30));

    /* invalid arguments */
    CHECK(!netsim_set_port_vlan(0, 0));
    CHECK(!netsim_set_port_vlan(0, 255));
    CHECK(!netsim_set_port_vlan(SWITCH_SIZE, 10));

    /* VLAN table (4 entries) fills up: 10, 20, 30, then 40, then no more */
    CHECK(netsim_set_port_vlan(2, 40));
    CHECK(!netsim_set_port_vlan(2, 50));
    CHECK_EQ_INT(vlan_get_port(2), 40);

    /* moving a port with nothing plugged in */
    netsim_port_link_down(2);
    CHECK(netsim_set_port_vlan(2, 10));
    CHECK(netsim_host(2) == NULL);
}

static void test_activity_hook(void)
{
    plug3();
    netsim_set_activity_hook(hook);
    memset(hook_count, 0, sizeof hook_count);
    CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));
    CHECK(hook_count[0] > 0);                                  /* sent and received */
    CHECK(hook_count[1] > 0);
    CHECK_EQ_INT(hook_count[2], 0);                            /* other VLAN: silent */
    netsim_set_activity_hook(NULL);
    CHECK(netsim_ping(0, IPV4(192, 168, 10, 12)));
}

static void test_reinit(void)
{
    plug3();
    netsim_init();
    CHECK(netsim_host(0) == NULL);
    CHECK_EQ_INT(mac_table_count(), 2);                        /* only the two router entries */
    CHECK(vlan_exists(10) && vlan_exists(20) && !vlan_exists(30));
    CHECK(router_svi_for_vlan(10) && router_svi_for_vlan(20));
    netsim_tick(1000);
}

int main(void)
{
    trace_set_enabled(false);
    trace_set_delay_ms(0);

    test_plug_and_addressing();
    test_pings();
    test_unplug();
    test_identical_names();
    test_vlan_move();
    test_activity_hook();
    test_reinit();
    TEST_SUMMARY();
}
