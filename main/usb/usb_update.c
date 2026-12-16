#include "usb_update.h"

#include <assert.h>
#include <stdatomic.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "tusb.h"
#include "esp32s3/rom/secure_boot.h"

#define MAX_CHUNK 4096
#define UPLOAD_TIMEOUT_MS 5000
#define STARTUP_TIMEOUT_MS 15000
#define SIGNATURE_SECTOR 4096

// On-wire integers are little-endian. Requests and replies start with this header.
typedef struct __attribute__((packed)) {
    uint8_t command;
    uint8_t result;
    uint16_t size;
} header_t;

enum {
    CMD_STATUS = 1,
    CMD_BEGIN,
    CMD_WRITE,
    CMD_FINISH,
    CMD_ACTIVATE,
};

enum {
    RESULT_OK,
    RESULT_BAD_REQUEST,
    RESULT_BAD_SIZE,
    RESULT_FLASH_ERROR,
    RESULT_BAD_IMAGE,
    RESULT_NOT_READY,
};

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

typedef struct {
    const esp_partition_t *target;
    esp_ota_handle_t handle;
    size_t expected;
    size_t received;
    bool validated;
} upload_t;

static_assert(sizeof(header_t) == 4, "update header wire size");
static_assert(sizeof(status_t) == 112, "update status wire size");

static const char *TAG = "usb_update";
const char __attribute__((section(".rodata_custom_desc"))) voxorb_ota_compatibility[8] = "VOXOTA01";
static atomic_uint bus_epoch;
static uint32_t boot_id;
static TaskHandle_t boot_check_task;
static uint8_t request_payload[MAX_CHUNK];
#if CONFIG_VOXORB_USB_CDC_LOG
enum { USB_IDLE, USB_UPDATING, USB_RESTARTING };
static atomic_uint usb_operation;
#endif

void usb_update_bus_changed(void)
{
    atomic_fetch_add_explicit(&bus_epoch, 1, memory_order_relaxed);
}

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
    send_reply(CMD_STATUS, RESULT_OK, &status, sizeof(status));
}

static void reset_upload(upload_t *upload)
{
    if (upload->handle) {
        esp_ota_abort(upload->handle);
    }
    *upload = (upload_t){0};
#if CONFIG_VOXORB_USB_CDC_LOG
    unsigned expected = USB_UPDATING;
    atomic_compare_exchange_strong(&usb_operation, &expected, USB_IDLE);
#endif
}

static uint8_t begin_upload(upload_t *upload, const uint8_t *payload, uint16_t size)
{
    if (upload->handle) {
        esp_ota_abort(upload->handle);
    }
    *upload = (upload_t){0};
    if (size != sizeof(uint32_t)) {
        return RESULT_BAD_REQUEST;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *target = esp_ota_get_next_update_partition(running);
    if (!target || target == running || ota_state(running) == ESP_OTA_IMG_PENDING_VERIFY) {
        return RESULT_NOT_READY;
    }

    uint32_t expected;
    memcpy(&expected, payload, sizeof(expected));
    if (expected < sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t) ||
        expected > target->size) {
        return RESULT_BAD_SIZE;
    }

    esp_err_t error = esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &upload->handle);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot begin OTA: %s", esp_err_to_name(error));
        return RESULT_FLASH_ERROR;
    }
    upload->target = target;
    upload->expected = expected;
    return RESULT_OK;
}

static uint8_t write_chunk(upload_t *upload, const uint8_t *payload, uint16_t size)
{
    if (!upload->handle || size == 0 || size > upload->expected - upload->received) {
        return RESULT_BAD_SIZE;
    }

    esp_err_t error = esp_ota_write(upload->handle, payload, size);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot write OTA: %s", esp_err_to_name(error));
        return error == ESP_ERR_OTA_VALIDATE_FAILED ? RESULT_BAD_IMAGE : RESULT_FLASH_ERROR;
    }
    upload->received += size;
    return RESULT_OK;
}

static bool uploaded_extent_valid(const upload_t *upload)
{
    // Bound the image parser by the bytes supplied so verification cannot borrow stale flash.
    esp_partition_pos_t position = {
        .offset = upload->target->address,
        .size = upload->received,
    };
    esp_image_metadata_t metadata = {0};
    if (esp_image_get_metadata(&position, &metadata) != ESP_OK || metadata.image.hash_appended != 1) {
        return false;
    }

    uint32_t signature_offset = (metadata.image_len + SIGNATURE_SECTOR - 1) & ~(SIGNATURE_SECTOR - 1);
#if !CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT
    if (upload->received == metadata.image_len) {
        return true;
    }
#endif
    // A signed v2 binary ends in a complete signature sector. Dev builds accept both forms.
    if (upload->received != signature_offset + SIGNATURE_SECTOR ||
        esp_partition_read(upload->target, signature_offset, request_payload, SIGNATURE_SECTOR) != ESP_OK ||
        request_payload[0] != ETS_SECURE_BOOT_V2_SIGNATURE_MAGIC) {
        return false;
    }

    // IDF trusts keys in the running app. Prevent appending an additional trusted key.
    for (size_t offset = sizeof(ets_secure_boot_sig_block_t); offset < SIGNATURE_SECTOR; ++offset) {
        if (request_payload[offset] != 0xff) {
            return false;
        }
    }
    return true;
}

static uint8_t finish_upload(upload_t *upload)
{
    if (!upload->handle || upload->received != upload->expected) {
        return RESULT_BAD_SIZE;
    }
    if (!uploaded_extent_valid(upload)) {
        return RESULT_BAD_IMAGE;
    }

    esp_err_t error = esp_ota_end(upload->handle);
    upload->handle = 0;
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot validate OTA: %s", esp_err_to_name(error));
        return error == ESP_ERR_OTA_VALIDATE_FAILED ? RESULT_BAD_IMAGE : RESULT_FLASH_ERROR;
    }

    esp_app_desc_t app;
    char compatibility[sizeof(voxorb_ota_compatibility)];
    const size_t compatibility_offset =
        sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
    if (esp_ota_get_partition_description(upload->target, &app) != ESP_OK ||
        strncmp(app.project_name, "voxorb", sizeof(app.project_name)) != 0 ||
        esp_partition_read(upload->target, compatibility_offset, compatibility, sizeof(compatibility)) != ESP_OK ||
        memcmp(compatibility, voxorb_ota_compatibility, sizeof(compatibility)) != 0) {
        return RESULT_BAD_IMAGE;
    }
    upload->validated = true;
    return RESULT_OK;
}

static uint8_t update_command(upload_t *upload, header_t request)
{
    switch (request.command) {
        case CMD_BEGIN:
            return begin_upload(upload, request_payload, request.size);
        case CMD_WRITE:
            return write_chunk(upload, request_payload, request.size);
        case CMD_FINISH:
            return request.size == 0 ? finish_upload(upload) : RESULT_BAD_REQUEST;
        case CMD_ACTIVATE:
            if (request.size == 0 && upload->validated) {
                esp_err_t error = esp_ota_set_boot_partition(upload->target);
                if (error != ESP_OK) {
                    ESP_LOGE(TAG, "Cannot select OTA slot: %s", esp_err_to_name(error));
                    return RESULT_FLASH_ERROR;
                }
                send_reply(CMD_ACTIVATE, RESULT_OK, NULL, 0);
                vTaskDelay(pdMS_TO_TICKS(250));
                usb_restart_after_disconnect();
            }
            return RESULT_BAD_REQUEST;
        default:
            return RESULT_BAD_REQUEST;
    }
}

static void update_task(void *arg)
{
    (void)arg;
    upload_t upload = {0};
    header_t request;
    size_t header_size = 0, payload_size = 0;
    unsigned epoch = 0;
    TickType_t last_data = xTaskGetTickCount();

    for (;;) {
        unsigned current_epoch = atomic_load_explicit(&bus_epoch, memory_order_relaxed);
        if (!tud_mounted() || epoch != current_epoch ||
            xTaskGetTickCount() - last_data >= pdMS_TO_TICKS(UPLOAD_TIMEOUT_MS)) {
            reset_upload(&upload);
            header_size = payload_size = 0;
            epoch = current_epoch;
            last_data = xTaskGetTickCount();
        }

        if (!tud_mounted() || !tud_vendor_available()) {
            vTaskDelay(1);
            continue;
        }

        if (header_size < sizeof(request)) {
            header_size += tud_vendor_read((uint8_t *)&request + header_size, sizeof(request) - header_size);
        }
        last_data = xTaskGetTickCount();
        if (header_size < sizeof(request)) {
            continue;
        }
        if (request.result || request.size > MAX_CHUNK) {
            tud_vendor_read_flush();
            reset_upload(&upload);
            send_reply(request.command, RESULT_BAD_REQUEST, NULL, 0);
        } else {
            if (payload_size < request.size) {
                payload_size += tud_vendor_read(request_payload + payload_size, request.size - payload_size);
            }
            if (payload_size < request.size) {
                continue;
            }
            if (!tud_mounted() || epoch != atomic_load_explicit(&bus_epoch, memory_order_relaxed)) {
                continue;
            }
            if (request.command == CMD_STATUS && request.size == 0) {
                send_status();
            } else {
#if CONFIG_VOXORB_USB_CDC_LOG
                unsigned expected = USB_IDLE;
                if (!atomic_compare_exchange_strong(&usb_operation, &expected, USB_UPDATING) &&
                    expected == USB_RESTARTING) {
                    send_reply(request.command, RESULT_NOT_READY, NULL, 0);
                    header_size = payload_size = 0;
                    continue;
                }
#endif
                uint8_t result = update_command(&upload, request);
                if (result != RESULT_OK) {
                    reset_upload(&upload);
                }
                send_reply(request.command, result, NULL, 0);
            }
        }
        header_size = payload_size = 0;
        last_data = xTaskGetTickCount();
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
