/*
 * platform_pico.c - platform services for the Raspberry Pi Pico 2 build.
 */

#include "platform.h"

#include "pico/stdlib.h"
#include "pico/stdio_usb.h"

void platform_init(void)
{
    stdio_init_all();

    /* USB serial only exists once a terminal program opens the port. Printing
     * before that loses the text, so wait (polling every 50 ms), then give the
     * host a moment to settle so the first lines of the banner arrive. */
    while (!stdio_usb_connected()) {
        sleep_ms(50);
    }
    sleep_ms(500);
}

uint32_t platform_millis(void)
{
    return to_ms_since_boot(get_absolute_time());
}

void platform_sleep_ms(uint32_t ms)
{
    if (ms == 0) return;
    sleep_ms(ms);
}

int platform_getchar_nonblocking(void)
{
    int c = getchar_timeout_us(0);        /* 0 us = do not wait */
    return (c == PICO_ERROR_TIMEOUT || c < 0) ? -1 : c;
}

bool platform_input_closed(void)
{
    return false;   /* a USB terminal never reaches "end of file" */
}

bool platform_needs_echo(void)
{
    return true;    /* the serial terminal does not echo what you type */
}

bool platform_terminal_connected(void)
{
    /* stdio_usb_connected() (pico-sdk, pico_stdio_usb/stdio_usb.c) returns
     * tud_cdc_connected(), i.e. the CDC DTR line ("data terminal ready").
     * A host sets DTR when a program OPENS the serial port and drops it when
     * the program closes the port. So this means "a program has the port
     * open", not merely "the USB cable is plugged in". (Only if the SDK option
     * PICO_STDIO_USB_CONNECTION_WITHOUT_DTR is set does it fall back to
     * tud_ready(), "enumerated by the host"; this project does not set it.) */
    return stdio_usb_connected();
}
