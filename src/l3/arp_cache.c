/*
 * arp_cache.c - IPv4 -> MAC cache.
 *
 * Eight entries and a linear search: at this size a hash table would cost more
 * code than it saves (Weiss: pick the structure that fits the data). The MAC
 * table next door is the one that earns its hash function. No heap: the cache
 * is embedded in whoever owns it (a host or a router SVI).
 */

#include "arp_cache.h"

#include "ipv4_addr.h"
#include "mac_addr.h"
#include "platform.h"

#include <stdio.h>
#include <string.h>

void arp_cache_init(arp_cache_t *c)
{
    memset(c, 0, sizeof *c);   /* valid = false for every slot */
}

bool arp_cache_lookup(const arp_cache_t *c, ipv4_addr_t ip, mac_addr_t *out_mac)
{
    for (unsigned i = 0; i < ARP_CACHE_SIZE; i++) {
        if (c->entries[i].valid && c->entries[i].ip == ip) {
            if (out_mac) *out_mac = c->entries[i].mac;
            return true;
        }
    }
    return false;
}

void arp_cache_insert(arp_cache_t *c, ipv4_addr_t ip, const mac_addr_t *mac, uint32_t now_ms)
{
    int slot = -1;

    for (unsigned i = 0; i < ARP_CACHE_SIZE; i++)   /* 1. already cached? update */
        if (c->entries[i].valid && c->entries[i].ip == ip) { slot = (int)i; break; }

    if (slot < 0)                                   /* 2. a free slot? */
        for (unsigned i = 0; i < ARP_CACHE_SIZE; i++)
            if (!c->entries[i].valid) { slot = (int)i; break; }

    if (slot < 0) {                                 /* 3. full: evict the oldest */
        slot = 0;
        for (unsigned i = 1; i < ARP_CACHE_SIZE; i++)
            if ((uint32_t)(c->entries[i].learned_ms) < (uint32_t)(c->entries[slot].learned_ms))
                slot = (int)i;
    }
    c->entries[slot].ip = ip;
    c->entries[slot].mac = *mac;
    c->entries[slot].valid = true;
    c->entries[slot].learned_ms = now_ms;
}

void arp_cache_print(const arp_cache_t *c, const char *owner_label)
{
    uint32_t now = platform_millis();
    bool any = false;

    printf("\nARP cache of %s\n", owner_label ? owner_label : "?");
    for (unsigned i = 0; i < ARP_CACHE_SIZE; i++) {
        char ip[IPV4_STR_LEN], mac[MAC_STR_LEN];
        if (!c->entries[i].valid) continue;
        if (!any) printf("  %-16s %-17s %s\n", "IP address", "MAC address", "age");
        any = true;
        printf("  %-16s %-17s %lus\n", ipv4_format(c->entries[i].ip, ip),
               mac_format(&c->entries[i].mac, mac),
               (unsigned long)((uint32_t)(now - c->entries[i].learned_ms) / 1000u));
    }
    if (!any) printf("  (empty)\n");
}
