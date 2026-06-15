// Control_button.c
#include "Control_button.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "Control_button";
static QueueHandle_t btn_queue = NULL;

static void button_task(void *arg)
{
    (void)arg;
    bool last_state = true; // pull-up => not pressed = 1
    const TickType_t poll_delay = pdMS_TO_TICKS(20);
    for (;;) {
        int level = gpio_get_level(PIN_BTN);
        bool pressed = (level == 0);
        if (pressed && last_state) {
            // posible flanco -> debounce
            vTaskDelay(pdMS_TO_TICKS(CONTROL_BUTTON_DEBOUNCE_MS));
            if (gpio_get_level(PIN_BTN) == 0) {
                uint8_t ev = 1;
                if (btn_queue) xQueueSend(btn_queue, &ev, 0);
                ESP_LOGI(TAG, "button pressed");
                // esperar liberación para no repetir varias veces
                while (gpio_get_level(PIN_BTN) == 0) vTaskDelay(poll_delay);
            }
        }
        last_state = pressed;
        vTaskDelay(poll_delay);
    }
}

bool control_button_init(QueueHandle_t queue)
{
    gpio_reset_pin(PIN_BTN);
    gpio_set_direction(PIN_BTN, GPIO_MODE_INPUT);
    gpio_set_pull_mode(PIN_BTN, GPIO_PULLUP_ONLY);
    btn_queue = queue;
    BaseType_t r = xTaskCreate(button_task, "button_task", 2048, NULL, 10, NULL);
    if (r != pdPASS) {
        ESP_LOGE(TAG, "create task failed");
        return false;
    }
    ESP_LOGI(TAG, "Control_button initialized on GPIO %d", PIN_BTN);
    return true;
}
