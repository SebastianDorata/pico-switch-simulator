#ifndef ARP_CACHE_H
#define ARP_CACHE_H

/*
 * arp_cache.h - IPv4 address -> MAC address cache (ARP table).
 *
 * Layer of the network: Layer 3 / 2 boundary. ARP answers "I know the IP I
 * want to reach; what MAC do I put in the Ethernet header?". Every host and
 * every router SVI owns one of these.
 *
 * Unlike the singleton modules this is an INSTANCE struct, so callers embed
 * it (host_t, svi_t). Tiny fixed array, linear search: with 8 entries a hash
 * table would be more code than it saves (Weiss: choose the structure that
 * fits the size of the data). No heap.
 */

#include "config.h"
#include "net_types.h"

typedef struct {
    ipv4_addr_t ip;
    mac_addr_t  mac;
    bool        valid;
    uint32_t    learned_ms;   /* when inserted/updated; eviction picks oldest */
} arp_entry_t;

typedef struct {
    arp_entry_t entries[ARP_CACHE_SIZE];
} arp_cache_t;

/* Marks every entry invalid. */
void arp_cache_init(arp_cache_t *c);

/* Finds ip. On success copies the MAC into *out_mac (may be NULL) and returns
 * true. */
bool arp_cache_lookup(const arp_cache_t *c, ipv4_addr_t ip, mac_addr_t *out_mac);

/* Stores ip -> mac. If ip is already cached the entry is updated in place;
 * otherwise a free slot is used; if the cache is full the entry with the
 * smallest learned_ms (the oldest) is
 * evicted. Does not narrate; callers narrate what they learned. */
void arp_cache_insert(arp_cache_t *c, ipv4_addr_t ip, const mac_addr_t *mac,
                      uint32_t now_ms);

/* Prints the cache (plain printf, so it shows even when narration is off) under a heading naming the owner, e.g.
 * "ARP cache of host on port 1". Prints "(empty)" when no valid entries. */
void arp_cache_print(const arp_cache_t *c, const char *owner_label);

#endif /* ARP_CACHE_H */
