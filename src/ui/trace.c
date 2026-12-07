/*
 * trace.c - the narration channel.
 *
 * Pacing: after each step we wait trace_delay_ms, but in ~5 ms slices rather
 * than one long sleep. A single long sleep would freeze the whole program: no
 * LED blinking, no typed characters read. Between slices we call the idle hook
 * so the main loop's housekeeping keeps running.
 */

#include "trace.h"

#include "config.h"
#include "platform.h"

#include <stdarg.h>
#include <stdio.h>

#define TRACE_LINE_MAX   384   /* fixed buffer instead of the heap */
#define TRACE_SLICE_MS   5

static bool     g_enabled  = true;
static bool     g_color    = true;
static uint32_t g_delay_ms = TRACE_DEFAULT_DELAY_MS;
static void   (*g_idle_hook)(void) = NULL;

/* Tag text and ANSI colour for each layer, indexed by trace_layer_t. */
static const char *const TAGS[] = {
    "SYS ", "PHY ", "DEV ", "HOST", "L2  ", "L3  "
};
static const char *const COLORS[] = {
    "\x1b[37m",   /* SYS  white   */
    "\x1b[33m",   /* PHY  yellow  */
    "\x1b[35m",   /* DEV  magenta */
    "\x1b[32m",   /* HOST green   */
    "\x1b[36m",   /* L2   cyan    */
    "\x1b[34m"    /* L3   blue    */
};
#define COLOR_RESET "\x1b[0m"

void trace_set_enabled(bool on)          { g_enabled = on; }
void trace_set_delay_ms(uint32_t ms)     { g_delay_ms = ms; }
uint32_t trace_get_delay_ms(void)        { return g_delay_ms; }
void trace_set_color(bool on)            { g_color = on; }
void trace_set_idle_hook(void (*hook)(void)) { g_idle_hook = hook; }

/* Sleeps for g_delay_ms in small slices, running the idle hook each time. */
static void pace(void)
{
    uint32_t left = g_delay_ms;
    while (left > 0) {
        uint32_t slice = left < TRACE_SLICE_MS ? left : TRACE_SLICE_MS;
        platform_sleep_ms(slice);
        left -= slice;
        if (g_idle_hook != NULL) {
            g_idle_hook();
        }
    }
}

void trace_banner(const char *fmt, ...)
{
    char buf[TRACE_LINE_MAX];
    va_list ap;

    if (!g_enabled) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    printf("\n=== %s ===\n", buf);
}

void trace_step(trace_layer_t layer, const char *fmt, ...)
{
    char buf[TRACE_LINE_MAX];
    va_list ap;

    if (!g_enabled) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);

    if ((unsigned)layer > (unsigned)TRACE_L3) {
        layer = TRACE_SYS;   /* defensive: never index out of the tables */
    }
    if (g_color) {
        printf("%s[%s]" COLOR_RESET " %s\n", COLORS[layer], TAGS[layer], buf);
    } else {
        printf("[%s] %s\n", TAGS[layer], buf);
    }
    pace();
}

void trace_detail(const char *fmt, ...)
{
    char buf[TRACE_LINE_MAX];
    va_list ap;

    if (!g_enabled) return;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    /* 7 spaces = width of "[L2  ] " so detail lines align under the text. */
    printf("       %s\n", buf);
}
