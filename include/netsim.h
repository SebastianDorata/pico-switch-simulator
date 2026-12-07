#ifndef NETSIM_H
#define NETSIM_H

/*
 * netsim.h - "the wire": glues hosts, the switch and the router together and
 * moves frames between them.
 *
 * Layer of the network: Layer 1 as a simulation concept (the cables), plus
 * orchestration of the whole plug-in story (see the contract: link up ->
 * identity -> IP -> gratuitous ARP -> learning/flooding -> gateway ping).
 *
 * Event-driven, no recursion: netsim owns a FIFO of pending frames
 * (FRAME_QUEUE_SIZE entries, each tagged with where it entered: a front-panel
 * port or the router + VLAN). Hosts and the router only ENQUEUE (via their tx
 * callbacks). netsim_run() pops one frame at a time and hands it to
 * switch_ingress / switch_ingress_cpu; the switch's deliver callback (also
 * owned here) hands a copy to the receiving host_receive / router_receive,
 * which may enqueue replies. A full queue drops the frame and narrates it.
 *
 * Owns: the host_t array (one per port), the queue, the router tx and the
 * switch deliver callbacks. Static storage, no heap.
 */

#include "device.h"
#include "host.h"
#include "net_types.h"

/* Resets mac_table, vlan, switch (all links down), router (then adds SVIs for
 * the default VLANs 10 and 20 following the addressing rule: VLAN v ->
 * 192.168.v.1/24), all hosts (detached) and the frame queue. Installs the
 * callbacks. Safe to call repeatedly (tests do). */
void netsim_init(void);

/* Registers a hook invoked for every frame received by, or sent from, a
 * front-panel port (the Pico blinks that port's LED). NULL disables. */
void netsim_set_activity_hook(void (*hook)(port_id_t port));

/* A device was plugged into port. Does, in order: if a host is already
 * attached remove it first; derive the MAC (device_derive_mac); if it
 * collides with an attached host or the router MAC, increment the last octet
 * until unique and narrate; compute IP config from the port's VLAN (addressing
 * rule: 192.168.v.(11+port)/24, gateway 192.168.v.1); host_init;
 * switch_set_link(up); host_announce; netsim_run; ping the gateway;
 * netsim_run; print the summary tables. Returns false (and attaches nothing)
 * if port is out of range, name is NULL, or the port's VLAN has no SVI. */
bool netsim_port_link_up(port_id_t port, const DeviceName *name);

/* Device removed: switch_set_link(down) (flushes its MACs), host detached and
 * its ARP state cleared. No-op (with narration) if nothing was attached. */
void netsim_port_link_down(port_id_t port);

/* Sends one ping from the host on src_port to dst_ip and runs the wire to
 * idle. Returns true iff an echo reply came back. Returns false if no host is
 * attached on src_port. */
bool netsim_ping(port_id_t src_port, ipv4_addr_t dst_ip);

/* Moves port into vlan (creating the VLAN, named "VLANnn", and its SVI
 * 192.168.v.1/24 on demand), flushes the port's MAC entries, and if a host is
 * attached re-addresses it for the new VLAN (new IP/gateway, keeps its MAC),
 * re-announces and runs. Returns false for an invalid port/VLAN id or if the
 * VLAN table is full. */
bool netsim_set_port_vlan(port_id_t port, vlan_id_t vlan);

/* Drains the frame queue (FIFO, one frame at a time), then reports unresolved
 * ARP for every attached host and the router, then drains again if the
 * reports caused new traffic (not expected). Returns when the wire is idle. */
void netsim_run(void);

/* Periodic housekeeping; forwards to switch_tick. */
void netsim_tick(uint32_t now_ms);

/* The host attached to port, or NULL if none / port out of range. */
const host_t *netsim_host(port_id_t port);

/* Prints a table of attached hosts (port 1-based, name, MAC, IP, gateway). */
void netsim_print_hosts(void);

/* Prints every attached host's ARP cache plus the router's. */
void netsim_print_host_arp(void);

#endif /* NETSIM_H */
