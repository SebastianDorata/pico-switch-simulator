/*
 * device.c - device identity: manufacturer + product name -> 48-bit MAC.
 *
 * Layer of the network: Layer 2 (data link). This is the address the device
 * will use on the wire.
 *
 * Grew out of:
 *   - prototypes/device.h and NewDevice.c (setDeviceName): the name fields and
 *     the fullName = "manufacturer product" step. Reading from the keyboard is
 *     gone; console.c does the prompting and calls device_name_set().
 *   - prototypes/convert.c (convertName): the letters-only walk over the name
 *     and the "XX:XX:XX" hex output. Digits are now kept as well, so
 *     "iPhone 14" and "iPhone 15" give different hex and different MACs.
 *
 * No heap and no runtime-changing globals: the caller owns every DeviceName.
 */

#include "device.h"

#include "mac_addr.h"
#include "trace.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* FNV-1a 32-bit constants. The offset basis is the hash of "nothing yet"; the
 * prime is chosen so that each step mixes the new byte into all the bits. */
#define FNV_OFFSET_BASIS 2166136261u
#define FNV_PRIME        16777619u

/* Built-in identities, offered as defaults in the prompt. The table is const,
 * so it lives in read-only data and never changes at run time. Each fullName
 * is written out by hand as "manufacturer product"; the test suite checks that
 * it matches. */
static const DeviceName PRESETS[] = {
    { "Apple",        "MacBook Air",   "Apple MacBook Air"    },
    { "Dell",         "Latitude 7440", "Dell Latitude 7440"   },
    { "Raspberry Pi", "Model 5",      "Raspberry Pi Model 5" },
    { "Cisco",        "IP Phone 7841", "Cisco IP Phone 7841"  },
    { "HP",           "LaserJet Pro",  "HP LaserJet Pro"      },
    { "Lenovo",       "ThinkPad X1",   "Lenovo ThinkPad X1"   },
};

#define PRESET_COUNT (sizeof PRESETS / sizeof PRESETS[0])

/* ---------------------------------------------------------------------------
 * device_name_set - replaces setDeviceName() from NewDevice.c.
 * ------------------------------------------------------------------------- */

void device_name_set(DeviceName *dn, const char *manufacturer,
                     const char *product)
{
    if (dn == NULL) {
        return;
    }
    /* A NULL argument becomes "" so nothing below ever dereferences NULL.
     * snprintf with "%s" is a bounded copy: it writes at most sizeof - 1
     * characters and always adds the '\0', so a long input is cut short,
     * never overflowed. (Same reason the prototype's fgets + strcspn was safe.)
     */
    snprintf(dn->manufacturer, sizeof dn->manufacturer, "%s",
             manufacturer != NULL ? manufacturer : "");
    snprintf(dn->productName, sizeof dn->productName, "%s",
             product != NULL ? product : "");

    /* Same technique as the prototype: one snprintf builds
     * "manufacturer product". The longest possible result is
     * 49 + 1 + 49 = 99 characters, which fits in fullName[101]. */
    snprintf(dn->fullName, sizeof dn->fullName, "%s %s",
             dn->manufacturer, dn->productName);
}

/* ---------------------------------------------------------------------------
 * device_name_to_hex - replaces convertName() from convert.c.
 * ------------------------------------------------------------------------- */

size_t device_name_to_hex(const DeviceName *dn, char *out, size_t out_len)
{
    static const char digits[] = "0123456789ABCDEF";
    const char *src = (dn != NULL) ? dn->fullName : "";
    size_t written = 0;   /* bytes in out, not counting the '\0' */
    size_t encoded = 0;   /* characters of the name that fit in out */

    if (out == NULL || out_len == 0) {
        return 0;
    }
    out[0] = '\0';

    /* readIndex walks the original name. written only moves when we keep a
     * character, so the kept characters are packed to the front of out. The
     * prototype walked the name the same way (letters only); the difference is
     * isalnum() here, which keeps digits too. */
    for (size_t readIndex = 0; src[readIndex] != '\0'; readIndex++) {
        unsigned char c = (unsigned char)src[readIndex];
        if (!isalnum(c)) {
            continue;             /* spaces and punctuation are dropped */
        }

        /* Room needed: ':' (not before the first pair), two hex digits, and
         * the '\0'. Stop at the first character that does not fit, so the
         * output is always whole pairs and never overruns out_len. */
        size_t need = (encoded > 0 ? 1 : 0) + 2 + 1;
        if (written + need > out_len) {
            break;
        }
        if (encoded > 0) {
            out[written++] = ':';
        }
        out[written++] = digits[c >> 4];     /* high nibble */
        out[written++] = digits[c & 0x0F];   /* low nibble  */
        encoded++;
    }
    out[written] = '\0';
    return encoded;
}

/* ---------------------------------------------------------------------------
 * device_hash_text - FNV-1a over the letters and digits of a string.
 * ------------------------------------------------------------------------- */

uint32_t device_hash_text(const char *text)
{
    uint32_t hash = FNV_OFFSET_BASIS;

    if (text == NULL) {
        return hash;              /* same as hashing "" */
    }
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        if (!isalnum(c)) {
            continue;             /* "Cisco 2960" and "Cisco2960" match */
        }
        /* Upper-case first so "Cisco" and "CISCO" give the same hash. */
        c = (unsigned char)toupper(c);

        /* FNV-1a order: XOR the byte in, then multiply. uint32_t arithmetic
         * wraps modulo 2^32, which is exactly what FNV expects. */
        hash ^= c;
        hash *= FNV_PRIME;
    }
    return hash;
}

/* ---------------------------------------------------------------------------
 * device_derive_mac - the teaching walk-through.
 * ------------------------------------------------------------------------- */

/* Writes the eight bits of v as "0"/"1" characters, most significant first. */
static void to_bits(uint8_t v, char out[9])
{
    for (int bit = 7; bit >= 0; bit--) {
        out[7 - bit] = ((v >> bit) & 1u) ? '1' : '0';
    }
    out[8] = '\0';
}

void device_derive_mac(const DeviceName *dn, mac_addr_t *out)
{
    char hex[DEVICE_HEX_STR_LEN];
    char text[MAC_STR_LEN];
    char bits_before[9];
    char bits_after[9];
    uint32_t hash_man;
    uint32_t hash_prod;
    uint8_t  first_before;
    uint8_t  first_after;
    size_t   chars;
    mac_addr_t mac;

    if (dn == NULL || out == NULL) {
        return;
    }

    /* Step 1: the name itself, and the hex form from convert.c. */
    trace_step(TRACE_DEV, "Device name: \"%s\"", dn->fullName);
    chars = device_name_to_hex(dn, hex, sizeof hex);
    trace_step(TRACE_DEV, "Name as hex: %s",
               chars > 0 ? hex : "(empty)");
    trace_detail("%u characters = %u octets (spaces dropped). A MAC has exactly 6,",
                 (unsigned)chars, (unsigned)chars);
    trace_detail("so this string cannot be the address, and its length depends on the name.");
    trace_detail("Instead we hash the manufacturer and the product, one fixed-size piece each.");

    /* Step 2: the manufacturer gives the first three octets (OUI). */
    hash_man = device_hash_text(dn->manufacturer);
    trace_step(TRACE_DEV, "Manufacturer \"%s\" -> hash 0x%08lX",
               dn->manufacturer, (unsigned long)hash_man);
    trace_detail("Keep the low 24 bits, 0x%06lX, as the first three octets.",
                 (unsigned long)(hash_man & 0xFFFFFFu));
    trace_detail("OUI: real vendors register these three octets with the IEEE.");
    trace_detail("We are making our own vendor code instead.");

    /* Step 3: the product gives the last three octets (NIC part). */
    hash_prod = device_hash_text(dn->productName);
    trace_step(TRACE_DEV, "Product \"%s\" -> hash 0x%08lX",
               dn->productName, (unsigned long)hash_prod);
    trace_detail("Keep the low 24 bits, 0x%06lX, as the last three octets.",
                 (unsigned long)(hash_prod & 0xFFFFFFu));
    trace_detail("NIC part: the device's own number, inside its vendor's range.");

    /* Step 4: the two flag bits in the first octet. */
    first_before = (uint8_t)((hash_man >> 16) & 0xFFu);
    /* Clear bit 0 (I/G) so the address is unicast; set bit 1 (U/L) so it is
     * marked as locally administered. The masks and the OR are the whole trick:
     * 0xFE keeps every bit except bit 0, and 0x02 forces bit 1 on. */
    first_after = (uint8_t)((first_before & 0xFEu) | 0x02u);
    to_bits(first_before, bits_before);
    to_bits(first_after, bits_after);

    trace_step(TRACE_DEV, "First octet before flag bits: %02X = %s",
               first_before, bits_before);
    trace_detail("Bit 0 (I/G): 0 = unicast, a frame for one device.");
    trace_detail("              1 would mean group (multicast). Clear it.");
    trace_detail("Bit 1 (U/L): 1 = locally administered, made up by software.");
    trace_detail("              0 would mean a real IEEE-assigned vendor prefix. Set it.");
    trace_step(TRACE_DEV, "First octet after flag bits:  %02X = %s",
               first_after, bits_after);

    /* Step 5: assemble and format the address. */
    mac.octet[0] = first_after;
    mac.octet[1] = (uint8_t)((hash_man >> 8) & 0xFFu);
    mac.octet[2] = (uint8_t)(hash_man & 0xFFu);
    mac.octet[3] = (uint8_t)((hash_prod >> 16) & 0xFFu);
    mac.octet[4] = (uint8_t)((hash_prod >> 8) & 0xFFu);
    mac.octet[5] = (uint8_t)(hash_prod & 0xFFu);

    trace_step(TRACE_DEV, "Device MAC address: %s", mac_format(&mac, text));

    *out = mac;
}

/* ---------------------------------------------------------------------------
 * Presets.
 * ------------------------------------------------------------------------- */

unsigned device_preset_count(void)
{
    return (unsigned)PRESET_COUNT;
}

const DeviceName *device_preset(unsigned index)
{
    /* Wrap instead of failing: the prompt can ask for "preset p" for any port
     * number, and the modulo keeps it inside the table. */
    return &PRESETS[index % PRESET_COUNT];
}
