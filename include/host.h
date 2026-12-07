#ifndef HOST_H
#define HOST_H

/*
 * host.h - a simulated end device (the thing "plugged into" a port).
 *
 * Layer of the network: Layers 2-3 from the end device's point of view: it has
 * a NIC (MAC), an IP configuration, an ARP cache, and answers/sends ARP and
 * ICMP echo.
 *
 * host_t is an INSTANCE struct; netsim owns one per port. All hosts share one
 * transmit callback (host_set_tx) that receives which host is sending, so
 * netsim can enqueue the frame on that host's port.
 *
 * Narration (trace, HOST layer) is done here: what the host decides and why
 * ("not for me, NIC discards", "ARP cache miss, asking for gateway", ...).
 * Static storage, no heap.
 */

#include "arp_cache.h"
#include "device.h"
#include "frame.h"
#include "net_types.h"

typedef struct host host_t;

/* Called by the host to put a frame on the wire. The frame is valid only
 * during the call. */
typedef void (*host_tx_fn)(host_t *host, const eth_frame_t *frame);

struct host {
    bool          attached;        /* true while something is plugged in */
    port_id_t     port;            /* 0-based */
    DeviceName    name;
    mac_addr_t    mac;
    ipv4_addr_t   ip;
    uint8_t       prefix_len;
    ipv4_addr_t   gateway;
    arp_cache_t   arp;
    bool          has_pending;     /* one echo request waiting for ARP */
    ipv4_packet_t pending;
    ipv4_addr_t   pending_next_hop;
    uint16_t      next_seq;        /* ICMP sequence number of the next ping */
    bool          ping_reply_seen; /* set when an echo reply for us arrives;
                                      cleared by host_ping */
};

/* Sets the shared transmit callback (all hosts). */
void host_set_tx(host_tx_fn tx);

/* Fills *h: attached = true, copies name, clears the ARP cache and pending
 * state, next_seq = 1, ping_reply_seen = false. Narrates the IP configuration
 * (ip, mask, gateway). */
void host_init(host_t *h, port_id_t port, const DeviceName *name,
               const mac_addr_t *mac, ipv4_addr_t ip, uint8_t prefix_len,
               ipv4_addr_t gateway);

/* Sends a gratuitous ARP (frame_make_gratuitous_arp) and narrates it. */
void host_announce(host_t *h);

/* A frame arrived at this host's NIC. Does nothing if !attached.
 *  - NIC filter: accept only dst == own MAC or broadcast; else narrate
 *    "discarded" and return.
 *  - ARP: learn the sender's IP->MAC (also from gratuitous ARP). ARP request whose
 *    target is our IP (and spa != tpa) -> send ARP reply. ARP reply -> if
 *    pending was waiting for that IP, build and send the echo request.
 *  - ICMP echo request to our IP -> send echo reply (dst MAC = sender MAC from
 *    the Ethernet header, TTL = IPV4_DEFAULT_TTL). Echo reply to our IP ->
 *    narrate and set ping_reply_seen.
 *  - Anything else: ignore. */
void host_receive(host_t *h, const eth_frame_t *frame);

/* Pings dst_ip: clears ping_reply_seen; next hop = dst_ip if same subnet else
 * the gateway. If the next hop's MAC is cached, sends the echo request
 * (ttl IPV4_DEFAULT_TTL, id = port+1, seq = next_seq++). Otherwise stores it
 * as pending (replacing any older one) and broadcasts an ARP request for the
 * next hop. Replies arrive later through host_receive. */
void host_ping(host_t *h, ipv4_addr_t dst_ip);

/* Call when the wire is idle. If a pending packet is still waiting, narrate
 * the ARP timeout, clear it and return true; otherwise false. */
bool host_report_unresolved(host_t *h);

#endif /* HOST_H */
