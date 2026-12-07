#ifndef CONSOLE_H
#define CONSOLE_H

/*
 * console.h - the interactive command line on the serial terminal.
 *
 * Layer of the network: none (user interface). Reads characters through
 * platform_getchar_nonblocking, edits a line (echo, backspace), and on Enter
 * runs a command: help, ports, plug/unplug/auto <port>, ping <src port> <dst port
 * or ip>, vlan <port> <id>, mac, arp, hosts, routes, vlans, show, adc, demo,
 * autoname on|off, delay <ms>, color on|off. Commands call into netsim / mac_table /
 * vlan / router / trace; the exact command set is defined by the console
 * implementation and shown by "help".
 *
 * Also provides a blocking line prompt used by the device identity step
 * (manufacturer / product with a bracketed default and a timeout).
 */

#include "port_hal.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Room for the text produced by console_volts ("3.30 V" plus a NUL). */
#define CONSOLE_VOLTS_LEN 12

/* Resets the line buffer and autoname (default off), prints the prompt. */
void console_init(void);

/* Non-blocking: consumes whatever input is waiting; when a full line has
 * arrived, executes it. Call from the main loop. */
void console_poll(void);

/* Prints prompt, then reads a line into buf (len bytes incl. NUL), echoing
 * and handling backspace. While waiting it keeps calling the idle hook (and
 * sleeping briefly) so LEDs keep working. Returns true when a line was
 * entered (buf may be "" if the user just pressed Enter). Returns false on
 * timeout_ms elapsing or input EOF, with buf set to "". timeout_ms == 0 means
 * wait forever (until EOF). */
bool console_read_line(const char *prompt, char *buf, size_t len,
                       uint32_t timeout_ms);

/* Hook run while console_read_line waits (the main loop's housekeeping:
 * port_hal_task, event handling is NOT done in it). May be NULL. */
void console_set_idle_hook(void (*hook)(void));

/* True when "autoname on": identity prompts are skipped and presets used. */
bool console_autoname(void);

/* Runs ONE command line (the same code Enter runs) and returns true if it was
 * a valid command or an empty line; false for an unknown command, wrong
 * arguments or an out-of-range number (a one-line usage message has been
 * printed). Exists so commands can be unit-tested without stdin. */
bool console_execute(const char *line);

/* Registers the function that handles one port event (link up / link down).
 * The main loop uses it for events from port_hal_poll; "demo" uses the same
 * function, so the plug-in story lives in exactly one place and console.c
 * never has to know about main.c. May be NULL (events are then dropped). */
void console_set_event_handler(void (*handler)(const port_event_t *ev));

/* Asks for the prompt to be shown again. Printing is deferred to the next
 * console_poll so it appears AFTER any narration that is still running. */
void console_reprompt(void);

/* Formats an ADC reading as volts ("1.87 V") using integer math only (no
 * floating point printf needed on the MCU). 12-bit reading, 3.3 V reference.
 * Returns out. */
const char *console_volts(uint16_t raw, char out[CONSOLE_VOLTS_LEN]);

/* Feeds ONE received byte to the main line editor, exactly as console_poll
 * does for every byte it reads (so tests can type without stdin). Returns -1
 * if no line was completed, otherwise the result of running the completed
 * line: 1 = valid command or empty line, 0 = unknown/invalid command. */
int console_feed_byte(int c);

/* Throws away a half-typed line and any half-received escape sequence. Used
 * when a new terminal connects so it does not inherit the previous one's
 * leftovers. Does not print anything. */
void console_discard_line(void);

#endif /* CONSOLE_H */
