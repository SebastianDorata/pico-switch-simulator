/*
 * console.c - the serial console: a tiny line editor plus the command set.
 *
 * Two jobs live here:
 *
 *   1. Reading what the owner types WITHOUT ever blocking the program.
 *      The Pico has one core doing everything: sampling the LEDs, blinking
 *      them, moving frames, narrating. If we waited inside getchar() for a
 *      key, the LEDs would freeze until the next keystroke. So input is
 *      POLLED: every pass of the main loop console_poll() asks "is a byte
 *      waiting?", takes whatever there is, and returns at once. A line is
 *      built up one character at a time; a command runs only on Enter.
 *
 *   2. The commands themselves. Each is a small function; a table maps a
 *      command word to its function (K&R 5.11, "Pointers to Functions"), so
 *      adding a command means writing one function and adding one table row.
 *
 * No heap: the line buffer and the argument vector are static arrays. On a
 * small MCU the worst-case memory use should be known when you link.
 *
 * Commands that only CHANGE HARDWARE STATE (plug / unplug / auto) do not run
 * the networking story themselves. They call port_hal_force(), which queues a
 * link event; the main loop picks the event up and tells the story. That is
 * exactly the path a real LED takes, so the simulated and the real plug-in
 * can never drift apart.
 */

#include "console.h"

#include "config.h"
#include "ipv4_addr.h"
#include "mac_addr.h"
#include "mac_table.h"
#include "netsim.h"
#include "platform.h"
#include "port_hal.h"
#include "router.h"
#include "switch_core.h"
#include "trace.h"
#include "vlan.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define CONSOLE_LINE_MAX  80    /* longest command line we keep */
#define CONSOLE_MAX_ARGS  4     /* the command word plus up to three arguments */
#define CONSOLE_PROMPT    "switch> "
#define CONSOLE_DELAY_MAX 5000u /* ms; more than this is a hang, not pacing */

/* ------------------------------------------------------------------------
 * State (file scope + static = private to this file, zeroed at start)
 * ------------------------------------------------------------------------ */

static char   g_line_buf[CONSOLE_LINE_MAX + 1];
static size_t g_line_len;
static bool   g_need_prompt;       /* print the prompt at the next poll */
static bool   g_last_was_cr;       /* swallow the '\n' of a "\r\n" pair */

/* Escape-sequence parser state; see editor_feed. */
typedef enum { ESC_NONE, ESC_GOT_ESC, ESC_IN_CSI, ESC_IN_SS3 } esc_state_t;
static esc_state_t g_esc_state = ESC_NONE;
static bool   g_autoname;
static void (*g_idle_hook)(void);
static void (*g_event_handler)(const port_event_t *ev);

/* ------------------------------------------------------------------------
 * Small public helpers
 * ------------------------------------------------------------------------ */

void console_set_idle_hook(void (*hook)(void)) { g_idle_hook = hook; }
bool console_autoname(void)                    { return g_autoname; }
void console_set_event_handler(void (*handler)(const port_event_t *ev))
{
    g_event_handler = handler;
}
void console_reprompt(void) { g_need_prompt = true; }

const char *console_volts(uint16_t raw, char out[CONSOLE_VOLTS_LEN])
{
    /* volts = raw * 3.3 / 4095. Done in whole millivolts so that no floating
     * point is needed: raw * 3300 fits easily in 32 bits (4095 * 3300). */
    unsigned mv = (unsigned)(((uint32_t)raw * 3300u + 2047u) / 4095u);
    snprintf(out, CONSOLE_VOLTS_LEN, "%u.%02u V", mv / 1000u, (mv % 1000u) / 10u);
    return out;
}

/* ------------------------------------------------------------------------
 * The line editor
 *
 * One character in, maybe one finished line out. It works on a buffer the
 * caller owns, so the main console and console_read_line (identity prompts)
 * share the same code.
 * ------------------------------------------------------------------------ */

typedef struct {
    char  *buf;
    size_t cap;    /* most characters we keep (the NUL is extra) */
    size_t len;
} editor_t;

static void echo_char(char c)
{
    if (platform_needs_echo()) {
        putchar(c);
    }
}

/* Feeds one received byte to the editor. Returns true when Enter completed a
 * line; the text is then in ed->buf (NUL terminated) and the caller must
 * reset ed->len before the next line. */
static bool editor_feed(editor_t *ed, int c)
{
    /* ESCAPE SEQUENCES. Keys that have no ASCII code (arrows, Home, End,
     * function keys) are sent by the terminal as a short run of bytes that
     * starts with ESC (0x1B). The up arrow, for example, is the three bytes
     * ESC '[' 'A': "ESC [" means "a control sequence follows" (CSI) and 'A'
     * names the key. The bytes after ESC are ordinary printable characters,
     * so ignoring the ESC alone would leave '[' and 'A' to be typed into the
     * line as if the user had pressed them (that is how "[A" appeared at the
     * prompt). We have to remember that we are INSIDE a sequence while its
     * following bytes arrive, which is what this small state machine does:
     *
     *   ESC '[' {0x20-0x3F}* {0x40-0x7E}   CSI: parameters, then one final byte
     *   ESC 'O' <one byte>                 SS3: some terminals send F1-F4/arrows so
     *   ESC <any other byte>               a two-byte sequence (e.g. Alt+key)
     *
     * Everything in a sequence is consumed silently: not echoed, not stored.
     * A lone ESC just waits in ESC_GOT_ESC for the next byte; there is no
     * timeout, which is fine because the very next key press resolves it.
     * Because parameter bytes are only skipped, never stored, a sequence of
     * any length cannot touch the line buffer. An unexpected byte (a control
     * character such as Enter, or a byte above 0x7E) cancels the sequence and
     * is then handled normally, so a stray ESC can never swallow Enter. */
    switch (g_esc_state) {
    case ESC_GOT_ESC:
        if (c == '[')      { g_esc_state = ESC_IN_CSI; return false; }
        if (c == 'O')      { g_esc_state = ESC_IN_SS3; return false; }
        if (c == 0x1B)     { return false; }               /* ESC ESC: still waiting */
        g_esc_state = ESC_NONE;
        if (c >= 0x20 && c < 0x7F) { return false; }        /* ESC + one byte: done */
        break;                                              /* control byte: cancel, handle it */
    case ESC_IN_CSI:
        if (c >= 0x40 && c <= 0x7E) { g_esc_state = ESC_NONE; return false; }  /* final byte */
        if (c >= 0x20 && c <= 0x3F) { return false; }       /* parameter / intermediate */
        g_esc_state = ESC_NONE;                             /* malformed: cancel */
        if (c >= 0x20) { return false; }                    /* stray high byte: drop it */
        break;
    case ESC_IN_SS3:
        g_esc_state = ESC_NONE;
        if (c >= 0x20) { return false; }                    /* the one key byte */
        break;
    case ESC_NONE:
        break;
    }
    if (c == 0x1B) {
        g_esc_state = ESC_GOT_ESC;
        return false;
    }

    /* Terminals disagree about what Enter sends. The Pico's serial terminal
     * sends '\r'; a Unix pipe sends '\n'; some programs send "\r\n". We take
     * any of them as Enter, but after a '\r' we swallow one directly following
     * '\n', otherwise "\r\n" would look like Enter pressed twice. */
    bool after_cr = g_last_was_cr;
    g_last_was_cr = (c == '\r');

    if (c == '\r' || c == '\n') {
        if (c == '\n' && after_cr) {
            return false;
        }
        ed->buf[ed->len] = '\0';
        echo_char('\n');
        return true;
    }

    /* Backspace: 0x08 (Ctrl-H) or 0x7F (DEL), depending on the terminal.
     * "Deleting" is just moving the end-of-text index back by one; the old
     * character stays in memory but is past the end, so it no longer exists as
     * far as C strings are concerned. On screen we back up, overwrite with a
     * space, and back up again. */
    if (c == 0x08 || c == 0x7F) {
        if (ed->len > 0) {
            ed->len--;
            if (platform_needs_echo()) {
                fputs("\b \b", stdout);
            }
        }
        return false;
    }

    /* Everything else that is not printable ASCII (Tab, arrow-key escape
     * sequences, Ctrl-letters, bytes above 127) is ignored. */
    if (c < 0x20 || c >= 0x7F) {
        return false;
    }

    /* A full buffer silently drops extra characters: the line is truncated
     * rather than written past the end of the array. */
    if (ed->len < ed->cap) {
        ed->buf[ed->len++] = (char)c;
        echo_char((char)c);
    }
    return false;
}

static void print_prompt(void)
{
    fputs(CONSOLE_PROMPT, stdout);
    /* After narration the user may have been mid-sentence: show what they had
     * typed so far (only when WE do the echoing; a tty shows it itself). */
    if (platform_needs_echo() && g_line_len > 0) {
        fwrite(g_line_buf, 1, g_line_len, stdout);
    }
    fflush(stdout);
}

bool console_read_line(const char *prompt, char *buf, size_t len,
                       uint32_t timeout_ms)
{
    editor_t ed;
    uint32_t start;

    if (buf == NULL || len == 0) {
        return false;
    }
    buf[0] = '\0';
    g_esc_state = ESC_NONE;     /* a fresh line starts outside any sequence */
    ed.buf = buf;
    ed.cap = len - 1;           /* leave room for the NUL */
    ed.len = 0;

    if (prompt != NULL) {
        fputs(prompt, stdout);
        fflush(stdout);
    }

    start = platform_millis();
    for (;;) {
        int c = platform_getchar_nonblocking();
        if (c >= 0) {
            if (editor_feed(&ed, c)) {
                return true;
            }
            continue;
        }
        if (platform_input_closed()) {
            break;                              /* EOF: nobody will answer */
        }
        /* Unsigned subtraction stays correct when the millisecond counter
         * wraps around. */
        if (timeout_ms != 0 && (uint32_t)(platform_millis() - start) >= timeout_ms) {
            break;
        }
        /* While we wait, keep the rest of the system alive (LEDs, plug
         * events), then rest 1 ms so we do not spin the CPU at full speed. */
        if (g_idle_hook != NULL) {
            g_idle_hook();
        }
        platform_sleep_ms(1);
    }
    buf[0] = '\0';
    putchar('\n');              /* end the prompt line before narration resumes */
    return false;
}

/* ------------------------------------------------------------------------
 * Strict number parsing
 *
 * atoi("2abc") quietly returns 2, which would make "ping 2abc 3" work and
 * hide typos. Here every character must be a digit, and the value must lie in
 * the range the caller allows; anything else is rejected so the command can
 * say what it expected.
 * ------------------------------------------------------------------------ */

static bool parse_uint(const char *s, unsigned lo, unsigned hi, unsigned *out)
{
    unsigned long v = 0;
    if (s == NULL || *s == '\0') {
        return false;
    }
    for (const char *p = s; *p != '\0'; p++) {
        if (!isdigit((unsigned char)*p)) {
            return false;
        }
        v = v * 10u + (unsigned long)(*p - '0');
        if (v > 1000000ul) {
            return false;               /* absurdly long; also stops overflow */
        }
    }
    if (v < lo || v > hi) {
        return false;
    }
    *out = (unsigned)v;
    return true;
}

/* A user-facing port number (1..SWITCH_SIZE) -> a 0-based port_id_t. */
static bool parse_port(const char *s, port_id_t *out)
{
    unsigned n;
    if (!parse_uint(s, 1, SWITCH_SIZE, &n)) {
        return false;
    }
    *out = (port_id_t)(n - 1u);
    return true;
}

static bool parse_on_off(const char *s, bool *out)
{
    if (strcmp(s, "on") == 0)  { *out = true;  return true; }
    if (strcmp(s, "off") == 0) { *out = false; return true; }
    return false;
}

/* ------------------------------------------------------------------------
 * Commands. Each takes argv[0] = the command word and returns true when it
 * worked, false after printing a one-line explanation.
 * ------------------------------------------------------------------------ */

static bool usage(const char *text)
{
    printf("  usage: %s\n", text);
    return false;
}

static bool bad_port(const char *what)
{
    printf("  '%s' is not a port: use a number from 1 to %d\n", what, SWITCH_SIZE);
    return false;
}

static bool cmd_help(int argc, char **argv)
{
    (void)argc; (void)argv;
    printf(
        "\n"
        "Commands (upper or lower case; ports are numbered 1 to %d)\n"
        "\n"
        "  Look at the network\n"
        "    ports                    every port: pin, link, VLAN, device, MAC, IP, sensor\n"
        "    hosts                    the devices that are plugged in\n"
        "    mac                      the switch's MAC address table (a hash table)\n"
        "    vlans                    VLANs = broadcast domains, and which ports are in them\n"
        "    arp                      ARP caches: who each host and the router has met\n"
        "    routes                   the router's table (one connected subnet per VLAN)\n"
        "    show                     all of the tables above, one after another\n"
        "    adc                      the raw LED sensor reading of each port\n"
        "\n"
        "  Do something\n"
        "    ping <src> <dst>         <src> = port number; <dst> = port number or IP address\n"
        "    vlan <port> <id>         move a port to another VLAN (id 1 to 254)\n"
        "    plug <port>              pretend a device was plugged in (no wiring needed)\n"
        "    unplug <port>            pretend it was pulled out\n"
        "    auto <port>              hand the port back to the real LED sensor\n"
        "\n"
        "  Settings\n"
        "    autoname on|off          on: skip the manufacturer/product questions\n"
        "    delay <ms>               pause after each narrated step, 0 to %u\n"
        "    color on|off             coloured [LAYER] tags\n"
        "\n"
        "  Guided\n"
        "    demo                     a tour of switching and routing, no wiring needed\n"
        "    help                     this list\n"
        "\n"
        "  Try this\n"
        "    demo                     watch everything happen once\n"
        "    plug 1                   then 'plug 2', then 'ping 1 2' (same VLAN: switching)\n"
        "    ping 1 3                 different VLAN: the packet has to be routed\n"
        "    vlan 2 20                move port 2 to VLAN 20, then try 'ping 1 2' again\n"
        "\n"
        "  'plug' and 'unplug' act like a real LED being inserted or removed, so you\n"
        "  can try every command before the breadboard is wired.\n\n",
        SWITCH_SIZE, CONSOLE_DELAY_MAX);
    return true;
}

static void print_ports_table(void)
{
    printf("\nPorts\n");
    printf("  %-4s %-12s %-5s %-4s %-22s %-17s %-15s %s\n",
           "port", "pin", "link", "VLAN", "device", "MAC", "IP", "sensor");
    for (port_id_t p = 0; p < SWITCH_SIZE; p++) {
        const host_t *h = netsim_host(p);
        char mac[MAC_STR_LEN], ip[IPV4_STR_LEN], volts[CONSOLE_VOLTS_LEN];
        char sensor[24];
        uint16_t raw;

        if (port_hal_read_raw(p, &raw)) {
            snprintf(sensor, sizeof sensor, "%4u (%s)", (unsigned)raw,
                     console_volts(raw, volts));
        } else {
            snprintf(sensor, sizeof sensor, "n/a");
        }
        printf("  %-4u %-12s %-5s %-4u %-22.22s %-17s %-15s %s\n",
               (unsigned)p + 1u, port_hal_describe(p),
               switch_link_is_up(p) ? "up" : "down",
               (unsigned)vlan_get_port(p),
               h ? h->name.fullName : "-",
               h ? mac_format(&h->mac, mac) : "-",
               h ? ipv4_format(h->ip, ip) : "-",
               sensor);
    }
}

static bool cmd_ports(int argc, char **argv)
{
    (void)argc; (void)argv;
    print_ports_table();
    printf("\n");
    return true;
}

static bool cmd_hosts(int argc, char **argv)  { (void)argc; (void)argv; netsim_print_hosts();      return true; }
static bool cmd_mac(int argc, char **argv)    { (void)argc; (void)argv; mac_table_print();         return true; }
static bool cmd_vlans(int argc, char **argv)  { (void)argc; (void)argv; vlan_print();              return true; }
static bool cmd_arp(int argc, char **argv)    { (void)argc; (void)argv; netsim_print_host_arp();   return true; }
static bool cmd_routes(int argc, char **argv) { (void)argc; (void)argv; router_print_routes();     return true; }

static bool cmd_show(int argc, char **argv)
{
    (void)argc; (void)argv;
    print_ports_table();
    netsim_print_hosts();
    vlan_print();
    mac_table_print();
    netsim_print_host_arp();
    router_print_routes();
    return true;
}

static bool cmd_ping(int argc, char **argv)
{
    port_id_t src, dst_port;
    ipv4_addr_t dst_ip;

    if (argc != 3) {
        return usage("ping <src port> <dst port | ip address>   e.g. ping 1 2   or   ping 1 192.168.20.13");
    }
    if (!parse_port(argv[1], &src)) {
        return bad_port(argv[1]);
    }
    if (netsim_host(src) == NULL) {
        printf("  nothing is plugged into port %u: try 'plug %u' first\n",
               (unsigned)src + 1u, (unsigned)src + 1u);
        return false;
    }

    /* The destination is either a port number or a dotted IP address. An
     * address always contains a '.', a port number never does: that is how we
     * tell them apart without guessing. */
    if (strchr(argv[2], '.') != NULL) {
        if (!ipv4_parse(argv[2], &dst_ip)) {
            printf("  '%s' is not an IP address (expected four numbers 0-255 like 192.168.10.12)\n",
                   argv[2]);
            return false;
        }
    } else {
        const host_t *dh;
        if (!parse_port(argv[2], &dst_port)) {
            printf("  '%s' is neither a port (1 to %d) nor an IP address\n",
                   argv[2], SWITCH_SIZE);
            return false;
        }
        if (dst_port == src) {
            printf("  port %u cannot ping itself; pick another port\n", (unsigned)src + 1u);
            return false;
        }
        dh = netsim_host(dst_port);
        if (dh == NULL) {
            printf("  nothing is plugged into port %u, so it has no IP address to ping\n",
                   (unsigned)dst_port + 1u);
            return false;
        }
        dst_ip = dh->ip;
    }
    netsim_ping(src, dst_ip);       /* narrates success or failure itself */
    printf("\n");
    return true;
}

static bool cmd_vlan(int argc, char **argv)
{
    port_id_t port;
    unsigned id;

    if (argc != 3) {
        return usage("vlan <port> <vlan id 1-254>   e.g. vlan 2 20");
    }
    if (!parse_port(argv[1], &port)) {
        return bad_port(argv[1]);
    }
    if (!parse_uint(argv[2], 1, 254, &id)) {
        printf("  '%s' is not a usable VLAN id: use a number from 1 to 254\n", argv[2]);
        return false;
    }
    if (!netsim_set_port_vlan(port, (vlan_id_t)id)) {
        printf("  cannot move port %u to VLAN %u (the switch can hold only %d VLANs at once)\n",
               (unsigned)port + 1u, id, VLAN_TABLE_SIZE);
        return false;
    }
    printf("\n");
    return true;
}

/* plug / unplug / auto differ only in which mode they hand to the HAL, so one
 * function serves all three. */
static bool force_port(int argc, char **argv, port_force_t mode, const char *what)
{
    port_id_t port;
    char usage_text[48];

    if (argc != 2) {
        snprintf(usage_text, sizeof usage_text, "%s <port>   e.g. %s 1", argv[0], argv[0]);
        return usage(usage_text);
    }
    if (!parse_port(argv[1], &port)) {
        return bad_port(argv[1]);
    }
    port_hal_force(port, mode);
    printf("  port %u: %s\n", (unsigned)port + 1u, what);
    return true;
}

static bool cmd_plug(int argc, char **argv)
{
    return force_port(argc, argv, PORT_FORCE_UP,
                      "link forced UP; the main loop will tell the story in a moment");
}
static bool cmd_unplug(int argc, char **argv)
{
    return force_port(argc, argv, PORT_FORCE_DOWN,
                      "link forced DOWN; the main loop will handle it in a moment");
}
static bool cmd_auto(int argc, char **argv)
{
    return force_port(argc, argv, PORT_FORCE_AUTO,
                      "back under the LED sensor's control");
}

static const char *classify_raw(uint16_t raw)
{
    if (raw < PORT_HAL_ADC_PRESENT_BELOW) return "LED present (pin clamped low)";
    if (raw > PORT_HAL_ADC_ABSENT_ABOVE)  return "empty slot (pulled up to 3.3 V)";
    return "in the hysteresis band (no change)";
}

static bool cmd_adc(int argc, char **argv)
{
    uint16_t raw;
    (void)argc; (void)argv;

    if (!port_hal_read_raw(0, &raw)) {
        printf("  there is no sensor in this build: the ports are simulated.\n"
               "  Use 'plug <port>' and 'unplug <port>' instead.\n");
        return true;
    }
    printf("\nADC readings (12-bit: 0 = 0 V, 4095 = 3.3 V)\n");
    printf("  LED present below %d, empty above %d, readings in between change nothing.\n",
           PORT_HAL_ADC_PRESENT_BELOW, PORT_HAL_ADC_ABSENT_ABOVE);
    for (port_id_t p = 0; p < SWITCH_SIZE; p++) {
        char volts[CONSOLE_VOLTS_LEN];
        if (!port_hal_read_raw(p, &raw)) {
            continue;
        }
        printf("  port %u  %-12s raw %4u  %-7s %s\n", (unsigned)p + 1u,
               port_hal_describe(p), (unsigned)raw, console_volts(raw, volts),
               classify_raw(raw));
    }
    printf("\n");
    return true;
}

static bool cmd_autoname(int argc, char **argv)
{
    bool on;
    if (argc != 2 || !parse_on_off(argv[1], &on)) {
        return usage("autoname on|off");
    }
    g_autoname = on;
    printf("  autoname %s: %s\n", on ? "on" : "off",
           on ? "devices get a preset name without questions"
              : "you will be asked for manufacturer and product");
    return true;
}

static bool cmd_color(int argc, char **argv)
{
    bool on;
    if (argc != 2 || !parse_on_off(argv[1], &on)) {
        return usage("color on|off");
    }
    trace_set_color(on);
    printf("  color %s\n", on ? "on" : "off");
    return true;
}

static bool cmd_delay(int argc, char **argv)
{
    unsigned ms;
    if (argc != 2) {
        return usage("delay <milliseconds 0-5000>   e.g. delay 600 (slower), delay 0 (instant)");
    }
    if (!parse_uint(argv[1], 0, CONSOLE_DELAY_MAX, &ms)) {
        printf("  '%s' is not a usable delay: use a whole number from 0 to %u\n",
               argv[1], CONSOLE_DELAY_MAX);
        return false;
    }
    trace_set_delay_ms(ms);
    printf("  narration pause: %u ms after each step\n", ms);
    return true;
}

/* Hands every queued port event to the registered handler: this is how demo
 * makes the plug-in story run NOW instead of waiting for the main loop. */
static void dispatch_pending_events(void)
{
    port_event_t ev;
    port_hal_task();
    while (port_hal_poll(&ev)) {
        if (g_event_handler != NULL) {
            g_event_handler(&ev);
        }
    }
}

static bool cmd_demo(int argc, char **argv)
{
    bool saved_autoname = g_autoname;
    const host_t *h1, *h2, *h3;
    (void)argc; (void)argv;

    trace_banner("Guided tour: switching, VLANs and routing");
    trace_step(TRACE_SYS, "three devices will join the switch; names are chosen for you");
    g_autoname = true;

    /* Start from an empty switch so the tour is the same every time. */
    for (port_id_t p = 0; p < SWITCH_SIZE; p++) {
        port_hal_force(p, PORT_FORCE_DOWN);
    }
    dispatch_pending_events();

    for (port_id_t p = 0; p < SWITCH_SIZE; p++) {
        port_hal_force(p, PORT_FORCE_UP);
        dispatch_pending_events();      /* the whole plug-in story plays here */
    }
    g_autoname = saved_autoname;

    h1 = netsim_host(0);
    h2 = netsim_host(1);
    h3 = netsim_host(2);
    if (h1 == NULL || h2 == NULL || h3 == NULL) {
        trace_step(TRACE_SYS, "the tour needs all three ports to come up; stopping here");
        return false;
    }

    trace_banner("Tour 1/2: port 1 -> port 2 (same VLAN: pure switching)");
    trace_step(TRACE_SYS, "watch for: no router involved; the MAC table already knows port 2, so the frame goes out ONE port only");
    netsim_ping(0, h2->ip);

    trace_banner("Tour 2/2: port 1 -> port 3 (different VLAN: routing)");
    trace_step(TRACE_SYS, "watch for: the frame is addressed to the ROUTER's MAC, the TTL drops by one, and the MAC addresses are rewritten");
    netsim_ping(0, h3->ip);

    trace_banner("Tour finished");
    trace_step(TRACE_SYS, "ports 1-3 are still plugged in: try 'show', 'vlan 2 20', then 'ping 1 2'");
    trace_step(TRACE_SYS, "'unplug <n>' removes a device; 'auto <n>' gives a port back to the real LED sensor");
    printf("\n");
    return true;
}

/* ------------------------------------------------------------------------
 * Command table and dispatcher
 * ------------------------------------------------------------------------ */

typedef struct {
    const char *name;
    bool (*run)(int argc, char **argv);
} command_t;

static const command_t COMMANDS[] = {
    { "help",     cmd_help },
    { "ports",    cmd_ports },
    { "hosts",    cmd_hosts },
    { "mac",      cmd_mac },
    { "vlans",    cmd_vlans },
    { "arp",      cmd_arp },
    { "routes",   cmd_routes },
    { "show",     cmd_show },
    { "adc",      cmd_adc },
    { "ping",     cmd_ping },
    { "vlan",     cmd_vlan },
    { "plug",     cmd_plug },
    { "unplug",   cmd_unplug },
    { "auto",     cmd_auto },
    { "autoname", cmd_autoname },
    { "delay",    cmd_delay },
    { "color",    cmd_color },
    { "demo",     cmd_demo },
};

bool console_execute(const char *line)
{
    char work[CONSOLE_LINE_MAX + 1];
    char *argv[CONSOLE_MAX_ARGS];
    int argc = 0;
    char *p;

    if (line == NULL) {
        return true;
    }

    /* Work on a lower-cased copy so commands are case-insensitive and the
     * caller's string is never modified. */
    strncpy(work, line, CONSOLE_LINE_MAX);
    work[CONSOLE_LINE_MAX] = '\0';
    for (p = work; *p != '\0'; p++) {
        *p = (char)tolower((unsigned char)*p);
    }

    /* Split into words in place: each run of non-space characters becomes one
     * argv entry and the space after it is overwritten with a NUL. Extra
     * whitespace therefore costs nothing. */
    p = work;
    for (;;) {
        while (*p != '\0' && isspace((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (argc == CONSOLE_MAX_ARGS) {
            printf("  too many words on that line; type 'help' for the commands\n");
            return false;
        }
        argv[argc++] = p;
        while (*p != '\0' && !isspace((unsigned char)*p)) {
            p++;
        }
        if (*p != '\0') {
            *p++ = '\0';
        }
    }

    if (argc == 0) {
        return true;                    /* just Enter: a fresh prompt is enough */
    }
    for (size_t i = 0; i < sizeof COMMANDS / sizeof COMMANDS[0]; i++) {
        if (strcmp(argv[0], COMMANDS[i].name) == 0) {
            return COMMANDS[i].run(argc, argv);
        }
    }
    printf("  unknown command '%s': type 'help' to see what is available\n", argv[0]);
    return false;
}

/* ------------------------------------------------------------------------
 * Main-loop side
 * ------------------------------------------------------------------------ */

void console_init(void)
{
    g_line_len    = 0;
    g_line_buf[0] = '\0';
    g_last_was_cr = false;
    g_esc_state   = ESC_NONE;
    g_autoname    = false;
    g_need_prompt = true;
}

int console_feed_byte(int c)
{
    editor_t ed = { g_line_buf, CONSOLE_LINE_MAX, g_line_len };

    if (!editor_feed(&ed, c)) {
        g_line_len = ed.len;
        return -1;
    }
    g_line_len = 0;
    g_need_prompt = true;
    return console_execute(g_line_buf) ? 1 : 0;
}

void console_discard_line(void)
{
    g_line_len    = 0;
    g_line_buf[0] = '\0';
    g_last_was_cr = false;
    g_esc_state   = ESC_NONE;
}

void console_poll(void)
{
    int c;

    /* The prompt is printed here, not right after a command, so that it comes
     * AFTER any narration the command set in motion (plug -> link event ->
     * story, handled by the main loop between two polls). */
    if (g_need_prompt) {
        g_need_prompt = false;
        print_prompt();
    }

    while ((c = platform_getchar_nonblocking()) >= 0) {
        if (console_feed_byte(c) >= 0) {
            return;     /* one line per poll: let the main loop handle the events it caused */
        }
    }

    /* End of a script whose last line had no newline: run what we have. */
    if (platform_input_closed() && g_line_len > 0) {
        g_line_buf[g_line_len] = '\0';
        g_line_len = 0;
        g_need_prompt = true;
        printf("\n");
        console_execute(g_line_buf);
    }
}
