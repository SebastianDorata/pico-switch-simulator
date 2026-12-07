#ifndef PLATFORM_H
#define PLATFORM_H

/*
 * platform.h - the few operating-environment services the rest of the code
 * needs: time, sleeping, and console input.
 *
 * Layer of the network: none. This is what lets the same logic run on the
 * Pico (platform_pico.c) and on macOS (platform_host.c).
 */

#include <stdbool.h>
#include <stdint.h>

/* Pico: stdio_init_all, then block until a USB terminal is connected (plus a
 * short settle delay) so the first lines are not lost. Host: make stdout
 * unbuffered so piped output interleaves correctly. Call once at start. */
void     platform_init(void);

/* Milliseconds since start (monotonic; wraps after ~49 days, so compare with
 * unsigned subtraction). */
uint32_t platform_millis(void);

/* Sleeps for ms milliseconds. ms == 0 returns immediately. */
void     platform_sleep_ms(uint32_t ms);

/* Next input byte (0..255) or -1 when nothing is waiting. Never blocks. */
int      platform_getchar_nonblocking(void);

/* Host: true once stdin reached end-of-file (scripted runs). Pico: always
 * false. */
bool     platform_input_closed(void);

/* True when the console must echo typed characters itself. Pico: true (a USB
 * serial terminal sends keystrokes but does not draw them). Host: true only
 * when stdin is NOT a terminal (a piped script), so a captured session shows
 * the commands next to their output; a real Mac terminal already echoes. */
bool     platform_needs_echo(void);

/* True while a terminal is attached to the console. Pico: reflects whether a
 * program (screen, minicom, ...) has the USB serial port open; the SDK's
 * stdio_usb_connected() reports the CDC "DTR" control line, which a host sets
 * when it opens the port and clears when it closes it (see platform_pico.c).
 * Host: always true (stdin/stdout are always there). */
bool     platform_terminal_connected(void);

#endif /* PLATFORM_H */
