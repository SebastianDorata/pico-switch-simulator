[← Back to root](../../README.md)

# l3

## Behaviour

This folder is Layer 3: IP addresses, ARP and routing between VLANs.

- [`arp_cache.c`](arp_cache.c) is a small IPv4 to MAC cache with 8 entries (`ARP_CACHE_SIZE`) and a linear search. Inserting an address that is already cached updates it. Otherwise it takes a free slot, or, when full, evicts the entry learned longest ago. Hosts and router interfaces each own one.
- [`router.c`](router.c) is the routing engine. It has one SVI (switch virtual interface) per VLAN, each with an address such as `192.168.10.1/24`, its own ARP cache and room for one held packet. Its MAC is the fixed `02:00:00:00:00:01` (`ROUTER_MAC_INIT`), shared by every SVI. For each frame it receives it:
  - answers ARP requests for an SVI address, learns the sender, and releases a held packet when the ARP reply comes,
  - answers ICMP echo requests sent to any SVI address,
  - routes any other IPv4 packet: it picks the connected subnet with the longest matching prefix, drops the packet if TTL is 1 or less, otherwise lowers TTL by one, rewrites the Ethernet addresses (source becomes the router, destination becomes the next hop), and sends it out on the destination VLAN,
  - when the next hop is not in the ARP cache, it holds the packet and sends an ARP request on the destination VLAN. If nobody answers before the wire goes idle, the packet is dropped with a narrated timeout.

The IP addresses inside a routed packet never change. Only the Layer 2 header is rewritten at each hop.

## Responsibilities

What this folder owns:

- The ARP cache data structure.
- The router: SVIs, the routing decision, the TTL rule, the Layer 2 rewrite and ARP for next hops.

What does **not** belong here:

- How a host behaves (NIC filter, its own IP settings, its ping). That is in [`sim/host.c`](../sim/host.c).
- Switching by MAC address. That is in [`l2/`](../l2/README.md). The router only gets the frames the switch delivers to the CPU port.
- The frame queue and the calls that connect the router to the switch. That is in [`sim/netsim.c`](../sim/netsim.c).
- Building frame bytes. The builders are in [`net/frame.c`](../net/frame.c).

## Code reused

- `arp_cache.h` is also used by `host.h`: every `host_t` embeds an `arp_cache_t`.
- `router.c` uses `frame.h` (`frame_make_arp_reply`, `frame_make_arp_request`, `frame_make_icmp_echo`), `ipv4_addr.h` (`ipv4_same_subnet`, `ipv4_netmask`, `ipv4_format`), `mac_table.h` (`mac_table_add_static`), `vlan.h` (`vlan_exists`, `vlan_set_cpu_member`, `vlan_name`), `config.h` (`ROUTER_MAC_INIT`, `IPV4_DEFAULT_TTL`, `VLAN_TABLE_SIZE`), `platform.h` (`platform_millis`) and `trace.h`.
- `arp_cache.c` uses `ipv4_addr.h`, `mac_addr.h` and `platform.h`.
- No code comes from my earlier practice programs.

## Contents

| File | What it does |
| --- | --- |
| [arp_cache.c](arp_cache.c) | Lookup, insert and print for the 8-entry IPv4 to MAC cache |
| [router.c](router.c) | SVIs, ARP and echo for the router, longest-prefix routing, TTL and Layer 2 rewrite |

Headers: [arp_cache.h](../../include/arp_cache.h) and [router.h](../../include/router.h).

[← Back to root](../../README.md)

## Sequence diagram

A host on VLAN 10 pings a host on VLAN 20. The router receives the frame, has no ARP entry for the destination, sends an ARP request on VLAN 20, and routes the packet once the reply arrives.

```mermaid
sequenceDiagram
    participant SW as switch_core
    participant RT as router_receive
    participant AC as arp_cache
    participant WI as netsim tx
    participant HO as host on VLAN 20
    SW->>RT: frame to the router MAC on VLAN 10
    Note over RT: longest prefix match picks the VLAN 20 subnet
    RT->>AC: arp_cache_lookup on the VLAN 20 cache
    AC-->>RT: not found
    RT->>WI: hold the packet and send ARP request on VLAN 20
    WI->>SW: switch_ingress_cpu floods VLAN 20
    SW->>HO: ARP request reaches the host
    HO->>SW: ARP reply sent back unicast
    SW->>RT: ARP reply delivered to the router
    RT->>AC: arp_cache_insert the host IP and MAC
    RT->>WI: send_routed with TTL reduced by one and new MAC addresses
    WI->>SW: switch_ingress_cpu delivers the routed packet
    SW->>HO: routed echo request reaches the host
```

Note: the diagram is simplified. The "held packet" stays in the router until the ARP reply arrives, and only one packet per VLAN is held at a time.
