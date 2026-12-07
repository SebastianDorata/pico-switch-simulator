/*
 * router.c - the Layer 3 routing engine (inter-VLAN routing).
 *
 * Why a router at all? Two VLANs are two broadcast domains, so a host in one
 * can never ARP for a host in the other. Instead every host sends such
 * traffic to its DEFAULT GATEWAY, which is this router's interface (SVI) in
 * the host's own VLAN. The router then:
 *   1. looks up which of its connected subnets contains the destination,
 *   2. decrements the TTL (so a routing loop cannot live forever),
 *   3. rewrites the Ethernet header (new source MAC = router, new destination
 *      MAC = the next hop, found with ARP on the OUTGOING VLAN),
 *   4. sends the frame out on that VLAN.
 * The IP addresses inside the packet never change: that is the key lesson.
 * Layer 2 addresses are per hop, Layer 3 addresses are end to end.
 *
 * No heap: SVIs live in a static array; each holds at most ONE packet that is
 * waiting for ARP, which is plenty for a ping simulator.
 */

#include "router.h"

#include "config.h"
#include "ipv4_addr.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "platform.h"
#include "trace.h"
#include "vlan.h"

#include <stdio.h>
#include <string.h>

static const mac_addr_t g_router_mac = ROUTER_MAC_INIT;
static router_tx_fn     g_tx = NULL;
static svi_t            g_svi[VLAN_TABLE_SIZE];
/* The L2 addresses the held packet arrived with, kept only for narration. */
static mac_addr_t       g_pending_old_src[VLAN_TABLE_SIZE];

void router_init(router_tx_fn tx)
{
    memset(g_svi, 0, sizeof g_svi);
    memset(g_pending_old_src, 0, sizeof g_pending_old_src);
    g_tx = tx;
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) arp_cache_init(&g_svi[i].arp);
}

const mac_addr_t *router_mac(void) { return &g_router_mac; }

static svi_t *svi_find(vlan_id_t vlan)
{
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++)
        if (g_svi[i].in_use && g_svi[i].vlan == vlan) return &g_svi[i];
    return NULL;
}

bool router_add_svi(vlan_id_t vlan, ipv4_addr_t ip, uint8_t prefix_len)
{
    char ips[IPV4_STR_LEN], ms[MAC_STR_LEN];

    if (!vlan_exists(vlan) || svi_find(vlan)) return false;
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        if (g_svi[i].in_use) continue;
        memset(&g_svi[i], 0, sizeof g_svi[i]);
        g_svi[i].in_use = true;
        g_svi[i].vlan = vlan;
        g_svi[i].ip = ip;
        g_svi[i].prefix_len = prefix_len;
        arp_cache_init(&g_svi[i].arp);

        trace_step(TRACE_L3, "router: SVI created for VLAN %u (%s): %s/%u, MAC %s",
                   (unsigned)vlan, vlan_name(vlan), ipv4_format(ip, ips), (unsigned)prefix_len,
                   mac_format(&g_router_mac, ms));
        trace_detail("the CPU joins VLAN %u so it receives broadcasts; its MAC is "
                     "installed as a static entry", (unsigned)vlan);
        vlan_set_cpu_member(vlan, true);
        mac_table_add_static(vlan, &g_router_mac, PORT_CPU);
        return true;
    }
    return false;
}

const svi_t *router_svi_for_vlan(vlan_id_t vlan) { return svi_find(vlan); }

static void send_on(vlan_id_t vlan, const eth_frame_t *f)
{
    if (g_tx) g_tx(vlan, f);
}

static unsigned svi_index(const svi_t *s) { return (unsigned)(s - g_svi); }

/* Transmit the (already TTL-decremented) packet toward next_mac out of svi. */
static void send_routed(svi_t *egress, const ipv4_packet_t *p, const mac_addr_t *next_mac,
                        const mac_addr_t *old_src, const mac_addr_t *old_dst)
{
    char a[MAC_STR_LEN], b[MAC_STR_LEN], c[MAC_STR_LEN], d[MAC_STR_LEN];
    char s[IPV4_STR_LEN], t[IPV4_STR_LEN];
    eth_frame_t f = frame_make_icmp_echo(&g_router_mac, next_mac, p->src, p->dst, p->icmp_type,
                                         p->icmp_id, p->icmp_seq, p->ttl);
    trace_step(TRACE_L3, "router: rewriting the Layer 2 header for VLAN %u",
               (unsigned)egress->vlan);
    if (old_dst) {
        trace_detail("src MAC %s -> %s (router)", mac_format(old_src, a),
                     mac_format(&g_router_mac, b));
        trace_detail("dst MAC %s -> %s (next hop)", mac_format(old_dst, c),
                     mac_format(next_mac, d));
    } else {
        trace_detail("src MAC %s -> %s (router)", mac_format(old_src, a),
                     mac_format(&g_router_mac, b));
        trace_detail("dst MAC -> %s (next hop, just learned by ARP)", mac_format(next_mac, d));
    }
    trace_detail("IP addresses unchanged: %s -> %s (Layer 3 is end to end)",
                 ipv4_format(p->src, s), ipv4_format(p->dst, t));
    send_on(egress->vlan, &f);
}

/* Handle an ARP frame that reached the router on svi. */
static void handle_arp(svi_t *svi, const eth_frame_t *frame)
{
    const arp_packet_t *a = &frame->payload.arp;
    char sip[IPV4_STR_LEN], tip[IPV4_STR_LEN], sm[MAC_STR_LEN];

    if (a->spa != 0) {
        arp_cache_insert(&svi->arp, a->spa, &a->sha, platform_millis());
        trace_step(TRACE_L3, "router: learned %s is at %s (VLAN %u ARP cache updated)",
                   ipv4_format(a->spa, sip), mac_format(&a->sha, sm), (unsigned)svi->vlan);
    }

    if (a->op == ARP_OP_REQUEST) {
        if (a->spa == a->tpa) {
            trace_detail("gratuitous ARP: just an announcement, no answer needed");
        } else if (a->tpa == svi->ip) {
            eth_frame_t r = frame_make_arp_reply(&g_router_mac, svi->ip, &a->sha, a->spa);
            ipv4_format(svi->ip, tip);
            trace_step(TRACE_L3, "router: ARP request is for my address %s -> reply "
                       "\"%s is at %s\"", tip, tip, mac_format(&g_router_mac, sm));
            send_on(svi->vlan, &r);
        } else {
            trace_detail("ARP request is for %s, not for me: ignored", ipv4_format(a->tpa, tip));
        }
        return;
    }

    /* ARP reply: did we have a packet waiting for exactly this sender? */
    if (svi->has_pending && svi->pending_next_hop == a->spa) {
        char sn[IPV4_STR_LEN];
        trace_step(TRACE_L3, "router: ARP answer resolves next hop %s: releasing the held packet",
                   ipv4_format(a->spa, sn));
        svi->has_pending = false;
        send_routed(svi, &svi->pending, &a->sha, &g_pending_old_src[svi_index(svi)], NULL);
    }
}

static void handle_ipv4(svi_t *in, const eth_frame_t *frame)
{
    const ipv4_packet_t *p = &frame->payload.ip;
    char s[IPV4_STR_LEN], d[IPV4_STR_LEN], g[IPV4_STR_LEN], m[MAC_STR_LEN];
    char n[IPV4_STR_LEN];

    /* 1. Is it addressed to one of my own interface addresses? */
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        if (g_svi[i].in_use && g_svi[i].ip == p->dst) {
            if (p->icmp_type == ICMP_ECHO_REQUEST) {
                eth_frame_t r = frame_make_icmp_echo(&g_router_mac, &frame->src, p->dst, p->src,
                                                     ICMP_ECHO_REPLY, p->icmp_id, p->icmp_seq,
                                                     IPV4_DEFAULT_TTL);
                trace_step(TRACE_L3, "router: ping for my own address %s -> I answer with an "
                           "echo reply to %s", ipv4_format(p->dst, d), ipv4_format(p->src, s));
                send_on(in->vlan, &r);
            } else {
                trace_detail("echo reply addressed to the router: nothing waits for it, ignored");
            }
            return;
        }
    }

    /* 2. Not for me: route it. Longest prefix among connected subnets. */
    trace_step(TRACE_L3, "router: packet %s -> %s arrived in VLAN %u, addressed to my MAC: "
               "it needs routing", ipv4_format(p->src, s), ipv4_format(p->dst, d),
               (unsigned)in->vlan);

    svi_t *best = NULL;
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        svi_t *c = &g_svi[i];
        if (!c->in_use || !ipv4_same_subnet(p->dst, c->ip, c->prefix_len)) continue;
        if (!best || c->prefix_len > best->prefix_len) best = c;
    }
    if (!best) {
        trace_detail("route lookup: no connected subnet contains %s: NO ROUTE, packet dropped",
                     ipv4_format(p->dst, d));
        return;
    }
    {
        ipv4_addr_t net = best->ip & ipv4_netmask(best->prefix_len);
        trace_detail("route lookup: %s matches connected %s/%u -> out VLAN %u via SVI %s",
                     d, ipv4_format(net, n), (unsigned)best->prefix_len, (unsigned)best->vlan,
                     ipv4_format(best->ip, g));
    }
    if (best == in) {
        trace_detail("that is the VLAN it arrived from: the sender could reach it directly; "
                     "dropped");
        return;
    }

    if (p->ttl <= 1) {
        trace_detail("TTL %u -> 0: the packet has run out of hops, DROPPED (a real router "
                     "would send ICMP time-exceeded)", (unsigned)p->ttl);
        return;
    }
    ipv4_packet_t out = *p;
    out.ttl = (uint8_t)(p->ttl - 1u);
    trace_detail("TTL %u -> %u (every router hop costs one)", (unsigned)p->ttl, (unsigned)out.ttl);

    mac_addr_t next;
    if (arp_cache_lookup(&best->arp, p->dst, &next)) {
        trace_detail("next hop %s is in the VLAN %u ARP cache: %s", d, (unsigned)best->vlan,
                     mac_format(&next, m));
        send_routed(best, &out, &next, &frame->src, &frame->dst);
        return;
    }

    trace_detail("next hop %s is not in the VLAN %u ARP cache: holding the packet and asking",
                 d, (unsigned)best->vlan);
    if (best->has_pending)
        trace_detail("(an older held packet is replaced: only one is kept per SVI)");
    best->has_pending = true;
    best->pending = out;
    best->pending_next_hop = p->dst;
    g_pending_old_src[svi_index(best)] = frame->src;
    {
        eth_frame_t q = frame_make_arp_request(&g_router_mac, best->ip, p->dst);
        trace_step(TRACE_L3, "router: ARP on VLAN %u: who has %s? tell %s", (unsigned)best->vlan,
                   d, ipv4_format(best->ip, g));
        send_on(best->vlan, &q);
    }
}

void router_receive(vlan_id_t vlan, const eth_frame_t *frame)
{
    svi_t *svi = svi_find(vlan);
    char desc[FRAME_DESC_LEN];

    if (!svi) return;
    if (!mac_is_broadcast(&frame->dst) && !mac_equal(&frame->dst, &g_router_mac))
        return;   /* flooded unicast meant for someone else: not the CPU's business */

    trace_step(TRACE_L3, "router rx (VLAN %u): %s", (unsigned)vlan,
               frame_describe(frame, desc));

    if (frame->ethertype == ETHERTYPE_ARP)       handle_arp(svi, frame);
    else if (frame->ethertype == ETHERTYPE_IPV4) handle_ipv4(svi, frame);
}

unsigned router_report_unresolved(void)
{
    unsigned dropped = 0;
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        char h[IPV4_STR_LEN];
        if (!g_svi[i].in_use || !g_svi[i].has_pending) continue;
        trace_step(TRACE_L3, "router: nobody on VLAN %u answered ARP for %s: ARP timeout, "
                   "held packet dropped", (unsigned)g_svi[i].vlan,
                   ipv4_format(g_svi[i].pending_next_hop, h));
        g_svi[i].has_pending = false;
        dropped++;
    }
    return dropped;
}

void router_print_routes(void)
{
    printf("\nRouting table (connected routes: one per SVI)\n");
    printf("  %-5s %-18s %-16s %s\n", "VLAN", "network", "interface IP", "MAC");
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        char net[IPV4_STR_LEN], ip[IPV4_STR_LEN], ms[MAC_STR_LEN], cidr[24];
        if (!g_svi[i].in_use) continue;
        snprintf(cidr, sizeof cidr, "%s/%u",
                 ipv4_format(g_svi[i].ip & ipv4_netmask(g_svi[i].prefix_len), net),
                 (unsigned)g_svi[i].prefix_len);
        printf("  %-5u %-18s %-16s %s\n", (unsigned)g_svi[i].vlan, cidr,
               ipv4_format(g_svi[i].ip, ip), mac_format(&g_router_mac, ms));
    }
    printf("\n");
}

void router_print_arp(void)
{
    for (unsigned i = 0; i < VLAN_TABLE_SIZE; i++) {
        char label[64], ip[IPV4_STR_LEN];
        if (!g_svi[i].in_use) continue;
        snprintf(label, sizeof label, "router SVI VLAN %u (%s)", (unsigned)g_svi[i].vlan,
                 ipv4_format(g_svi[i].ip, ip));
        arp_cache_print(&g_svi[i].arp, label);
    }
}
