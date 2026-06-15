/*
 * Teclado_Mat.h
 *
 * Driver para teclado matricial 4x4
 */

#pragma once

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include <stdbool.h>

// --- ¡¡¡ATENCIÓN!!! ---
// MODIFICA ESTOS PINES PARA QUE COINCIDAN CON TU CONEXIÓN
// Pines de las FILAS (OUTPUT)
#define KEYPAD_ROW_0_PIN GPIO_NUM_1
#define KEYPAD_ROW_1_PIN GPIO_NUM_2
#define KEYPAD_ROW_2_PIN GPIO_NUM_42
#define KEYPAD_ROW_3_PIN GPIO_NUM_41
// Pines de las COLUMNAS (INPUT con PULL-UP)
#define KEYPAD_COL_0_PIN GPIO_NUM_40
#define KEYPAD_COL_1_PIN GPIO_NUM_39
#define KEYPAD_COL_2_PIN GPIO_NUM_35
#define KEYPAD_COL_3_PIN GPIO_NUM_0
// -------------------------

/**
 * @brief Inicializa el driver del teclado matricial.
 *
 * Configura los GPIOs y lanza una tarea de FreeRTOS para escanear el teclado.
 * Las teclas presionadas se enviarán a la cola especificada.
 *
 * @param queue Handle de la cola (QueueHandle_t) a la que se enviarán
 * los caracteres (char) de las teclas presionadas.
 * @return true si la inicialización y la creación de la tarea fueron exitosas, false en caso contrario.
 */
bool keypad_init(QueueHandle_t queue);