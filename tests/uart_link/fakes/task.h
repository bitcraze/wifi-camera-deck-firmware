#pragma once

#include "FreeRTOS.h"

typedef void *TaskHandle_t;
BaseType_t xTaskCreate(void (*entry)(void *), const char *name,
                       uint16_t stack, void *context, UBaseType_t priority,
                       TaskHandle_t *handle);
void xTaskNotifyGive(TaskHandle_t task);
void vTaskNotifyGiveFromISR(TaskHandle_t task, BaseType_t *woken);
uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t wait);
