/*
 * host.c - a simulated end device: NIC, IP configuration, ARP cache, ping.
 *
 * What a host does that a switch does not: it has an IP address, it decides
 * "is the destination on my own subnet?" (then ARP for it directly) or "no,
 * hand it to my default gateway" (then ARP for the gateway), and its NIC
 * silently discards frames that are not addressed to it.
 *
 * No heap: host_t instances are owned by netsim's static array.
 */

#include "host.h"

#include "config.h"
#include "ipv4_addr.h"
#include "mac_addr.h"
#include "platform.h"
#include "trace.h"

#include <stdio.h>
#include <string.h>

static host_tx_fn g_tx = NULL;

void host_set_tx(host_tx_fn tx) { g_tx = tx; }

/* "iPhone 14 (port 2)": how the narration refers to a host. */
static void label(const host_t *h, char out[96])
{
    snprintf(out, 96, "%s (port %u)",
             h->name.productName[0] ? h->name.productName : "host", (unsigned)h->port + 1u);
}

static void send_frame(host_t *h, const eth_frame_t *f)
{
    if (g_tx) g_tx(h, f);
}

void host_init(host_t *h, port_id_t port, const DeviceName *name, const mac_addr_t *mac,
               ipv4_addr_t ip, uint8_t prefix_len, ipv4_addr_t gateway)
{
    char lb[96], a[IPV4_STR_LEN], m[IPV4_STR_LEN], g[IPV4_STR_LEN];

    memset(h, 0, sizeof *h);
    h->attached = true;
    h->port = port;
    if (name) h->name = *name;
    h->mac = *mac;
    h->ip = ip;
    h->prefix_len = prefix_len;
    h->gateway = gateway;
    arp_cache_init(&h->arp);
    h->next_seq = 1;

    label(h, lb);
    trace_step(TRACE_HOST, "%s: IP configuration", lb);
    trace_detail("address %s/%u, mask %s, default gateway %s", ipv4_format(ip, a),
                 (unsigned)prefix_len, ipv4_format(ipv4_netmask(prefix_len), m),
                 ipv4_format(gateway, g));
}

void host_announce(host_t *h)
{
    char lb[96], ip[IPV4_STR_LEN];
    eth_frame_t f = frame_make_gratuitous_arp(&h->mac, h->ip);
    label(h, lb);
    trace_step(TRACE_HOST, "%s: gratuitous ARP, broadcasting \"%s is at me\"", lb,
               ipv4_format(h->ip, ip));
    trace_detail("this tells neighbours my IP/MAC pair and lets the switch learn my MAC");
    send_frame(h, &f);
}

/* Build and send the echo request for the pending packet once its MAC is known. */
static void send_echo_request(host_t *h, const ipv4_packet_t *p, const mac_addr_t *next_mac)
{
    char lb[96], s[IPV4_STR_LEN], d[IPV4_STR_LEN], m[MAC_STR_LEN];
    eth_frame_t f = frame_make_icmp_echo(&h->mac, next_mac, p->src, p->dst, ICMP_ECHO_REQUEST,
                                         p->icmp_id, p->icmp_seq, p->ttl);
    label(h, lb);
    trace_step(TRACE_HOST, "%s: sending echo request %s -> %s", lb, ipv4_format(p->src, s),
               ipv4_format(p->dst, d));
    trace_detail("Ethernet dst = %s (the next hop's MAC), ttl=%u, seq=%u",
                 mac_format(next_mac, m), (unsigned)p->ttl, (unsigned)p->icmp_seq);
    send_frame(h, &f);
}

void host_ping(host_t *h, ipv4_addr_t dst_ip)
{
    char lb[96], d[IPV4_STR_LEN], n[IPV4_STR_LEN], hop[IPV4_STR_LEN], m[MAC_STR_LEN];
    ipv4_packet_t p;
    ipv4_addr_t next_hop;
    mac_addr_t mac;

    if (!h->attached) return;
    h->ping_reply_seen = false;
    label(h, lb);
    ipv4_format(dst_ip, d);

    if (ipv4_same_subnet(h->ip, dst_ip, h->prefix_len)) {
        next_hop = dst_ip;
        trace_step(TRACE_HOST, "%s: ping %s: same subnet %s/%u, ARP for it directly", lb,
                   d, ipv4_format(h->ip & ipv4_netmask(h->prefix_len), n), (unsigned)h->prefix_len);
    } else {
        next_hop = h->gateway;
        trace_step(TRACE_HOST, "%s: ping %s: NOT on my subnet %s/%u, so use my gateway "
                   "%s", lb, d, ipv4_format(h->ip & ipv4_netmask(h->prefix_len), n),
                   (unsigned)h->prefix_len, ipv4_format(h->gateway, hop));
    }

    memset(&p, 0, sizeof p);
    p.src = h->ip;
    p.dst = dst_ip;
    p.ttl = IPV4_DEFAULT_TTL;
    p.icmp_type = ICMP_ECHO_REQUEST;
    p.icmp_id = (uint16_t)(h->port + 1u);
    p.icmp_seq = h->next_seq++;

    ipv4_format(next_hop, hop);
    if (arp_cache_lookup(&h->arp, next_hop, &mac)) {
        trace_detail("ARP cache hit: %s is at %s", hop, mac_format(&mac, m));
        send_echo_request(h, &p, &mac);
        return;
    }
    trace_detail("ARP cache miss for %s: the echo waits while I ask", hop);
    h->has_pending = true;
    h->pending = p;
    h->pending_next_hop = next_hop;
    {
        char me[IPV4_STR_LEN];
        eth_frame_t q = frame_make_arp_request(&h->mac, h->ip, next_hop);
        trace_step(TRACE_HOST, "%s: ARP request broadcast: who has %s? tell %s", lb, hop,
                   ipv4_format(h->ip, me));
        send_frame(h, &q);
    }
}

bool host_report_unresolved(host_t *h)
{
    char lb[96], hop[IPV4_STR_LEN];
    if (!h->attached || !h->has_pending) return false;
    label(h, lb);
    trace_step(TRACE_HOST, "%s: ARP timeout, nobody answered for %s: ping abandoned", lb,
               ipv4_format(h->pending_next_hop, hop));
    h->has_pending = false;
    return true;
}

static void handle_arp(host_t *h, const eth_frame_t *frame)
{
    const arp_packet_t *a = &frame->payload.arp;
    char lb[96], sip[IPV4_STR_LEN], tip[IPV4_STR_LEN], sm[MAC_STR_LEN];

    label(h, lb);
    if (a->spa != 0 && a->spa != h->ip) {
        arp_cache_insert(&h->arp, a->spa, &a->sha, platform_millis());
        trace_detail("ARP cache updated: %s is at %s", ipv4_format(a->spa, sip),
                     mac_format(&a->sha, sm));
    }

    if (a->op == ARP_OP_REQUEST) {
        if (a->spa == a->tpa) {
            trace_detail("gratuitous ARP: an announcement, no reply needed");
        } else if (a->tpa == h->ip) {
            eth_frame_t r = frame_make_arp_reply(&h->mac, h->ip, &a->sha, a->spa);
            ipv4_format(h->ip, tip);
            trace_step(TRACE_HOST, "%s: the ARP request is for my IP %s: replying \"%s is at "
                       "%s\" straight back (unicast)", lb, tip, tip, mac_format(&h->mac, sm));
            send_frame(h, &r);
        } else {
            trace_detail("ARP request is for %s, not my IP: no reply", ipv4_format(a->tpa, tip));
        }
        return;
    }

    if (h->has_pending && h->pending_next_hop == a->spa) {
        ipv4_packet_t p = h->pending;
        h->has_pending = false;
        trace_detail("this answers my pending ARP: the waiting echo can go out now");
        send_echo_request(h, &p, &a->sha);
    }
}

static void handle_ipv4(host_t *h, const eth_frame_t *frame)
{
    const ipv4_packet_t *p = &frame->payload.ip;
    char lb[96], s[IPV4_STR_LEN], d[IPV4_STR_LEN], m[MAC_STR_LEN];

    label(h, lb);
    if (p->dst != h->ip) {
        trace_detail("IP destination %s is not my address: ignored", ipv4_format(p->dst, d));
        return;
    }
    if (p->icmp_type == ICMP_ECHO_REQUEST) {
        eth_frame_t r = frame_make_icmp_echo(&h->mac, &frame->src, h->ip, p->src,
                                             ICMP_ECHO_REPLY, p->icmp_id, p->icmp_seq,
                                             IPV4_DEFAULT_TTL);
        trace_step(TRACE_HOST, "%s: echo request from %s (arrived with ttl=%u): replying", lb,
                   ipv4_format(p->src, s), (unsigned)p->ttl);
        trace_detail("reply goes to the MAC it came from: %s", mac_format(&frame->src, m));
        send_frame(h, &r);
    } else {
        h->ping_reply_seen = true;
        trace_step(TRACE_HOST, "%s: echo REPLY from %s, ttl=%u, seq=%u: the ping worked", lb,
                   ipv4_format(p->src, s), (unsigned)p->ttl, (unsigned)p->icmp_seq);
    }
}

void host_receive(host_t *h, const eth_frame_t *frame)
{
    char lb[96], dm[MAC_STR_LEN];

    if (!h->attached) return;
    label(h, lb);
    mac_format(&frame->dst, dm);

    if (mac_equal(&frame->dst, &h->mac)) {
        trace_step(TRACE_HOST, "%s: NIC accepts the frame, dst %s is my MAC", lb, dm);
    } else if (mac_is_broadcast(&frame->dst)) {
        trace_step(TRACE_HOST, "%s: NIC accepts the frame, dst is the broadcast address", lb);
    } else {
        trace_step(TRACE_HOST, "%s: NIC ignores the frame, dst %s is not my MAC (flooded copy)",
                   lb, dm);
        return;
    }

    if (frame->ethertype == ETHERTYPE_ARP)       handle_arp(h, frame);
    else if (frame->ethertype == ETHERTYPE_IPV4) handle_ipv4(h, frame);
}
