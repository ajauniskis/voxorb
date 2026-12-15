#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "tusb.h"
#include "../battery.h"
#include "../ui.h"

#define FRAME_START "\0VOXORB1 "
#define SCREEN_END "\0VOXORB1 END\n"

static vprintf_like_t s_uart_vprintf;
static SemaphoreHandle_t s_tx_lock;

// UART keeps every line. CDC drops lines during a reply or when its FIFO is full.
static int usb_log_vprintf(const char *fmt, va_list args)
{
    va_list usb_args;
    va_copy(usb_args, args);
    const int n = s_uart_vprintf(fmt, args);

    if (tud_cdc_connected() && xSemaphoreTake(s_tx_lock, 0) == pdTRUE) {
        char line[160];
        const int usb_n = vsnprintf(line, sizeof(line), fmt, usb_args);
        if (usb_n > 0) {
            const size_t len = (size_t)usb_n < sizeof(line) ? (size_t)usb_n : sizeof(line) - 1;
            tud_cdc_write(line, len);
            tud_cdc_write_flush();
        }
        xSemaphoreGive(s_tx_lock);
    }
    va_end(usb_args);
    return n;
}

static bool send_bytes(const void *data, size_t length)
{
    const uint8_t *next = data;
    TickType_t last_write = xTaskGetTickCount();

    while (length && tud_cdc_connected()) {
        const size_t available = tud_cdc_write_available();
        const size_t count = available ? tud_cdc_write(next, TU_MIN(length, available)) : 0;
        if (count) {
            next += count;
            length -= count;
            last_write = xTaskGetTickCount();
        } else {
            if (xTaskGetTickCount() - last_write >= pdMS_TO_TICKS(1000)) {
                break;
            }
            vTaskDelay(1);
        }
        tud_cdc_write_flush();
    }
    return length == 0;
}

static bool send_screen(void)
{
    lv_draw_buf_t image;
    if (!ui_debug_snapshot(&image)) {
        static const char error[] = FRAME_START "ERROR display unavailable\n";
        return send_bytes(error, sizeof(error) - 1);
    }

    char header[64] = FRAME_START;
    const size_t prefix = sizeof(FRAME_START) - 1;
    const size_t row_bytes = image.header.w * 2;
    const int n = snprintf(header + prefix, sizeof(header) - prefix, "SCREEN %u %u %u\n",
                           (unsigned)image.header.w, (unsigned)image.header.h,
                           (unsigned)(row_bytes * image.header.h));
    bool ok = n > 0 && (size_t)n < sizeof(header) - prefix && send_bytes(header, prefix + n);
    for (unsigned y = 0; ok && y < image.header.h; ++y) {
        ok = send_bytes(image.data + y * image.header.stride, row_bytes);
    }
    free(image.data);
    return ok && send_bytes(SCREEN_END, sizeof(SCREEN_END) - 1);
}

static bool run_command(const char *command)
{
    if (strcmp(command, "screen") == 0) {
        return send_screen();
    }

    if (strcmp(command, "battery") == 0) {
        const battery_status_t status = battery_status();
        if (status.percent == BATTERY_UNKNOWN) {
            static const char unavailable[] = FRAME_START "BATTERY unavailable\n";
            return send_bytes(unavailable, sizeof(unavailable) - 1);
        }
        if (status.percent == BATTERY_ABSENT) {
            static const char absent[] = FRAME_START "BATTERY absent\n";
            return send_bytes(absent, sizeof(absent) - 1);
        }

        char reply[40] = FRAME_START;
        const size_t prefix = sizeof(FRAME_START) - 1;
        const int n = snprintf(reply + prefix, sizeof(reply) - prefix, "BATTERY %d %s\n",
                               status.percent, status.charging ? "charging" : "idle");
        return n > 0 && (size_t)n < sizeof(reply) - prefix && send_bytes(reply, prefix + n);
    }

    if (strcmp(command, "power") == 0) {
        if (ui_debug_power_press()) {
            static const char ok[] = FRAME_START "OK\n";
            return send_bytes(ok, sizeof(ok) - 1);
        }
        static const char error[] = FRAME_START "ERROR display unavailable\n";
        return send_bytes(error, sizeof(error) - 1);
    }

    char x[4], y[4], space[2], extra;
    if (strncmp(command, "tap ", 4) == 0 &&
        sscanf(command + 4, "%3[0-9]%1[ ]%3[0-9]%c", x, space, y, &extra) == 3) {
        if (ui_debug_tap(atoi(x), atoi(y))) {
            static const char ok[] = FRAME_START "OK\n";
            return send_bytes(ok, sizeof(ok) - 1);
        }
        static const char error[] = FRAME_START "ERROR invalid coordinates or display unavailable\n";
        return send_bytes(error, sizeof(error) - 1);
    }

    static const char error[] = FRAME_START "ERROR unknown command\n";
    return send_bytes(error, sizeof(error) - 1);
}

static void usb_debug_task(void *arg)
{
    (void)arg;
    char command[32];
    size_t length = sizeof(command);

    for (;;) {
        if (!tud_cdc_connected()) {
            length = sizeof(command);
        } else {
            uint8_t input[32];
            const uint32_t count = tud_cdc_read(input, sizeof(input));
            for (uint32_t i = 0; i < count; ++i) {
                const uint8_t c = input[i];
                if (c == '\0') {
                    // Start a new request even if the previous client disconnected mid-command.
                    length = 0;
                } else if (length < sizeof(command)) {
                    if (c == '\n') {
                        command[length] = '\0';
                        xSemaphoreTake(s_tx_lock, portMAX_DELAY);
                        if (!run_command(command)) {
                            tud_cdc_write_clear();
                        }
                        xSemaphoreGive(s_tx_lock);
                        length = sizeof(command);
                    } else if (c >= ' ' && c <= '~' && length < sizeof(command) - 1) {
                        command[length++] = c;
                    } else {
                        length = sizeof(command);
                    }
                }
            }
        }
        vTaskDelay(1);
    }
}

void usb_debug_start(void)
{
    // Snapshot renders LVGL widgets on this task, with the same stack budget as the BSP renderer.
    if (s_tx_lock && xTaskCreate(usb_debug_task, "usb_debug", 8 * 1024, NULL, 2, NULL) != pdPASS) {
        ESP_LOGE("usb_debug", "Failed to start CDC command task");
    }
}

void usb_log_start(void)
{
    s_tx_lock = xSemaphoreCreateMutex();
    if (s_tx_lock) {
        s_uart_vprintf = esp_log_set_vprintf(usb_log_vprintf);
    }
}
