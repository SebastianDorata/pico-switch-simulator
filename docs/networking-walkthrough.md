[← Back to docs](README.md) · [← Back to root](../README.md)

# Networking walkthrough

This document follows one real session from an empty switch to an unplugged device, and explains the networking idea behind each part of the output. Every excerpt is real output from the host build, trimmed with `...`. On the Pico you get the same story; the only difference is that the plug-in is a real LED instead of the typed `plug` command.

To reproduce it, build the host version (see [build-and-flash.md](build-and-flash.md)) and start `./build/host/switchsim_host`. Type these three lines first so the output is fast, plain and needs no typing of names:

```text
delay 0
color off
autoname on
```

`delay 0` removes the reading pause between steps, `color off` removes the colour codes, `autoname on` skips the "who is this device?" questions and uses a preset name. Without them the program pauses a third of a second after each step so you can read along, and asks you to name each device.

How to read a line: `[PHY ]` physical link, `[DEV ]` device identity, `[HOST]` a simulated computer, `[L2  ]` the switch (Layer 2), `[L3  ]` the router (Layer 3), `[SYS ]` results. Indented lines without a tag continue the line above.

The starting point, from `ports` and `vlans`: three ports, all links down. Ports 1 and 2 are access ports in VLAN 10 ("USERS"), port 3 is in VLAN 20 ("SERVERS"). The router already has one virtual interface (called an SVI, switch virtual interface) in each VLAN: 192.168.10.1 and 192.168.20.1.

## Stage 1: plug a device into port 1

```text
switch> plug 1
=== Port 1: link detected ===
[PHY ] port 1: link UP (simulated)
[PHY ] link light for port 1 switched on
[DEV ] port 1: who is this device? autoname is on, so it is the preset Apple MacBook Air
```

### Where a MAC address comes from

Every network card has a 48-bit **MAC address**, written as six hex pairs. The first three bytes are the **OUI** (organisationally unique identifier): a prefix that the IEEE assigns to a manufacturer. The last three bytes are the **NIC part**, the number the manufacturer gives that one card. Together they are meant to be unique in the world.

Two bits in the first byte have special meaning<sup>1</sup>:

- **I/G bit** (bit 0, value 0x01): 0 means the address belongs to one device (unicast), 1 means a group of devices (multicast). Broadcast, `FF:FF:FF:FF:FF:FF`, has all bits set, so it is a group address.
- **U/L bit** (bit 1, value 0x02): 0 means the address was assigned by the manufacturer (universally administered), 1 means it was made up by software (locally administered).

This project has no real card, so it derives a MAC from the device's name:

```text
[DEV ] Name as hex: 41:70:70:6C:65:4D:61:63:42:6F:6F:6B:41:69:72
       15 characters = 15 octets (spaces dropped). A MAC has exactly 6,
       so this string cannot be the address, and its length depends on the name.
[DEV ] Manufacturer "Apple" -> hash 0x620DE2DF
       Keep the low 24 bits, 0x0DE2DF, as the first three octets.
       OUI: real vendors register these three octets with the IEEE.
[DEV ] Product "MacBook Air" -> hash 0xC2914CEF
       Keep the low 24 bits, 0x914CEF, as the last three octets.
       NIC part: the device's own number, inside its vendor's range.
[DEV ] First octet before flag bits: 0D = 00001101
       Bit 0 (I/G): 0 = unicast, a frame for one device.
       Bit 1 (U/L): 1 = locally administered, made up by software.
[DEV ] First octet after flag bits:  0E = 00001110
[DEV ] Device MAC address: 0E:E2:DF:91:4C:EF
```

The steps: the name is hashed (FNV-1a over its letters and digits, upper-cased) in two parts. The manufacturer's hash becomes the OUI, the product's hash becomes the NIC part. So all "Apple" devices share a prefix, like real vendors do. Then the two flag bits are forced: I/G cleared, U/L set. Look at the first octet: the hash happened to produce `0D`, whose I/G bit is 1, which would have made this a multicast address. Clearing it gives `0C`, and setting U/L gives `0E`. A made-up address must say "I am locally administered" so it can never be mistaken for a real vendor's.

The same name always gives the same MAC.

### The IP address, and the default gateway

```text
=== Port 1: device plugged in (VLAN 10 USERS) ===
[HOST] MacBook Air (port 1): IP configuration
       address 192.168.10.11/24, mask 255.255.255.0, default gateway 192.168.10.1
```

A real device would get this from DHCP. Here a fixed rule is used: a device on port number *p* (counting from 0) in VLAN *v* gets `192.168.v.(11 + p)`, with mask `/24` and gateway `192.168.v.1`. The **default gateway** is the router's address on your own subnet: anything not on your subnet is sent there. The `/24` means the first 24 bits (`192.168.10`) name the network and the last 8 name the device<sup>2</sup>.

### Access ports and VLANs

```text
[L2  ] port 1 rx: ARP gratuitous: 192.168.10.11 is at 0E:E2:DF:91:4C:EF
       Ethernet src 0E:E2:DF:91:4C:EF -> dst FF:FF:FF:FF:FF:FF
       classify: untagged frame, port 1 is an access port in VLAN 10 (USERS)
```

A **VLAN** (virtual LAN)<sup>3</sup> splits one physical switch into several separate logical switches. An **access port** belongs to exactly one VLAN, and the device plugged into it knows nothing about VLANs: its frames are *untagged*. The switch decides the VLAN from the port the frame arrived on ("classify" in the output).

### What a broadcast domain is

A **broadcast domain** is the set of devices that receive a frame sent to `FF:FF:FF:FF:FF:FF`. In a switch with VLANs, the broadcast domain is the VLAN. The flood lines show it:

```text
[L2  ] forwarding: dst FF:FF:FF:FF:FF:FF is the BROADCAST address -> flood VLAN 10
       flooding to  : CPU (router)
       not sent to  : port 1, it is the ingress port
       not sent to  : port 2, link is down
       not sent to  : port 3, VLAN 20 is a different broadcast domain
```

"CPU" is the router's side of the switch. The frame goes to every member of VLAN 10 except the port it came in on. Port 2 is excluded because nothing is plugged in, and port 3 is excluded because it is in a different VLAN, so it never even sees this broadcast.

### Gratuitous ARP

The first frame a new host sends is a **gratuitous ARP**. ARP (Address Resolution Protocol)<sup>4</sup> answers the question "I know an IP address; what MAC address do I put in the Ethernet header?". Normally a host asks "who has 192.168.10.1? tell 192.168.10.11". A gratuitous ARP is a request where the host asks about *its own* address: effectively an announcement "192.168.10.11 is at 0E:E2:DF:91:4C:EF". It is useful for two reasons, both visible here: neighbours cache the pair, and the switch learns the sender's MAC from the source address of the frame.

### MAC learning, the hash table, buckets

```text
[L2  ] learn: key = (VLAN 10, 0E:E2:DF:91:4C:EF) seen on port 1
       hash: Horner over [vlan, 6 octets] base 131 -> 1834542135; 1834542135 mod 31 = bucket 17
       bucket 17 is empty: NEW entry stored (0E:E2:DF:91:4C:EF on port 1)
```

A switch's job is to remember "this MAC is on that port", so later frames for it go out of one port instead of all of them. It learns by looking at the **source** MAC of every frame it receives. The memory is the **MAC address table**, here a hash table:

- The **key** is the pair (VLAN, MAC). The same MAC in two VLANs is two separate entries.
- A **hash function** turns the key into a number. This one treats the VLAN id and the six bytes as digits of a number in base 131 and evaluates it with Horner's rule<sup>5</sup>; then `mod 31` picks one of the table's 31 **buckets**. 31 is prime on purpose: a divisor that is not a power of two spreads keys more evenly<sup>5</sup>.
- Looking something up costs the same however many entries exist, because you go straight to the bucket instead of searching.
- If two keys land in the same bucket (a **collision**), this table uses **linear probing**: try the next bucket, then the next, wrapping around. The output shows it as `bucket N taken by (VLAN .., ..), trying N+1`. With three devices a collision is unlikely, so you will probably not see it; the unit tests in `tests/test_mac_table.c` force one. Removing an entry repairs the probe chain by re-inserting the entries after the hole (no tombstones), as the comments in `src/l2/mac_table.c` explain.

The next time this MAC sends a frame the table says "REFRESHED": same port, timestamp updated.

### The gateway ping

After the announcement the program checks connectivity: the new host pings its gateway.

```text
=== Connectivity check: port 1 pings its gateway ===
[HOST] MacBook Air (port 1): ping 192.168.10.1: same subnet 192.168.10.0/24, ARP for it directly
       ARP cache miss for 192.168.10.1: the echo waits while I ask
[HOST] MacBook Air (port 1): ARP request broadcast: who has 192.168.10.1? tell 192.168.10.11
...
[L3  ] router: ARP request is for my address 192.168.10.1 -> reply "192.168.10.1 is at 02:00:00:00:00:01"
...
[L2  ] forwarding: dst 0E:E2:DF:91:4C:EF is KNOWN, on port 1 -> forward out port 1 only, no flooding
[HOST] MacBook Air (port 1): sending echo request 192.168.10.11 -> 192.168.10.1
       Ethernet dst = 02:00:00:00:00:01 (the next hop's MAC), ttl=64, seq=1
...
[HOST] MacBook Air (port 1): echo REPLY from 192.168.10.1, ttl=64, seq=1: the ping worked
```

This is the ARP cycle: the host cannot send the echo until it knows the gateway's MAC, so it parks the echo, broadcasts an ARP request, and the router answers with a **unicast** ARP reply. Because the switch already learned port 1's MAC, the reply is *forwarded* out one port, not flooded. Then the echo request (ICMP echo, the thing `ping` sends<sup>6</sup>, inside an IPv4 packet<sup>7</sup>) goes out with the router's MAC as the Ethernet destination.

The router's MAC (`02:00:00:00:00:01`) is a fixed address from `config.h`, used for every virtual router interface. It also sets the U/L bit and clears I/G.

## Stage 2: plug a device into port 2

```text
switch> plug 2
[DEV ] Device MAC address: B6:D8:D2:95:D8:92
...
[L2  ] learn: key = (VLAN 10, B6:D8:D2:95:D8:92) seen on port 2
       hash: Horner over [vlan, 6 octets] base 131 -> 3403983633; 3403983633 mod 31 = bucket 20
       bucket 20 is empty: NEW entry stored (B6:D8:D2:95:D8:92 on port 2)
[L2  ] forwarding: dst FF:FF:FF:FF:FF:FF is the BROADCAST address -> flood VLAN 10
       flooding to  : port 1, CPU (router)
       not sent to  : port 2, it is the ingress port
       not sent to  : port 3, VLAN 20 is a different broadcast domain
[HOST] MacBook Air (port 1): NIC accepts the frame, dst is the broadcast address
       ARP cache updated: 192.168.10.12 is at B6:D8:D2:95:D8:92
```

Now the broadcast reaches the other host. A host's NIC accepts a frame only if the destination is its own MAC or broadcast; anything else is discarded in hardware. The MacBook accepts the broadcast and learns that `.12` has that MAC, so it already knows the Dell's MAC before it ever pings it.

## Stage 3: `ping 1 2` (same VLAN: pure switching)

```text
switch> ping 1 2
=== ping from port 1 to 192.168.10.12 ===
[HOST] MacBook Air (port 1): ping 192.168.10.12: same subnet 192.168.10.0/24, ARP for it directly
       ARP cache hit: 192.168.10.12 is at B6:D8:D2:95:D8:92
[HOST] MacBook Air (port 1): sending echo request 192.168.10.11 -> 192.168.10.12
       Ethernet dst = B6:D8:D2:95:D8:92 (the next hop's MAC), ttl=64, seq=2
[L2  ] learn: (VLAN 10, 0E:E2:DF:91:4C:EF) hash -> bucket 17, already on port 1: REFRESHED
[L2  ] forwarding: dst B6:D8:D2:95:D8:92 is KNOWN, on port 2 -> forward out port 2 only, no flooding
[HOST] Latitude 7440 (port 2): echo request from 192.168.10.11 (arrived with ttl=64): replying
...
[HOST] MacBook Air (port 1): echo REPLY from 192.168.10.12, ttl=64, seq=2: the ping worked
[SYS ] result: ping 192.168.10.12 succeeded
```

Three things to notice:

1. **No ARP request.** The cache already had the answer (cache hit).
2. **Forwarding.** The destination MAC is in the table, on port 2, so the frame leaves only that port. The three outcomes for a frame are: **flood** (broadcast or unknown destination: all other ports in the VLAN), **forward** (known destination: one port), **filter** (known destination on the *same* port it arrived on: drop it, because the destination already saw it).
3. **No router involvement and TTL stays 64.** Same subnet, so the frame is switched at Layer 2 only.

The reply is forwarded the same way, to port 1, because the switch learned port 1 earlier.

## Stage 4: plug into port 3, then `ping 1 3` (different VLAN: routing)

Port 3 is in VLAN 20, so its device gets `192.168.20.13` and the gateway `192.168.20.1`. Its MAC lands in another bucket under VLAN 20. Then:

```text
switch> ping 1 3
[HOST] MacBook Air (port 1): ping 192.168.20.13: NOT on my subnet 192.168.10.0/24, so use my gateway 192.168.10.1
       ARP cache hit: 192.168.10.1 is at 02:00:00:00:00:01
[HOST] MacBook Air (port 1): sending echo request 192.168.10.11 -> 192.168.20.13
       Ethernet dst = 02:00:00:00:00:01 (the next hop's MAC), ttl=64, seq=3
[L2  ] forwarding: dst 02:00:00:00:00:01 is KNOWN, on CPU -> forward out CPU only, no flooding
[L3  ] router: packet 192.168.10.11 -> 192.168.20.13 arrived in VLAN 10, addressed to my MAC: it needs routing
       route lookup: 192.168.20.13 matches connected 192.168.20.0/24 -> out VLAN 20 via SVI 192.168.20.1
       TTL 64 -> 63 (every router hop costs one)
       next hop 192.168.20.13 is in the VLAN 20 ARP cache: 6E:AE:7E:82:59:DD
[L3  ] router: rewriting the Layer 2 header for VLAN 20
       src MAC 0E:E2:DF:91:4C:EF -> 02:00:00:00:00:01 (router)
       dst MAC 02:00:00:00:00:01 -> 6E:AE:7E:82:59:DD (next hop)
       IP addresses unchanged: 192.168.10.11 -> 192.168.20.13 (Layer 3 is end to end)
[L2  ] forwarding: dst 6E:AE:7E:82:59:DD is KNOWN, on port 3 -> forward out port 3 only, no flooding
[HOST] Model 5 (port 3): echo request from 192.168.10.11 (arrived with ttl=63): replying
...
[HOST] MacBook Air (port 1): echo REPLY from 192.168.20.13, ttl=63, seq=3: the ping worked
```

This is the central lesson of routing:

- The host compares the destination with its own subnet. `192.168.20.13` is not in `192.168.10.0/24`, so the host does not try to ARP for it (it could never reach it: different broadcast domain). It sends the frame to its **default gateway**, but the *IP* destination stays the final target.
- The Ethernet destination is the **router's MAC**. Layer 2 addresses only say who the next hop is; IP addresses say where the packet is going in the end.
- The router looks up the destination in its **routing table** (`routes` shows it: one connected route per VLAN), picks the interface in VLAN 20, and **decrements the TTL** (time to live) from 64 to 63. TTL protects against packets looping forever: a router drops a packet whose TTL would reach zero.
- The router **rewrites the Layer 2 header**: new source = router MAC, new destination = the target's MAC (found through the router's own ARP cache for VLAN 20). The **IP source and destination are unchanged**. The reply travels the same path in reverse and also arrives with TTL 63 (it started at 64).

## Stage 5: `ping` to an address nobody has

```text
switch> ping 1 192.168.10.99
[HOST] MacBook Air (port 1): ping 192.168.10.99: same subnet 192.168.10.0/24, ARP for it directly
       ARP cache miss for 192.168.10.99: the echo waits while I ask
[L2  ] forwarding: dst FF:FF:FF:FF:FF:FF is the BROADCAST address -> flood VLAN 10
       flooding to  : port 2, CPU (router)
       not sent to  : port 1, it is the ingress port
       not sent to  : port 3, VLAN 20 is a different broadcast domain
[HOST] Latitude 7440 (port 2): NIC accepts the frame, dst is the broadcast address
       ARP request is for 192.168.10.99, not my IP: no reply
[L3  ] router: ARP request ... ARP request is for 192.168.10.99, not for me: ignored
[HOST] MacBook Air (port 1): ARP timeout, nobody answered for 192.168.10.99: ping abandoned
[SYS ] result: ping 192.168.10.99 got NO reply
```

On the same subnet the host must resolve the address with ARP. The request is a broadcast, so it is flooded through the whole VLAN, and everyone else decides "not me". Nobody answers, so when the wire goes idle the pending ping is abandoned. This is what a real "host unreachable on the local network" looks like.

A destination outside every known subnet behaves differently: after `plug 1` and `plug 3`, `ping 1 192.168.30.5` is sent to the gateway, and the router prints `route lookup: no connected subnet contains 192.168.30.5: NO ROUTE, packet dropped`.

## Stage 6: `vlan 2 20` and what changes

```text
switch> vlan 2 20
=== Port 2 moves to VLAN 20 ===
       removing (VLAN 10, B6:D8:D2:95:D8:92) from bucket 20
[L2  ] MAC table: flushed 1 dynamic entry learned on port 2
[L2  ] port 2 is now an access port in VLAN 20 (SERVERS): its broadcasts reach only VLAN 20
[HOST] the host keeps its MAC but must be re-addressed for the new subnet (as if it asked DHCP again)
[HOST] Latitude 7440 (port 2): IP configuration
       address 192.168.20.12/24, mask 255.255.255.0, default gateway 192.168.20.1
...
       hash: Horner over [vlan, 6 octets] base 131 -> 3655254411; 3655254411 mod 31 = bucket 19
       bucket 19 is empty: NEW entry stored (B6:D8:D2:95:D8:92 on port 2)
[L2  ] forwarding: dst FF:FF:FF:FF:FF:FF is the BROADCAST address -> flood VLAN 20
       flooding to  : port 3, CPU (router)
       not sent to  : port 1, VLAN 10 is a different broadcast domain
       not sent to  : port 2, it is the ingress port
```

What changed, and why:

- The old table entry was **flushed**: it belonged to VLAN 10 and is no longer valid.
- The device kept its MAC (that belongs to the "card") but its IP address changed, because a different VLAN means a different subnet. A real device would renew its address through DHCP; here the simulator re-addresses it with the same rule and announces it again with a gratuitous ARP.
- The same MAC now hashes to a different bucket (20 became 19), because the VLAN is part of the key.
- The broadcast domain changed: port 2 now floods with port 3 and no longer with port 1.

Then `ping 2 3` is a pure switching ping again (same subnet, same VLAN, TTL stays 64), and `ping 1 2` is now a routed ping with TTL 63. After `vlan 2 20`, port 1 and port 2 are on different subnets and can only talk through the router.

## Stage 7: unplug

```text
switch> unplug 1
=== Port 1: link lost ===
[PHY ] port 1: link DOWN
[PHY ] link light for port 1 switched off

=== Port 1: device unplugged ===
[L2  ] port 1: link DOWN; whatever was learned on it is stale, flushing it
       removing (VLAN 10, 0E:E2:DF:91:4C:EF) from bucket 17
[L2  ] MAC table: flushed 1 dynamic entry learned on port 1
[HOST] host on port 1 removed (its IP, MAC and ARP cache are gone)
```

### Aging and flushing

The table must not keep entries forever: a device may move or disappear without telling anyone. Two mechanisms remove entries:

- **Flushing**: when a link goes down (or a port changes VLAN), everything learned on that port is deleted at once, as above.
- **Aging**: every entry remembers when it last sent a frame. The main loop calls the table's aging check continuously, and an entry silent for longer than `MAC_AGING_MS` (300000 ms, 5 minutes, the usual switch default) is removed with an `aging:` line. Every frame from the device refreshes the timestamp. The `mac` command shows the age of each entry. (The session above is far shorter than 5 minutes, so no aging line appears.)

The final `mac` shows the result:

```text
switch> mac
MAC address table: 4 of 31 buckets used
  bucket VLAN  MAC               port  type     age
  0      10    02:00:00:00:00:01 CPU   static   -
  2      20    6E:AE:7E:82:59:DD 3     dynamic  0s
  19     20    B6:D8:D2:95:D8:92 2     dynamic  0s
  30     20    02:00:00:00:00:01 CPU   static   -
```

Runs of empty buckets are printed as `---` lines; the excerpt leaves them out. The unplugged MAC is gone. The two `static` entries are the router's MAC in each VLAN, installed when each router interface was created; static entries are never aged or flushed. The first line counts entries (the router's included) against the 31 buckets.

## What is simplified compared with a real switch

- **No real frames on a wire.** Frames are C structs passed between functions through a queue. There are no bits, no preamble, no frame check sequence, and no collisions.
- **No trunk ports and no 802.1Q tags.** Every port is an untagged access port in exactly one VLAN. Real networks carry several VLANs over one link with a tag in the frame<sup>3</sup>.
- **No spanning tree.** There are no loops possible with three ports and one switch, so nothing protects against them. A safety counter (500 frames per run) stops a runaway simulation.
- **ARP and ICMP echo only.** The simulated hosts speak ARP<sup>4</sup> and ping<sup>6</sup> over IPv4<sup>7</sup> and nothing else: no TCP, UDP, DHCP, DNS, and the router never sends ICMP "time exceeded" (it narrates dropping the packet).
- **One router MAC.** One address (`02:00:00:00:00:01`) serves every router interface. Real routers usually give each interface its own MAC.
- **Made-up MAC addresses.** They are derived from names and always locally administered. Real cards have vendor-assigned OUIs.
- **Static addressing rule instead of DHCP.** `192.168.<VLAN>.<11 + port index>/24`.
- **Small tables.** 31 MAC buckets, 8 ARP entries per cache, at most 4 VLANs at a time. There is no ARP entry timeout; a host's cache is cleared when that host is unplugged.
- **Routing is connected subnets only.** No static routes, no routing protocols, no default route.

## Exercises

Each one uses only console commands. Start with `delay 0`, `color off`, `autoname on` unless noted.

1. **Watch the buckets.** `plug 1`, `plug 2`, `plug 3`, then `mac`. Note each bucket. Unplug and re-plug a port (`unplug 1`, `plug 1`) and look at the bucket again. Hint: the re-plugged device gets the next preset name, so a different MAC and possibly a different bucket.
2. **Name to MAC.** Run `autoname off`, `plug 1`, and type a manufacturer and product of your own. Plug again with the same names on another port after unplugging the first, and confirm you get the same MAC. Then change one digit of the product name and compare the whole address. Which half changes? (The NIC half.) What happens if you change the manufacturer? (The OUI half changes.)
3. **Same subnet or not.** `plug 1`, `plug 2`, `ping 1 2` and note that the TTL stays 64. Now `vlan 2 20` and `ping 1 2` again: the TTL is 63 and the router appears. Explain why in one sentence.
4. **Broadcast domains.** `plug 1`, `plug 2`, `plug 3`. Now `vlan 3 10`. Port 3 is re-addressed and announces itself again; read the flood lines: it is now in the same broadcast domain as ports 1 and 2. Then `ping 1 3` is a plain switched ping.
5. **No route.** `plug 1`, then `ping 1 192.168.99.5`. Read the router's explanation.
6. **Create a VLAN.** `plug 1`, `vlan 1 30`, then `vlans` and `routes`. A new VLAN and a router interface (`192.168.30.1`) were created on demand. The table holds four VLANs and two exist from the start, so after `vlan 1 40` a further new VLAN id (for example `vlan 1 50`) is refused with a message that the VLAN table is full.
7. **Unknown unicast.** `plug 1`, `plug 2`, then `unplug 2` and `ping 1 2`: the console says nothing is plugged into port 2. Now try `ping 1 192.168.10.12` instead. Port 1 still has the old ARP entry for `.12`, so it sends the echo to the old MAC, but the switch flushed that MAC when the link went down. Read the forwarding line: UNKNOWN UNICAST, so the frame is flooded (to the router only, since nobody else is there) and the ping gets no reply. Compare with stage 5 above, where the ARP request itself timed out.
8. **Aging, by reading.** Run `mac` several times over a few minutes without sending traffic and watch the age column grow. After 5 minutes of silence the dynamic entry disappears with an `aging:` line.
9. **Tour.** Run `demo` and, before it finishes, predict what the next ping will look like (the tour does a switched ping and then a routed ping). Then compare.
10. **Sequence.** `arp` after the walkthrough: whose cache holds which entries, and why does the router's cache for VLAN 20 contain port 2 after the VLAN move?
