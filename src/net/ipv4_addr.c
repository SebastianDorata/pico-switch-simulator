/*
 * ipv4_addr.c - IPv4 address helpers (Layer 3).
 *
 * Addresses are uint32_t in host byte order, so "same subnet" is simply
 * (a & mask) == (b & mask).
 */

#include "ipv4_addr.h"

#include <stdio.h>

char *ipv4_format(ipv4_addr_t ip, char out[IPV4_STR_LEN])
{
    /* Shift each octet down to the low byte and mask it off (K&R 2.9). */
    snprintf(out, IPV4_STR_LEN, "%u.%u.%u.%u",
             (unsigned)((ip >> 24) & 0xFFu), (unsigned)((ip >> 16) & 0xFFu),
             (unsigned)((ip >> 8) & 0xFFu), (unsigned)(ip & 0xFFu));
    return out;
}

bool ipv4_parse(const char *text, ipv4_addr_t *out)
{
    uint32_t result = 0;

    if (text == NULL || out == NULL) {
        return false;
    }
    for (int part = 0; part < 4; part++) {
        unsigned value = 0;
        int digits = 0;

        /* Read 1..3 decimal digits. Anything else (sign, space, letter) is
         * rejected because we only accept digits here. */
        while (*text >= '0' && *text <= '9') {
            value = value * 10u + (unsigned)(*text - '0');
            digits++;
            text++;
            if (digits > 3) {
                return false;
            }
        }
        if (digits == 0 || value > 255u) {
            return false;
        }
        result = (result << 8) | value;

        if (part < 3) {
            if (*text != '.') {
                return false;
            }
            text++;
        }
    }
    if (*text != '\0') {
        return false;   /* trailing junk */
    }
    *out = result;
    return true;
}

ipv4_addr_t ipv4_netmask(uint8_t prefix_len)
{
    if (prefix_len == 0) {
        return 0;       /* shifting a 32-bit value by 32 is undefined in C */
    }
    if (prefix_len >= 32) {
        return 0xFFFFFFFFu;
    }
    /* prefix_len one-bits at the top: e.g. 24 -> 0xFFFFFF00. */
    return ~(0xFFFFFFFFu >> prefix_len);
}

bool ipv4_same_subnet(ipv4_addr_t a, ipv4_addr_t b, uint8_t prefix_len)
{
    ipv4_addr_t mask = ipv4_netmask(prefix_len);
    return (a & mask) == (b & mask);
}
