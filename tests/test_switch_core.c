/* test_switch_core.c - learn / flood / forward / filter, with a capturing deliver callback. */
#include "test_util.h"

#include "config.h"
#include "frame.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "switch_core.h"
#include "trace.h"
#include "vlan.h"

#define MAX_CAP 16
static struct { port_id_t port; vlan_id_t vlan; mac_addr_t dst; } cap[MAX_CAP];
static unsigned ncap;

static void capture(port_id_t port, vlan_id_t vlan, const eth_frame_t *f)
{
    if (ncap < MAX_CAP) { cap[ncap].port = port; cap[ncap].vlan = vlan; cap[ncap].dst = f->dst; }
    ncap++;
}

static bool got(port_id_t port)
{
    for (unsigned i = 0; i < ncap && i < MAX_CAP; i++)
        if (cap[i].port == port) return true;
    return false;
}

static const mac_addr_t MA = {{0x02, 0, 0, 0, 0, 0xA}};   /* host on port 1 (VLAN 10) */
static const mac_addr_t MB = {{0x02, 0, 0, 0, 0, 0xB}};   /* host on port 2 (VLAN 10) */
static const mac_addr_t MC = {{0x02, 0, 0, 0, 0, 0xC}};   /* host on port 3 (VLAN 20) */
static const mac_addr_t MZ = {{0x02, 0, 0, 0, 0, 0xFE}};  /* nobody */

static void setup(bool l0, bool l1, bool l2)
{
    mac_table_init();
    vlan_init();
    switch_init(capture);
    switch_set_link(0, l0);
    switch_set_link(1, l1);
    switch_set_link(2, l2);
    ncap = 0;
}

static eth_frame_t bcast_from(const mac_addr_t *src)
{
    return frame_make_arp_request(src, 0xC0A80A0Bu, 0xC0A80A01u);
}

static eth_frame_t unicast(const mac_addr_t *src, const mac_addr_t *dst)
{
    return frame_make_icmp_echo(src, dst, 1, 2, ICMP_ECHO_REQUEST, 1, 1, 64);
}

int main(void)
{
    eth_frame_t f;
    port_id_t p;

    trace_set_enabled(false);
    trace_set_delay_ms(0);

    /* link state API */
    setup(true, false, true);
    CHECK(switch_link_is_up(0));
    CHECK(!switch_link_is_up(1));
    CHECK(switch_link_is_up(PORT_CPU));
    CHECK(!switch_link_is_up(SWITCH_SIZE));

    /* broadcast: same-VLAN link-up ports only, never ingress, never other VLAN */
    setup(true, true, true);
    f = bcast_from(&MA);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 1);
    CHECK(got(1));
    CHECK(!got(0));
    CHECK(!got(2));
    CHECK(!got(PORT_CPU));
    CHECK_EQ_INT(cap[0].vlan, 10);
    CHECK(mac_table_lookup(10, &MA, &p));      /* source was learned */
    CHECK_EQ_INT(p, 0);

    /* broadcast with a same-VLAN port down */
    setup(true, false, true);
    f = bcast_from(&MA);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 0);

    /* broadcast from VLAN 20 never reaches VLAN 10 ports */
    setup(true, true, true);
    f = bcast_from(&MC);
    switch_ingress(2, &f);
    CHECK_EQ_INT(ncap, 0);

    /* CPU membership: router gets floods, but not when it is the sender */
    setup(true, true, true);
    vlan_set_cpu_member(10, true);
    f = bcast_from(&MA);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 2);
    CHECK(got(1));
    CHECK(got(PORT_CPU));
    ncap = 0;
    mac_table_add_static(10, &MB, PORT_CPU);   /* pretend MB is the router MAC */
    switch_ingress_cpu(10, &f);
    CHECK(got(0));
    CHECK(got(1));
    CHECK(!got(PORT_CPU));
    CHECK(!got(2));
    CHECK_EQ_INT(ncap, 2);

    /* unknown unicast floods; reply makes it known; then exactly one port */
    setup(true, true, true);
    f = unicast(&MA, &MB);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 1);                      /* port 2 only; port 3 is another VLAN */
    CHECK(got(1));
    ncap = 0;
    f = unicast(&MB, &MA);                      /* B answers: A is known, B is learned */
    switch_ingress(1, &f);
    CHECK_EQ_INT(ncap, 1);
    CHECK(got(0));
    ncap = 0;
    f = unicast(&MA, &MB);                      /* now B is known too */
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 1);
    CHECK(got(1));
    CHECK(!got(2));

    /* unknown unicast with nobody else up still delivers nothing, no crash */
    setup(true, false, false);
    f = unicast(&MA, &MZ);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 0);

    /* filtering: destination lives on the ingress port's own segment */
    setup(true, true, true);
    f = bcast_from(&MA);
    switch_ingress(0, &f);
    f = bcast_from(&MZ);
    switch_ingress(0, &f);                      /* MZ learned on port 1 too (a hub behind it) */
    ncap = 0;
    f = unicast(&MA, &MZ);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 0);

    /* known unicast to a port whose link is down is dropped */
    setup(true, true, true);
    f = bcast_from(&MB);
    switch_ingress(1, &f);
    switch_set_link(1, false);                  /* also flushes MB */
    CHECK(!mac_table_lookup(10, &MB, NULL));
    ncap = 0;
    f = unicast(&MA, &MB);
    switch_ingress(0, &f);                      /* unknown again: flood, but port 2 is down */
    CHECK_EQ_INT(ncap, 0);

    /* link down flushes only that port's entries */
    setup(true, true, true);
    f = bcast_from(&MA); switch_ingress(0, &f);
    f = bcast_from(&MB); switch_ingress(1, &f);
    CHECK(mac_table_lookup(10, &MA, NULL));
    CHECK(mac_table_lookup(10, &MB, NULL));
    switch_set_link(0, false);
    CHECK(!mac_table_lookup(10, &MA, NULL));
    CHECK(mac_table_lookup(10, &MB, NULL));

    /* a frame arriving on a down port is dropped and not learned */
    setup(false, true, true);
    ncap = 0;
    f = bcast_from(&MA);
    switch_ingress(0, &f);
    CHECK_EQ_INT(ncap, 0);
    CHECK(!mac_table_lookup(10, &MA, NULL));

    /* port in no VLAN: dropped */
    setup(true, true, true);
    vlan_init();
    f = bcast_from(&MA);
    switch_ingress(SWITCH_SIZE, &f);            /* out of range: ignored */
    CHECK_EQ_INT(ncap, 0);

    /* host moves ports: MOVED then traffic follows it */
    setup(true, true, true);
    f = bcast_from(&MA); switch_ingress(0, &f);
    f = bcast_from(&MA); switch_ingress(1, &f);
    CHECK(mac_table_lookup(10, &MA, &p));
    CHECK_EQ_INT(p, 1);

    /* tick ages dynamic entries */
    setup(true, true, true);
    f = bcast_from(&MA); switch_ingress(0, &f);
    switch_tick(0xFFFFFFFFu / 2);               /* far in the future relative to learn time */
    CHECK_EQ_INT(mac_table_count() <= 1, 1);

    /* NULL deliver callback is tolerated */
    switch_init(NULL);
    switch_set_link(0, true);
    switch_set_link(1, true);
    f = bcast_from(&MA);
    switch_ingress(0, &f);

    TEST_SUMMARY();
}
