#include "Switch.h"

void switches_init(void) {
    gpio_config_t io_conf = {
        .pin_bit_mask = (1ULL << SW_SMOOTH_PIN) | (1ULL << SW_IDLE_PIN) | 
                        (1ULL << SW_INFO_1_PIN) | (1ULL << SW_INFO_2_PIN),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, // Asumimos que el switch conecta a GND
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    gpio_config(&io_conf);
}

// Retorna true si el switch está en LOW (conectado a GND/Activo)
bool sw_is_smooth_active(void)     { return gpio_get_level(SW_SMOOTH_PIN) == 0; }
bool sw_is_idle_active(void)       { return gpio_get_level(SW_IDLE_PIN) == 0; }
bool sw_is_info_rules_active(void) { return gpio_get_level(SW_INFO_1_PIN) == 0; }
bool sw_is_info_why_active(void)   { return gpio_get_level(SW_INFO_2_PIN) == 0; }