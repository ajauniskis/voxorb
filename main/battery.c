#include "battery.h"

#include <stdatomic.h>

#include "bsp/esp-bsp.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// From the Waveshare 1.75C 01_AXP2101 example referenced in docs/hardware-baseline.md.
enum {
    AXP2101_ADDRESS = 0x34,
    AXP2101_STATUS = 0x00,
    AXP2101_BATTERY_PRESENT = 1 << 3,
    AXP2101_POWER_STATE_SHIFT = 5,
    AXP2101_CHARGING = 1,
    AXP2101_DISCHARGING = 2,
    AXP2101_BATTERY_PERCENT = 0xA4,
    AXP2101_TIMEOUT_MS = 20,
};

static _Atomic(battery_status_t) latest = { .percent = BATTERY_UNKNOWN };

static battery_status_t read_status(i2c_master_dev_handle_t pmic)
{
    const uint8_t status_reg = AXP2101_STATUS;
    const uint8_t percent_reg = AXP2101_BATTERY_PERCENT;
    uint8_t status[2];
    uint8_t percent;
    if (i2c_master_transmit_receive(pmic, &status_reg, 1, status, sizeof(status), AXP2101_TIMEOUT_MS) != ESP_OK) {
        return (battery_status_t){ .percent = BATTERY_UNKNOWN };
    }
    if (!(status[0] & AXP2101_BATTERY_PRESENT)) {
        return (battery_status_t){ .percent = BATTERY_ABSENT };
    }
    const unsigned power_state = status[1] >> AXP2101_POWER_STATE_SHIFT;
    if (power_state > AXP2101_DISCHARGING ||
        i2c_master_transmit_receive(pmic, &percent_reg, 1, &percent, 1, AXP2101_TIMEOUT_MS) != ESP_OK ||
        percent > 100) {
        return (battery_status_t){ .percent = BATTERY_UNKNOWN };
    }
    return (battery_status_t){ .percent = percent, .charging = power_state == AXP2101_CHARGING };
}

static void poll_battery(void *arg)
{
    i2c_master_dev_handle_t pmic = arg;
    TickType_t last_poll = xTaskGetTickCount();
    for (;;) {
        const battery_status_t status = read_status(pmic);
#if CONFIG_VOXORB_USB_CDC_LOG
        const battery_status_t previous = battery_status();
        if (status.percent != previous.percent || status.charging != previous.charging) {
            if (status.percent >= 0) {
                ESP_LOGI("voxorb_battery", "AXP2101 charge=%d%% charging=%s",
                         status.percent, status.charging ? "yes" : "no");
            } else {
                ESP_LOGI("voxorb_battery", "AXP2101 battery %s",
                         status.percent == BATTERY_ABSENT ? "absent" : "unavailable");
            }
        }
#endif
        atomic_store_explicit(&latest, status, memory_order_relaxed);
        vTaskDelayUntil(&last_poll, pdMS_TO_TICKS(1000));
    }
}

void battery_start(void)
{
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = AXP2101_ADDRESS,
        .scl_speed_hz = 100000,
    };
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    i2c_master_dev_handle_t pmic;
    if (!bus || i2c_master_bus_add_device(bus, &config, &pmic) != ESP_OK) {
        ESP_LOGW("voxorb_battery", "Battery telemetry unavailable");
        return;
    }
    if (xTaskCreate(poll_battery, "battery", 3072, pmic, 2, NULL) != pdPASS) {
        i2c_master_bus_rm_device(pmic);
        ESP_LOGW("voxorb_battery", "Battery polling task failed to start");
    }
}

battery_status_t battery_status(void)
{
    return atomic_load_explicit(&latest, memory_order_relaxed);
}
