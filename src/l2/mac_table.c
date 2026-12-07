/*
 * mac_table.c - the switch's MAC address table, as a hash table.
 *
 * Lineage: this is the grown-up version of prototypes/HashMap.c.
 *   InstantiateSwitch()      -> mac_table_init()
 *   print_table()            -> mac_table_print()
 *   NetworkSwitch_obj        -> mac_entry_t   (MacAddress string -> mac_addr_t,
 *                                              PortNumber -> port, isActive kept)
 *   NetworkSwitch_obj *MAC_Table[SWITCH_SIZE]
 *                            -> mac_entry_t g_table[MAC_TABLE_SIZE]
 * The prototype used an array of POINTERS where NULL meant "empty". With no
 * heap there is nothing to point at, so each slot holds the entry itself and
 * the isActive flag (is_active here) says whether the slot is in use.
 *
 * "Step 2: create the hash function" - the part the prototype left open - is
 * hash_raw() below. My three notes from HashMap.c, and how they are met:
 *   1. Every input must yield the same output every time -> pure arithmetic
 *      on the key, no clock, no randomness.
 *   2. O(1) -> a fixed number of multiply/add steps (one per MAC octet, 6 in
 *      total), independent of how many entries the table holds.
 *   3. Do not use a power of two as the divisor -> MAC_TABLE_SIZE is 31, prime.
 *
 * Which hash? Weiss (Data Structures and Algorithm Analysis in C, hashing
 * chapter) starts with the additive hash "add up the characters, then mod
 * TableSize", and shows why it is weak: similar keys give similar sums and
 * the sums bunch together. Sedgewick (Algorithms in C, ch.14) gives the cure,
 * Horner's rule: treat the key as digits of a number in some base and
 * evaluate   h = (((k0 * B + k1) * B + k2) ...)   one digit at a time. Here the
 * "digits" are the VLAN id and the six MAC octets, and the base B is 131: a
 * prime, not a power of two, in the spirit of the prime base Sedgewick uses
 * for string keys. With a power-of-two base (256 would be the natural choice
 * for octets) the early digits are just shifted left and can stop mattering
 * to the remainder. So order matters: aa:bb is not bb:aa.
 *
 * Collisions: open addressing with linear probing (Sedgewick ch.14). If the
 * bucket is taken by a different key, try the next one, wrapping around.
 *
 * Deletion: with linear probing you cannot just blank a slot, because a
 * lookup for a key that probed PAST that slot would stop at the new hole and
 * wrongly say "not found". Sedgewick's cure (used here, no tombstones): after
 * emptying the slot, pull out every entry in the cluster that follows it and
 * insert it again, so each one lands in the earliest legal slot.
 *
 * Memory: static array, no heap - a small MCU wants deterministic memory.
 */

#include "mac_table.h"

#include "config.h"
#include "mac_addr.h"
#include "platform.h"
#include "trace.h"

#include <stdio.h>
#include <string.h>

#define HASH_BASE 131u

static mac_entry_t g_table[MAC_TABLE_SIZE];

/* 1-based printable port: "3", or "CPU" for the routing engine. */
static void port_label(port_id_t port, char out[8])
{
    if (port == PORT_CPU)       snprintf(out, 8, "CPU");
    else if (port == PORT_NONE) snprintf(out, 8, "-");
    else                        snprintf(out, 8, "%u", (unsigned)port + 1u);
}

/* The full-width hash (before "mod"), by Horner's rule over VLAN + 6 octets. */
static uint32_t hash_raw(vlan_id_t vlan, const mac_addr_t *mac)
{
    uint32_t h = (uint32_t)vlan;
    for (int i = 0; i < MAC_ADDR_LEN; i++)
        h = h * HASH_BASE + mac->octet[i];   /* wraps mod 2^32: still deterministic */
    return h;
}

void mac_table_init(void)
{
    memset(g_table, 0, sizeof g_table);   /* is_active = false everywhere */
}

unsigned mac_table_hash(vlan_id_t vlan, const mac_addr_t *mac)
{
    return hash_raw(vlan, mac) % MAC_TABLE_SIZE;
}

static bool key_matches(const mac_entry_t *e, vlan_id_t vlan, const mac_addr_t *mac)
{
    return e->is_active && e->vlan == vlan && mac_equal(&e->mac, mac);
}

/* Quiet search. Returns the slot index of the key, or -1. A probe chain ends
 * at the first empty slot (there are no tombstones), or after one full lap. */
static int find_slot(vlan_id_t vlan, const mac_addr_t *mac)
{
    unsigned start = mac_table_hash(vlan, mac);
    for (unsigned n = 0; n < MAC_TABLE_SIZE; n++) {
        unsigned i = (start + n) % MAC_TABLE_SIZE;
        if (!g_table[i].is_active) return -1;
        if (key_matches(&g_table[i], vlan, mac)) return (int)i;
    }
    return -1;
}

/* Quiet insert of a key known to be absent. Returns slot index or -1 if full. */
static int insert_raw(const mac_entry_t *e)
{
    unsigned start = mac_table_hash(e->vlan, &e->mac);
    for (unsigned n = 0; n < MAC_TABLE_SIZE; n++) {
        unsigned i = (start + n) % MAC_TABLE_SIZE;
        if (!g_table[i].is_active) {
            g_table[i] = *e;
            return (int)i;
        }
    }
    return -1;
}

/* Removes slot i and repairs the probe cluster after it (see header comment). */
static void remove_slot(unsigned i)
{
    g_table[i].is_active = false;
    for (unsigned j = (i + 1) % MAC_TABLE_SIZE; g_table[j].is_active;
         j = (j + 1) % MAC_TABLE_SIZE) {
        mac_entry_t moved = g_table[j];
        g_table[j].is_active = false;
        insert_raw(&moved);   /* always succeeds: we just freed at least one slot */
    }
}

mac_learn_result_t mac_table_learn(vlan_id_t vlan, const mac_addr_t *mac,
                                   port_id_t port, uint32_t now_ms)
{
    char ms[MAC_STR_LEN], pa[8], pb[8];
    mac_format(mac, ms);
    port_label(port, pa);

    if (mac_is_multicast(mac)) {
        trace_step(TRACE_L2, "learn: %s is a group address, a source MAC is never a group; "
                   "not stored", ms);
        return MAC_LEARN_REFRESHED;
    }

    /* Common case first: a known, unmoved source (every frame after the first).
     * One quiet-ish line instead of the full walk-through. */
    {
        int hit = find_slot(vlan, mac);
        if (hit >= 0 && (g_table[hit].is_static || g_table[hit].port == port)) {
            mac_entry_t *e = &g_table[hit];
            unsigned h0 = mac_table_hash(vlan, mac);
            if (e->is_static) {
                trace_step(TRACE_L2, "learn: (VLAN %u, %s) is a static entry, bucket %d: "
                           "learning never overrides it", (unsigned)vlan, ms, hit);
            } else {
                e->last_seen_ms = now_ms;
                trace_step(TRACE_L2, "learn: (VLAN %u, %s) hash -> bucket %u%s, already on "
                           "port %s: REFRESHED", (unsigned)vlan, ms, h0,
                           (unsigned)hit != h0 ? " (found after probing)" : "", pa);
            }
            return MAC_LEARN_REFRESHED;
        }
    }

    /* New or moved: show the key and the arithmetic, then follow the probes. */
    uint32_t raw = hash_raw(vlan, mac);
    unsigned start = raw % MAC_TABLE_SIZE;
    trace_step(TRACE_L2, "learn: key = (VLAN %u, %s) seen on port %s", (unsigned)vlan, ms, pa);
    trace_detail("hash: Horner over [vlan, 6 octets] base %u -> %lu; %lu mod %u = bucket %u",
                 HASH_BASE, (unsigned long)raw, (unsigned long)raw,
                 (unsigned)MAC_TABLE_SIZE, start);

    for (unsigned n = 0; n < MAC_TABLE_SIZE; n++) {
        unsigned i = (start + n) % MAC_TABLE_SIZE;
        mac_entry_t *e = &g_table[i];

        if (!e->is_active) {
            mac_entry_t fresh;
            memset(&fresh, 0, sizeof fresh);
            fresh.mac = *mac;
            fresh.vlan = vlan;
            fresh.port = port;
            fresh.is_active = true;
            fresh.last_seen_ms = now_ms;
            *e = fresh;
            trace_detail("bucket %u is empty: NEW entry stored (%s on port %s)", i, ms, pa);
            return MAC_LEARN_NEW;
        }
        if (key_matches(e, vlan, mac)) {
            if (e->is_static) {
                trace_detail("bucket %u: static entry (port %s); learning never overrides it",
                             i, (port_label(e->port, pb), pb));
                return MAC_LEARN_REFRESHED;
            }
            if (e->port == port) {
                e->last_seen_ms = now_ms;
                trace_detail("bucket %u: already known on port %s: REFRESHED (age reset)", i, pa);
                return MAC_LEARN_REFRESHED;
            }
            port_label(e->port, pb);
            trace_detail("bucket %u: was on port %s, now on port %s: MOVED "
                         "(the device was re-plugged)", i, pb, pa);
            e->port = port;
            e->last_seen_ms = now_ms;
            return MAC_LEARN_MOVED;
        }
        {
            char other[MAC_STR_LEN];
            mac_format(&e->mac, other);
            trace_detail("bucket %u taken by (VLAN %u, %s), trying %u", i,
                         (unsigned)e->vlan, other, (i + 1) % MAC_TABLE_SIZE);
        }
    }
    trace_detail("every one of the %u buckets is taken: TABLE FULL, nothing learned",
                 (unsigned)MAC_TABLE_SIZE);
    return MAC_LEARN_TABLE_FULL;
}

bool mac_table_add_static(vlan_id_t vlan, const mac_addr_t *mac, port_id_t port)
{
    char ms[MAC_STR_LEN], pa[8];
    mac_entry_t e;
    int slot = find_slot(vlan, mac);

    memset(&e, 0, sizeof e);
    e.mac = *mac;
    e.vlan = vlan;
    e.port = port;
    e.is_active = true;
    e.is_static = true;
    e.last_seen_ms = platform_millis();

    mac_format(mac, ms);
    port_label(port, pa);
    if (slot >= 0) {
        g_table[slot] = e;
    } else if ((slot = insert_raw(&e)) < 0) {
        trace_step(TRACE_L2, "static entry (VLAN %u, %s): table full", (unsigned)vlan, ms);
        return false;
    }
    {
        char dest[24];
        if (port == PORT_CPU) snprintf(dest, sizeof dest, "routing engine (CPU)");
        else snprintf(dest, sizeof dest, "port %s", pa);
        trace_step(TRACE_L2, "static entry: (VLAN %u, %s) -> %s, bucket %d; never aged out",
                   (unsigned)vlan, ms, dest, slot);
    }
    return true;
}

bool mac_table_lookup(vlan_id_t vlan, const mac_addr_t *mac, port_id_t *out_port)
{
    int i = find_slot(vlan, mac);
    if (i < 0) return false;
    if (out_port) *out_port = g_table[i].port;
    return true;
}

static unsigned flush_matching(bool any_vlan, vlan_id_t vlan, port_id_t port)
{
    unsigned removed = 0;
    /* Restart the scan after each removal: remove_slot may shuffle entries. */
    bool again = true;
    while (again) {
        again = false;
        for (unsigned i = 0; i < MAC_TABLE_SIZE; i++) {
            mac_entry_t *e = &g_table[i];
            if (e->is_active && !e->is_static && e->port == port &&
                (any_vlan || e->vlan == vlan)) {
                char ms[MAC_STR_LEN];
                mac_format(&e->mac, ms);
                trace_detail("removing (VLAN %u, %s) from bucket %u", (unsigned)e->vlan, ms, i);
                remove_slot(i);
                removed++;
                again = true;
                break;
            }
        }
    }
    return removed;
}

unsigned mac_table_flush_port(port_id_t port)
{
    char pa[8];
    unsigned n;
    port_label(port, pa);
    n = flush_matching(true, 0, port);
    if (n > 0)
        trace_step(TRACE_L2, "MAC table: flushed %u dynamic entr%s learned on port %s",
                   n, n == 1 ? "y" : "ies", pa);
    return n;
}

unsigned mac_table_flush_vlan_port(vlan_id_t vlan, port_id_t port)
{
    char pa[8];
    unsigned n;
    port_label(port, pa);
    n = flush_matching(false, vlan, port);
    if (n > 0)
        trace_step(TRACE_L2, "MAC table: flushed %u dynamic entr%s of VLAN %u on port %s",
                   n, n == 1 ? "y" : "ies", (unsigned)vlan, pa);
    return n;
}

unsigned mac_table_age(uint32_t now_ms, uint32_t max_age_ms)
{
    unsigned removed = 0;
    bool again = true;
    while (again) {
        again = false;
        for (unsigned i = 0; i < MAC_TABLE_SIZE; i++) {
            mac_entry_t *e = &g_table[i];
            /* Unsigned subtraction keeps working when the 32-bit clock wraps. */
            if (e->is_active && !e->is_static &&
                (uint32_t)(now_ms - e->last_seen_ms) > max_age_ms) {
                char ms[MAC_STR_LEN], pa[8];
                mac_format(&e->mac, ms);
                port_label(e->port, pa);
                trace_step(TRACE_L2, "aging: (VLAN %u, %s) on port %s silent for %lu ms "
                           "(limit %lu): removed from bucket %u",
                           (unsigned)e->vlan, ms, pa,
                           (unsigned long)(uint32_t)(now_ms - e->last_seen_ms),
                           (unsigned long)max_age_ms, i);
                remove_slot(i);
                removed++;
                again = true;
                break;
            }
        }
    }
    return removed;
}

unsigned mac_table_count(void)
{
    unsigned n = 0;
    for (unsigned i = 0; i < MAC_TABLE_SIZE; i++)
        if (g_table[i].is_active) n++;
    return n;
}

void mac_table_print(void)
{
    uint32_t now = platform_millis();
    printf("\nMAC address table: %u of %u buckets used\n", mac_table_count(),
           (unsigned)MAC_TABLE_SIZE);
    printf("  %-6s %-5s %-17s %-5s %-8s %s\n", "bucket", "VLAN", "MAC", "port", "type", "age");
    for (unsigned i = 0; i < MAC_TABLE_SIZE; i++) {
        const mac_entry_t *e = &g_table[i];
        if (!e->is_active) {
            /* Like print_table() in the prototype, but a run of empty buckets
             * is shown once as "a-b ---" to keep the table short. */
            unsigned last = i;
            while (last + 1 < MAC_TABLE_SIZE && !g_table[last + 1].is_active) last++;
            if (last > i) {
                char range[16];
                snprintf(range, sizeof range, "%u-%u", i, last);
                printf("  %-6s ---\n", range);
            } else {
                printf("  %-6u ---\n", i);
            }
            i = last;
        } else {
            char ms[MAC_STR_LEN], pa[8], age[16];
            mac_format(&e->mac, ms);
            port_label(e->port, pa);
            if (e->is_static) snprintf(age, sizeof age, "-");
            else snprintf(age, sizeof age, "%lus",
                          (unsigned long)((uint32_t)(now - e->last_seen_ms) / 1000u));
            printf("  %-6u %-5u %-17s %-5s %-8s %s\n", i, (unsigned)e->vlan, ms, pa,
                   e->is_static ? "static" : "dynamic", age);
        }
    }
    printf("\n");
}
