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
    AXP2101_VBUS_GOOD = 1 << 5,
    AXP2101_POWER_STATE_SHIFT = 5,
    AXP2101_CHARGING = 1,
    AXP2101_DISCHARGING = 2,
    AXP2101_BATTERY_PERCENT = 0xA4,
    AXP2101_INTEN2 = 0x41,
    AXP2101_INTSTS2 = 0x49,
    // PWR key short press. XPowersLib maps XPOWERS_AXP2101_PKEY_SHORT_IRQ to bit 3 of INTSTS2/INTEN2.
    AXP2101_PKEY_SHORT_IRQ = 1 << 3,
    AXP2101_TIMEOUT_MS = 20,
};

static const battery_status_t unknown = {
    .percent = BATTERY_UNKNOWN, .present = -1, .charging = -1, .vbus_good = -1,
};
static _Atomic(battery_status_t) latest = { .percent = BATTERY_UNKNOWN, .present = -1, .charging = -1, .vbus_good = -1 };
static _Atomic bool power_key_pressed;
static _Atomic bool refresh_requested;

// The PMIC latches the press until we clear it, so a 100 ms poll can't miss a click.
static void poll_power_key(i2c_master_dev_handle_t pmic)
{
    const uint8_t status_reg = AXP2101_INTSTS2;
    uint8_t status;
    if (i2c_master_transmit_receive(pmic, &status_reg, 1, &status, 1, AXP2101_TIMEOUT_MS) == ESP_OK &&
        (status & AXP2101_PKEY_SHORT_IRQ)) {
        // Writing 1 clears only this bit.
        const uint8_t clear[] = { AXP2101_INTSTS2, AXP2101_PKEY_SHORT_IRQ };
        i2c_master_transmit(pmic, clear, sizeof(clear), AXP2101_TIMEOUT_MS);
        atomic_store_explicit(&power_key_pressed, true, memory_order_relaxed);
    }
}

static void enable_power_key(i2c_master_dev_handle_t pmic)
{
    const uint8_t enable_reg = AXP2101_INTEN2;
    uint8_t enabled;
    if (i2c_master_transmit_receive(pmic, &enable_reg, 1, &enabled, 1, AXP2101_TIMEOUT_MS) != ESP_OK) {
        ESP_LOGW("voxorb_battery", "PWR key interrupt unavailable");
        return;
    }
    const uint8_t enable[] = { AXP2101_INTEN2, enabled | AXP2101_PKEY_SHORT_IRQ };
    if (i2c_master_transmit(pmic, enable, sizeof(enable), AXP2101_TIMEOUT_MS) != ESP_OK) {
        ESP_LOGW("voxorb_battery", "PWR key interrupt unavailable");
    }
}

static battery_status_t read_status(i2c_master_dev_handle_t pmic)
{
    const uint8_t status_reg = AXP2101_STATUS;
    const uint8_t percent_reg = AXP2101_BATTERY_PERCENT;
    uint8_t status[2];
    uint8_t percent;
    if (i2c_master_transmit_receive(pmic, &status_reg, 1, status, sizeof(status), AXP2101_TIMEOUT_MS) != ESP_OK) {
        return unknown;
    }
    battery_status_t sample = unknown;
    sample.present = (status[0] & AXP2101_BATTERY_PRESENT) != 0;
    sample.vbus_good = (status[0] & AXP2101_VBUS_GOOD) != 0;
    if (!sample.present) {
        sample.percent = BATTERY_ABSENT;
        sample.charging = 0;
        return sample;
    }
    const unsigned power_state = (status[1] >> AXP2101_POWER_STATE_SHIFT) & 3;
    if (power_state <= AXP2101_DISCHARGING) {
        sample.charging = power_state == AXP2101_CHARGING;
    }
    if (i2c_master_transmit_receive(pmic, &percent_reg, 1, &percent, 1, AXP2101_TIMEOUT_MS) == ESP_OK &&
        percent <= 100) {
        sample.percent = percent;
    }
    return sample;
}

static void poll_battery(void *arg)
{
    i2c_master_dev_handle_t pmic = arg;
    TickType_t last_poll = xTaskGetTickCount();
    for (unsigned tick = 0;; ++tick) {
        poll_power_key(pmic);
        if (tick % 10 == 0 || atomic_exchange_explicit(&refresh_requested, false, memory_order_relaxed)) {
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
        }
        vTaskDelayUntil(&last_poll, pdMS_TO_TICKS(100));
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
    enable_power_key(pmic);
    if (xTaskCreate(poll_battery, "battery", 3072, pmic, 2, NULL) != pdPASS) {
        i2c_master_bus_rm_device(pmic);
        ESP_LOGW("voxorb_battery", "Battery polling task failed to start");
    }
}

battery_status_t battery_status(void)
{
    return atomic_load_explicit(&latest, memory_order_relaxed);
}

void battery_request_refresh(void)
{
    atomic_store_explicit(&refresh_requested, true, memory_order_relaxed);
}

bool battery_power_key_pressed(void)
{
    return atomic_exchange_explicit(&power_key_pressed, false, memory_order_relaxed);
}
