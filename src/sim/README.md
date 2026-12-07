[← Back to root](../../README.md)

# sim

## Behaviour

This folder makes the simulator a network rather than a set of tables. It has two files:

- [`host.c`](host.c) is a simulated end device, one per port. It has a NIC, an IP configuration (address, prefix, gateway), an ARP cache and a single pending ping. Its rules:
  - the NIC accepts a frame only if the destination is its own MAC or broadcast, and narrates the rest as discarded,
  - for a ping, it ARPs for the destination if it is on its own subnet, and for its gateway if not,
  - it answers ARP requests for its own address and echo requests sent to it,
  - it sends a gratuitous ARP when it is plugged in, to announce its address.
- [`netsim.c`](netsim.c) is "the wire". It owns a FIFO queue of up to 16 frames (`FRAME_QUEUE_SIZE`). Hosts and the router only put frames on the queue. `netsim_run` takes frames off one at a time and passes them to the switch, and the switch's delivery callback passes copies to hosts and the router, which may queue replies. Nothing calls anything recursively. A run is stopped after 500 frames (`RUN_FRAME_LIMIT`) as a guard against loops. `netsim.c` also runs the whole plug-in story: a device gets a MAC from `device.c`, an address in its VLAN, a gratuitous ARP and a ping to its gateway. It also handles unplugging, moving a port to another VLAN, pings from the console, and the tables printed afterwards.

The address rule: a host on port `p` in VLAN `v` gets `192.168.v.(11+p)/24` with gateway `192.168.v.1`. A VLAN move re-addresses the host but keeps its MAC.

## Responsibilities

What this folder owns:

- How a host behaves.
- The wire: the queue, the callbacks that connect hosts, switch and router, and the run loop.
- The plug, unplug, ping and VLAN-move sequences, in the order they happen.

What does **not** belong here:

- Forwarding decisions. Those are in [`l2/switch_core.c`](../l2/switch_core.c).
- Routing and ARP caches. Those are in [`l3/`](../l3/README.md).
- Deriving MAC addresses. That is in [`device/device.c`](../device/device.c).
- Pins, LEDs and link detection. Those are in [`hal/`](../hal/README.md). `main.c` turns a link event into a call to `netsim_port_link_up`.
- Parsing commands. That is in [`ui/console.c`](../ui/console.c).

## Code reused

- `host.h` uses `arp_cache.h` (the cache a host embeds), `device.h` (`DeviceName`) and `frame.h` (frame builders).
- `host.c` uses `ipv4_addr.h`, `mac_addr.h`, `frame.h`, `config.h` (`IPV4_DEFAULT_TTL`), `platform.h` (`platform_millis`) and `trace.h`.
- `netsim.c` uses `device.h` (`device_derive_mac`), `switch_core.h` (`switch_init`, `switch_set_link`, `switch_ingress`, `switch_ingress_cpu`, `switch_tick`), `router.h` (`router_init`, `router_add_svi`, `router_receive`, `router_svi_for_vlan`, `router_report_unresolved`, `router_mac`, `router_print_arp`), `mac_table.h` (`mac_table_init`, `mac_table_flush_port`, `mac_table_print`), `vlan.h` (`vlan_init`, `vlan_create`, `vlan_name`, `vlan_set_port`, `vlan_get_port`), `config.h` and `trace.h`.
- No code comes from my earlier practice programs.

## Contents

| File | What it does |
| --- | --- |
| [host.c](host.c) | The end device: NIC filter, IP settings, ARP, echo request and reply |
| [netsim.c](netsim.c) | The frame queue, the run loop, the callbacks, and the plug, unplug, ping and VLAN sequences |

Headers: [host.h](../../include/host.h) and [netsim.h](../../include/netsim.h).

[← Back to root](../../README.md)

## Sequence diagram

The plug-in story for one device on port 1, as `netsim.c` runs it: derive the MAC, configure the host, announce it, then ping the gateway.

```mermaid
sequenceDiagram
    participant MN as main.c
    participant NS as netsim.c
    participant DV as device.c
    participant HO as host.c
    participant SW as switch_core.c
    participant RT as router.c
    MN->>NS: netsim_port_link_up for port 1 and the name
    NS->>DV: device_derive_mac from the name
    DV-->>NS: MAC address
    NS->>HO: host_init with MAC, IP 192.168.10.11 and gateway
    NS->>SW: switch_set_link port 1 up
    NS->>HO: host_announce sends a gratuitous ARP
    HO-->>NS: frame queued on the wire
    NS->>SW: netsim_run delivers the frame to the switch
    SW->>RT: router learns the host from the ARP
    NS->>HO: host_ping for the gateway 192.168.10.1
    HO-->>NS: ARP request for the gateway queued
    NS->>RT: router answers the ARP request
    RT-->>HO: ARP reply, then the echo request goes out
    NS-->>MN: echo reply seen, tables printed
```

Note: the diagram shows the main steps in order. Each `netsim_run` call drains the whole queue before returning.
