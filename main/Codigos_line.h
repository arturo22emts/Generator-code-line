#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "driver/i2c.h"

#define LG_MAX_BITS 1024
#define LG_DEFAULT_TBIT_MS 1
#define LG_SAMPLES_PER_BIT 16
#define LG_MCP4725_ADDR 0x60

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t lg_init(i2c_port_t i2c_num, int sda_gpio, int scl_gpio);
void lg_set_mode(uint8_t mode); 
bool lg_load_sequence(const char *bits_ascii);
void lg_set_tbit_ms(uint32_t ms);
void lg_start(void);
void lg_stop(void);
void lg_status(char *out, size_t out_len);

// --- NUEVA FUNCIÓN ---
/**
 * @brief Habilita o deshabilita el suavizado (Pulse Shaping)
 * @param enable true = formas senoidales, false = formas cuadradas
 */
void lg_set_smoothing(bool enable);

#ifdef __cplusplus
}
#endif