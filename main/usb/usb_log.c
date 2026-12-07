#include <stdarg.h>
#include <stdio.h>

#include "esp_log.h"
#include "tusb.h"

static vprintf_like_t s_uart_vprintf;

// Keep the UART0 output that esp_log already had, and also send each line to the CDC port while a host
// has it open. tud_cdc_write() drops what does not fit, so logging never blocks the USB audio task.
// Lines longer than the buffer are truncated.
static int usb_log_vprintf(const char *fmt, va_list args)
{
    va_list usb_args;
    va_copy(usb_args, args);
    const int n = s_uart_vprintf(fmt, args);

    char line[160];
    const int usb_n = vsnprintf(line, sizeof(line), fmt, usb_args);
    va_end(usb_args);
    if (usb_n > 0 && tud_cdc_connected()) {
        const size_t len = (size_t)usb_n < sizeof(line) ? (size_t)usb_n : sizeof(line) - 1;
        tud_cdc_write(line, len);
        tud_cdc_write_flush();
    }
    return n;
}

void usb_log_start(void)
{
    s_uart_vprintf = esp_log_set_vprintf(usb_log_vprintf);
}
