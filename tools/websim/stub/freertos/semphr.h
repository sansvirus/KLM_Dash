#pragma once
typedef int* SemaphoreHandle_t;
static int g_sem;
static inline SemaphoreHandle_t xSemaphoreCreateMutex(void) { return &g_sem; }
#define xSemaphoreTake(s, t) ((void)(s), 1)
#define xSemaphoreGive(s) ((void)(s), 1)
