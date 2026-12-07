/* test_l3.c - ARP cache, router, and host, each with capturing transmit callbacks. */
#include "test_util.h"

#include "arp_cache.h"
#include "config.h"
#include "frame.h"
#include "host.h"
#include "ipv4_addr.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "router.h"
#include "trace.h"
#include "vlan.h"

#define MAX_CAP 16
static eth_frame_t   tx[MAX_CAP];
static vlan_id_t     tx_vlan[MAX_CAP];
static host_t       *tx_host[MAX_CAP];
static unsigned      ntx;

static void router_cap(vlan_id_t vlan, const eth_frame_t *f)
{
    if (ntx < MAX_CAP) { tx[ntx] = *f; tx_vlan[ntx] = vlan; }
    ntx++;
}
static void host_cap(host_t *h, const eth_frame_t *f)
{
    if (ntx < MAX_CAP) { tx[ntx] = *f; tx_host[ntx] = h; }
    ntx++;
}

static const mac_addr_t H1 = {{0x02, 0, 0, 0, 0x10, 0x11}};   /* 192.168.10.11 */
static const mac_addr_t H3 = {{0x02, 0, 0, 0, 0x20, 0x13}};   /* 192.168.20.13 */
static const ipv4_addr_t IP1 = IPV4(192, 168, 10, 11);
static const ipv4_addr_t IP3 = IPV4(192, 168, 20, 13);
static const ipv4_addr_t GW10 = IPV4(192, 168, 10, 1);
static const ipv4_addr_t GW20 = IPV4(192, 168, 20, 1);

/* ---------------- ARP cache ---------------- */
static void test_arp_cache(void)
{
    arp_cache_t c;
    mac_addr_t m, got;
    mac_addr_t a = {{2, 0, 0, 0, 0, 1}}, b = {{2, 0, 0, 0, 0, 2}};

    arp_cache_init(&c);
    CHECK(!arp_cache_lookup(&c, 100, &got));

    arp_cache_insert(&c, 100, &a, 10);
    CHECK(arp_cache_lookup(&c, 100, &got));
    CHECK(mac_equal(&got, &a));
    CHECK(arp_cache_lookup(&c, 100, NULL));

    arp_cache_insert(&c, 100, &b, 20);           /* update in place */
    CHECK(arp_cache_lookup(&c, 100, &got));
    CHECK(mac_equal(&got, &b));
    {
        unsigned valid = 0;
        for (unsigned i = 0; i < ARP_CACHE_SIZE; i++) valid += c.entries[i].valid;
        CHECK_EQ_INT(valid, 1);
    }

    /* fill; entry for ip 200+i learned at time 100+i; ip 100 is the oldest (time 20) */
    for (unsigned i = 1; i < ARP_CACHE_SIZE; i++) {
        m = a; m.octet[5] = (uint8_t)(10 + i);
        arp_cache_insert(&c, 200 + i, &m, 100 + i);
    }
    CHECK(arp_cache_lookup(&c, 100, NULL));
    arp_cache_insert(&c, 999, &a, 500);          /* evicts the oldest: ip 100 */
    CHECK(!arp_cache_lookup(&c, 100, NULL));
    CHECK(arp_cache_lookup(&c, 999, NULL));
    CHECK(arp_cache_lookup(&c, 201, NULL));
    arp_cache_insert(&c, 998, &a, 600);          /* next oldest: ip 201 */
    CHECK(!arp_cache_lookup(&c, 201, NULL));
    CHECK(arp_cache_lookup(&c, 202, NULL));

    arp_cache_print(&c, "test");   /* smoke */
    arp_cache_init(&c);
    arp_cache_print(&c, "empty");
}

/* ---------------- router ---------------- */
static void router_setup(void)
{
    mac_table_init();
    vlan_init();
    router_init(router_cap);
    CHECK(router_add_svi(10, GW10, 24));
    CHECK(router_add_svi(20, GW20, 24));
    ntx = 0;
}

static void test_router_basics(void)
{
    port_id_t p = PORT_NONE;
    const svi_t *s;

    mac_table_init();
    vlan_init();
    router_init(router_cap);
    CHECK(router_svi_for_vlan(10) == NULL);
    CHECK(!router_add_svi(99, GW10, 24));        /* VLAN does not exist */
    CHECK(router_add_svi(10, GW10, 24));
    CHECK(!router_add_svi(10, GW10, 24));        /* duplicate */
    s = router_svi_for_vlan(10);
    CHECK(s != NULL);
    CHECK_EQ_INT(s->ip, GW10);
    CHECK_EQ_INT(s->prefix_len, 24);
    CHECK(vlan_cpu_is_member(10));
    CHECK(!vlan_cpu_is_member(20));
    CHECK(mac_table_lookup(10, router_mac(), &p));
    CHECK_EQ_INT(p, PORT_CPU);
    CHECK(router_add_svi(20, GW20, 24));
    vlan_create(30, "A"); vlan_create(40, "B");
    CHECK(router_add_svi(30, IPV4(192, 168, 30, 1), 24));
    CHECK(router_add_svi(40, IPV4(192, 168, 40, 1), 24));
    router_print_routes();
    router_print_arp();
}

static void test_router_arp_and_echo(void)
{
    eth_frame_t f;
    mac_addr_t got;

    router_setup();

    /* ARP request for the SVI's own address is answered */
    f = frame_make_arp_request(&H1, IP1, GW10);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx_vlan[0], 10);
    CHECK_EQ_INT(tx[0].ethertype, ETHERTYPE_ARP);
    CHECK_EQ_INT(tx[0].payload.arp.op, ARP_OP_REPLY);
    CHECK(mac_equal(&tx[0].dst, &H1));
    CHECK(mac_equal(&tx[0].src, router_mac()));
    CHECK(mac_equal(&tx[0].payload.arp.sha, router_mac()));
    CHECK_EQ_INT(tx[0].payload.arp.spa, GW10);
    CHECK_EQ_INT(tx[0].payload.arp.tpa, IP1);
    CHECK(arp_cache_lookup(&router_svi_for_vlan(10)->arp, IP1, &got));   /* sender learned */
    CHECK(mac_equal(&got, &H1));

    /* ARP for somebody else: learn the sender, do not answer */
    ntx = 0;
    f = frame_make_arp_request(&H3, IP3, IPV4(192, 168, 20, 99));
    router_receive(20, &f);
    CHECK_EQ_INT(ntx, 0);
    CHECK(arp_cache_lookup(&router_svi_for_vlan(20)->arp, IP3, NULL));

    /* gratuitous ARP: learned, no answer */
    ntx = 0;
    f = frame_make_gratuitous_arp(&H1, IP1);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 0);

    /* ICMP echo request to the SVI is answered on the arrival VLAN */
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, GW10, ICMP_ECHO_REQUEST, 7, 9, 64);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx_vlan[0], 10);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_type, ICMP_ECHO_REPLY);
    CHECK_EQ_INT(tx[0].payload.ip.src, GW10);
    CHECK_EQ_INT(tx[0].payload.ip.dst, IP1);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_id, 7);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_seq, 9);
    CHECK(mac_equal(&tx[0].dst, &H1));
    CHECK(mac_equal(&tx[0].src, router_mac()));

    /* ... also when it asks for the OTHER SVI's address */
    ntx = 0;
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, GW20, ICMP_ECHO_REQUEST, 7, 10, 64);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx[0].payload.ip.src, GW20);
    CHECK_EQ_INT(tx_vlan[0], 10);

    /* a frame addressed to another MAC is ignored */
    ntx = 0;
    f = frame_make_icmp_echo(&H1, &H3, IP1, GW10, ICMP_ECHO_REQUEST, 1, 1, 64);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 0);

    /* unknown VLAN is ignored */
    f = frame_make_arp_request(&H1, IP1, GW10);
    router_receive(55, &f);
    CHECK_EQ_INT(ntx, 0);
}

static void test_router_routing(void)
{
    eth_frame_t f, r;

    /* resolved next hop: route immediately */
    router_setup();
    f = frame_make_gratuitous_arp(&H3, IP3);
    router_receive(20, &f);                      /* router learns H3 on VLAN 20 */
    ntx = 0;
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 4, 64);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx_vlan[0], 20);
    CHECK(mac_equal(&tx[0].src, router_mac()));          /* L2 rewritten */
    CHECK(mac_equal(&tx[0].dst, &H3));
    CHECK_EQ_INT(tx[0].payload.ip.src, IP1);             /* L3 untouched */
    CHECK_EQ_INT(tx[0].payload.ip.dst, IP3);
    CHECK_EQ_INT(tx[0].payload.ip.ttl, 63);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_seq, 4);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_type, ICMP_ECHO_REQUEST);

    /* TTL expiry */
    ntx = 0;
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 5, 1);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 0);
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 5, 0);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 0);
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 5, 2);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 1);                                /* ttl 2 -> 1 still passes */
    CHECK_EQ_INT(tx[0].payload.ip.ttl, 1);

    /* no route */
    ntx = 0;
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IPV4(10, 9, 9, 9), ICMP_ECHO_REQUEST, 1, 6, 64);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 0);
    CHECK_EQ_INT(router_report_unresolved(), 0);

    /* unresolved next hop: hold, ARP, release */
    router_setup();
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 8, 64);
    router_receive(10, &f);
    CHECK_EQ_INT(ntx, 1);                                /* only the ARP request so far */
    CHECK_EQ_INT(tx_vlan[0], 20);
    CHECK_EQ_INT(tx[0].ethertype, ETHERTYPE_ARP);
    CHECK_EQ_INT(tx[0].payload.arp.op, ARP_OP_REQUEST);
    CHECK_EQ_INT(tx[0].payload.arp.tpa, IP3);
    CHECK_EQ_INT(tx[0].payload.arp.spa, GW20);
    CHECK(mac_is_broadcast(&tx[0].dst));
    CHECK(router_svi_for_vlan(20)->has_pending);
    CHECK_EQ_INT(router_svi_for_vlan(20)->pending.ttl, 63);

    r = frame_make_arp_reply(&H3, IP3, router_mac(), GW20);
    router_receive(20, &r);
    CHECK_EQ_INT(ntx, 2);                                /* the held packet was released */
    CHECK_EQ_INT(tx_vlan[1], 20);
    CHECK_EQ_INT(tx[1].ethertype, ETHERTYPE_IPV4);
    CHECK(mac_equal(&tx[1].dst, &H3));
    CHECK(mac_equal(&tx[1].src, router_mac()));
    CHECK_EQ_INT(tx[1].payload.ip.ttl, 63);
    CHECK_EQ_INT(tx[1].payload.ip.icmp_seq, 8);
    CHECK(!router_svi_for_vlan(20)->has_pending);
    CHECK_EQ_INT(router_report_unresolved(), 0);

    /* ARP never answered: reported and dropped */
    router_setup();
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 9, 64);
    router_receive(10, &f);
    CHECK(router_svi_for_vlan(20)->has_pending);
    CHECK_EQ_INT(router_report_unresolved(), 1);
    CHECK(!router_svi_for_vlan(20)->has_pending);
    CHECK_EQ_INT(router_report_unresolved(), 0);

    /* an ARP reply from somebody else does not release it */
    router_setup();
    f = frame_make_icmp_echo(&H1, router_mac(), IP1, IP3, ICMP_ECHO_REQUEST, 1, 9, 64);
    router_receive(10, &f);
    r = frame_make_arp_reply(&H3, IPV4(192, 168, 20, 77), router_mac(), GW20);
    ntx = 0;
    router_receive(20, &r);
    CHECK_EQ_INT(ntx, 0);
    CHECK(router_svi_for_vlan(20)->has_pending);
}

/* ---------------- host ---------------- */
static host_t make_host(const mac_addr_t *mac, ipv4_addr_t ip, ipv4_addr_t gw, port_id_t port)
{
    host_t h;
    DeviceName dn;
    device_name_set(&dn, "Acme", "Box");
    host_set_tx(host_cap);
    host_init(&h, port, &dn, mac, ip, 24, gw);
    ntx = 0;
    return h;
}

static void test_host(void)
{
    host_t h = make_host(&H1, IP1, GW10, 0);
    eth_frame_t f;
    mac_addr_t got;
    mac_addr_t other = {{2, 0, 0, 0, 0, 0x99}};

    CHECK(h.attached);
    CHECK_EQ_INT(h.next_seq, 1);
    CHECK(!h.has_pending);

    /* announce = gratuitous ARP broadcast */
    host_announce(&h);
    CHECK_EQ_INT(ntx, 1);
    CHECK(mac_is_broadcast(&tx[0].dst));
    CHECK_EQ_INT(tx[0].payload.arp.spa, IP1);
    CHECK_EQ_INT(tx[0].payload.arp.tpa, IP1);

    /* NIC filter: unicast for someone else is ignored (nothing learned, no reply) */
    ntx = 0;
    f = frame_make_arp_request(&H3, IP3, IP1);
    f.dst = other;
    host_receive(&h, &f);
    CHECK_EQ_INT(ntx, 0);
    CHECK(!arp_cache_lookup(&h.arp, IP3, NULL));

    /* broadcast ARP request for my IP: reply unicast, sender learned */
    f = frame_make_arp_request(&H3, IP3, IP1);
    host_receive(&h, &f);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx[0].payload.arp.op, ARP_OP_REPLY);
    CHECK(mac_equal(&tx[0].dst, &H3));
    CHECK(mac_equal(&tx[0].payload.arp.sha, &H1));
    CHECK_EQ_INT(tx[0].payload.arp.spa, IP1);
    CHECK(arp_cache_lookup(&h.arp, IP3, &got));
    CHECK(mac_equal(&got, &H3));

    /* ARP request for another IP: no reply */
    ntx = 0;
    f = frame_make_arp_request(&H3, IP3, IPV4(192, 168, 10, 200));
    host_receive(&h, &f);
    CHECK_EQ_INT(ntx, 0);

    /* gratuitous ARP from a neighbour: learned, no reply */
    f = frame_make_gratuitous_arp(&other, IPV4(192, 168, 10, 12));
    host_receive(&h, &f);
    CHECK_EQ_INT(ntx, 0);
    CHECK(arp_cache_lookup(&h.arp, IPV4(192, 168, 10, 12), NULL));

    /* echo request to me: reply goes to the Ethernet source MAC */
    f = frame_make_icmp_echo(&H3, &H1, IP3, IP1, ICMP_ECHO_REQUEST, 3, 12, 60);
    host_receive(&h, &f);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_type, ICMP_ECHO_REPLY);
    CHECK_EQ_INT(tx[0].payload.ip.src, IP1);
    CHECK_EQ_INT(tx[0].payload.ip.dst, IP3);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_seq, 12);
    CHECK_EQ_INT(tx[0].payload.ip.ttl, IPV4_DEFAULT_TTL);
    CHECK(mac_equal(&tx[0].dst, &H3));

    /* echo request for another IP (e.g. mis-delivered): ignored */
    ntx = 0;
    f = frame_make_icmp_echo(&H3, &H1, IP3, IPV4(192, 168, 10, 99), ICMP_ECHO_REQUEST, 3, 1, 60);
    host_receive(&h, &f);
    CHECK_EQ_INT(ntx, 0);

    /* echo reply to me sets the flag */
    f = frame_make_icmp_echo(&H3, &H1, IP3, IP1, ICMP_ECHO_REPLY, 1, 1, 60);
    CHECK(!h.ping_reply_seen);
    host_receive(&h, &f);
    CHECK(h.ping_reply_seen);
    CHECK_EQ_INT(ntx, 0);
}

static void test_host_ping(void)
{
    host_t h = make_host(&H1, IP1, GW10, 0);
    eth_frame_t r;
    ipv4_addr_t same = IPV4(192, 168, 10, 12);

    /* same subnet: ARP for the destination itself, then send */
    host_ping(&h, same);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx[0].payload.arp.op, ARP_OP_REQUEST);
    CHECK_EQ_INT(tx[0].payload.arp.tpa, same);
    CHECK(h.has_pending);
    CHECK(!h.ping_reply_seen);
    {
        mac_addr_t m12 = {{2, 0, 0, 0, 0, 0x12}};
        r = frame_make_arp_reply(&m12, same, &H1, IP1);
        host_receive(&h, &r);
    }
    CHECK_EQ_INT(ntx, 2);
    CHECK_EQ_INT(tx[1].ethertype, ETHERTYPE_IPV4);
    CHECK_EQ_INT(tx[1].payload.ip.dst, same);
    CHECK_EQ_INT(tx[1].payload.ip.icmp_type, ICMP_ECHO_REQUEST);
    CHECK_EQ_INT(tx[1].payload.ip.ttl, IPV4_DEFAULT_TTL);
    CHECK_EQ_INT(tx[1].payload.ip.icmp_seq, 1);
    CHECK_EQ_INT(tx[1].payload.ip.icmp_id, 1);           /* port + 1 */
    CHECK(!h.has_pending);
    CHECK_EQ_INT(h.next_seq, 2);

    /* cached: straight out, next sequence number */
    ntx = 0;
    host_ping(&h, same);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx[0].ethertype, ETHERTYPE_IPV4);
    CHECK_EQ_INT(tx[0].payload.ip.icmp_seq, 2);

    /* off subnet: ARP asks for the GATEWAY, the echo still targets the far IP */
    ntx = 0;
    host_ping(&h, IP3);
    CHECK_EQ_INT(ntx, 1);
    CHECK_EQ_INT(tx[0].payload.arp.tpa, GW10);
    CHECK_EQ_INT(h.pending.dst, IP3);
    r = frame_make_arp_reply(router_mac(), GW10, &H1, IP1);
    host_receive(&h, &r);
    CHECK_EQ_INT(ntx, 2);
    CHECK_EQ_INT(tx[1].payload.ip.dst, IP3);
    CHECK(mac_equal(&tx[1].dst, router_mac()));

    /* nobody answers: report once, then clear */
    ntx = 0;
    host_ping(&h, IPV4(192, 168, 10, 77));
    CHECK(h.has_pending);
    CHECK(host_report_unresolved(&h));
    CHECK(!h.has_pending);
    CHECK(!host_report_unresolved(&h));

    /* a detached host does nothing */
    h.attached = false;
    ntx = 0;
    host_ping(&h, same);
    r = frame_make_arp_request(&H3, IP3, IP1);
    host_receive(&h, &r);
    CHECK_EQ_INT(ntx, 0);
}

int main(void)
{
    trace_set_enabled(false);
    trace_set_delay_ms(0);

    test_arp_cache();
    test_router_basics();
    test_router_arp_and_echo();
    test_router_routing();
    test_host();
    test_host_ping();
    TEST_SUMMARY();
}
