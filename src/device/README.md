[← Back to root](../../README.md)

# device

## Behaviour

`device.c` answers one question: when a device is plugged in, what MAC address does it get? The answer is derived from its name, so the same name always gives the same address. The steps, as the trace narrates them:

1. `device_name_set` stores the manufacturer and product, and builds `fullName` as "manufacturer product".
2. `device_name_to_hex` writes the name as hex pairs. It keeps letters and digits and drops spaces and punctuation. This is the step from my earlier `convert.c` program, kept so you can see it. The MAC address does not come from it, because the name length changes and a MAC has exactly six octets.
3. `device_hash_text` runs FNV-1a over the letters and digits of a string, upper-cased first, so "Cisco 2960" and "CISCO2960" give the same hash. It is called once for the manufacturer and once for the product.
4. `device_derive_mac` takes the low 24 bits of the manufacturer hash as the first three octets (the "OUI", vendor part) and the low 24 bits of the product hash as the last three (the device part). It then clears the I/G bit (unicast) and sets the U/L bit (locally administered, because the software invented it).
5. `device_preset_count` and `device_preset` give six built-in identities (Apple, Dell, Raspberry Pi, Cisco, HP and Lenovo). They are the defaults in the prompts and the names used when `autoname` is on. The index wraps around, so any number is valid.

## Responsibilities

What this folder owns:

- The `DeviceName` operations: setting it, writing its hex form, hashing it, deriving the MAC.
- The built-in presets.

What does **not** belong here:

- Asking the user for a name. The prompts are in [`ui/console.c`](../ui/console.c) (`console_read_line`) and in [`main.c`](../main.c) (`choose_identity`). This module never reads stdin.
- Placing the device on a port, or fixing a MAC collision. That is in [`sim/netsim.c`](../sim/netsim.c), which bumps the last octet when two devices would share an address.
- Storing the MAC. That is in [`l2/mac_table.c`](../l2/mac_table.c).

## Code reused

- [`device.h`](../../include/device.h) defines `DeviceName`. Its `DEVICE_HEX_STR_LEN` sizes the hex buffer.
- [`mac_addr.h`](../../include/mac_addr.h) supplies `mac_format` and `MAC_STR_LEN`.
- [`trace.h`](../../include/trace.h) supplies `trace_step` and `trace_detail` for the DEV narration.
- From my earlier practice programs (my early practice programs, not included in this repository): `device.h` and `NewDevice.c` gave the `DeviceName` struct and the name-building step. `setDeviceName` became `device_name_set`, which takes its values as arguments, so it never reads stdin and never calls `malloc`. `convert.c` gave the hex step, now `device_name_to_hex`. The difference: the prototype kept letters only, and this version also keeps digits, so "iPhone 14" and "iPhone 15" get different MACs.

## Contents

| File | What it does |
| --- | --- |
| [device.c](device.c) | Name handling, hex form, FNV-1a hash, MAC derivation with trace, presets |

Header: [device.h](../../include/device.h).

[← Back to root](../../README.md)

## Sequence diagram

What happens inside `device_derive_mac` for one device. The calls to the hash and hex helpers are shown as messages to this folder's own functions.

```mermaid
sequenceDiagram
    participant NS as netsim_port_link_up
    participant DM as device_derive_mac
    participant HX as device_name_to_hex
    participant HT as device_hash_text
    participant TR as trace.c
    NS->>DM: derive the MAC for the name
    DM->>HX: write the name as hex pairs
    HX-->>DM: number of characters kept
    DM->>TR: step shows the name and its hex form
    DM->>HT: hash of the manufacturer
    HT-->>DM: 32-bit hash
    DM->>TR: step shows the manufacturer hash and the OUI bits
    DM->>HT: hash of the product
    HT-->>DM: 32-bit hash
    DM->>TR: step shows the product hash and the NIC bits
    Note over DM: clear bit 0 for unicast and set bit 1 for locally administered
    DM->>TR: step shows the flag bits before and after
    DM->>TR: step shows the final device MAC address
    DM-->>NS: mac_addr_t returned through the out pointer
```
