[← Back to root](../../README.md)

# l2

## Behaviour

This folder is the switch itself, at Layer 2. It is what makes the simulator a switch rather than a hub:

- [`mac_table.c`](mac_table.c) is the switch's memory. It is a hash table that maps (VLAN, MAC address) to the port where that address was last seen. Entries are learned from source addresses, refreshed on every frame, moved when a device is re-plugged elsewhere, and removed after 5 minutes of silence (`MAC_AGING_MS`) or when the port's link goes down. The table has 31 buckets (`MAC_TABLE_SIZE`, a prime). Collisions use linear probing. Deleting an entry re-inserts the rest of its probe cluster, so there are no tombstones. Static entries, such as the router's MAC on the CPU port, are never aged or flushed.
- [`switch_core.c`](switch_core.c) makes the forwarding decision for each frame. It classifies the frame by the ingress port's VLAN, learns the source, then:
  - a broadcast or multicast destination is flooded to the VLAN,
  - an unknown unicast destination is flooded to the VLAN,
  - a destination on the port the frame came in on is filtered (dropped),
  - a destination on another link-up port, or on the CPU, gets the frame on that port only.
  The module only decides. Actual delivery is a callback that `netsim.c` provides.
- [`vlan.c`](vlan.c) holds the VLAN table (up to 4 VLANs) and which access port is in which VLAN. At start-up ports 1 and 2 are in VLAN 10 ("USERS") and port 3 is in VLAN 20 ("SERVERS"). A VLAN is a broadcast domain: floods never leave it.

## Responsibilities

What this folder owns:

- The MAC table: learning, lookup, static entries, flushing, aging, and printing.
- The forwarding decision: learn, flood, forward, filter.
- VLAN definitions and port membership.

What does **not** belong here:

- Hosts, IP and ARP. Those are in [`sim/host.c`](../sim/host.c) and [`l3/`](../l3/README.md).
- Routing between VLANs. That is in [`l3/router.c`](../l3/router.c). The switch only hands the CPU port's frames to the router.
- The wire queue and the code that connects the switch to hosts. That is in [`sim/netsim.c`](../sim/netsim.c).
- Reading pins or LEDs. That is in [`hal/`](../hal/README.md).

## Code reused

- `config.h`: `SWITCH_SIZE`, `MAC_TABLE_SIZE`, `MAC_AGING_MS`, `VLAN_TABLE_SIZE`.
- `mac_addr.h`: `mac_equal`, `mac_is_broadcast`, `mac_is_multicast`, `mac_format`.
- `frame.h`: `frame_describe` for the port receive line, and the frame type.
- `platform.h`: `platform_millis` as the clock for learning and aging.
- `trace.h`: `trace_step` and `trace_detail` for the L2 narration.
- `net_types.h`: `port_id_t`, `vlan_id_t`, `PORT_CPU`, `PORT_NONE`, `VLAN_NONE`.
- From my earlier practice programs (my early practice programs, not included in this repository): `HashMap.c` gave the idea of a switch table with `SWITCH_SIZE` slots. `InstantiateSwitch` became `mac_table_init` and `print_table` became `mac_table_print`. The prototype used an array of pointers with NULL for empty. The table here stores the entries themselves, with an `is_active` flag, because there is no heap. `hashingPractice.c` gave the hashing notes: a deterministic function, O(1) work, and a prime divisor. The additive hash in those notes was replaced by Horner's rule in `mac_table_hash`.

## Contents

| File | What it does |
| --- | --- |
| [mac_table.c](mac_table.c) | The hash table: learn, lookup, static entries, flush, aging, print |
| [switch_core.c](switch_core.c) | The forwarding decision: classify, learn, flood, forward or filter |
| [vlan.c](vlan.c) | VLAN table and access port membership, with start-up defaults |

Headers: [mac_table.h](../../include/mac_table.h), [switch_core.h](../../include/switch_core.h) and [vlan.h](../../include/vlan.h).

[← Back to root](../../README.md)

## Sequence diagram

A frame arrives on port 1 in VLAN 10. The switch learns its source, finds the destination unknown, and floods it inside VLAN 10 only.

```mermaid
sequenceDiagram
    participant WI as netsim wire
    participant SC as switch_ingress
    participant VL as vlan.c
    participant MT as mac_table.c
    participant DL as deliver callback
    WI->>SC: frame arrives on port 1
    SC->>VL: vlan_get_port for port 1
    VL-->>SC: VLAN 10
    SC->>MT: mac_table_learn source MAC on port 1
    MT-->>SC: MAC_LEARN_NEW
    SC->>MT: mac_table_lookup destination MAC
    MT-->>SC: not found
    Note over SC: unknown unicast, so flood inside VLAN 10
    SC->>VL: vlan_get_port for ports 2 and 3
    VL-->>SC: port 2 is in VLAN 10, port 3 is in VLAN 20
    SC->>DL: deliver copy to port 2
    Note over SC: port 3 is left out, a different broadcast domain
    SC->>VL: vlan_cpu_is_member for VLAN 10
    VL-->>SC: CPU is a member, so the router gets a copy
    SC->>DL: deliver copy to CPU
```

Note on the diagram: the "port 3 is left out" step is printed by the trace, not by a function call. The wire queue calls `switch_ingress` for each frame it takes off the queue.
