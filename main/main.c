/*
 * main.c
 *
 * Integración Final: ST7735 + Teclado + Botón + Generador + WiFi.
 * CORRECCIONES:
 * 1. Velocidad aumentada a 20 MHz.
 * 2. Fix Text: Wrap automático y protección de bordes.
 * 3. Fix Visual: Inversión ACTIVADA para colores fuertes.
 * 4. MEJORA UI: El título del código NO se borra al escribir la secuencia.
 * 5. MEJORA UI: Mensajes "Subiendo" (2s) y "Listo" (1s) en Teclado (*) y WiFi.
 */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_log.h"

#include "Control_button.h"
#include "codigos_line.h"
#include "Teclado_Mat.h"
#include "wifi_app.h"
#include "Switch.h" 

// --- PIN CONFIG ESP32-S3 ---
#define PIN_NUM_MOSI 11
#define PIN_NUM_CLK  18
#define PIN_NUM_CS   5
#define PIN_NUM_DC   16
#define PIN_NUM_RST  17
#define PIN_NUM_BL   4
#define I2C_SDA_PIN 37
#define I2C_SCL_PIN 38

// --- TFT CONFIG ---
#define ST77XX_SWRESET 0x01
#define ST77XX_SLPOUT  0x11
#define ST77XX_DISPON  0x29
#define ST77XX_CASET   0x2A
#define ST77XX_RASET   0x2B
#define ST77XX_RAMWR   0x2C
#define ST77XX_MADCTL  0x36
#define ST77XX_COLMOD  0x3A
#define ST77XX_INVOFF  0x20 
#define ST77XX_INVON   0x21 

#define TFT_WIDTH  128
#define TFT_HEIGHT 160
#define ST7735_XSTART 2
#define ST7735_YSTART 1
#define COLOR_BLACK 0x0000
#define COLOR_WHITE 0xFFFF
#define COLOR_BLUE  0x001F
#define COLOR_GREEN 0x07E0
#define COLOR_RED   0xF800

spi_device_handle_t spi;
static char current_binary_sequence[LG_MAX_BITS + 1] = "101";
static int current_code_index = 0;
static const char* code_names[] = {"NRZ", "RZ", "UNIPOLAR", "BIPOLAR", "MANCHESTER", "AMI", "DIFERENCIAL", "MULTINIVEL"};
#define CODE_COUNT 8
static const char* key_to_binary_map[10] = {"0", "1", "10", "11", "100", "101", "110", "111", "1000", "1001"};

// --- MAQUINA DE ESTADOS ---
typedef enum {
    STATE_INIT,             
    STATE_NORMAL_NO_SMOOTH, 
    STATE_NORMAL_SMOOTH,    
    STATE_INFO_RULES,       
    STATE_INFO_WHY,         
    STATE_IDLE_FACE         
} system_state_t;

static system_state_t current_state = STATE_INIT;

static bool wifi_force_idle = false;
static bool wifi_force_smooth = false;

// --- SPI DRIVER ---
static esp_err_t spi_send_bytes(const uint8_t *data, int len, bool is_data) {
    gpio_set_level(PIN_NUM_DC, is_data); 
    spi_transaction_t t = {0}; 
    t.length = len * 8; 
    t.tx_buffer = data; 
    return spi_device_transmit(spi, &t);
}
static void st_cmd(uint8_t c) { spi_send_bytes(&c, 1, 0); } 
static void st_dat(const void* d, int l) { spi_send_bytes(d, l, 1); }
static void st_win(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1){
    uint16_t xa = x0 + ST7735_XSTART;
    uint16_t xb = x1 + ST7735_XSTART;
    uint16_t ya = y0 + ST7735_YSTART;
    uint16_t yb = y1 + ST7735_YSTART;
    uint8_t d[4]; 
    d[0] = xa >> 8; d[1] = xa; d[2] = xb >> 8; d[3] = xb; 
    st_cmd(ST77XX_CASET); st_dat(d, 4);
    d[0] = ya >> 8; d[1] = ya; d[2] = yb >> 8; d[3] = yb; 
    st_cmd(ST77XX_RASET); st_dat(d, 4); st_cmd(ST77XX_RAMWR);
}
static void st_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color){
    if (!w || !h) { return; }
    st_win(x, y, x + w - 1, y + h - 1); 
    uint8_t b[2] = {color >> 8, color};
    for (int i = 0; i < w * h; i++) { st_dat(b, 2); }
}

/* --- INICIALIZACIÓN --- */
static void st_init(){
    gpio_set_level(PIN_NUM_RST, 0); vTaskDelay(pdMS_TO_TICKS(50)); 
    gpio_set_level(PIN_NUM_RST, 1); vTaskDelay(pdMS_TO_TICKS(150));

    st_cmd(ST77XX_SWRESET); vTaskDelay(pdMS_TO_TICKS(150));
    st_cmd(ST77XX_SLPOUT);  vTaskDelay(pdMS_TO_TICKS(150)); 
    
    uint8_t c = 0x05; 
    st_cmd(ST77XX_COLMOD); st_dat(&c, 1);
    
    // Rotación 180 (Encabezado abajo)
    uint8_t m = 0x08; 
    st_cmd(ST77XX_MADCTL); st_dat(&m, 1); 

    // Inversión ACTIVADA para contrarrestar la atenuación (negros profundos)
    st_cmd(ST77XX_INVON); 

    st_cmd(ST77XX_DISPON); vTaskDelay(pdMS_TO_TICKS(100));
}

// --- FUENTE ---
static const uint8_t font5x7[] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5F,0x00,0x00,0x00,0x07,0x00,0x07,0x00,
    0x14,0x7F,0x14,0x7F,0x14,0x24,0x2A,0x7F,0x2A,0x12,0x23,0x13,0x08,0x64,0x62,
    0x36,0x49,0x55,0x22,0x50,0x00,0x05,0x03,0x00,0x00,0x00,0x1C,0x22,0x41,0x00,
    0x00,0x41,0x22,0x1C,0x00,0x14,0x08,0x3E,0x08,0x14,0x08,0x08,0x3E,0x08,0x08,
    0x00,0x50,0x30,0x00,0x00,0x08,0x08,0x08,0x08,0x08,0x00,0x60,0x60,0x00,0x00,
    0x20,0x10,0x08,0x04,0x02,0x3E,0x51,0x49,0x45,0x3E,0x00,0x42,0x7F,0x40,0x00,
    0x42,0x61,0x51,0x49,0x46,0x21,0x41,0x45,0x4B,0x31,0x18,0x14,0x12,0x7F,0x10,
    0x27,0x45,0x45,0x45,0x39,0x3C,0x4A,0x49,0x49,0x30,0x01,0x71,0x09,0x05,0x03,
    0x36,0x49,0x49,0x49,0x36,0x06,0x49,0x49,0x29,0x1E,0x00,0x36,0x36,0x00,0x00,
    0x00,0x56,0x36,0x00,0x00,0x08,0x14,0x22,0x41,0x00,0x14,0x14,0x14,0x14,0x14,
    0x00,0x41,0x22,0x14,0x08,0x02,0x01,0x51,0x09,0x06,0x32,0x49,0x79,0x41,0x3E,
    0x7E,0x11,0x11,0x11,0x7E,0x7F,0x49,0x49,0x49,0x36,0x3E,0x41,0x41,0x41,0x22,
    0x7F,0x41,0x41,0x22,0x1C,0x7F,0x49,0x49,0x49,0x41,0x7F,0x09,0x09,0x09,0x01,
    0x3E,0x41,0x49,0x49,0x7A,0x7F,0x08,0x08,0x08,0x7F,0x00,0x41,0x7F,0x41,0x00,
    0x20,0x40,0x41,0x3F,0x01,0x7F,0x08,0x14,0x22,0x41,0x7F,0x40,0x40,0x40,0x40,
    0x7F,0x02,0x0C,0x02,0x7F,0x7F,0x04,0x08,0x10,0x7F,0x3E,0x41,0x41,0x41,0x3E,
    0x7F,0x09,0x09,0x09,0x06,0x3E,0x41,0x51,0x21,0x5E,0x7F,0x09,0x19,0x29,0x46,
    0x46,0x49,0x49,0x49,0x31,0x01,0x01,0x7F,0x01,0x01,0x3F,0x40,0x40,0x40,0x3F,
    0x1F,0x20,0x40,0x20,0x1F,0x7F,0x20,0x18,0x20,0x7F,0x63,0x14,0x08,0x14,0x63,
    0x07,0x08,0x70,0x08,0x07,0x61,0x51,0x49,0x45,0x43
};

static void draw_char(char c, int x, int y, uint16_t f, uint16_t b) {
    // Protección de bordes para evitar escritura corrupta
    if (x + 5 >= TFT_WIDTH || y + 7 >= TFT_HEIGHT) return;
    
    c = toupper(c); 
    if (c < 32 || c > 90) { c = ' '; }
    int idx = (c - 32) * 5;
    for (int i = 0; i < 5; i++) {
        uint8_t cb = font5x7[idx+i];
        for (int r = 0; r < 7; r++) {
            uint16_t color = ((cb >> r) & 1) ? f : b;
            st_win(x + i, y + r, x + i, y + r);
            uint8_t d[2] = {color >> 8, color};
            st_dat(d, 2);
        }
    }
    // Espacio entre caracteres
    st_fill(x + 5, y, 1, 7, b);
}

static void draw_text(const char* t, int x, int y, uint16_t f, uint16_t b, bool ctr) {
    int l = strlen(t);
    int cx = x; 
    if (ctr) { cx = (128 - (l * 6)) / 2; }
    if (cx < 0) { cx = 0; }
    
    // Limpiar la primera línea completa antes de escribir
    if (ctr) { st_fill(0, y, 128, 8, b); }
    
    while (*t) { 
        if (*t == '\n') {
            y += 10;
            cx = x;
            if (ctr) { cx = 0; } // Reseteo simple si era centrado
            
            // Protección: Si se sale de pantalla abajo, parar de escribir
            if (y + 7 >= TFT_HEIGHT) break;
            
            t++;
            continue;
        }
        
        // Wrap automático si se sale a la derecha
        if (cx + 6 > TFT_WIDTH) {
             y += 10;
             cx = x;
             if (ctr) cx = 0;
             // Protección vertical al hacer wrap
             if (y + 7 >= TFT_HEIGHT) break;
        }
        
        draw_char(*t++, cx, y, f, b); 
        cx += 6; 
    }
}

// --- DIBUJO ESTATICO ---
static void draw_face_static() {
    st_fill(0, 0, 128, 160, COLOR_WHITE); 
    st_fill(40, 100, 48, 5, COLOR_BLACK);
    st_fill(35, 95, 5, 5, COLOR_BLACK);
    st_fill(88, 95, 5, 5, COLOR_BLACK);
    draw_text("Sistema Apagado", 0, 130, COLOR_BLACK, COLOR_WHITE, true);
}

static void draw_eyes_update(int eye_offset) {
    st_fill(0, 40, 128, 40, COLOR_WHITE); 
    st_fill(30 + eye_offset, 50, 15, 25, COLOR_BLACK);
    st_fill(83 + eye_offset, 50, 15, 25, COLOR_BLACK);
}

static void draw_rules_static() {
    st_fill(0, 0, 128, 160, COLOR_WHITE);
    draw_text("REGLAS CODIGO", 0, 10, COLOR_BLACK, COLOR_WHITE, true);
    st_fill(10, 35, 108, 2, COLOR_BLACK);
}

static void draw_why_smooth_static() {
    st_fill(0, 0, 128, 160, COLOR_WHITE);
    draw_text("POR QUE SUAVIZADO?", 0, 10, COLOR_BLACK, COLOR_WHITE, true);
    st_fill(10, 25, 108, 2, COLOR_BLACK);
    const char* msg = "1. Menos Ancho\n   de Banda.\n\n2. Menos Ruido\n   Electromagnetico\n\n3. Simula cables\n   reales y filtros\n   Coseno Alzado.\n\n4. Evita Interf.\n   Entre Simbolos.";
    draw_text(msg, 5, 40, COLOR_BLACK, COLOR_WHITE, false);
}

static void draw_normal_static(bool smoothed) {
    st_fill(0, 0, 128, 160, COLOR_WHITE);
    st_fill(10, 40, 108, 2, COLOR_BLACK);
    if (smoothed) {
        draw_text("(SUAVIZADO)", 0, 50, 0x07E0, COLOR_WHITE, true); 
    } else {
        draw_text("(NO SUAVIZADO)", 0, 50, 0xF800, COLOR_WHITE, true); 
    }
}

// --- ACTUALIZACIONES DINAMICAS (Solo lo que cambia) ---
static void update_normal_values() {
    char buffer[64];
    // 1. DIBUJAR EL NOMBRE DEL CÓDIGO SIEMPRE (Para que no desaparezca)
    snprintf(buffer, sizeof(buffer), "%-16s", code_names[current_code_index]); 
    draw_text(buffer, 0, 20, COLOR_BLACK, COLOR_WHITE, true);

    // 2. Limpiar SOLO la zona donde va la secuencia (no el título)
    st_fill(0, 80, 128, TFT_HEIGHT - 80, COLOR_WHITE);

    if (strlen(current_binary_sequence) == 0) {
        draw_text("[VACIO]", 0, 80, COLOR_BLACK, COLOR_WHITE, true);
    } else {
        // Usar draw_text que ahora maneja el wrap correctamente
        draw_text(current_binary_sequence, 5, 80, COLOR_BLACK, COLOR_WHITE, false);
    }
}

static void update_rules_text() {
    st_fill(0, 45, 128, 115, COLOR_WHITE);
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "%-16s", code_names[current_code_index]);
    draw_text(buffer, 0, 25, 0xF800, COLOR_WHITE, true);

    const char* desc = "";
    switch(current_code_index) {
        case 0: desc = "NRZ: Nivel Alto=1\nNivel Bajo=0\nSin retorno a 0."; break;
        case 1: desc = "RZ: 1 es pulso\nmitad de tiempo.\nVuelve a 0."; break;
        case 2: desc = "UNIPOLAR:\nSolo voltaje +\npara el 1.\n0 es tierra."; break;
        case 3: desc = "BIPOLAR:\n1 alterna + y -\n0 es centro.\nSin componente DC"; break;
        case 4: desc = "MANCHESTER:\nTransicion en\nmitad de bit.\nSincronizacion."; break;
        case 5: desc = "AMI:\nComo bipolar,\ninvierte 1s.\n0 sin voltaje."; break;
        case 6: desc = "DIFERENCIAL:\n1 cambia nivel.\n0 mantiene nivel."; break;
        case 7: desc = "MULTINIVEL:\nUsa mas niveles\nde voltaje."; break;
    }
    draw_text(desc, 5, 50, COLOR_BLACK, COLOR_WHITE, false);
}

// Nueva función para mostrar mensajes de estado temporales
static void display_status_overlay(const char* msg, uint16_t color) {
    // Dibuja una barra en la parte inferior
    int bar_height = 15;
    int y_pos = TFT_HEIGHT - bar_height;
    
    // Limpiar solo el área de la barra
    st_fill(0, y_pos, TFT_WIDTH, bar_height, COLOR_WHITE);
    
    // Escribir texto
    draw_text(msg, 0, y_pos + 4, color, COLOR_WHITE, true);
}

void app_main(void) {
    // SETUP
    gpio_set_direction(PIN_NUM_BL, GPIO_MODE_OUTPUT); gpio_set_level(PIN_NUM_BL, 1);
    gpio_set_direction(PIN_NUM_DC, GPIO_MODE_OUTPUT); gpio_set_direction(PIN_NUM_RST, GPIO_MODE_OUTPUT);
    
    spi_bus_config_t bc = {
        .mosi_io_num = PIN_NUM_MOSI, .miso_io_num = -1, .sclk_io_num = PIN_NUM_CLK,
        .quadwp_io_num = -1, .quadhd_io_num = -1
    };
    spi_bus_initialize(SPI2_HOST, &bc, SPI_DMA_CH_AUTO);
    
    // AUMENTO DE VELOCIDAD A 20 MHz
    spi_device_interface_config_t dc = {
        .clock_speed_hz = 20000000, .mode = 0, .spics_io_num = PIN_NUM_CS, .queue_size = 7
    };
    spi_bus_add_device(SPI2_HOST, &dc, &spi);
    
    st_init(); 
    lg_init(I2C_NUM_0, I2C_SDA_PIN, I2C_SCL_PIN);
    switches_init(); 
    
    QueueHandle_t b_q = xQueueCreate(4, sizeof(uint8_t));
    QueueHandle_t k_q = xQueueCreate(8, sizeof(char));
    QueueHandle_t w_q = xQueueCreate(5, sizeof(app_wifi_event_t));
    
    control_button_init(b_q); 
    keypad_init(k_q); 
    wifi_app_init(w_q);
    
    lg_load_sequence(current_binary_sequence);
    lg_set_mode(current_code_index);
    
    int face_anim_timer = 0;
    int eye_pos = 0;
    bool force_full_redraw = true;

    while(1) {
        // 1. LECTURA DE SWITCHES
        bool sw_smooth = sw_is_smooth_active() || wifi_force_smooth;
        bool sw_idle   = sw_is_idle_active()   || wifi_force_idle;
        bool sw_rules  = sw_is_info_rules_active();
        bool sw_why    = sw_is_info_why_active();

        system_state_t next_state = STATE_NORMAL_NO_SMOOTH;

        if (sw_idle) {
            next_state = STATE_IDLE_FACE;
        } else {
            if (sw_smooth) {
                next_state = STATE_NORMAL_SMOOTH; 
            } else {
                if (sw_rules) {
                    next_state = STATE_INFO_RULES;
                } else if (sw_why) {
                    next_state = STATE_INFO_WHY;
                } else {
                    next_state = STATE_NORMAL_NO_SMOOTH;
                }
            }
        }

        // 2. TRANSICION
        if (next_state != current_state) {
            current_state = next_state;
            force_full_redraw = true; 
            
            if (current_state == STATE_NORMAL_SMOOTH) {
                lg_set_smoothing(true); lg_start();
            } else if (current_state == STATE_NORMAL_NO_SMOOTH) {
                lg_set_smoothing(false); lg_start();
            } else if (current_state == STATE_IDLE_FACE) {
                lg_stop();
            } else {
                lg_set_smoothing(false); 
            }
        }

        if (force_full_redraw) {
            switch (current_state) {
                case STATE_IDLE_FACE:         draw_face_static(); break;
                case STATE_INFO_RULES:        draw_rules_static(); update_rules_text(); break;
                case STATE_INFO_WHY:          draw_why_smooth_static(); break;
                case STATE_NORMAL_SMOOTH:     draw_normal_static(true); update_normal_values(); break;
                case STATE_NORMAL_NO_SMOOTH:  draw_normal_static(false); update_normal_values(); break;
                default: break;
            }
            force_full_redraw = false;
        }

        // 3. ANIMACIONES
        if (current_state == STATE_IDLE_FACE) {
            face_anim_timer++;
            if (face_anim_timer > 20) { 
                eye_pos = (eye_pos == 0) ? 5 : -5; 
                draw_eyes_update(eye_pos); 
                face_anim_timer = 0;
            }
        }

        // 4. EVENTOS
        uint8_t bev; 
        char kev; 
        app_wifi_event_t wev;
        bool data_changed = false;

        if (xQueueReceive(b_q, &bev, 0)) {
            current_code_index = (current_code_index + 1) % CODE_COUNT;
            lg_set_mode(current_code_index);
            data_changed = true;
        }

        if (xQueueReceive(k_q, &kev, 0)) {
            if (current_state == STATE_NORMAL_SMOOTH || current_state == STATE_NORMAL_NO_SMOOTH) {
                if (isdigit((int)kev)) { 
                    size_t len = strlen(current_binary_sequence);
                    size_t add_len = strlen(key_to_binary_map[kev - '0']);
                    if (len + add_len < LG_MAX_BITS) {
                        strcat(current_binary_sequence, key_to_binary_map[kev - '0']); 
                        data_changed = true;
                    }
                }
                else if (kev == 'A') { 
                      size_t len = strlen(current_binary_sequence);
                      if (len > 0) {
                          current_binary_sequence[len - 1] = 0;
                          data_changed = true;
                      }
                }
                else if (kev == 'B') {
                    strcpy(current_binary_sequence, "");
                    data_changed = true;
                }
                else if (kev == '*') { 
                    // --- INICIO SECUENCIA DE SUBIDA (TECLADO) ---
                    display_status_overlay("Subiendo", COLOR_BLUE);
                    lg_load_sequence(current_binary_sequence); 
                    lg_start(); 
                    
                    vTaskDelay(pdMS_TO_TICKS(2000)); // "Subiendo" por 2 seg

                    display_status_overlay("Listo", COLOR_GREEN);
                    vTaskDelay(pdMS_TO_TICKS(1000)); // "Listo" por 1 seg

                    force_full_redraw = true; // Refrescar pantalla
                    // --------------------------------------------
                }
            }
        }

        if (xQueueReceive(w_q, &wev, 0)) {
            if (wev.type == WIFI_CMD_SET_SEQUENCE) {
                strcpy(current_binary_sequence, wev.str_val);
                data_changed = true;
            } else if (wev.type == WIFI_CMD_SET_MODE) {
                current_code_index = wev.int_val;
                lg_set_mode(current_code_index);
                data_changed = true;
            } else if (wev.type == WIFI_CMD_START) {
                // --- INICIO SECUENCIA DE SUBIDA (WIFI) ---
                display_status_overlay("Subiendo", COLOR_WHITE);
                lg_load_sequence(current_binary_sequence); 
                lg_start();
                
                vTaskDelay(pdMS_TO_TICKS(2000)); // "Subiendo" por 2 seg
                
                display_status_overlay("Listo", COLOR_GREEN);
                vTaskDelay(pdMS_TO_TICKS(1000)); // "Listo" por 1 seg
                
                force_full_redraw = true; // Refrescar pantalla
                // -----------------------------------------
            } else if (wev.type == WIFI_CMD_TOGGLE_SMOOTH) {
                wifi_force_smooth = wev.int_val; 
                force_full_redraw = true;
            } else if (wev.type == WIFI_CMD_TOGGLE_IDLE) {
                wifi_force_idle = wev.int_val;
                force_full_redraw = true;
            }
        }
        
        if (data_changed) {
            if (current_state == STATE_NORMAL_SMOOTH || current_state == STATE_NORMAL_NO_SMOOTH) {
                update_normal_values(); 
            } else if (current_state == STATE_INFO_RULES) {
                update_rules_text();
            }
        }

        vTaskDelay(pdMS_TO_TICKS(20)); 
    }
}