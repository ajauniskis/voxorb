# shortcut: matches Waveshare BSP 3.0.1; update when the pinned BSP changes.
# Hold the AMOLED at zero brightness until the app has drawn its first frame.
set(bsp_source "${bsp_dir}/esp32_s3_touch_amoled_1_75c.c")
file(READ "${bsp_source}" bsp_original)
set(panel_dimmed "{0x51, (uint8_t[]){0x00}, 1, 0}")
set(start_dimmed "    bsp_display_brightness_set(0);\n    return ESP_OK;")
string(REPLACE "{0x51, (uint8_t[]){0xFF}, 1, 0}" "${panel_dimmed}" bsp_text "${bsp_original}")
string(REPLACE "    bsp_display_brightness_set(100);\n    return ESP_OK;" "${start_dimmed}" bsp_text "${bsp_text}")
string(FIND "${bsp_text}" "${panel_dimmed}" panel_dimmed_pos)
string(FIND "${bsp_text}" "${start_dimmed}" start_dimmed_pos)
if(panel_dimmed_pos LESS 0 OR start_dimmed_pos LESS 0)
    message(FATAL_ERROR "Unsupported Waveshare BSP brightness initialization")
endif()
# The SPI driver stages PSRAM pixels in internal DMA memory. A 50-row transfer
# needs 46,600 contiguous bytes and can fail once Voice starts. Cap at 14,912.
string(REPLACE ".buffer_height = 50," ".buffer_height = 16," bsp_text "${bsp_text}")
string(FIND "${bsp_text}" ".buffer_height = 16," buffer_height_pos)
if(buffer_height_pos LESS 0)
    message(FATAL_ERROR "Unsupported Waveshare BSP display buffer height")
endif()
# Expose the touch handle so settings can remap touch when the panel rotates. Applied once; the
# anchor stays in the file, so check for the accessor before inserting it again.
if(NOT bsp_text MATCHES "bsp_display_touch_handle")
    set(touch_anchor "lv_indev_t *bsp_display_get_input_dev(void)")
    string(FIND "${bsp_text}" "${touch_anchor}" touch_anchor_pos)
    if(touch_anchor_pos LESS 0)
        message(FATAL_ERROR "Unsupported Waveshare BSP touch accessor location")
    endif()
    string(REPLACE "${touch_anchor}"
        "esp_lcd_touch_handle_t bsp_display_touch_handle(void)\n{\n    return tp;\n}\n\n${touch_anchor}"
        bsp_text "${bsp_text}")
endif()
# Expose the panel handle so settings can set the rotation-dependent gap. Anchored on the touch accessor above.
if(NOT bsp_text MATCHES "bsp_display_panel_handle")
    set(panel_anchor "esp_lcd_touch_handle_t bsp_display_touch_handle(void)")
    string(FIND "${bsp_text}" "${panel_anchor}" panel_anchor_pos)
    if(panel_anchor_pos LESS 0)
        message(FATAL_ERROR "Unsupported Waveshare BSP panel accessor location")
    endif()
    string(REPLACE "${panel_anchor}"
        "esp_lcd_panel_handle_t bsp_display_panel_handle(void)\n{\n    return panel_handle;\n}\n\n${panel_anchor}"
        bsp_text "${bsp_text}")
endif()
if(NOT bsp_text STREQUAL bsp_original)
    file(WRITE "${bsp_source}" "${bsp_text}")
endif()
