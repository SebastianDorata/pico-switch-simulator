#ifndef TRACE_H
#define TRACE_H

/*
 * trace.h - the narration channel. Everything the simulator "says" about what
 * the network is doing goes through here, never straight to printf, so output
 * can be coloured per layer, paced for reading, or silenced in tests.
 *
 * Layer of the network: none (presentation).
 *
 * Output format:
 *   trace_banner:  a blank line, then "=== text ===" style heading.
 *   trace_step:    "[L2  ] text\n" - tag padded to 4 chars, in square
 *                  brackets, one tag per layer: SYS, PHY, DEV, HOST, L2, L3.
 *                  Then the pacing delay.
 *   trace_detail:  "       text\n" - indented to line up under the text of a
 *                  step, no tag, no delay.
 * When colour is on, the "[TAG ]" prefix is wrapped in an ANSI colour specific
 * to the layer and reset afterwards. When tracing is disabled nothing is
 * printed and nothing sleeps. A trailing '\n' is added by the functions; do
 * not put one in fmt. Formatted output is limited to a few hundred characters
 * per call (it uses a fixed buffer, no heap).
 *
 * The pacing delay is spent in small slices (about 5 ms) via
 * platform_sleep_ms; between slices the idle hook runs so LEDs keep blinking
 * and input keeps being read while the narration is paced.
 */

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    TRACE_SYS,
    TRACE_PHY,
    TRACE_DEV,
    TRACE_HOST,
    TRACE_L2,
    TRACE_L3
} trace_layer_t;

/* Section heading. printf-style. No delay. */
void trace_banner(const char *fmt, ...);

/* One narrated step for a layer, followed by the pacing delay. printf-style. */
void trace_step(trace_layer_t layer, const char *fmt, ...);

/* Indented continuation line for the previous step. No delay. */
void trace_detail(const char *fmt, ...);

/* Master switch (default on). Off: print nothing, never sleep. */
void trace_set_enabled(bool on);

/* Pacing delay after each trace_step in ms (default TRACE_DEFAULT_DELAY_MS;
 * 0 = no sleeping). */
void trace_set_delay_ms(uint32_t ms);
uint32_t trace_get_delay_ms(void);

/* ANSI colour per layer (default on). */
void trace_set_color(bool on);

/* Function called once per sleep slice while pacing (may be NULL). */
void trace_set_idle_hook(void (*hook)(void));

#endif /* TRACE_H */
