/*
 * Teclado_Mat.c
 *
 * Driver para teclado matricial 4x4 con tarea FreeRTOS.
 */

#include "Teclado_Mat.h"
#include "freertos/task.h"
#include "esp_log.h"

static const char* TAG = "Teclado_Mat";

// Handle de la cola para enviar eventos
static QueueHandle_t keypad_queue = NULL;

// Mapa de pines para facilitar el escaneo
static const gpio_num_t row_pins[4] = {
    KEYPAD_ROW_0_PIN,
    KEYPAD_ROW_1_PIN,
    KEYPAD_ROW_2_PIN,
    KEYPAD_ROW_3_PIN
};
static const gpio_num_t col_pins[4] = {
    KEYPAD_COL_0_PIN,
    KEYPAD_COL_1_PIN,
    KEYPAD_COL_2_PIN,
    KEYPAD_COL_3_PIN
};

// Mapa de caracteres
static const char key_map[4][4] = {
    {'1', '2', '3', 'A'},
    {'4', '5', '6', 'B'},
    {'7', '8', '9', 'C'},
    {'*', '0', '#', 'D'}
};

/**
 * @brief Tarea de FreeRTOS que escanea el teclado.
 */
static void keypad_scan_task(void* arg)
{
    bool key_pressed[4][4] = {0};
    bool key_state_changed = false;

    ESP_LOGI(TAG, "Tarea de escaneo iniciada.");

    while (1) {
        key_state_changed = false;
        for (int r = 0; r < 4; r++) {
            // Poner todas las filas en ALTO (alta impedancia)
            for (int i = 0; i < 4; i++) {
                gpio_set_level(row_pins[i], 1);
            }
            // Poner la fila actual en BAJO
            gpio_set_level(row_pins[r], 0);

            // Pequeña espera para que la señal se estabilice
            //vTaskDelay(pdMS_TO_TICKS(1)); // Opcional

            // Leer todas las columnas
            for (int c = 0; c < 4; c++) {
                bool current_key_state = (gpio_get_level(col_pins[c]) == 0);

                if (current_key_state && !key_pressed[r][c]) {
                    // Flanco de subida (tecla recién presionada)
                    key_pressed[r][c] = true;
                    key_state_changed = true;
                    
                    char key = key_map[r][c];
                    ESP_LOGI(TAG, "Tecla presionada: %c", key);
                    
                    // Enviar a la cola
                    if (keypad_queue) {
                        xQueueSend(keypad_queue, &key, pdMS_TO_TICKS(10));
                    }
                } else if (!current_key_state && key_pressed[r][c]) {
                    // Flanco de bajada (tecla recién soltada)
                    key_pressed[r][c] = false;
                    key_state_changed = true;
                }
            }
        }

        // Delay de anti-rebote y para ceder tiempo de CPU
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

/**
 * @brief Inicializa el driver del teclado.
 */
bool keypad_init(QueueHandle_t queue)
{
    if (!queue) {
        ESP_LOGE(TAG, "La cola no puede ser NULL.");
        return false;
    }
    keypad_queue = queue;

    // Configurar pines de FILAS como OUTPUT
    gpio_config_t row_conf = {
        .pin_bit_mask = (1ULL << KEYPAD_ROW_0_PIN) | (1ULL << KEYPAD_ROW_1_PIN) |
                        (1ULL << KEYPAD_ROW_2_PIN) | (1ULL << KEYPAD_ROW_3_PIN),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&row_conf);

    // Configurar pines de COLUMNAS como INPUT con PULL-UP
    gpio_config_t col_conf = {
        .pin_bit_mask = (1ULL << KEYPAD_COL_0_PIN) | (1ULL << KEYPAD_COL_1_PIN) |
                        (1ULL << KEYPAD_COL_2_PIN) | (1ULL << KEYPAD_COL_3_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&col_conf);

    // Poner todas las filas en ALTO al inicio
    for (int i = 0; i < 4; i++) {
        gpio_set_level(row_pins[i], 1);
    }

    // Crear la tarea de escaneo
    BaseType_t r = xTaskCreate(keypad_scan_task, "keypad_task", 2048, NULL, 10, NULL);
    if (r != pdPASS) {
        ESP_LOGE(TAG, "Error al crear la tarea del teclado.");
        return false;
    }

    ESP_LOGI(TAG, "Teclado inicializado.");
    return true;
}