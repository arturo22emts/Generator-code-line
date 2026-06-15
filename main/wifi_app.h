#ifndef wifi_app.h
#define wifi_app.h

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Tipos de comando manejados por la web
typedef enum {
    WIFI_CMD_SET_SEQUENCE = 0,
    WIFI_CMD_SET_MODE,
    WIFI_CMD_TOGGLE_SMOOTH,
    WIFI_CMD_TOGGLE_IDLE,
    WIFI_CMD_START,
} wifi_cmd_type_t;

// Estructura de evento que se pasa por la cola
typedef struct {
    wifi_cmd_type_t type;
    union {
        int int_val;
        char str_val[128];
    };
} app_wifi_event_t;

void wifi_app_init(QueueHandle_t main_queue); // inicializa AP y servidor web

#ifdef __cplusplus
}
#endif

#endif // WIFI_APP_H
