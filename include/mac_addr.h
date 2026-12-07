#ifndef MAC_ADDR_H
#define MAC_ADDR_H

/*
 * mac_addr.h - helpers for 48-bit Ethernet (MAC) addresses.
 *
 * Layer of the network: Layer 2 (data link). Pure functions, no state, no
 * narration.
 *
 * Grew out of: the hex "41:70:70..." printing in prototypes/convert.c - the
 * colon-separated upper-case hex style is the same.
 *
 * The two low bits of the FIRST octet carry meaning:
 *   bit 0 (0x01) I/G: 0 = individual (unicast), 1 = group (multicast).
 *   bit 1 (0x02) U/L: 0 = universally administered (burned-in by a vendor),
 *                     1 = locally administered (made up by software).
 */

#include "net_types.h"

#define MAC_STR_LEN 18   /* "AA:BB:CC:DD:EE:FF" + NUL */

/* ff:ff:ff:ff:ff:ff - the Layer 2 broadcast address. */
extern const mac_addr_t MAC_BROADCAST;

/* True when all six octets of a and b match. */
bool  mac_equal(const mac_addr_t *a, const mac_addr_t *b);

/* True only for ff:ff:ff:ff:ff:ff. */
bool  mac_is_broadcast(const mac_addr_t *m);

/* True when the I/G bit is set. Broadcast is also multicast, so this returns
 * true for ff:ff:ff:ff:ff:ff as well. */
bool  mac_is_multicast(const mac_addr_t *m);

/* True when the U/L bit is set (software-assigned address). */
bool  mac_is_locally_administered(const mac_addr_t *m);

/* Writes "AA:BB:CC:DD:EE:FF" (upper-case hex, NUL terminated) into out and
 * returns out, so it can be used directly as a printf argument. out must hold
 * MAC_STR_LEN bytes. */
char *mac_format(const mac_addr_t *m, char out[MAC_STR_LEN]);

/* Parses exactly six two-digit hex octets separated by ':' (either case).
 * Returns true and fills *out on success. Returns false (and leaves *out
 * untouched) for NULL, wrong length, missing separators or non-hex digits. */
bool  mac_parse(const char *text, mac_addr_t *out);

#endif /* MAC_ADDR_H */
