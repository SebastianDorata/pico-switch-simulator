#ifndef VLAN_H
#define VLAN_H

/*
 * vlan.h - VLAN definitions and access-port membership.
 *
 * Layer of the network: Layer 2. A VLAN is a broadcast domain: a broadcast
 * frame is only flooded to ports in the same VLAN as the ingress port.
 *
 * Model: each front-panel port is an ACCESS port in exactly one VLAN (frames
 * are untagged). The internal PORT_CPU (routing engine) is a member of every
 * VLAN that has an SVI (virtual routing interface); it is tracked separately
 * with vlan_set_cpu_member rather than via vlan_set_port.
 *
 * Static storage, no heap: fixed table of VLAN_TABLE_SIZE entries.
 *
 * Narration: vlan_create / vlan_set_port narrate (trace, L2). Queries do not.
 */

#include "net_types.h"

/* Resets everything and loads the defaults: VLAN 10 "USERS" with ports 0,1
 * and VLAN 20 "SERVERS" with port 2 (ports beyond SWITCH_SIZE are ignored).
 * No CPU memberships are set (router_add_svi does that). Safe to call
 * repeatedly. Any port not given a VLAN reads back as VLAN_NONE. */
void      vlan_init(void);

/* Defines a VLAN. Valid ids are 1..254. Returns true if created or if it
 * already exists (name is left unchanged then); false if the id is invalid or
 * the table is full. name is copied (truncated to fit, max 15 chars). */
bool      vlan_create(vlan_id_t vlan, const char *name);

/* True if the VLAN is defined. */
bool      vlan_exists(vlan_id_t vlan);

/* The VLAN's name, or "?" if it does not exist. Pointer stays valid until the
 * next vlan_init. */
const char *vlan_name(vlan_id_t vlan);

/* Puts front-panel port into VLAN vlan (moving it out of its old VLAN).
 * Returns false (changing nothing) if port >= SWITCH_SIZE or the VLAN does not
 * exist. */
bool      vlan_set_port(port_id_t port, vlan_id_t vlan);

/* VLAN of a port, or VLAN_NONE if unassigned or port out of range. */
vlan_id_t vlan_get_port(port_id_t port);

/* Marks whether the routing engine (PORT_CPU) is a member of the VLAN. No-op
 * for a VLAN that does not exist. */
void      vlan_set_cpu_member(vlan_id_t vlan, bool member);

/* True if PORT_CPU belongs to the VLAN. */
bool      vlan_cpu_is_member(vlan_id_t vlan);

/* Writes the front-panel member ports of the VLAN (ascending port id, NOT
 * including PORT_CPU) into out, at most max entries, and returns how many
 * members the VLAN has (writes min(count, max)). out may be NULL when max is
 * 0 to just count. */
size_t    vlan_members(vlan_id_t vlan, port_id_t *out, size_t max);

/* Prints the VLAN table: id, name, member ports (1-based), CPU membership. */
void      vlan_print(void);

#endif /* VLAN_H */
