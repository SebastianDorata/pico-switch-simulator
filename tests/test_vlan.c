/* test_vlan.c - VLAN table and access-port membership. */
#include "test_util.h"

#include "config.h"
#include "trace.h"
#include "vlan.h"

int main(void)
{
    port_id_t m[SWITCH_SIZE];

    trace_set_enabled(false);
    trace_set_delay_ms(0);

    /* defaults */
    vlan_init();
    CHECK(vlan_exists(10));
    CHECK(vlan_exists(20));
    CHECK(!vlan_exists(30));
    CHECK_STR_EQ(vlan_name(10), "USERS");
    CHECK_STR_EQ(vlan_name(20), "SERVERS");
    CHECK_STR_EQ(vlan_name(30), "?");
    CHECK_EQ_INT(vlan_get_port(0), 10);
    CHECK_EQ_INT(vlan_get_port(1), 10);
    CHECK_EQ_INT(vlan_get_port(2), 20);
    CHECK_EQ_INT(vlan_get_port(SWITCH_SIZE), VLAN_NONE);
    CHECK_EQ_INT(vlan_get_port(PORT_CPU), VLAN_NONE);
    CHECK(!vlan_cpu_is_member(10));

    /* membership queries */
    CHECK_EQ_INT(vlan_members(10, m, SWITCH_SIZE), 2);
    CHECK_EQ_INT(m[0], 0);
    CHECK_EQ_INT(m[1], 1);
    CHECK_EQ_INT(vlan_members(20, m, SWITCH_SIZE), 1);
    CHECK_EQ_INT(m[0], 2);
    CHECK_EQ_INT(vlan_members(10, NULL, 0), 2);        /* count only */
    CHECK_EQ_INT(vlan_members(10, m, 1), 2);           /* returns full count, writes 1 */
    CHECK_EQ_INT(m[0], 0);
    CHECK_EQ_INT(vlan_members(99, m, SWITCH_SIZE), 0); /* unknown VLAN */

    /* create / exists / name */
    CHECK(vlan_create(30, "LAB"));
    CHECK(vlan_exists(30));
    CHECK_STR_EQ(vlan_name(30), "LAB");
    CHECK(vlan_create(30, "OTHER"));                   /* already exists: true, name kept */
    CHECK_STR_EQ(vlan_name(30), "LAB");
    CHECK_EQ_INT(vlan_members(30, m, SWITCH_SIZE), 0);
    CHECK(vlan_create(40, "A_NAME_THAT_IS_MUCH_TOO_LONG"));
    CHECK(strlen(vlan_name(40)) <= 15);
    CHECK(!vlan_create(50, "FULL"));                   /* table of 4 is full */
    CHECK(!vlan_exists(50));

    /* moving a port */
    CHECK(vlan_set_port(1, 30));
    CHECK_EQ_INT(vlan_get_port(1), 30);
    CHECK_EQ_INT(vlan_members(10, m, SWITCH_SIZE), 1);
    CHECK_EQ_INT(vlan_members(30, m, SWITCH_SIZE), 1);
    CHECK_EQ_INT(m[0], 1);

    /* invalid ids and ports change nothing */
    CHECK(!vlan_set_port(0, 99));
    CHECK_EQ_INT(vlan_get_port(0), 10);
    CHECK(!vlan_set_port(SWITCH_SIZE, 10));
    CHECK(!vlan_set_port(PORT_CPU, 10));
    vlan_init();
    CHECK(!vlan_create(0, "ZERO"));
    CHECK(!vlan_create(255, "BIG"));
    CHECK(!vlan_create(4094, "BIGGER"));
    CHECK(!vlan_exists(0));
    CHECK(!vlan_exists(255));

    /* CPU membership */
    vlan_set_cpu_member(10, true);
    CHECK(vlan_cpu_is_member(10));
    CHECK(!vlan_cpu_is_member(20));
    CHECK_EQ_INT(vlan_members(10, NULL, 0), 2);        /* CPU is not a front-panel member */
    vlan_set_cpu_member(99, true);                     /* no-op for unknown VLAN */
    CHECK(!vlan_cpu_is_member(99));
    vlan_set_cpu_member(10, false);
    CHECK(!vlan_cpu_is_member(10));

    /* init resets everything */
    vlan_set_cpu_member(10, true);
    vlan_create(30, "LAB");
    vlan_set_port(0, 30);
    vlan_init();
    CHECK(!vlan_exists(30));
    CHECK(!vlan_cpu_is_member(10));
    CHECK_EQ_INT(vlan_get_port(0), 10);

    vlan_print();   /* smoke */
    TEST_SUMMARY();
}
