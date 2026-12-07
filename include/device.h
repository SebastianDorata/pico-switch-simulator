#ifndef DEVICE_H
#define DEVICE_H

/*
 * device.h - device identity: a name (manufacturer + product) becomes a MAC.
 *
 * Layer of the network: sits between the physical and data-link layers - it
 * answers "who is this thing that just plugged in?" and produces the Layer 2
 * address it will use.
 *
 * Grew out of: prototypes/device.h + NewDevice.c (the DeviceName struct and
 * the manufacturer/product prompts) and prototypes/convert.c (the name -> hex
 * step). Differences from the prototypes:
 *   - No stdin and no heap here: console.c does the prompting, this module
 *     only fills a caller-owned DeviceName (small MCU, deterministic memory).
 *   - Digits are kept as well as letters when stripping the name, so
 *     "iPhone 14" and "iPhone 15" produce different hex and different MACs.
 *     (convert.c kept letters only.)
 */

#include "net_types.h"

/* Kept exactly from the prototype. fullName = "manufacturer product". */
typedef struct {
    char manufacturer[50];
    char productName[50];
    char fullName[101];
} DeviceName;

/* Copies manufacturer and product (truncating to fit, always NUL terminated;
 * NULL is treated as "") and rebuilds fullName as "manufacturer product".
 * Never reads stdin. Replaces setDeviceName() from the prototype. */
void     device_name_set(DeviceName *dn, const char *manufacturer,
                         const char *product);

#define  DEVICE_HEX_STR_LEN (101 * 3)

/* Keeps only letters and digits of dn->fullName (spaces, punctuation dropped)
 * and writes their ASCII codes as upper-case hex pairs separated by ':'
 * ("Apple" -> "41:70:70:6C:65"). Original case is preserved.
 * out_len is the size of out in bytes; output is truncated at a whole pair and
 * always NUL terminated (if out_len > 0). Returns the number of characters
 * actually encoded. This is the convert.c step. */
size_t   device_name_to_hex(const DeviceName *dn, char *out, size_t out_len);

/* FNV-1a 32-bit hash over the letters and digits of text, each upper-cased
 * first (so "Cisco" and "CISCO" hash equally, "Cisco 2960" and "Cisco2960"
 * too). Deterministic, O(n). NULL hashes like "" (the FNV offset basis
 * 2166136261). Offset basis 2166136261, prime 16777619. */
uint32_t device_hash_text(const char *text);

/* Derives the device MAC and narrates the steps via trace (hex string, the
 * two hashes, OUI/NIC split, I/G and U/L bit explanation, final address).
 * OUI (first 3 octets) = low 24 bits of device_hash_text(manufacturer),
 * NIC (last 3 octets)  = low 24 bits of device_hash_text(productName).
 * Then the I/G bit (0x01 of octet 0) is cleared (unicast) and the U/L bit
 * (0x02 of octet 0) is set (locally administered, because we invented it). */
void     device_derive_mac(const DeviceName *dn, mac_addr_t *out);

/* Number of built-in default identities (at least 3). */
unsigned device_preset_count(void);

/* Default identity number index; wraps modulo device_preset_count(). Never
 * NULL. Used as the bracketed default in the identity prompt: main.c hands
 * out the presets in turn, one per plug-in, so a re-plugged port is treated
 * as a different device arriving. */
const DeviceName *device_preset(unsigned index);

#endif /* DEVICE_H */
