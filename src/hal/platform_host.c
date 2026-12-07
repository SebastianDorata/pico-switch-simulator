/*
 * platform_host.c - platform services for the native (macOS/Linux) build.
 */

#define _POSIX_C_SOURCE 200809L

#include "platform.h"

#include <poll.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static bool g_input_closed = false;

void platform_init(void)
{
    /* Unbuffered stdout: when output is piped (scripted runs, tests) stdio
     * would otherwise buffer in blocks and interleave badly with stderr. */
    setvbuf(stdout, NULL, _IONBF, 0);
}

uint32_t platform_millis(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    /* Truncate to 32 bits on purpose: same wrap-around behaviour as the Pico. */
    return (uint32_t)((uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u);
}

void platform_sleep_ms(uint32_t ms)
{
    struct timespec ts;
    if (ms == 0) return;
    ts.tv_sec  = (time_t)(ms / 1000u);
    ts.tv_nsec = (long)(ms % 1000u) * 1000000L;
    nanosleep(&ts, NULL);
}

int platform_getchar_nonblocking(void)
{
    struct pollfd pfd;
    unsigned char c;

    if (g_input_closed) return -1;

    pfd.fd = STDIN_FILENO;
    pfd.events = POLLIN;
    pfd.revents = 0;
    /* Timeout 0 = just ask "is anything there right now?". */
    if (poll(&pfd, 1, 0) <= 0) return -1;

    /* POLLHUP without POLLIN, or read() == 0, both mean EOF. */
    ssize_t n = read(STDIN_FILENO, &c, 1);
    if (n == 1) return (int)c;
    if (n == 0) g_input_closed = true;
    return -1;
}

bool platform_input_closed(void)
{
    return g_input_closed;
}

bool platform_needs_echo(void)
{
    /* In a terminal the tty driver already echoes keystrokes (and handles
     * backspace) before we ever see them. With piped input nobody echoes, so
     * we do it, which makes a scripted run read like a typed session. */
    return !isatty(STDIN_FILENO);
}

bool platform_terminal_connected(void)
{
    return true;    /* a Mac terminal or a pipe is always there */
}
