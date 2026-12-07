/* test_mac_table.c - the hash-table MAC table: learning, probing, deletion, aging. */
#include "test_util.h"

#include "config.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "trace.h"

static mac_addr_t mac_n(uint8_t a, uint8_t b)
{
    mac_addr_t m = {{0x02, 0x11, 0x22, 0x33, a, b}};
    return m;
}

/* Finds three MACs (differing in the last octet) that share one bucket in VLAN v. */
static bool find_colliding_trio(vlan_id_t v, mac_addr_t out[3])
{
    for (unsigned target = 0; target < MAC_TABLE_SIZE; target++) {
        unsigned n = 0;
        for (unsigned i = 0; i < 256 && n < 3; i++) {
            mac_addr_t m = mac_n(0, (uint8_t)i);
            if (mac_table_hash(v, &m) == target) out[n++] = m;
        }
        if (n == 3) return true;
    }
    return false;
}

static void test_learn_lookup_refresh_move(void)
{
    mac_addr_t a = mac_n(0, 1);
    port_id_t p = PORT_NONE;

    mac_table_init();
    CHECK_EQ_INT(mac_table_count(), 0);
    CHECK(!mac_table_lookup(10, &a, &p));

    CHECK_EQ_INT(mac_table_learn(10, &a, 0, 1000), MAC_LEARN_NEW);
    CHECK(mac_table_lookup(10, &a, &p));
    CHECK_EQ_INT(p, 0);
    CHECK(mac_table_lookup(10, &a, NULL));   /* NULL out_port allowed */
    CHECK_EQ_INT(mac_table_count(), 1);

    CHECK_EQ_INT(mac_table_learn(10, &a, 0, 2000), MAC_LEARN_REFRESHED);
    CHECK_EQ_INT(mac_table_count(), 1);

    CHECK_EQ_INT(mac_table_learn(10, &a, 2, 3000), MAC_LEARN_MOVED);
    CHECK(mac_table_lookup(10, &a, &p));
    CHECK_EQ_INT(p, 2);
    CHECK_EQ_INT(mac_table_count(), 1);

    /* Same MAC in another VLAN is a separate entry. */
    CHECK(!mac_table_lookup(20, &a, NULL));
    CHECK_EQ_INT(mac_table_learn(20, &a, 1, 3000), MAC_LEARN_NEW);
    CHECK_EQ_INT(mac_table_count(), 2);
}

static void test_hash(void)
{
    mac_addr_t a = mac_n(0, 1), b = mac_n(0, 2);
    for (unsigned i = 0; i < 256; i++) {
        mac_addr_t m = mac_n(7, (uint8_t)i);
        CHECK(mac_table_hash(10, &m) < MAC_TABLE_SIZE);
        CHECK_EQ_INT(mac_table_hash(10, &m), mac_table_hash(10, &m));   /* deterministic */
    }
    /* Not a degenerate hash: 256 keys land in many different buckets. */
    {
        bool used[MAC_TABLE_SIZE] = {false};
        unsigned distinct = 0;
        for (unsigned i = 0; i < 256; i++) {
            mac_addr_t m = mac_n(7, (uint8_t)i);
            unsigned h = mac_table_hash(10, &m);
            if (!used[h]) { used[h] = true; distinct++; }
        }
        CHECK(distinct > MAC_TABLE_SIZE / 2);
    }
    (void)a; (void)b;
}

static void test_multicast_source_not_learned(void)
{
    mac_addr_t bc = MAC_BROADCAST;
    mac_addr_t grp = {{0x01, 0x00, 0x5E, 0, 0, 1}};
    mac_table_init();
    CHECK_EQ_INT(mac_table_learn(10, &bc, 0, 1), MAC_LEARN_REFRESHED);
    CHECK_EQ_INT(mac_table_learn(10, &grp, 0, 1), MAC_LEARN_REFRESHED);
    CHECK_EQ_INT(mac_table_count(), 0);
}

static void test_static(void)
{
    mac_addr_t r = mac_n(9, 9);
    port_id_t p = PORT_NONE;

    mac_table_init();
    CHECK(mac_table_add_static(10, &r, PORT_CPU));
    CHECK(mac_table_lookup(10, &r, &p));
    CHECK_EQ_INT(p, PORT_CPU);

    CHECK_EQ_INT(mac_table_learn(10, &r, 1, 5), MAC_LEARN_REFRESHED);   /* not moved */
    CHECK(mac_table_lookup(10, &r, &p));
    CHECK_EQ_INT(p, PORT_CPU);

    CHECK_EQ_INT(mac_table_flush_port(PORT_CPU), 0);                    /* static survives */
    CHECK_EQ_INT(mac_table_flush_port(1), 0);
    CHECK_EQ_INT(mac_table_age(0xFFFFFFF0u, 1), 0);                     /* never ages */
    CHECK_EQ_INT(mac_table_count(), 1);

    /* Re-adding the same key replaces rather than duplicates. */
    CHECK(mac_table_add_static(10, &r, 2));
    CHECK_EQ_INT(mac_table_count(), 1);
    CHECK(mac_table_lookup(10, &r, &p));
    CHECK_EQ_INT(p, 2);
}

static void test_table_full(void)
{
    mac_addr_t extra = mac_n(5, 5);
    mac_table_init();
    for (unsigned i = 0; i < MAC_TABLE_SIZE; i++) {
        mac_addr_t m = mac_n(1, (uint8_t)i);
        CHECK_EQ_INT(mac_table_learn(10, &m, 0, 100), MAC_LEARN_NEW);
    }
    CHECK_EQ_INT(mac_table_count(), MAC_TABLE_SIZE);
    CHECK_EQ_INT(mac_table_learn(10, &extra, 0, 100), MAC_LEARN_TABLE_FULL);
    CHECK(!mac_table_lookup(10, &extra, NULL));
    CHECK(!mac_table_add_static(10, &extra, 0));
    /* Every stored key is still findable in a 100% full table. */
    for (unsigned i = 0; i < MAC_TABLE_SIZE; i++) {
        mac_addr_t m = mac_n(1, (uint8_t)i);
        CHECK(mac_table_lookup(10, &m, NULL));
    }
    /* A lookup that misses in a full table must terminate. */
    CHECK(!mac_table_lookup(11, &extra, NULL));
    /* Known keys still refresh when full. */
    {
        mac_addr_t m = mac_n(1, 3);
        CHECK_EQ_INT(mac_table_learn(10, &m, 0, 200), MAC_LEARN_REFRESHED);
    }
}

static void test_flush(void)
{
    mac_addr_t a = mac_n(0, 1), b = mac_n(0, 2), c = mac_n(0, 3), d = mac_n(0, 4);
    mac_table_init();
    mac_table_learn(10, &a, 0, 1);
    mac_table_learn(10, &b, 1, 1);
    mac_table_learn(20, &c, 1, 1);
    mac_table_learn(10, &d, 1, 1);

    CHECK_EQ_INT(mac_table_flush_vlan_port(10, 1), 2);   /* b and d, not c */
    CHECK(mac_table_lookup(10, &a, NULL));
    CHECK(!mac_table_lookup(10, &b, NULL));
    CHECK(mac_table_lookup(20, &c, NULL));
    CHECK(!mac_table_lookup(10, &d, NULL));

    CHECK_EQ_INT(mac_table_flush_port(1), 1);            /* c, any VLAN */
    CHECK_EQ_INT(mac_table_flush_port(1), 0);
    CHECK_EQ_INT(mac_table_count(), 1);
    CHECK(mac_table_lookup(10, &a, NULL));
}

static void test_aging(void)
{
    mac_addr_t a = mac_n(0, 1), b = mac_n(0, 2);
    mac_table_init();
    mac_table_learn(10, &a, 0, 1000);
    mac_table_learn(10, &b, 1, 1000);
    mac_table_learn(10, &b, 1, 200000);   /* b keeps talking */

    CHECK_EQ_INT(mac_table_age(1000 + MAC_AGING_MS, MAC_AGING_MS), 0);   /* exactly at limit */
    CHECK_EQ_INT(mac_table_age(1001 + MAC_AGING_MS, MAC_AGING_MS), 1);   /* a only */
    CHECK(!mac_table_lookup(10, &a, NULL));
    CHECK(mac_table_lookup(10, &b, NULL));

    /* Millisecond clock wrap-around. */
    mac_table_init();
    mac_table_learn(10, &a, 0, 0xFFFFFF00u);
    CHECK_EQ_INT(mac_table_age(0x00000010u, 1000), 0);   /* only 0x110 ms passed */
    CHECK_EQ_INT(mac_table_age(0x00000500u, 1000), 1);   /* 0x600 = 1536 ms passed */
}

static void test_collisions_survive_delete(void)
{
    mac_addr_t t[3];
    port_id_t p;

    CHECK(find_colliding_trio(10, t));
    CHECK_EQ_INT(mac_table_hash(10, &t[0]), mac_table_hash(10, &t[1]));
    CHECK_EQ_INT(mac_table_hash(10, &t[1]), mac_table_hash(10, &t[2]));

    /* Delete the chain head: the two behind it must stay findable. */
    mac_table_init();
    mac_table_learn(10, &t[0], 0, 1);
    mac_table_learn(10, &t[1], 1, 1);
    mac_table_learn(10, &t[2], 1, 1);
    CHECK_EQ_INT(mac_table_flush_port(0), 1);
    CHECK(!mac_table_lookup(10, &t[0], NULL));
    CHECK(mac_table_lookup(10, &t[1], &p));
    CHECK_EQ_INT(p, 1);
    CHECK(mac_table_lookup(10, &t[2], &p));
    CHECK_EQ_INT(p, 1);
    CHECK_EQ_INT(mac_table_count(), 2);

    /* Delete the middle one. */
    mac_table_init();
    mac_table_learn(10, &t[0], 1, 1);
    mac_table_learn(10, &t[1], 0, 1);
    mac_table_learn(10, &t[2], 1, 1);
    CHECK_EQ_INT(mac_table_flush_port(0), 1);
    CHECK(mac_table_lookup(10, &t[0], NULL));
    CHECK(!mac_table_lookup(10, &t[1], NULL));
    CHECK(mac_table_lookup(10, &t[2], NULL));

    /* Delete by aging instead. */
    mac_table_init();
    mac_table_learn(10, &t[0], 0, 1);          /* old */
    mac_table_learn(10, &t[1], 0, 900000);
    mac_table_learn(10, &t[2], 0, 900000);
    CHECK_EQ_INT(mac_table_age(900000, MAC_AGING_MS), 1);
    CHECK(mac_table_lookup(10, &t[1], NULL));
    CHECK(mac_table_lookup(10, &t[2], NULL));

    /* A removed key can be learned again, and cluster wrap-around at the end of the array. */
    mac_table_init();
    for (unsigned i = 0; i < 20; i++) {
        mac_addr_t m = mac_n(2, (uint8_t)i);
        mac_table_learn(10, &m, (port_id_t)(i % 2), 1);
    }
    CHECK_EQ_INT(mac_table_flush_port(0), 10);
    for (unsigned i = 0; i < 20; i++) {
        mac_addr_t m = mac_n(2, (uint8_t)i);
        CHECK_EQ_INT(mac_table_lookup(10, &m, NULL), (i % 2) == 1);
    }
    {
        mac_addr_t m = mac_n(2, 0);
        CHECK_EQ_INT(mac_table_learn(10, &m, 0, 5), MAC_LEARN_NEW);
    }
}

int main(void)
{
    trace_set_enabled(false);
    trace_set_delay_ms(0);

    test_learn_lookup_refresh_move();
    test_hash();
    test_multicast_source_not_learned();
    test_static();
    test_table_full();
    test_flush();
    test_aging();
    test_collisions_survive_delete();
    mac_table_print();   /* smoke: must not crash */
    TEST_SUMMARY();
}
