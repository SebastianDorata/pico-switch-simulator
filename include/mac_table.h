#ifndef MAC_TABLE_H
#define MAC_TABLE_H

/*
 * mac_table.h - the switch's MAC address table (a.k.a. CAM / forwarding table).
 *
 * Layer of the network: Layer 2. This is the data structure that makes a
 * switch different from a hub: it remembers which port each source MAC was
 * last seen on, so later frames to that MAC go out one port instead of all.
 *
 * Grew out of: prototypes/HashMap.c (InstantiateSwitch -> mac_table_init,
 * print_table -> mac_table_print, SWITCH_SIZE for the port count). The
 * prototype used an array of pointers with NULL = empty; here the table is a
 * fixed array of entries with an is_active flag instead, because there is no
 * heap. Reference: Sedgewick, Algorithms in C, ch.14 (hashing, open
 * addressing with linear probing).
 *
 * Design: fixed array of MAC_TABLE_SIZE entries. The key is (vlan, mac): the
 * same MAC in two VLANs is two separate entries (separate broadcast domains,
 * "independent VLAN learning"). Collisions use linear probing. Deleting an
 * entry must not break probe chains, so the entries in the cluster that
 * follows a removed slot are pulled out and re-inserted (Sedgewick's method,
 * no tombstones; see mac_table.c).
 *
 * Narration: this module narrates its own work via trace (hash value, bucket,
 * probes, new/refreshed/moved), except mac_table_age and mac_table_lookup
 * which stay quiet unless something is removed.
 */

#include "net_types.h"

typedef struct {
    mac_addr_t mac;
    vlan_id_t  vlan;
    port_id_t  port;
    bool       is_active;     /* slot holds a live entry */
    bool       is_static;     /* installed by hand/router: never aged or flushed */
    uint32_t   last_seen_ms;  /* platform_millis() of the last frame from it */
} mac_entry_t;

typedef enum {
    MAC_LEARN_NEW,         /* a new entry was created */
    MAC_LEARN_REFRESHED,   /* known, same port: timestamp updated */
    MAC_LEARN_MOVED,       /* known, different port: entry now points at new port */
    MAC_LEARN_TABLE_FULL   /* no free slot; nothing learned */
} mac_learn_result_t;

/* Empties the table completely (including static entries). Was
 * InstantiateSwitch(). Safe to call repeatedly. */
void     mac_table_init(void);

/* Hash of (vlan, mac) into 0..MAC_TABLE_SIZE-1. Deterministic. Horner's rule
 * over the VLAN id and the six octets with base 131, then modulo
 * MAC_TABLE_SIZE (see mac_table.c). */
unsigned mac_table_hash(vlan_id_t vlan, const mac_addr_t *mac);

/* Source-MAC learning. Looks up (vlan, mac): if absent inserts (NEW); if
 * present on the same port refreshes last_seen_ms (REFRESHED); if present on
 * another port updates the port (MOVED). A static entry is never overwritten
 * or moved by learning: it returns REFRESHED and changes nothing. Never learns
 * broadcast/multicast sources (returns REFRESHED without storing). Returns
 * MAC_LEARN_TABLE_FULL if there is no slot. */
mac_learn_result_t mac_table_learn(vlan_id_t vlan, const mac_addr_t *mac,
                                   port_id_t port, uint32_t now_ms);

/* Installs a permanent entry (is_static = true) for (vlan, mac) -> port;
 * replaces an existing entry for the same key. Returns false when full. */
bool     mac_table_add_static(vlan_id_t vlan, const mac_addr_t *mac,
                              port_id_t port);

/* Finds (vlan, mac). On success stores the port in *out_port (may be NULL if
 * the caller only wants existence) and returns true. Does not refresh
 * timestamps. */
bool     mac_table_lookup(vlan_id_t vlan, const mac_addr_t *mac,
                          port_id_t *out_port);

/* Removes every DYNAMIC entry whose port == port (any VLAN). Static entries
 * stay. Returns the number removed. Called when a link goes down. */
unsigned mac_table_flush_port(port_id_t port);

/* Same, but only for one VLAN (used when a port changes VLAN). */
unsigned mac_table_flush_vlan_port(vlan_id_t vlan, port_id_t port);

/* Removes dynamic entries with (now_ms - last_seen_ms) > max_age_ms (use
 * unsigned subtraction so millisecond wrap-around works). Returns the count
 * removed and narrates each removal. */
unsigned mac_table_age(uint32_t now_ms, uint32_t max_age_ms);

/* Number of active entries (static included). */
unsigned mac_table_count(void);

/* Prints the whole table as a bucket-indexed teaching table (bucket number,
 * VLAN, MAC, port (1-based), static/dynamic, age), empty buckets shown as
 * "---" like print_table() in the prototype. Uses printf. */
void     mac_table_print(void);

#endif /* MAC_TABLE_H */
