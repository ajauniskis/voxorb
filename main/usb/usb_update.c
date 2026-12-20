#include "usb_update.h"

#include "usb_host.h"
#include "usb_upload_esp.h"

#include <assert.h>
#include <stdatomic.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tusb.h"

#define MAX_CHUNK 4096
#define UPLOAD_TIMEOUT_MS 5000
#define STARTUP_TIMEOUT_MS 15000

// On-wire integers are little-endian. Requests and replies start with this header.
typedef struct __attribute__((packed)) {
    uint8_t command;
    uint8_t result;
    uint16_t size;
} header_t;

typedef struct __attribute__((packed)) {
    uint8_t protocol;
    uint8_t requires_signature;
    uint8_t running_slot;
    uint8_t running_state;
    uint8_t other_state;
    uint8_t reserved[3];
    uint32_t slot_size;
    uint32_t boot_id;
    char version[32];
    uint8_t running_sha[32];
    uint8_t other_sha[32];
} status_t;

static_assert(sizeof(header_t) == 4, "update header wire size");
static_assert(sizeof(status_t) == 112, "update status wire size");

static const char *TAG = "usb_update";
const char __attribute__((section(".rodata_custom_desc"))) voxorb_ota_compatibility[8] = "VOXOTA01";
static uint32_t boot_id;
static TaskHandle_t boot_check_task;
static uint8_t request_payload[MAX_CHUNK];
#if CONFIG_VOXORB_USB_CDC_LOG
enum { USB_IDLE, USB_UPDATING, USB_RESTARTING };
static atomic_uint usb_operation;
#endif

static uint8_t ota_state(const esp_partition_t *partition)
{
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(partition, &state) == ESP_OK ? (uint8_t)state : UINT8_MAX;
}

#if CONFIG_VOXORB_USB_CDC_LOG
uint32_t usb_update_boot_id(void)
{
    return boot_id;
}

bool usb_update_reserve_restart(void)
{
    if (ota_state(esp_ota_get_running_partition()) == ESP_OTA_IMG_PENDING_VERIFY) {
        return false;
    }
    unsigned expected = USB_IDLE;
    return atomic_compare_exchange_strong(&usb_operation, &expected, USB_RESTARTING);
}
#else
static
#endif
void usb_restart_after_disconnect(void)
{
    // ESP32-S3 software restart leaves USB-OTG active. Give the host time to see the detach.
    if (tud_inited()) {
        tud_disconnect();
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    esp_restart();
}

static void check_pending_boot(void *arg)
{
    (void)arg;
    if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(STARTUP_TIMEOUT_MS)) &&
        esp_ota_mark_app_valid_cancel_rollback() == ESP_OK) {
        ESP_LOGI(TAG, "USB and microphone initialized. OTA app confirmed.");
        vTaskDelete(NULL);
        return;
    }
    // A restart makes the bootloader abandon a still-pending image, even if marking it invalid failed.
    ESP_LOGE(TAG, "OTA startup did not complete. Restarting to roll back.");
    usb_restart_after_disconnect();
}

void usb_update_startup_complete(void)
{
    if (boot_check_task) {
        // Only app_main sends the notification. The task cannot exit until this call or the timeout.
        xTaskNotifyGive(boot_check_task);
    }
}

static void send_reply(uint8_t command, uint8_t result, const void *payload, uint16_t size)
{
    header_t reply = {.command = command, .result = result, .size = size};
    if (tud_vendor_write_available() >= sizeof(reply) + size) {
        tud_vendor_write(&reply, sizeof(reply));
        if (size) {
            tud_vendor_write(payload, size);
        }
        tud_vendor_write_flush();
    }
}

static void send_status(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *other = esp_ota_get_next_update_partition(running);
    const esp_app_desc_t *app = esp_app_get_description();
    status_t status = {
        .protocol = 1,
#if CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT
        .requires_signature = 1,
#endif
        .running_slot = running->subtype - ESP_PARTITION_SUBTYPE_APP_OTA_0,
        .running_state = ota_state(running),
        .other_state = ota_state(other),
        .slot_size = other && other != running ? other->size : 0,
        .boot_id = boot_id,
    };
    memcpy(status.version, app->version, sizeof(status.version));
    memcpy(status.running_sha, app->app_elf_sha256, sizeof(status.running_sha));

    esp_app_desc_t other_app;
    if (other && esp_ota_get_partition_description(other, &other_app) == ESP_OK) {
        memcpy(status.other_sha, other_app.app_elf_sha256, sizeof(status.other_sha));
    }
    send_reply(USB_UPDATE_STATUS, USB_UPDATE_OK, &status, sizeof(status));
}

static void reset_upload(usb_upload_t *upload, const usb_upload_flash_t *flash)
{
    usb_upload_reset(upload, flash);
#if CONFIG_VOXORB_USB_CDC_LOG
    unsigned expected = USB_UPDATING;
    atomic_compare_exchange_strong(&usb_operation, &expected, USB_IDLE);
#endif
}

static void update_task(void *arg)
{
    (void)arg;
    usb_upload_t upload = {0};
    const usb_upload_flash_t flash = usb_upload_esp_flash(request_payload);
    header_t request;
    size_t header_size = 0, payload_size = 0;
    usb_upload_session_t session = {.last_data_tick = xTaskGetTickCount()};

    for (;;) {
        unsigned current_epoch = usb_host_epoch();
        if (usb_upload_session_poll(&session, usb_host_mounted(), current_epoch,
                                    xTaskGetTickCount(), pdMS_TO_TICKS(UPLOAD_TIMEOUT_MS))) {
            reset_upload(&upload, &flash);
            header_size = payload_size = 0;
        }

        if (!usb_host_mounted() || !tud_vendor_available()) {
            vTaskDelay(1);
            continue;
        }

        size_t received = 0;
        if (header_size < sizeof(request)) {
            received = tud_vendor_read((uint8_t *)&request + header_size, sizeof(request) - header_size);
            header_size += received;
        }
        usb_upload_session_received(&session, received, xTaskGetTickCount());
        if (header_size < sizeof(request)) {
            if (!received) {
                vTaskDelay(1);
            }
            continue;
        }
        if (request.result || request.size > MAX_CHUNK) {
            tud_vendor_read_flush();
            reset_upload(&upload, &flash);
            send_reply(request.command, USB_UPDATE_BAD_REQUEST, NULL, 0);
        } else {
            if (payload_size < request.size) {
                received = tud_vendor_read(request_payload + payload_size, request.size - payload_size);
                payload_size += received;
                usb_upload_session_received(&session, received, xTaskGetTickCount());
            }
            if (payload_size < request.size) {
                if (!received) {
                    vTaskDelay(1);
                }
                continue;
            }
            if (!usb_host_mounted() || session.epoch != usb_host_epoch()) {
                continue;
            }
            if (request.command == USB_UPDATE_STATUS && request.size == 0) {
                send_status();
            } else {
#if CONFIG_VOXORB_USB_CDC_LOG
                unsigned expected = USB_IDLE;
                if (!atomic_compare_exchange_strong(&usb_operation, &expected, USB_UPDATING) &&
                    expected == USB_RESTARTING) {
                    send_reply(request.command, USB_UPDATE_NOT_READY, NULL, 0);
                    header_size = payload_size = 0;
                    continue;
                }
#endif
                usb_update_result_t result = usb_upload_execute(&upload, &flash, request.command,
                                                                request_payload, request.size);
                if (result != USB_UPDATE_OK) {
                    reset_upload(&upload, &flash);
                }
                send_reply(request.command, result, NULL, 0);
                if (request.command == USB_UPDATE_ACTIVATE && result == USB_UPDATE_OK) {
                    vTaskDelay(pdMS_TO_TICKS(250));
                    usb_restart_after_disconnect();
                }
            }
        }
        header_size = payload_size = 0;
    }
}

void usb_update_start(void)
{
    boot_id = esp_random();
    if (ota_state(esp_ota_get_running_partition()) == ESP_OTA_IMG_PENDING_VERIFY &&
        xTaskCreate(check_pending_boot, "ota_boot", 4096, NULL, 6, &boot_check_task) != pdPASS) {
        ESP_LOGE(TAG, "Cannot start OTA startup check");
        usb_restart_after_disconnect();
    }

    // Flash work runs outside TinyUSB and ahead of the capture task. Audio serves silence on underrun.
    if (xTaskCreate(update_task, "usb_update", 8192, NULL, 6, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Cannot start USB updater");
        if (boot_check_task) {
            usb_restart_after_disconnect();
        }
    }
}
