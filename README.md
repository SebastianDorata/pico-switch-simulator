# Pico Switch Simulator

A Raspberry Pi Pico 2 firmware, written in C, that turns three breadboard LED slots into the ports of an Ethernet switch. Plug an LED in and your serial terminal narrates what a switch does: the device gets a MAC address, the link comes up, the port joins a VLAN, the switch learns and floods, hosts use ARP, and a router moves packets between VLANs.

## Table of contents

- [include](include/README.md) - the module contracts: one commented header per module, plus `config.h` with the tunable numbers shared between modules.
- [src](src/README.md) - the implementation, split by network layer (`net`, `device`, `l2`, `l3`, `sim`, `hal`, `ui`) plus `main.c`.
- [tests](tests/README.md) - nine unit-test programs and two end-to-end console scripts, all run by CTest on the host build.
- [docs](docs/README.md) - wiring, build and flash, a networking walkthrough, and the architecture notes.

## Project overview

**What it does.** The firmware treats each of three GPIO pins (GP26, GP27, GP28, the pins that can be read by the RP2350's ADC<sup>1</sup><sup>2</sup>) as a switch port. An LED plugged into a slot changes the voltage on its pin, and the firmware reads that as "a device joined this port". Everything after that is narration on the USB serial terminal: every decision a real switch would make is printed, one tagged line at a time (`[PHY ]`, `[DEV ]`, `[HOST]`, `[L2  ]`, `[L3  ]`, `[SYS ]`).

**Why.** I built this to make the invisible parts of a network visible while I learn C and networking. My goal was simple: plug an LED into my breadboard, then watch my terminal show the entire process of MAC addresses, routing, the broadcast domain, and so on. The project grew out of a few small practice programs I wrote first (a hash map, a name-to-hex converter and a device struct); those stay on my machine and are not part of this repository. No real Ethernet frames exist. Frames are C structs, and the point is what their fields mean and which decision each module makes.

**How the pieces fit.** The code is layered. Each layer only calls the ones below it:

| Layer | Modules | Job |
| --- | --- | --- |
| Device identity | `device` | Turns a name such as "Apple MacBook Air" into a MAC address (FNV-1a hash into an OUI part and a NIC part, then the I/G and U/L bits of the IEEE 802 address format<sup>3</sup>). |
| Layer 2 switching | `mac_table`, `vlan`, `switch_core` | MAC learning in a hash table with linear probing<sup>4</sup><sup>5</sup>, VLAN access-port membership, flood / forward / filter decisions. |
| Layer 3 routing | `router`, `arp_cache` | One virtual router interface per VLAN, ARP, TTL decrement, Layer 2 header rewrite. |
| Simulated hosts and wire | `host`, `netsim`, `frame` | Each plugged-in device is a small simulated computer; `netsim` is the "cable": a queue of frames moved one at a time. |
| Port HAL | `port_hal` (pico and host versions) | Reports link up / link down events. On the Pico it samples the pin with the ADC, on the host the console fakes the events. |
| Console and trace | `console`, `trace` | The command line (`plug`, `ping`, `vlan`, `mac`, ...) and the one channel all narration goes through. |

A MAC address is wrapped in a small struct so it can be copied and returned by value like any other variable<sup>6</sup>.

`main.c` runs one endless non-blocking loop: sample the ports, handle plug/unplug events, read the keyboard, age the MAC table. A real LED and the typed command `plug 1` both produce the same port event and take exactly the same path.

**Two platforms, one code base.** `-DSWITCHSIM_PLATFORM=pico` (default) builds the firmware. `-DSWITCHSIM_PLATFORM=host` builds the same logic as a native macOS program with simulated ports; that is how it is unit-tested and how you can try it without any hardware. Only `platform_*.c` and `port_hal_*.c` differ between the two. The LED sensing uses the ADC rather than a plain digital read because an LED clamps its pin to a voltage that lies between the logic thresholds (see the comments in `include/port_hal.h`).

## Quick start

There are two ways to run it: on the host (your computer, no hardware, ports are simulated) or on a Pico 2 with LEDs on a breadboard.

### Try it without a board (host build)

Needs CMake 3.13+ and a C11 compiler (Apple clang or gcc).

```sh
cmake -S . -B build/host -DSWITCHSIM_PLATFORM=host
cmake --build build/host
ctest --test-dir build/host --output-on-failure    # 11 tests
./build/host/switchsim_host
```

For a fast, colourless, un-paced run, start with `delay 0`, `color off`, `autoname on`. Typing `plug 1` then prints (trimmed from a real run):

```text
=== Port 1: link detected ===
[PHY ] port 1: link UP (simulated)
[PHY ] link light for port 1 switched on
[DEV ] port 1: who is this device? autoname is on, so it is the preset Apple MacBook Air
[DEV ] Manufacturer "Apple" -> hash 0x620DE2DF
       Keep the low 24 bits, 0x0DE2DF, as the first three octets.
[DEV ] Product "MacBook Air" -> hash 0xC2914CEF
       Keep the low 24 bits, 0x914CEF, as the last three octets.
[DEV ] Device MAC address: 0E:E2:DF:91:4C:EF
[HOST] MacBook Air (port 1): IP configuration
       address 192.168.10.11/24, mask 255.255.255.0, default gateway 192.168.10.1
[L2  ] learn: key = (VLAN 10, 0E:E2:DF:91:4C:EF) seen on port 1
       hash: Horner over [vlan, 6 octets] base 131 -> 1834542135; 1834542135 mod 31 = bucket 17
       bucket 17 is empty: NEW entry stored (0E:E2:DF:91:4C:EF on port 1)
[L2  ] forwarding: dst FF:FF:FF:FF:FF:FF is the BROADCAST address -> flood VLAN 10
       not sent to  : port 3, VLAN 20 is a different broadcast domain
...
[HOST] MacBook Air (port 1): echo REPLY from 192.168.10.1, ttl=64, seq=1: the ping worked
```

A complete annotated session is in [docs/networking-walkthrough.md](docs/networking-walkthrough.md).

### Run it on a Pico 2

1. **Wire it.** Each port is `GPIO pin -> 220 ohm resistor -> LED anode`, LED cathode to GND: Port 1 = GP26 (pin 31), Port 2 = GP27 (pin 32), Port 3 = GP28 (pin 34). The resistor and ground wire stay put; the LED is the removable "device". Full breadboard guide: [docs/wiring.md](docs/wiring.md).
2. **Build.** You need the Pico SDK 2.x<sup>7</sup> and the Arm GNU Toolchain (`arm-none-eabi`). Point CMake at them with `PICO_SDK_PATH` and `PICO_TOOLCHAIN_PATH` (environment or `-D`), or place them in a sibling `../pico-dev/` folder, which `CMakeLists.txt` checks by default:

   ```sh
   export PICO_SDK_PATH=/path/to/pico-sdk
   export PICO_TOOLCHAIN_PATH=/path/to/arm-gnu-toolchain
   cmake -S . -B build/pico                      # add -Dpicotool_DIR=/path/to/picotool to reuse an existing picotool
   cmake --build build/pico
   ```

   The result is `build/pico/switchsim.uf2` (about 150 KB). `PICO_BOARD` defaults to `pico2`.
3. **Flash.** Hold BOOTSEL while plugging the board in, then copy the file to the drive that appears: `cp build/pico/switchsim.uf2 /Volumes/RP2350/` (macOS; the drive name may differ). Once this firmware is running you can reflash without the button: see [docs/build-and-flash.md](docs/build-and-flash.md).
4. **Connect.** `screen /dev/tty.usbmodem<name> 115200` (exit with Ctrl-A, K, y). Every new terminal connection prints the banner, the `ports` table and a `switch>` prompt. Events that happen while no terminal is attached wait in a queue and play when one connects.

### First things to type

```text
help            the command list
adc             raw sensor reading of each port
demo            a guided tour: three devices join, then a switched ping and a routed ping
plug 1          pretend a device joined port 1 (no LED needed)
plug 2
ping 1 2        same VLAN: pure switching
plug 3
ping 1 3        different VLAN: the packet is routed
vlan 2 20       move port 2 to VLAN 20, then try ping 1 2 again
```

Or just push an LED into a slot. The firmware asks for a manufacturer and a product name (press Enter to accept the bracketed default, or wait 20 seconds), and the story starts. On the Pico the physical line reads `link UP (GP26 / ADC0)`, followed by the sensor reading, for example `sensor reading: 2146 of 4095 = 1.72 V`.

All commands: `help ports hosts mac vlans arp routes show adc ping vlan plug unplug auto autoname delay color demo`.

## Sequence diagram

The primary flow, from an LED being plugged in to the narration appearing in the terminal. It is an orientation, not a complete trace.

```mermaid
sequenceDiagram
    participant User as You
    participant HAL as Port HAL
    participant Main as main loop
    participant Dev as device identity
    participant Net as netsim
    participant Sw as switch
    participant Rtr as router and hosts
    participant Term as Terminal

    User->>HAL: plug LED into slot
    loop every main loop pass
        Main->>HAL: port_hal_task samples ADC and debounces
    end
    HAL-->>Main: LINK_UP event for the port
    Main->>Term: banner and link UP line
    Main->>Dev: choose identity (prompt or preset)
    Dev->>Dev: hash name into OUI and NIC, set U/L bit, clear I/G bit
    Dev-->>Main: MAC address
    Main->>Net: netsim_port_link_up
    Net->>Sw: switch_set_link up
    Net->>Rtr: host_init and host_announce (gratuitous ARP)
    Rtr->>Net: enqueue broadcast frame
    Net->>Sw: switch_ingress
    Sw->>Sw: learn source MAC in hash table
    Sw->>Sw: flood within the VLAN only
    Sw->>Rtr: deliver copies to other hosts and the router
    Net->>Rtr: ping the gateway
    Rtr->>Net: enqueue ARP then echo frames
    Net->>Sw: forward known unicast
    Sw->>Rtr: deliver to the host
    Rtr-->>Term: echo reply, ping worked
    Sw-->>Term: every step narrated through trace
    Net->>Term: summary tables
```

## Dependencies

From `CMakeLists.txt` and the build:

- **Pico SDK** (I developed and tested with 2.3.0)<sup>7</sup>, linking `pico_stdlib` and `hardware_adc` into the firmware; USB serial comes from the SDK's USB stdio (`pico_enable_stdio_usb`), UART stdio is disabled. Found through `PICO_SDK_PATH`, or at `../pico-dev/pico-sdk` if that is not set.
- **Arm GNU Toolchain** `arm-none-eabi` (I tested with 15.2.rel1)<sup>12</sup>. Found through `PICO_TOOLCHAIN_PATH`, or at `../pico-dev/arm-gnu-toolchain-15.2.rel1-darwin-arm64-arm-none-eabi` if that is not set.
- **CMake** 3.13 or newer (the project declares `cmake_minimum_required(VERSION 3.13...3.27)`).
- **picotool**<sup>13</sup>, used by the SDK to produce the `.uf2`. Pass `-Dpicotool_DIR=...` to reuse an existing build; otherwise the SDK fetches and builds it during configure (needs network access).
- **Host build only:** a C11 compiler and the C standard library with POSIX. Nothing else.

No third-party libraries are used beyond the above.

## Tech stack

C11 (strict ISO mode on the host build), CMake, Raspberry Pi Pico 2 (RP2350)<sup>1</sup><sup>2</sup>, USB CDC serial (a `/dev/tty.usbmodem*` device on macOS), CTest for the tests.

## Project status and limitations

**Status:** complete. Both targets build without warnings and all 11 host tests pass. Every hardware check has passed on my Pico 2:

| Check | Result on the board |
| --- | --- |
| Boot, USB console, banner on every (re)connect | works; arrow keys are ignored by the line editor |
| Empty slots | `adc` reads 3913 to 3962 (about 3.17 V), above the 3650 "empty" threshold |
| LED detected and lit on all three ports | red-type LEDs read about 2120 to 2250 (1.70 to 1.81 V); a higher-voltage LED about 3105 (2.50 V); "present" threshold is 3500 |
| `ping 1 2` (same VLAN) | switched: ARP flooded only within VLAN 10, reply arrived with ttl=64 |
| `ping 1 3` (VLAN 10 to VLAN 20) | routed: reply arrived with ttl=63 |
| Pulling an LED out / pushing it back | link lost, light off, host removed; then the full plug-in story and gateway ping |
| Events with no terminal attached | queued and played in order when a terminal connects |
| Activity blink | each frame crossing a port turns its LED dark for 60 ms; visible flicker on traffic |
| MAC aging | entries age out after 5 minutes |

**Real:** the LED sensing design (ADC with pull-up, debounce, hysteresis), the USB serial console, the data structures (MAC hash table with linear probing, ARP caches), and the decision logic of the switch and router.

**Simulated:** there are no real frames on any wire; the hosts are C structs inside the firmware; the MAC addresses are made up (locally administered); IPs follow a fixed rule (`192.168.<VLAN>.<10 + port number>`, gateway `.1`) instead of DHCP.

**Simplified compared with a real switch:** access ports only (no trunks, no 802.1Q tags)<sup>8</sup>, no spanning tree, only ARP<sup>9</sup>, IPv4<sup>10</sup> and ICMP echo<sup>11</sup>, one router MAC shared by every virtual router interface, a three-port switch with at most four VLANs. Details are in [docs/networking-walkthrough.md](docs/networking-walkthrough.md).

**Known rough edges:**

- Narration printed while the prompt is waiting (for example a MAC aging line) lands on the prompt's line.
- Default device names are handed out in turn, so a re-plugged port gets a different name and MAC.
- `demo` takes about 78 seconds at the default pace (`delay 0` makes it instant).
- Changing the port count takes more than a `config.h` edit; [docs/architecture.md](docs/architecture.md) lists the places.

## License

I release this project under the MIT License: you may use, copy, change and share the code, including in commercial projects, as long as you keep the copyright notice. See [LICENSE](LICENSE).

## References

1. Raspberry Pi Ltd, *Raspberry Pi Pico 2 Datasheet*, document RP-008299-DS-2. <https://datasheets.raspberrypi.com/pico/pico-2-datasheet.pdf>
2. Raspberry Pi Ltd, *RP2350 Datasheet*, document RP-008373-DS-2. <https://datasheets.raspberrypi.com/rp2350/rp2350-datasheet.pdf>
3. IEEE 802, *Overview and Architecture* (the 48-bit MAC address format, including the I/G and U/L bits).
4. R. Sedgewick, *Algorithms in C, Parts 1-4: Fundamentals, Data Structures, Sorting, Searching*, 3rd ed., Addison-Wesley, 1997 (hashing, ch. 14, as cited in `include/config.h` and `src/l2/mac_table.c`).
5. M. A. Weiss, *Data Structures and Algorithm Analysis in C* (hashing, as cited in `src/l2/mac_table.c`). The edition is not recorded in the code comments.
6. B. W. Kernighan and D. M. Ritchie, *The C Programming Language* (structures, as cited in `include/net_types.h`; also `include/config.h`). The edition is not recorded in the code comments.
7. Raspberry Pi Pico SDK repository. <https://github.com/raspberrypi/pico-sdk>
8. IEEE 802.1Q, *Bridges and Bridged Networks* (VLANs).
9. D. Plummer, RFC 826, *An Ethernet Address Resolution Protocol*. <https://www.rfc-editor.org/rfc/rfc826>
10. J. Postel (ed.), RFC 791, *Internet Protocol*. <https://www.rfc-editor.org/rfc/rfc791>
11. J. Postel, RFC 792, *Internet Control Message Protocol*. <https://www.rfc-editor.org/rfc/rfc792>
12. Arm, *Arm GNU Toolchain Downloads*. <https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads>
13. Raspberry Pi picotool repository. <https://github.com/raspberrypi/picotool>
