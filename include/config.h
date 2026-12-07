#ifndef CONFIG_H
#define CONFIG_H

/*
 * config.h - the tunable numbers that more than one module depends on.
 * (Constants private to a single file, such as the hash base in mac_table.c,
 * stay next to the code that uses them.)
 *
 * Why one file? When a constant is used by several modules (the number of
 * ports, the size of the MAC table) there must be exactly one place that
 * defines it, otherwise two modules can silently disagree. K&R (section 1.4,
 * "Symbolic Constants") makes the same argument for #define over "magic
 * numbers" scattered through the code.
 *
 * Layer of the network: none - this is plain configuration.
 *
 * Grew out of: SWITCH_SIZE in prototypes/HashMap.c (kept by name; the value
 * went from 4 to 3 because the breadboard has three LED slots).
 */

/* ---- Switch geometry ------------------------------------------------- */
#define SWITCH_SIZE               3        /* front-panel ports */

/* ---- MAC table (Layer 2) --------------------------------------------- */
/* Number of buckets. Prime on purpose: Sedgewick (Algorithms in C, ch.14)
 * and the prototype notes both say a non-power-of-two divisor spreads keys
 * better. 31 is prime. */
#define MAC_TABLE_SIZE            31
#define MAC_AGING_MS              300000u  /* 5 min, the usual switch default */

/* ---- VLANs ------------------------------------------------------------ */
#define VLAN_TABLE_SIZE           4        /* VLANs defined at once */

/* ---- ARP / IPv4 (Layer 3) --------------------------------------------- */
#define ARP_CACHE_SIZE            8
#define FRAME_QUEUE_SIZE          16       /* pending frames inside netsim */
#define IPV4_DEFAULT_TTL          64

/* ---- Terminal narration ----------------------------------------------- */
#define TRACE_DEFAULT_DELAY_MS    350      /* pause after each trace_step */
#define DEVICE_PROMPT_TIMEOUT_MS  20000u   /* identity prompt auto-accepts */

/* ---- Addressing ------------------------------------------------------- */
/* One MAC for every SVI (virtual router interface). The leading 0x02 sets
 * the locally-administered bit and clears the multicast bit. */
#define ROUTER_MAC_INIT           {{0x02,0x00,0x00,0x00,0x00,0x01}}
#define HOST_IP_FIRST_OCTET_OFFSET 11      /* host on port index p -> .(11+p) */

/* ---- Pico port HAL (see port_hal.h) ----------------------------------- */
#define PORT_HAL_GPIO_PINS            {26, 27, 28}   /* port index -> GPIO */
/* LED sensor thresholds, as raw 12-bit ADC counts (4095 = 3.3 V).
 * Measured on my Pico 2 (15 Nov 2026): an empty slot reads
 * 3913-3962 (about 3.17 V, a little under the ideal 3.3 V). The kit's LEDs
 * read 2122-2146 (about 1.71 V), or 3104-3112 (about 2.50 V) for one with a
 * higher forward voltage. The two thresholds sit in the gap above the
 * highest LED reading, with room on both sides. */
#define PORT_HAL_ADC_PRESENT_BELOW    3500  /* about 2.82 V: below = LED present */
#define PORT_HAL_ADC_ABSENT_ABOVE     3650  /* about 2.94 V: above = empty slot */
#define PORT_HAL_SAMPLE_PERIOD_MS     20
#define PORT_HAL_DEBOUNCE_SAMPLES     5
#define PORT_HAL_BLINK_MS             60
/* HAL-only: how long the pin rests in sense mode before the ADC sample when
 * the LED was just lit. The pin node (a few pF) discharges through 220 ohm
 * into the LED within microseconds and the LED's own capacitance settles
 * within about a microsecond at the tiny pull-up current; 50 us is a wide
 * margin and still far too short to see (0.25 % of a 20 ms sample period). */
#define PORT_HAL_SETTLE_US            50
/* HAL-only: capacity of the link-event ring (oldest dropped on overflow). */
#define PORT_HAL_EVENT_QUEUE_SIZE     8

#endif /* CONFIG_H */
