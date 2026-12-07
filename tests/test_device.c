/*
 * test_device.c - unit tests for device.c (name, hex, hash, MAC, presets).
 */

#include "test_util.h"

#include "device.h"
#include "mac_addr.h"
#include "trace.h"

#include <stdio.h>
#include <string.h>

/* fullName is built by snprintf, so a set name must read "manufacturer product". */
static void test_full_name(void)
{
    DeviceName dn;

    device_name_set(&dn, "Apple", "iPhone");
    CHECK_STR_EQ(dn.manufacturer, "Apple");
    CHECK_STR_EQ(dn.productName, "iPhone");
    CHECK_STR_EQ(dn.fullName, "Apple iPhone");
}

/* Over-long input must be cut to the field size and stay NUL terminated. */
static void test_truncation(void)
{
    char longText[300];
    DeviceName dn;

    memset(longText, 'A', 299);
    longText[299] = '\0';
    device_name_set(&dn, longText, longText);

    CHECK_EQ_INT(strlen(dn.manufacturer), 49);   /* 50 bytes minus NUL */
    CHECK_EQ_INT(strlen(dn.productName), 49);
    CHECK_EQ_INT(strlen(dn.fullName), 99);       /* 49 + space + 49 */
    CHECK(dn.fullName[99] == '\0');
}

/* NULL is treated as "". Both NULL leaves just the separating space. */
static void test_null_inputs(void)
{
    DeviceName dn;

    device_name_set(&dn, NULL, NULL);
    CHECK_STR_EQ(dn.manufacturer, "");
    CHECK_STR_EQ(dn.productName, "");
    CHECK_STR_EQ(dn.fullName, " ");

    device_name_set(&dn, NULL, "Phone");
    CHECK_STR_EQ(dn.manufacturer, "");
    CHECK_STR_EQ(dn.fullName, " Phone");
}

/* The convert.c step: letters and digits only, as upper-case hex pairs. */
static void test_hex_output(void)
{
    DeviceName dn;
    char out[DEVICE_HEX_STR_LEN];
    size_t n;

    device_name_set(&dn, "Ab", "1");          /* fullName "Ab 1" */
    n = device_name_to_hex(&dn, out, sizeof out);
    CHECK_STR_EQ(out, "41:62:31");
    CHECK_EQ_INT(n, 3);

    /* Digits are kept, so these two names must differ. */
    char hex14[DEVICE_HEX_STR_LEN];
    char hex15[DEVICE_HEX_STR_LEN];
    device_name_set(&dn, "Apple", "iPhone 14");
    device_name_to_hex(&dn, hex14, sizeof hex14);
    device_name_set(&dn, "Apple", "iPhone 15");
    device_name_to_hex(&dn, hex15, sizeof hex15);
    CHECK(strcmp(hex14, hex15) != 0);
}

/* A small buffer must never be overrun, and must end in a whole pair. */
static void test_hex_small_buffer(void)
{
    DeviceName dn;
    char out[16];
    size_t n;

    device_name_set(&dn, "Ab", "1");          /* "41:62:31" needs 9 bytes */

    /* 8 bytes: room for "41:62" plus NUL. The "31" pair does not fit. */
    memset(out, 'Z', sizeof out);
    n = device_name_to_hex(&dn, out, 8);
    CHECK_STR_EQ(out, "41:62");
    CHECK_EQ_INT(n, 2);
    CHECK(out[7] == 'Z');                     /* nothing written past out_len */

    /* 1 byte: only the NUL fits. */
    memset(out, 'Z', sizeof out);
    n = device_name_to_hex(&dn, out, 1);
    CHECK_STR_EQ(out, "");
    CHECK_EQ_INT(n, 0);
    CHECK(out[1] == 'Z');

    /* 0 bytes: nothing may be written at all. */
    memset(out, 'Z', sizeof out);
    n = device_name_to_hex(&dn, out, 0);
    CHECK_EQ_INT(n, 0);
    CHECK(out[0] == 'Z');

    /* A long name in 64 bytes: each character after the first costs 3 bytes,
     * so 21 characters (62 bytes plus NUL) fit. */
    char longName[60];
    char out64[64];
    memset(longName, 'A', 40);
    longName[40] = '\0';
    device_name_set(&dn, longName, "");
    n = device_name_to_hex(&dn, out64, sizeof out64);
    CHECK_EQ_INT(n, 21);
    CHECK_EQ_INT(strlen(out64), 62);
}

/* FNV-1a over letters and digits, upper-cased first. */
static void test_hash(void)
{
    CHECK(device_hash_text("Apple") == device_hash_text("Apple"));       /* deterministic */
    CHECK(device_hash_text("Cisco") == device_hash_text("CISCO"));       /* case */
    CHECK(device_hash_text("Cisco 2960") == device_hash_text("Cisco2960")); /* punctuation */
    CHECK(device_hash_text("Cisco2960") != device_hash_text("Cisco2961"));  /* digit matters */
    CHECK(device_hash_text("iPhone 14") != device_hash_text("iPhone 15"));

    CHECK(device_hash_text("") == 2166136261u);     /* empty = offset basis */
    CHECK(device_hash_text(NULL) == 2166136261u);   /* NULL hashes like "" */
    CHECK(device_hash_text("  --  ") == 2166136261u); /* no letters/digits */
}

/* Derived MAC: flag bits, hash-to-octet mapping, and determinism. */
static void test_derive_mac(void)
{
    DeviceName dn;
    mac_addr_t m1;
    mac_addr_t m2;
    uint32_t hm;
    uint32_t hp;

    device_name_set(&dn, "Apple", "iPhone 15");
    device_derive_mac(&dn, &m1);
    device_derive_mac(&dn, &m2);
    CHECK(mac_equal(&m1, &m2));                       /* deterministic */

    CHECK((m1.octet[0] & 0x01u) == 0);                /* I/G clear: unicast */
    CHECK((m1.octet[0] & 0x02u) != 0);                /* U/L set: local */
    CHECK(!mac_is_multicast(&m1));
    CHECK(mac_is_locally_administered(&m1));

    /* The octets must be exactly the hash bits, with only the two flags changed. */
    hm = device_hash_text("Apple");
    hp = device_hash_text("iPhone 15");
    CHECK_EQ_INT(m1.octet[0], ((hm >> 16) & 0xFEu) | 0x02u);
    CHECK_EQ_INT(m1.octet[1], (hm >> 8) & 0xFFu);
    CHECK_EQ_INT(m1.octet[2], hm & 0xFFu);
    CHECK_EQ_INT(m1.octet[3], (hp >> 16) & 0xFFu);
    CHECK_EQ_INT(m1.octet[4], (hp >> 8) & 0xFFu);
    CHECK_EQ_INT(m1.octet[5], hp & 0xFFu);

    /* Every built-in preset must also come out unicast and locally administered. */
    for (unsigned i = 0; i < device_preset_count(); i++) {
        mac_addr_t pm;
        device_derive_mac(device_preset(i), &pm);
        CHECK((pm.octet[0] & 0x01u) == 0);
        CHECK((pm.octet[0] & 0x02u) != 0);
    }
}

/* Same manufacturer, different product: same OUI, different NIC part. */
static void test_same_vendor_different_product(void)
{
    DeviceName a;
    DeviceName b;
    mac_addr_t ma;
    mac_addr_t mb;

    device_name_set(&a, "Apple", "iPhone 14");
    device_name_set(&b, "Apple", "iPhone 15");
    device_derive_mac(&a, &ma);
    device_derive_mac(&b, &mb);

    CHECK(memcmp(ma.octet, mb.octet, 3) == 0);        /* first three octets equal */
    CHECK(memcmp(ma.octet + 3, mb.octet + 3, 3) != 0); /* last three differ */
}

/* Presets: non-empty, consistent fullName, and index wraps modulo the count. */
static void test_presets(void)
{
    unsigned count = device_preset_count();
    char expected[101];

    CHECK(count >= 3);
    CHECK_EQ_INT(count, 6);

    for (unsigned i = 0; i < count; i++) {
        const DeviceName *p = device_preset(i);
        CHECK(p->manufacturer[0] != '\0');
        CHECK(p->productName[0] != '\0');
        snprintf(expected, sizeof expected, "%s %s", p->manufacturer, p->productName);
        CHECK_STR_EQ(p->fullName, expected);
    }

    CHECK(device_preset(count) == device_preset(0));          /* wraps to 0 */
    CHECK(device_preset(count + 2) == device_preset(2));      /* wraps */
    CHECK(device_preset(0) != device_preset(1));
}

int main(void)
{
    /* Keep the test output short: no narration, no pacing sleeps. */
    trace_set_enabled(false);
    trace_set_delay_ms(0);

    test_full_name();
    test_truncation();
    test_null_inputs();
    test_hex_output();
    test_hex_small_buffer();
    test_hash();
    test_derive_mac();
    test_same_vendor_different_product();
    test_presets();

    TEST_SUMMARY();
}
