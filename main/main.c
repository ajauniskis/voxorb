#include "bsp/esp-bsp.h"
#include "esp_log.h"

void app_main(void)
{
    // Exercise BSP linkage without initializing the display or touch controller.
    (void)bsp_display_get_input_dev();
    ESP_LOGI("voxorb", "Firmware baseline ready");
}
