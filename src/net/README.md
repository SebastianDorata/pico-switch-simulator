[← Back to root](../../README.md)

# net

## Behaviour

This folder is the shared vocabulary of the simulator: how addresses look and how frames are built. Everything here is a pure function. There is no state and no narration, apart from the one-line text that `frame_describe` returns.

- [`mac_addr.c`](mac_addr.c) works on the six-byte MAC address. It compares addresses, tests the broadcast, multicast and locally-administered bits, prints `AA:BB:CC:DD:EE:FF` and parses that form strictly.
- [`ipv4_addr.c`](ipv4_addr.c) works on the 32-bit IPv4 address, stored in host byte order. It prints and parses dotted-quad text, builds a netmask from a prefix length, and tests whether two addresses share a subnet.
- [`frame.c`](frame.c) builds frames and returns them by value: an ARP request, an ARP reply, a gratuitous ARP (an ARP request for one's own address), and an ICMP echo request or reply. `frame_describe` turns a frame into one short line for the trace.

A frame here is a C struct, not bytes on a wire. The lesson is what each field means, so the layout is kept readable.

## Responsibilities

What this folder owns:

- The address types' operations and their text forms.
- The layout of an Ethernet frame and of the ARP and ICMP payloads inside it.

What does **not** belong here:

- Deciding what to do with a frame. That is in [`l2/switch_core.c`](../l2/switch_core.c) (forwarding), [`l3/router.c`](../l3/router.c) (routing) and [`sim/host.c`](../sim/host.c) (the end device).
- Printing narration. That is in [`ui/trace.c`](../ui/trace.c). `frame_describe` only builds a string.
- Storing addresses. That is in [`l2/mac_table.c`](../l2/mac_table.c) and [`l3/arp_cache.c`](../l3/arp_cache.c).

## Code reused

- `net_types.h` supplies `mac_addr_t`, `ipv4_addr_t` and `MAC_ADDR_LEN`.
- `frame.c` uses `mac_format` and `ipv4_format` inside `frame_describe`, and `MAC_BROADCAST` for ARP requests.
- `mac_addr.c` defines `MAC_BROADCAST`, which the other modules use.
- `mac_addr.h` keeps the upper-case, colon-separated hex style of my earlier `convert.c` practice program (my early practice programs, not included in this repository). No code is shared with it.

## Contents

| File | What it does |
| --- | --- |
| [frame.c](frame.c) | Builds ARP and ICMP frames and describes them in one line |
| [ipv4_addr.c](ipv4_addr.c) | Formats and parses IPv4 addresses, builds netmasks, tests subnets |
| [mac_addr.c](mac_addr.c) | Compares, classifies, formats and parses MAC addresses |

Headers for these files are in [`include/`](../../include/README.md): [frame.h](../../include/frame.h), [ipv4_addr.h](../../include/ipv4_addr.h) and [mac_addr.h](../../include/mac_addr.h).

[← Back to root](../../README.md)

## Sequence diagram

A host builds an ARP request, the wire queues it, the switch describes it for the trace, and the helpers format the addresses in that line.

```mermaid
sequenceDiagram
    participant HO as host.c
    participant FR as frame.c
    participant WI as netsim.c wire
    participant SW as switch_core.c
    participant IP as ipv4_addr.c
    participant MA as mac_addr.c
    HO->>FR: frame_make_arp_request with sender MAC, IP and target IP
    Note over FR: dst is broadcast and the target MAC is all zeros
    FR-->>HO: eth_frame_t returned by value
    HO->>WI: frame queued for the wire
    WI->>SW: switch_ingress receives the frame
    SW->>FR: frame_describe builds the trace line
    FR->>IP: ipv4_format for the sender and target IP
    IP-->>FR: dotted text
    FR->>MA: mac_format for the sender MAC
    MA-->>FR: AA:BB text
    FR-->>SW: one line describing the ARP request
```
