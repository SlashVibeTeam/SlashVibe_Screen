#include "persistence.h"

#include "slashvibe_settings_service.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static TaskHandle_t task;
static StaticTask_t task_storage;
static StackType_t stack[4096 / sizeof(StackType_t)];

static void persist(void *unused)
{
    (void)unused;
    for(;;) {
        (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        uint32_t delay_ms = 50;
        while(sv_settings_service_retry_persistence() != ESP_OK) {
            (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(delay_ms));
            if(delay_ms < 3200) delay_ms *= 2;
        }
    }
}

bool sv_settings_prepare_persistence(void)
{
    if(!task) {
        task = xTaskCreateStatic(persist, "settings_nvs", sizeof(stack), NULL, 2, stack, &task_storage);
    }
    return task != NULL;
}

void sv_settings_schedule_persistence(void)
{
    xTaskNotifyGive(task);
}
