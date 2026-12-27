set(srcs "main.c" "audio_capture.c" "battery.c" "battery_gauge.c" "mic_mute.c" "mute_policy.c" "screen_policy.c" "settings.c" "settings_store.c" "settings_display.c" "ui.c" "voice.c" "usb/usb_descriptors.c" "usb/mic_volume.c" "usb/usb_host.c" "usb/usb_update.c" "usb/usb_update_receive.c" "usb/usb_upload.c" "usb/usb_upload_esp.c")
if(CONFIG_VOXORB_USB_CDC_LOG)
    list(APPEND srcs "usb/usb_log.c")
endif()
if(CONFIG_VOXORB_DIAGNOSTIC_STEREO)
    list(APPEND srcs "afe_replay.c")
endif()

# TinyUSB calls our tud_descriptor_* callbacks, and the linker would drop those objects from a
# static archive because nothing references them when it scans main.
set(priv_requires app_update json log esp_timer espressif__tinyusb nvs_flash espressif__esp_lcd_touch espressif__esp-sr)
idf_component_register(SRCS ${srcs} PRIV_INCLUDE_DIRS "." PRIV_REQUIRES ${priv_requires}
                       EMBED_FILES "cues/downstep.pcm" "cues/upstep.pcm" WHOLE_ARCHIVE)
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u voxorb_ota_compatibility")

# AS_PART: the UAC component no longer adds its own TinyUSB config and descriptors.
# TinyUSB and the UAC component still need its UAC headers, so point them there.
idf_component_get_property(tusb_lib espressif__tinyusb COMPONENT_LIB)
idf_component_get_property(tusb_dir espressif__tinyusb COMPONENT_DIR)
idf_component_get_property(uac_dir espressif__usb_device_uac COMPONENT_DIR)
idf_component_get_property(uac_lib espressif__usb_device_uac COMPONENT_LIB)
set(UAC_COMPONENT_DIR "${uac_dir}")
set(TUSB_COMPONENT_DIR "${tusb_dir}")
include("${CMAKE_CURRENT_SOURCE_DIR}/usb/patch_uac.cmake")
target_include_directories(${tusb_lib} PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/usb" "${uac_dir}/tusb_uac")
target_include_directories(${uac_lib} PRIVATE "${uac_dir}/tusb_uac" "${CMAKE_CURRENT_SOURCE_DIR}/usb")

idf_component_get_property(bsp_dir waveshare__esp32_s3_touch_amoled_1_75c COMPONENT_DIR)
include("${CMAKE_CURRENT_SOURCE_DIR}/patch_bsp.cmake")
