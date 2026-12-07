#ifndef FRAME_H
#define FRAME_H

/*
 * frame.h - the Ethernet frame and the two payloads we simulate (ARP, ICMP
 * echo inside IPv4), plus constructors for each kind.
 *
 * Layer of the network: Layer 2 header with Layer 3 payloads. A real frame is
 * bytes on a wire; here it is a C struct, because the lesson is about what the
 * fields MEAN, not about bit-packing. Frames are passed by value (they are
 * small) so a receiver can never alter the sender's copy.
 *
 * VLAN tags are not part of the frame: hosts send untagged frames and the
 * switch classifies them by ingress port (see switch_core.h).
 */

#include "net_types.h"

typedef enum {
    ETHERTYPE_IPV4 = 0x0800,
    ETHERTYPE_ARP  = 0x0806
} ethertype_t;

typedef enum {
    ARP_OP_REQUEST = 1,   /* "who has tpa? tell spa" */
    ARP_OP_REPLY   = 2    /* "spa is at sha" */
} arp_op_t;

typedef enum {
    ICMP_ECHO_REPLY   = 0,
    ICMP_ECHO_REQUEST = 8
} icmp_type_t;

/* ARP payload. sha/spa = sender hardware/protocol address, tha/tpa = target.
 * In a request tha is all zeros ("unknown"). */
typedef struct {
    arp_op_t    op;
    mac_addr_t  sha;
    ipv4_addr_t spa;
    mac_addr_t  tha;
    ipv4_addr_t tpa;
} arp_packet_t;

/* IPv4 packet carrying an ICMP echo (ping). Only the fields the lesson needs. */
typedef struct {
    ipv4_addr_t src, dst;
    uint8_t     ttl;
    icmp_type_t icmp_type;
    uint16_t    icmp_id, icmp_seq;
} ipv4_packet_t;

/* Ethernet frame. Which union member is valid is decided by ethertype. */
typedef struct {
    mac_addr_t dst, src;
    uint16_t   ethertype;    /* an ethertype_t value */
    union {
        arp_packet_t  arp;   /* when ethertype == ETHERTYPE_ARP  */
        ipv4_packet_t ip;    /* when ethertype == ETHERTYPE_IPV4 */
    } payload;
} eth_frame_t;

/* ARP request: Ethernet dst = broadcast, src = sha; ARP tha = 00:..:00.
 * Asks "who has tpa?". */
eth_frame_t frame_make_arp_request(const mac_addr_t *sha, ipv4_addr_t spa,
                                   ipv4_addr_t tpa);

/* ARP reply: Ethernet dst = tha (unicast back to the asker), src = sha. */
eth_frame_t frame_make_arp_reply(const mac_addr_t *sha, ipv4_addr_t spa,
                                 const mac_addr_t *tha, ipv4_addr_t tpa);

/* Gratuitous ARP: an ARP REQUEST whose target IP equals the sender's own IP
 * (spa == tpa), broadcast, tha zeroed. Announces "this IP is at this MAC" so
 * neighbours refresh their caches and the switch learns the source MAC. */
eth_frame_t frame_make_gratuitous_arp(const mac_addr_t *sha, ipv4_addr_t spa);

/* ICMP echo request or reply inside IPv4 inside Ethernet. type must be
 * ICMP_ECHO_REQUEST or ICMP_ECHO_REPLY. ethertype = ETHERTYPE_IPV4. */
eth_frame_t frame_make_icmp_echo(const mac_addr_t *src_mac,
                                 const mac_addr_t *dst_mac,
                                 ipv4_addr_t src_ip, ipv4_addr_t dst_ip,
                                 icmp_type_t type, uint16_t id, uint16_t seq,
                                 uint8_t ttl);

#define FRAME_DESC_LEN 160

/* One-line human summary, e.g.
 *   "ARP request: who has 192.168.10.1? tell 192.168.10.11 (02:..)"
 *   "ICMP echo request 192.168.10.11 -> 192.168.20.12 ttl=64 id=1 seq=1"
 * Writes at most FRAME_DESC_LEN bytes (always NUL terminated) and returns out.
 * Unknown ethertypes produce "unknown ethertype 0x...." . */
char *frame_describe(const eth_frame_t *f, char out[FRAME_DESC_LEN]);

#endif /* FRAME_H */
