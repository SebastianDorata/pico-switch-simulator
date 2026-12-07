#ifndef SWITCH_CORE_H
#define SWITCH_CORE_H

/*
 * switch_core.h - the forwarding engine: learn, flood, forward, filter.
 *
 * Layer of the network: Layer 2. This is the heart of the simulator; it ties
 * together mac_table.h (what we know) and vlan.h (who is in which broadcast
 * domain).
 *
 * Decision for a frame arriving on an access port (switch_ingress):
 *   1. Classify: vlan = vlan_get_port(ingress). If VLAN_NONE or the link is
 *      down, drop with narration.
 *   2. Learn: mac_table_learn(vlan, frame->src, ingress, now).
 *   3. If dst is broadcast/multicast, or a unicast with no table entry
 *      ("unknown unicast"): FLOOD = deliver a copy to every link-up member of
 *      the VLAN except the ingress port, plus PORT_CPU if it is a member of
 *      the VLAN and is not the ingress. Narrate the ports included and the
 *      ports excluded and why (other VLAN / link down / ingress).
 *   4. Otherwise known unicast: look up the egress port. If it equals the
 *      ingress port, FILTER (drop, same segment). If it is PORT_CPU, or a
 *      link-up front-panel port, deliver to that port only. If it is a
 *      front-panel port whose link is down, drop with narration.
 *
 * switch_ingress_cpu does the same for a frame the routing engine sends: the
 * ingress is PORT_CPU in the given VLAN. The router MAC is learned/static as
 * PORT_CPU, so no flooding to PORT_CPU back to itself. Learning is skipped for
 * the CPU's source MAC if a static entry exists (mac_table_learn guarantees
 * that).
 *
 * Delivery is a callback so this module knows nothing about hosts or the
 * router (netsim wires them up). The callback is invoked once per egress port;
 * the frame pointer is only valid during the call (copy if you keep it).
 */

#include "frame.h"
#include "net_types.h"

/* egress_port is a front-panel port or PORT_CPU; vlan is the frame's VLAN. */
typedef void (*switch_deliver_fn)(port_id_t egress_port, vlan_id_t vlan,
                                  const eth_frame_t *frame);

/* Resets link state (all ports down) and stores the delivery callback. Does
 * NOT reset mac_table or vlan (netsim_init resets those in the right order).
 * deliver may be NULL (frames are then dropped silently after decisions). */
void switch_init(switch_deliver_fn deliver);

/* Sets a front-panel port's link state and narrates it. Going down flushes
 * that port's dynamic MAC entries (mac_table_flush_port). Out-of-range ports
 * are ignored. */
void switch_set_link(port_id_t port, bool up);

/* True if the port is a front-panel port with link up. PORT_CPU is always up
 * (returns true for it). Out of range -> false. */
bool switch_link_is_up(port_id_t port);

/* Handles a frame received on a front-panel port (see decision list above).
 * Uses platform_millis() as "now" for learning. Narrates every decision. */
void switch_ingress(port_id_t ingress_port, const eth_frame_t *frame);

/* Handles a frame originated by the routing engine for the given VLAN. */
void switch_ingress_cpu(vlan_id_t vlan, const eth_frame_t *frame);

/* Periodic housekeeping: ages the MAC table with MAC_AGING_MS. Cheap; call
 * from the main loop. */
void switch_tick(uint32_t now_ms);

#endif /* SWITCH_CORE_H */
