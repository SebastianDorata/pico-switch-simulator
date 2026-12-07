/*
 * frame.c - building and describing Ethernet frames.
 *
 * Frames are returned by value. They are small (a few dozen bytes), so copying
 * is cheap and it means a receiver can never scribble on the sender's frame.
 */

#include "frame.h"

#include "ipv4_addr.h"
#include "mac_addr.h"

#include <stdio.h>
#include <string.h>

static const mac_addr_t MAC_ZERO = {{0, 0, 0, 0, 0, 0}};

eth_frame_t frame_make_arp_request(const mac_addr_t *sha, ipv4_addr_t spa,
                                   ipv4_addr_t tpa)
{
    eth_frame_t f;
    memset(&f, 0, sizeof f);   /* deterministic padding, handy for tests */
    f.dst = MAC_BROADCAST;     /* the asker does not know the MAC yet */
    f.src = *sha;
    f.ethertype = ETHERTYPE_ARP;
    f.payload.arp.op  = ARP_OP_REQUEST;
    f.payload.arp.sha = *sha;
    f.payload.arp.spa = spa;
    f.payload.arp.tha = MAC_ZERO;
    f.payload.arp.tpa = tpa;
    return f;
}

eth_frame_t frame_make_arp_reply(const mac_addr_t *sha, ipv4_addr_t spa,
                                 const mac_addr_t *tha, ipv4_addr_t tpa)
{
    eth_frame_t f;
    memset(&f, 0, sizeof f);
    f.dst = *tha;              /* unicast straight back to the asker */
    f.src = *sha;
    f.ethertype = ETHERTYPE_ARP;
    f.payload.arp.op  = ARP_OP_REPLY;
    f.payload.arp.sha = *sha;
    f.payload.arp.spa = spa;
    f.payload.arp.tha = *tha;
    f.payload.arp.tpa = tpa;
    return f;
}

eth_frame_t frame_make_gratuitous_arp(const mac_addr_t *sha, ipv4_addr_t spa)
{
    /* "Who has my own IP? (nobody should answer)" - spa == tpa is what marks
     * a request as gratuitous. */
    return frame_make_arp_request(sha, spa, spa);
}

eth_frame_t frame_make_icmp_echo(const mac_addr_t *src_mac,
                                 const mac_addr_t *dst_mac,
                                 ipv4_addr_t src_ip, ipv4_addr_t dst_ip,
                                 icmp_type_t type, uint16_t id, uint16_t seq,
                                 uint8_t ttl)
{
    eth_frame_t f;
    memset(&f, 0, sizeof f);
    f.dst = *dst_mac;
    f.src = *src_mac;
    f.ethertype = ETHERTYPE_IPV4;
    f.payload.ip.src = src_ip;
    f.payload.ip.dst = dst_ip;
    f.payload.ip.ttl = ttl;
    f.payload.ip.icmp_type = type;
    f.payload.ip.icmp_id = id;
    f.payload.ip.icmp_seq = seq;
    return f;
}

char *frame_describe(const eth_frame_t *f, char out[FRAME_DESC_LEN])
{
    char a[IPV4_STR_LEN], b[IPV4_STR_LEN];
    char m[MAC_STR_LEN];

    if (f->ethertype == ETHERTYPE_ARP) {
        const arp_packet_t *p = &f->payload.arp;
        if (p->op == ARP_OP_REQUEST && p->spa == p->tpa) {
            snprintf(out, FRAME_DESC_LEN,
                     "ARP gratuitous: %s is at %s",
                     ipv4_format(p->spa, a), mac_format(&p->sha, m));
        } else if (p->op == ARP_OP_REQUEST) {
            snprintf(out, FRAME_DESC_LEN,
                     "ARP request: who has %s? tell %s (%s)",
                     ipv4_format(p->tpa, a), ipv4_format(p->spa, b),
                     mac_format(&p->sha, m));
        } else {
            snprintf(out, FRAME_DESC_LEN,
                     "ARP reply: %s is at %s",
                     ipv4_format(p->spa, a), mac_format(&p->sha, m));
        }
    } else if (f->ethertype == ETHERTYPE_IPV4) {
        const ipv4_packet_t *p = &f->payload.ip;
        snprintf(out, FRAME_DESC_LEN,
                 "ICMP echo %s %s -> %s ttl=%u id=%u seq=%u",
                 p->icmp_type == ICMP_ECHO_REQUEST ? "request" : "reply",
                 ipv4_format(p->src, a), ipv4_format(p->dst, b),
                 (unsigned)p->ttl, (unsigned)p->icmp_id,
                 (unsigned)p->icmp_seq);
    } else {
        snprintf(out, FRAME_DESC_LEN, "unknown ethertype 0x%04X",
                 (unsigned)f->ethertype);
    }
    return out;
}
