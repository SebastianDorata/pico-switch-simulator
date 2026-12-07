/*
 * mac_addr.c - MAC address helpers (Layer 2).
 *
 * No heap, no global state: these are pure functions on small structs.
 */

#include "mac_addr.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* All six octets 0xFF. Frames sent here are delivered to everyone in the
 * broadcast domain. */
const mac_addr_t MAC_BROADCAST = {{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF}};

bool mac_equal(const mac_addr_t *a, const mac_addr_t *b)
{
    /* memcmp compares raw bytes; safe here because mac_addr_t is just six
     * uint8_t with no padding. */
    return memcmp(a->octet, b->octet, MAC_ADDR_LEN) == 0;
}

bool mac_is_broadcast(const mac_addr_t *m)
{
    return mac_equal(m, &MAC_BROADCAST);
}

bool mac_is_multicast(const mac_addr_t *m)
{
    /* I/G bit = least significant bit of the first octet (K&R 2.9: use &
     * to test a bit). Broadcast has it set too. */
    return (m->octet[0] & 0x01u) != 0;
}

bool mac_is_locally_administered(const mac_addr_t *m)
{
    /* U/L bit = second least significant bit of the first octet. */
    return (m->octet[0] & 0x02u) != 0;
}

char *mac_format(const mac_addr_t *m, char out[MAC_STR_LEN])
{
    /* %02X = at least two upper-case hex digits, zero padded. */
    snprintf(out, MAC_STR_LEN, "%02X:%02X:%02X:%02X:%02X:%02X",
             m->octet[0], m->octet[1], m->octet[2],
             m->octet[3], m->octet[4], m->octet[5]);
    return out;
}

/* Value of one hex digit, or -1 when c is not a hex digit. */
static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool mac_parse(const char *text, mac_addr_t *out)
{
    mac_addr_t tmp;

    if (text == NULL || out == NULL || strlen(text) != MAC_STR_LEN - 1) {
        return false;
    }
    for (int i = 0; i < MAC_ADDR_LEN; i++) {
        /* Each octet occupies 3 characters: two digits and a ':' (the last
         * one has no ':' after it). */
        const char *p = text + i * 3;
        int hi = hex_value(p[0]);
        int lo = hex_value(p[1]);
        if (hi < 0 || lo < 0) {
            return false;
        }
        if (i < MAC_ADDR_LEN - 1 && p[2] != ':') {
            return false;
        }
        tmp.octet[i] = (uint8_t)((hi << 4) | lo);
    }
    *out = tmp;   /* only touch the caller's value once everything parsed */
    return true;
}
