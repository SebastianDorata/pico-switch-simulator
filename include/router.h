#ifndef ROUTER_H
#define ROUTER_H

/*
 * router.h - the Layer 3 routing engine ("inter-VLAN routing", a.k.a. the
 * switch's CPU / SVIs).
 *
 * Layer of the network: Layer 3. Hosts in different VLANs cannot reach each
 * other at Layer 2 (different broadcast domains), so they send to their
 * default gateway, which is one SVI (switch virtual interface) per VLAN. The
 * router receives such frames via PORT_CPU, looks at the destination IP,
 * decrements the TTL, rewrites the Ethernet header and sends the packet out on
 * the destination VLAN.
 *
 * One router MAC (from config.h ROUTER_MAC_INIT) is shared by every SVI. It is
 * installed as a static MAC-table entry per VLAN pointing at PORT_CPU.
 *
 * Static storage, no heap. Narration (trace, L3) is done here for every step:
 * ARP replies, route lookup, TTL, L2 rewrite, drops.
 */

#include "arp_cache.h"
#include "frame.h"
#include "net_types.h"

/* How the router puts a frame onto a VLAN: netsim implements this by calling
 * switch_ingress_cpu / enqueueing. The frame pointer is valid only during the
 * call. */
typedef void (*router_tx_fn)(vlan_id_t vlan, const eth_frame_t *frame);

/* One SVI = the router's interface in one VLAN. */
typedef struct {
    bool        in_use;
    vlan_id_t   vlan;
    ipv4_addr_t ip;               /* the gateway address, e.g. 192.168.10.1 */
    uint8_t     prefix_len;       /* e.g. 24 */
    arp_cache_t arp;              /* neighbours seen on this VLAN */
    bool        has_pending;      /* one routed packet waiting for ARP */
    ipv4_packet_t pending;        /* the packet (TTL already decremented) */
    ipv4_addr_t pending_next_hop; /* IP whose MAC we asked for */
} svi_t;

/* Clears all SVIs and stores the transmit callback. Safe to call repeatedly.
 * Does not touch vlan or mac_table. */
void router_init(router_tx_fn tx);

/* The shared router MAC (never NULL). */
const mac_addr_t *router_mac(void);

/* Creates an SVI for vlan with address ip/prefix_len. Also calls
 * vlan_set_cpu_member(vlan, true) and mac_table_add_static(vlan, router_mac,
 * PORT_CPU), and narrates. Returns false if the VLAN does not exist
 * (vlan_exists), an SVI for it already exists, or the SVI table (VLAN_TABLE_SIZE
 * entries) is full. */
bool router_add_svi(vlan_id_t vlan, ipv4_addr_t ip, uint8_t prefix_len);

/* The SVI for a VLAN, or NULL. Pointer valid until the next router_init. */
const svi_t *router_svi_for_vlan(vlan_id_t vlan);

/* Handles a frame the switch delivered to PORT_CPU on the given VLAN:
 *  - Ethernet dst must be broadcast or the router MAC, else ignore silently.
 *  - ARP (any op): learn sender into that SVI's arp cache. ARP request whose
 *    target is the SVI ip -> send ARP reply. ARP reply -> if a pending packet
 *    was waiting for this sender, rewrite and transmit it.
 *  - IPv4 ICMP echo request addressed to an SVI ip (any SVI) -> echo reply
 *    (sent out on the VLAN it arrived on, to the sender's MAC).
 *  - IPv4 for another connected subnet: route. Pick the SVI with the longest
 *    matching prefix among in-use SVIs; decrement TTL (drop and narrate if it
 *    reaches 0); next hop = destination (directly connected); resolve via that
 *    SVI's ARP cache; on a miss hold this one packet in svi_t.pending (replacing
 *    any older one) and broadcast an ARP request; on a hit rewrite src MAC =
 *    router MAC, dst MAC = resolved, and transmit on the egress VLAN.
 *  - No matching connected subnet -> narrate "no route" and drop. */
void router_receive(vlan_id_t vlan, const eth_frame_t *frame);

/* Call when the wire is idle: for every SVI still holding a pending packet,
 * narrate the ARP timeout, drop the packet, and clear it. Returns how many
 * were dropped. */
unsigned router_report_unresolved(void);

/* Prints the connected routes (VLAN, network/prefix, interface IP, MAC). */
void router_print_routes(void);

/* Prints every SVI's ARP cache via arp_cache_print. */
void router_print_arp(void);

#endif /* ROUTER_H */
