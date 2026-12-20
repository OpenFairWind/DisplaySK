#pragma once
/* The FreeRTOS calls of the firmware sources, on threads (player shim). Ticks are milliseconds. */
#include <stdbool.h>
#include <stdint.h>
typedef int BaseType_t;
typedef unsigned UBaseType_t;
typedef uint32_t TickType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdPASS 1
#define pdMS_TO_TICKS(x) ((TickType_t)(x))
#define portMAX_DELAY ((TickType_t)0xFFFFFFFF)
#define portTICK_PERIOD_MS 1
typedef struct { int unused; } portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED { 0 }
void shim_critical_enter(void);
void shim_critical_exit(void);
#define taskENTER_CRITICAL(m) ((void)(m), shim_critical_enter())
#define taskEXIT_CRITICAL(m) ((void)(m), shim_critical_exit())
#define portENTER_CRITICAL(m) taskENTER_CRITICAL(m)
#define portEXIT_CRITICAL(m) taskEXIT_CRITICAL(m)
