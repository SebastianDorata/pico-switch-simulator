#ifndef NET_TYPES_H
#define NET_TYPES_H

/*
 * net_types.h - the small vocabulary types every module shares.
 *
 * Layer of the network: spans L2 and L3 (a MAC is L2, an IPv4 address is L3).
 *
 * Why wrap a MAC in a struct instead of passing a bare uint8_t[6]? In C an
 * array decays to a pointer when passed to a function and cannot be assigned
 * with '=' or returned by value. Wrapping it in a struct gives us value
 * semantics: we can copy a MAC with '=', store it inside other structs and
 * return it from functions (K&R section 6.2, structures and functions).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAC_ADDR_LEN 6

/* 48-bit Ethernet address, most significant octet first (the order it is
 * written and sent on the wire). */
typedef struct {
    uint8_t octet[MAC_ADDR_LEN];
} mac_addr_t;

/* IPv4 address in HOST byte order: 192.168.10.1 == 0xC0A80A01.
 * (We never touch real sockets, so there is no need for network byte order.) */
typedef uint32_t ipv4_addr_t;

/* Switch port index. 0-based in code, 1-based in anything printed. */
typedef uint8_t port_id_t;

/* VLAN id. Valid ids are 1..254 in this project. */
typedef uint16_t vlan_id_t;

#define PORT_NONE ((port_id_t)0xFF)   /* "no port" / not found */
#define PORT_CPU  ((port_id_t)0xFE)   /* internal port of the routing engine */
#define VLAN_NONE ((vlan_id_t)0)      /* "no VLAN" / unassigned */

#endif /* NET_TYPES_H */
