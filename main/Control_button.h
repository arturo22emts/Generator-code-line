// Control_button.h
#pragma once
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <stdbool.h>

#define PIN_BTN 21
#define CONTROL_BUTTON_DEBOUNCE_MS 50

bool control_button_init(QueueHandle_t queue);
