#pragma once
#include <stdbool.h>
#include "driver/gpio.h"

// Definición de Pines
#define SW_SMOOTH_PIN 14  // ¡OJO! En S3 es USB D-
#define SW_IDLE_PIN   13  // ¡OJO! En S3 es USB D+
#define SW_INFO_1_PIN 12  // Reglas
#define SW_INFO_2_PIN 10  // Por qué suavizado

/**
 * @brief Inicializa los 4 switches como INPUT con PULL-UP.
 */
void switches_init(void);

/**
 * @brief Lee el estado de los switches (true = activo/tierra, false = inactivo/aire).
 */
bool sw_is_smooth_active(void);
bool sw_is_idle_active(void);
bool sw_is_info_rules_active(void);
bool sw_is_info_why_active(void);