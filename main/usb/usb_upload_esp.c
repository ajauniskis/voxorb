#include "usb_upload_esp.h"

#include <string.h>

#include "esp_app_desc.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp32s3/rom/secure_boot.h"
#include "sdkconfig.h"

extern const char voxorb_ota_compatibility[8];

enum { SIGNATURE_SECTOR = 4096 };
static const char *TAG = "usb_update";
static uint8_t *sector_scratch;

static usb_update_result_t select_slot(const void **target, size_t *capacity)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(running);
    esp_ota_img_states_t state;
    if (!next || next == running ||
        (esp_ota_get_state_partition(running, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY)) {
        return USB_UPDATE_NOT_READY;
    }
    *target = next;
    *capacity = next->size;
    return USB_UPDATE_OK;
}

static usb_update_result_t begin_slot(const void *target, uintptr_t *handle)
{
    esp_ota_handle_t ota;
    esp_err_t error = esp_ota_begin(target, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot begin OTA: %s", esp_err_to_name(error));
        return USB_UPDATE_FLASH_ERROR;
    }
    *handle = ota;
    return USB_UPDATE_OK;
}

static usb_update_result_t write_slot(uintptr_t handle, const uint8_t *data, size_t size)
{
    esp_err_t error = esp_ota_write(handle, data, size);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot write OTA: %s", esp_err_to_name(error));
        return error == ESP_ERR_OTA_VALIDATE_FAILED ? USB_UPDATE_BAD_IMAGE : USB_UPDATE_FLASH_ERROR;
    }
    return USB_UPDATE_OK;
}

static bool extent_valid(const void *target, size_t received)
{
    const esp_partition_t *partition = target;
    // Bound the image parser by the bytes supplied so verification cannot borrow stale flash.
    esp_partition_pos_t position = {
        .offset = partition->address,
        .size = received,
    };
    esp_image_metadata_t metadata = {0};
    if (esp_image_get_metadata(&position, &metadata) != ESP_OK || metadata.image.hash_appended != 1) {
        return false;
    }

    uint32_t signature_offset = (metadata.image_len + SIGNATURE_SECTOR - 1) & ~(SIGNATURE_SECTOR - 1);
#if !CONFIG_SECURE_SIGNED_ON_UPDATE_NO_SECURE_BOOT
    if (received == metadata.image_len) {
        return true;
    }
#endif
    if (received != signature_offset + SIGNATURE_SECTOR ||
        esp_partition_read(partition, signature_offset, sector_scratch, SIGNATURE_SECTOR) != ESP_OK ||
        sector_scratch[0] != ETS_SECURE_BOOT_V2_SIGNATURE_MAGIC) {
        return false;
    }

    // IDF trusts keys in the running app. Prevent appending an additional trusted key.
    for (size_t offset = sizeof(ets_secure_boot_sig_block_t); offset < SIGNATURE_SECTOR; ++offset) {
        if (sector_scratch[offset] != 0xff) {
            return false;
        }
    }
    return true;
}

static usb_update_result_t end_slot(uintptr_t handle)
{
    esp_err_t error = esp_ota_end(handle);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot validate OTA: %s", esp_err_to_name(error));
        return error == ESP_ERR_OTA_VALIDATE_FAILED ? USB_UPDATE_BAD_IMAGE : USB_UPDATE_FLASH_ERROR;
    }
    return USB_UPDATE_OK;
}

static bool app_valid(const void *target)
{
    esp_app_desc_t app;
    char compatibility[8];
    const size_t offset = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t);
    return esp_ota_get_partition_description(target, &app) == ESP_OK &&
           strncmp(app.project_name, "voxorb", sizeof(app.project_name)) == 0 &&
           esp_partition_read(target, offset, compatibility, sizeof(compatibility)) == ESP_OK &&
           memcmp(compatibility, voxorb_ota_compatibility, sizeof(compatibility)) == 0;
}

static usb_update_result_t activate_slot(const void *target)
{
    esp_err_t error = esp_ota_set_boot_partition(target);
    if (error != ESP_OK) {
        ESP_LOGE(TAG, "Cannot select OTA slot: %s", esp_err_to_name(error));
        return USB_UPDATE_FLASH_ERROR;
    }
    return USB_UPDATE_OK;
}

static void abort_slot(uintptr_t handle)
{
    esp_ota_abort(handle);
}

usb_upload_flash_t usb_upload_esp_flash(uint8_t *scratch)
{
    sector_scratch = scratch;
    return (usb_upload_flash_t){
        .minimum_size = sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t),
        .select = select_slot, .begin = begin_slot, .write = write_slot,
        .extent_valid = extent_valid, .end = end_slot, .app_valid = app_valid,
        .activate = activate_slot, .abort = abort_slot,
    };
}
