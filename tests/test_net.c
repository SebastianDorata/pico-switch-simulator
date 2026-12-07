/* Tests for mac_addr, ipv4_addr and frame helpers. */

#include "test_util.h"

#include "frame.h"
#include "ipv4_addr.h"
#include "mac_addr.h"

#include <string.h>

static void test_mac(void)
{
    char s[MAC_STR_LEN];
    mac_addr_t m, n;
    const mac_addr_t uni = {{0x02, 0x00, 0x00, 0x00, 0x00, 0x01}};
    const mac_addr_t mc  = {{0x01, 0x00, 0x5E, 0x00, 0x00, 0x01}};

    CHECK(mac_is_broadcast(&MAC_BROADCAST));
    CHECK(mac_is_multicast(&MAC_BROADCAST));
    CHECK(!mac_is_broadcast(&uni));
    CHECK(!mac_is_multicast(&uni));
    CHECK(mac_is_locally_administered(&uni));
    CHECK(mac_is_multicast(&mc));
    CHECK(!mac_is_broadcast(&mc));
    CHECK(!mac_is_locally_administered(&mc));

    CHECK_STR_EQ(mac_format(&uni, s), "02:00:00:00:00:01");
    CHECK(mac_parse("aa:BB:0c:dd:EE:ff", &m));
    CHECK_STR_EQ(mac_format(&m, s), "AA:BB:0C:DD:EE:FF");

    n = m;
    CHECK(mac_equal(&m, &n));
    n.octet[5] ^= 1;
    CHECK(!mac_equal(&m, &n));

    /* rejects leave the output alone */
    n = uni;
    CHECK(!mac_parse(NULL, &n));
    CHECK(!mac_parse("", &n));
    CHECK(!mac_parse("AA:BB:CC:DD:EE", &n));
    CHECK(!mac_parse("AA:BB:CC:DD:EE:FF:00", &n));
    CHECK(!mac_parse("AA-BB-CC-DD-EE-FF", &n));
    CHECK(!mac_parse("AA:BB:CC:DD:EE:GG", &n));
    CHECK(mac_equal(&n, &uni));
}

static void test_ipv4(void)
{
    char s[IPV4_STR_LEN];
    ipv4_addr_t ip = 0;

    CHECK_EQ_INT(IPV4(192, 168, 10, 1), 0xC0A80A01u);
    CHECK_STR_EQ(ipv4_format(IPV4(192, 168, 10, 1), s), "192.168.10.1");
    CHECK_STR_EQ(ipv4_format(IPV4(255, 255, 255, 255), s), "255.255.255.255");
    CHECK_STR_EQ(ipv4_format(0, s), "0.0.0.0");

    CHECK(ipv4_parse("10.0.200.255", &ip));
    CHECK_EQ_INT(ip, IPV4(10, 0, 200, 255));
    CHECK(!ipv4_parse("256.1.1.1", &ip));
    CHECK(!ipv4_parse("1.2.3", &ip));
    CHECK(!ipv4_parse("1.2.3.4.5", &ip));
    CHECK(!ipv4_parse("1.2.3.4 ", &ip));
    CHECK(!ipv4_parse("1..3.4", &ip));
    CHECK(!ipv4_parse("a.b.c.d", &ip));
    CHECK(!ipv4_parse("", &ip));
    CHECK(!ipv4_parse(NULL, &ip));
    CHECK_EQ_INT(ip, IPV4(10, 0, 200, 255));

    CHECK_EQ_INT(ipv4_netmask(0), 0);
    CHECK_EQ_INT(ipv4_netmask(8), 0xFF000000u);
    CHECK_EQ_INT(ipv4_netmask(24), 0xFFFFFF00u);
    CHECK_EQ_INT(ipv4_netmask(32), 0xFFFFFFFFu);
    CHECK_EQ_INT(ipv4_netmask(40), 0xFFFFFFFFu);

    CHECK(ipv4_same_subnet(IPV4(192, 168, 10, 11), IPV4(192, 168, 10, 1), 24));
    CHECK(!ipv4_same_subnet(IPV4(192, 168, 10, 11), IPV4(192, 168, 20, 1), 24));
    CHECK(ipv4_same_subnet(IPV4(192, 168, 10, 11), IPV4(192, 168, 20, 1), 16));
    CHECK(ipv4_same_subnet(1, 2, 0));
}

static void test_frames(void)
{
    const mac_addr_t a = {{0x02, 0, 0, 0, 0, 0x0A}};
    const mac_addr_t b = {{0x02, 0, 0, 0, 0, 0x0B}};
    const ipv4_addr_t ia = IPV4(192, 168, 10, 11);
    const ipv4_addr_t ib = IPV4(192, 168, 10, 1);
    char d[FRAME_DESC_LEN];
    eth_frame_t f;

    f = frame_make_arp_request(&a, ia, ib);
    CHECK(mac_is_broadcast(&f.dst));
    CHECK(mac_equal(&f.src, &a));
    CHECK_EQ_INT(f.ethertype, ETHERTYPE_ARP);
    CHECK_EQ_INT(f.payload.arp.op, ARP_OP_REQUEST);
    CHECK_EQ_INT(f.payload.arp.spa, ia);
    CHECK_EQ_INT(f.payload.arp.tpa, ib);
    CHECK(f.payload.arp.tha.octet[0] == 0 && f.payload.arp.tha.octet[5] == 0);
    CHECK_STR_EQ(frame_describe(&f, d),
                 "ARP request: who has 192.168.10.1? tell 192.168.10.11 "
                 "(02:00:00:00:00:0A)");

    f = frame_make_arp_reply(&b, ib, &a, ia);
    CHECK(mac_equal(&f.dst, &a));
    CHECK(mac_equal(&f.src, &b));
    CHECK_EQ_INT(f.payload.arp.op, ARP_OP_REPLY);
    CHECK(mac_equal(&f.payload.arp.tha, &a));
    CHECK_STR_EQ(frame_describe(&f, d),
                 "ARP reply: 192.168.10.1 is at 02:00:00:00:00:0B");

    f = frame_make_gratuitous_arp(&a, ia);
    CHECK(mac_is_broadcast(&f.dst));
    CHECK_EQ_INT(f.payload.arp.spa, f.payload.arp.tpa);
    CHECK_EQ_INT(f.payload.arp.op, ARP_OP_REQUEST);
    CHECK(strstr(frame_describe(&f, d), "gratuitous") != NULL);

    f = frame_make_icmp_echo(&a, &b, ia, IPV4(192, 168, 20, 12),
                             ICMP_ECHO_REQUEST, 1, 7, 64);
    CHECK_EQ_INT(f.ethertype, ETHERTYPE_IPV4);
    CHECK(mac_equal(&f.dst, &b));
    CHECK_EQ_INT(f.payload.ip.ttl, 64);
    CHECK_EQ_INT(f.payload.ip.icmp_seq, 7);
    CHECK_STR_EQ(frame_describe(&f, d),
                 "ICMP echo request 192.168.10.11 -> 192.168.20.12 "
                 "ttl=64 id=1 seq=7");
    f.payload.ip.icmp_type = ICMP_ECHO_REPLY;
    CHECK(strstr(frame_describe(&f, d), "echo reply") != NULL);

    f.ethertype = 0x1234;
    CHECK_STR_EQ(frame_describe(&f, d), "unknown ethertype 0x1234");
}

int main(void)
{
    test_mac();
    test_ipv4();
    test_frames();
    TEST_SUMMARY();
}
