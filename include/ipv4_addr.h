#ifndef IPV4_ADDR_H
#define IPV4_ADDR_H

/*
 * ipv4_addr.h - helpers for IPv4 addresses and subnet masks.
 *
 * Layer of the network: Layer 3 (network). Pure functions, no state, no
 * narration.
 *
 * Addresses are plain uint32_t in host byte order (see net_types.h), so
 * subnet tests are just bitwise AND (K&R section 2.9, bitwise operators).
 */

#include "net_types.h"

#define IPV4_STR_LEN 16   /* "255.255.255.255" + NUL */

/* Builds an address from four octets: IPV4(192,168,10,1) == 0xC0A80A01.
 * Arguments are evaluated once each; pass constants or plain values. */
#define IPV4(a,b,c,d) ((ipv4_addr_t)((((uint32_t)(a) & 0xFFu) << 24) | \
                                     (((uint32_t)(b) & 0xFFu) << 16) | \
                                     (((uint32_t)(c) & 0xFFu) <<  8) | \
                                      ((uint32_t)(d) & 0xFFu)))

/* Writes dotted-quad text ("192.168.10.1") into out and returns out.
 * out must hold IPV4_STR_LEN bytes. */
char       *ipv4_format(ipv4_addr_t ip, char out[IPV4_STR_LEN]);

/* Parses "a.b.c.d" with each part 0..255 (decimal, no signs, no spaces, no
 * trailing text). Returns true and fills *out; false on any malformed input
 * (*out untouched). */
bool        ipv4_parse(const char *text, ipv4_addr_t *out);

/* Netmask for a prefix length: 24 -> 0xFFFFFF00. prefix_len 0 -> 0, values
 * above 32 are clamped to 32. */
ipv4_addr_t ipv4_netmask(uint8_t prefix_len);

/* True when a and b are on the same subnet for the given prefix length. */
bool        ipv4_same_subnet(ipv4_addr_t a, ipv4_addr_t b, uint8_t prefix_len);

#endif /* IPV4_ADDR_H */
