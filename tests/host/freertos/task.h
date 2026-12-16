#pragma once

// Host-only stand-in for FreeRTOS task calls. tests/usb_host_test.c defines xTaskCreate and vTaskDelay.
#include <stdint.h>

typedef int BaseType_t;
typedef void *TaskHandle_t;
typedef void (*TaskFunction_t)(void *);

#define pdPASS 1
#define pdMS_TO_TICKS(ms) ((uint32_t)(ms))

BaseType_t xTaskCreate(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                       uint32_t priority, TaskHandle_t *handle);
void vTaskDelay(uint32_t ticks);
