#include "codigos_line.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <ctype.h>
#include <math.h> 
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/i2c.h"
#include "esp_log.h"
#include "esp_rom_sys.h" 

static const char *TAG = "codigos_line";

#define MCP4725_ADDR_DEFAULT LG_MCP4725_ADDR
#define I2C_FREQ_HZ 400000
static SemaphoreHandle_t state_mutex = NULL;
static uint8_t mode_current = 0;
static char bits_buf[LG_MAX_BITS + 1];
static size_t bits_len = 0;
static uint32_t tbit_ms = LG_DEFAULT_TBIT_MS;
static i2c_port_t i2c_num_global = I2C_NUM_0;
static uint8_t mcp4725_addr = MCP4725_ADDR_DEFAULT;
#define DAC_MAX 4095
#define DAC_MID (DAC_MAX/2)
static uint16_t AMP_DEFAULT = 1200;
static TaskHandle_t lg_task_handle = NULL;
static volatile bool lg_stop_request = false;
static volatile bool lg_start_request = false;
static volatile bool lg_smoothing_enabled = false; 

#define PULSE_SAMPLES LG_SAMPLES_PER_BIT 
static uint16_t pulse_shape_lut[PULSE_SAMPLES];

static void init_pulse_shaping_lut(uint16_t amplitude) {
    for (int i = 0; i < PULSE_SAMPLES; i++) {
        double sin_value = sin((double)i * M_PI / (double)(PULSE_SAMPLES - 1));
        pulse_shape_lut[i] = (uint16_t)(sin_value * (double)amplitude);
    }
}

static esp_err_t mcp4725_write_12bit(i2c_port_t i2c_num, uint8_t addr, uint16_t value) {
    if (value > DAC_MAX) value = DAC_MAX;
    uint8_t out[3]; 
    out[0] = 0x40; 
    out[1] = (value >> 4) & 0xFF; 
    out[2] = (value & 0x0F) << 4;
    
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (addr << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write(cmd, out, sizeof(out), true);
    i2c_master_stop(cmd);
    esp_err_t r = i2c_master_cmd_begin(i2c_num, cmd, pdMS_TO_TICKS(50));
    i2c_cmd_link_delete(cmd);
    return r;
}

static void lg_task_func(void *arg);

esp_err_t lg_init(i2c_port_t i2c_num, int sda_gpio, int scl_gpio) {
    if (state_mutex == NULL) state_mutex = xSemaphoreCreateMutex();
    
    i2c_config_t conf = { 
        .mode = I2C_MODE_MASTER, 
        .sda_io_num = sda_gpio, 
        .scl_io_num = scl_gpio, 
        .sda_pullup_en = GPIO_PULLUP_ENABLE, 
        .scl_pullup_en = GPIO_PULLUP_ENABLE, 
        .master = { .clk_speed = I2C_FREQ_HZ } 
    };
    
    i2c_param_config(i2c_num, &conf);
    i2c_driver_install(i2c_num, I2C_MODE_MASTER, 0, 0, 0);
    
    i2c_num_global = i2c_num; 
    mcp4725_addr = MCP4725_ADDR_DEFAULT;
    bits_buf[0] = 0; 
    bits_len = 0; 
    lg_stop_request = true; 
    lg_start_request = false;
    
    init_pulse_shaping_lut(AMP_DEFAULT);
    
    if (lg_task_handle == NULL) {
        xTaskCreatePinnedToCore(lg_task_func, "lg_task", 4096, NULL, 6, &lg_task_handle, tskNO_AFFINITY);
    }
    return ESP_OK;
}

// Funciones setter con formato limpio
void lg_set_mode(uint8_t mode) { 
    if (mode > 7) return; 
    xSemaphoreTake(state_mutex, portMAX_DELAY); 
    mode_current = mode; 
    xSemaphoreGive(state_mutex); 
}

bool lg_load_sequence(const char *bits) { 
    if (!bits) return false; 
    size_t L = strlen(bits); 
    if (L > LG_MAX_BITS) return false; 
    xSemaphoreTake(state_mutex, portMAX_DELAY); 
    memcpy(bits_buf, bits, L); 
    bits_buf[L] = 0; 
    bits_len = L; 
    xSemaphoreGive(state_mutex); 
    return true; 
}

void lg_set_tbit_ms(uint32_t ms) { 
    if (ms == 0) return; 
    xSemaphoreTake(state_mutex, portMAX_DELAY); 
    tbit_ms = ms; 
    xSemaphoreGive(state_mutex); 
}

void lg_start(void) { 
    lg_stop_request = false; 
    lg_start_request = true; 
}

void lg_stop(void) { 
    lg_start_request = false; 
    lg_stop_request = true; 
}

void lg_status(char *out, size_t out_len) { 
    if (!out) return; 
    xSemaphoreTake(state_mutex, portMAX_DELAY); 
    snprintf(out, out_len, "M:%d S:%d", mode_current, lg_smoothing_enabled); 
    xSemaphoreGive(state_mutex); 
}

void lg_set_smoothing(bool enable) {
    lg_smoothing_enabled = enable;
    ESP_LOGI(TAG, "Smoothing set to: %d", enable);
}

static void lg_task_func(void *arg) {
    (void)arg;
    for (;;) {
        while (!lg_start_request) { 
            vTaskDelay(pdMS_TO_TICKS(50)); 
        }
        lg_start_request = false; 
        lg_stop_request = false;
        
        while (!lg_stop_request && !lg_start_request) {
            size_t local_len; 
            char local_bits[LG_MAX_BITS+1]; 
            uint8_t local_mode; 
            uint32_t local_tbit; 
            bool local_smooth;
            
            xSemaphoreTake(state_mutex, portMAX_DELAY);
            local_len = bits_len; 
            memcpy(local_bits, bits_buf, local_len+1);
            local_mode = mode_current; 
            local_tbit = tbit_ms;
            local_smooth = lg_smoothing_enabled; 
            xSemaphoreGive(state_mutex);
            
            if (local_len == 0) break; 

            const int samples_per_bit = PULSE_SAMPLES; 
            uint32_t sample_interval_us = (local_tbit * 1000u) / (uint32_t)samples_per_bit;
            if (sample_interval_us == 0) sample_interval_us = 1;

            size_t bit_idx = 0; 
            int last_pol = 1; 
            int last_ami = 1; 
            int last_level = 1;    

            while (!lg_stop_request && !lg_start_request && bit_idx < local_len) {
                char bitc = local_bits[bit_idx]; 
                int bitv = (bitc == '1') ? 1 : 0;
                
                for (int s = 0; s < samples_per_bit; ++s) {
                    if (lg_stop_request || lg_start_request) break; 
                    
                    uint16_t dac_value = DAC_MID;
                    uint16_t pulse_val = local_smooth ? pulse_shape_lut[s] : AMP_DEFAULT;
                    uint16_t half_pulse_val = local_smooth ? 
                                              ((s < samples_per_bit / 2) ? pulse_shape_lut[s*2] : 0) : 
                                              ((s < samples_per_bit / 2) ? AMP_DEFAULT : 0);

                    switch (local_mode) {
                        case 0: // NRZ
                            dac_value = bitv ? (DAC_MID + AMP_DEFAULT) : (DAC_MID - AMP_DEFAULT); 
                            break;
                        case 1: // RZ
                            if (bitv) dac_value = DAC_MID + half_pulse_val;
                            else dac_value = DAC_MID;
                            break;
                        case 2: // UNIPOLAR
                            if (bitv) {
                                dac_value = 0 + (local_smooth ? (pulse_val * 2) : (AMP_DEFAULT * 2)); 
                                if (dac_value > DAC_MAX) dac_value = DAC_MAX;
                            } else {
                                dac_value = 0;
                            }
                            break;
                        case 3: // Bipolar
                            if (bitv) { 
                                last_pol = -last_pol; 
                                dac_value = (last_pol > 0) ? (DAC_MID + pulse_val) : (DAC_MID - pulse_val); 
                            } else { 
                                dac_value = DAC_MID; 
                            }
                            break;
                        case 4: // Manchester
                            if (local_smooth) {
                                uint16_t mv = (s < samples_per_bit/2) ? pulse_shape_lut[s*2] : pulse_shape_lut[(s-samples_per_bit/2)*2];
                                if (s < samples_per_bit/2) dac_value = bitv ? (DAC_MID - mv) : (DAC_MID + mv);
                                else dac_value = bitv ? (DAC_MID + mv) : (DAC_MID - mv);
                            } else {
                                if (s < samples_per_bit/2) dac_value = bitv ? (DAC_MID - AMP_DEFAULT) : (DAC_MID + AMP_DEFAULT);
                                else dac_value = bitv ? (DAC_MID + AMP_DEFAULT) : (DAC_MID - AMP_DEFAULT);
                            }
                            break;
                        case 5: // AMI
                            if (bitv) { 
                                last_ami = -last_ami; 
                                dac_value = (last_ami > 0) ? (DAC_MID + pulse_val) : (DAC_MID - pulse_val); 
                            } else { 
                                dac_value = DAC_MID; 
                            }
                            break;
                        case 6: // Diferencial
                            if (bitv) last_level = -last_level;
                            dac_value = (last_level > 0) ? (DAC_MID + AMP_DEFAULT) : (DAC_MID - AMP_DEFAULT);
                            break;
                        case 7: // Multinivel
                            dac_value = bitv ? (DAC_MID + AMP_DEFAULT) : (DAC_MID - AMP_DEFAULT);
                            break;
                    }
                    mcp4725_write_12bit(i2c_num_global, mcp4725_addr, dac_value);
                    
                    // CORRECCIÓN: Indentación estricta para el if/else
                    if (sample_interval_us > 0) {
                        esp_rom_delay_us(sample_interval_us); 
                    } else {
                        taskYIELD();
                    }
                }
                
                // CORRECCIÓN: Separar el if del incremento
                if (lg_stop_request || lg_start_request) {
                    break;
                }
                bit_idx++;
            }
        }
        if (lg_stop_request) {
            mcp4725_write_12bit(i2c_num_global, mcp4725_addr, DAC_MID);
        }
    }
}