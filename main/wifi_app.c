#include "wifi_app.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_system.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "esp_http_server.h"

static const char *TAG = "wifi_app";
static QueueHandle_t g_main_queue = NULL;

/* --- PÁGINA WEB --- */
static const char *html_page =
"<!DOCTYPE html><html><head><meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
"<style>"
"body{font-family:sans-serif;text-align:center;background:#222;color:#fff;padding:10px;} "
"button{font-size:16px;padding:12px;width:45%;margin:5px;border-radius:5px;cursor:pointer;border:none;} "
".btn-g{background:#28a745;color:#fff} .btn-r{background:#dc3545;color:#fff} "
".btn-b{background:#17a2b8;color:#fff} .btn-y{background:#ffc107;color:#000} "
"input{padding:10px;width:80%;font-size:18px;text-align:center;margin-bottom:10px;} "
"h3{border-bottom:1px solid #555;padding-bottom:5px;margin-top:20px;} "
"</style></head><body>"
"<h2>Panel de Control S3</h2>"

"<h3>Secuencia Binaria</h3>"
"<input type=\"text\" id=\"seq\" placeholder=\"Ej: 10110\" oninput=\"this.value=this.value.replace(/[^01]/g,'')\">"
"<br><button class=\"btn-g\" onclick=\"cmd('/api/seq', document.getElementById('seq').value)\">SUBIR SEQ</button>"
"<button class=\"btn-r\" onclick=\"cmd('/api/seq', '');document.getElementById('seq').value=''\">BORRAR</button>"

"<h3>Codigo de Linea</h3>"
"<select id=\"mode\" style=\"padding:10px;font-size:16px;width:90%;margin-bottom:10px;\">"
"<option value=\"0\">NRZ</option><option value=\"1\">RZ</option><option value=\"2\">UNIPOLAR</option>"
"<option value=\"3\">BIPOLAR</option><option value=\"4\">MANCHESTER</option><option value=\"5\">AMI</option>"
"<option value=\"6\">DIFERENCIAL</option><option value=\"7\">MULTINIVEL</option></select>"
"<br><button class=\"btn-b\" onclick=\"cmd('/api/mode', document.getElementById('mode').value)\">CAMBIAR MODO</button>"

"<h3>Controles Especiales</h3>"
"<p>Suavizado (Senoidal vs Cuadrado)</p>"
"<button class=\"btn-y\" onclick=\"cmd('/api/toggle_smooth', '1')\">SUAVIZADO ON</button>"
"<button class=\"btn-y\" onclick=\"cmd('/api/toggle_smooth', '0')\">SUAVIZADO OFF</button>"
"<p>Modo Espera (Carita)</p>"
"<button class=\"btn-r\" onclick=\"cmd('/api/toggle_idle', '1')\">CARITA ON</button>"
"<button class=\"btn-g\" onclick=\"cmd('/api/toggle_idle', '0')\">CARITA OFF</button>"

"<hr><p style=\"font-size:12px;color:#aaa;\">Nota: Los switches fisicos tienen prioridad sobre estos controles.</p>"

"<script>"
"function cmd(url, val){"
"  fetch(url, {method:'POST', body:val})"
"  .then(r=>{if(r.ok)console.log('OK');else alert('Error');})"
"  .catch(e=>alert('Fallo conexion'));"
"}"
"</script>"
"</body></html>";

/* --- HANDLERS --- */

static esp_err_t root_get_handler(httpd_req_t *req) {
    httpd_resp_send(req, html_page, HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

// Handler seguro que lee req->content_len en bucle y envia evento a la cola
static esp_err_t generic_post_handler(httpd_req_t *req, wifi_cmd_type_t cmd_type) {
    if (g_main_queue == NULL) {
        ESP_LOGE(TAG, "Queue no inicializada!");
        // enviar 500
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    size_t content_len = req->content_len;
    ESP_LOGI(TAG, "POST %s content_len=%u", req->uri, (unsigned)content_len);

    // permitir cuerpo vacío (por ejemplo BORRAR)
    if (content_len == 0) {
        app_wifi_event_t ev = { .type = cmd_type };
        if (cmd_type == WIFI_CMD_SET_SEQUENCE) {
            ev.str_val[0] = '\0';
        } else {
            ev.int_val = 0;
        }
        if (xQueueSend(g_main_queue, &ev, pdMS_TO_TICKS(10)) != pdPASS) {
            ESP_LOGW(TAG, "No se pudo enviar evento (cola llena?)");
        }
        httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
        return ESP_OK;
    }

    // Buffer dinámico en heap para evitar consumir mucha pila
    const size_t buf_size = 256; // ajusta si esperas cadenas mayores
    char *buf = calloc(1, buf_size);
    if (buf == NULL) {
        ESP_LOGE(TAG, "calloc fallo");
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    size_t received = 0;
    while (received < content_len) {
        size_t to_read = content_len - received;
        if (to_read > (buf_size - 1 - received)) to_read = buf_size - 1 - received;

        int ret = httpd_req_recv(req, buf + received, to_read);
        if (ret < 0) {
            ESP_LOGE(TAG, "httpd_req_recv error: %d", ret);
            free(buf);
            return ESP_FAIL;
        } else if (ret == 0) {
            // no hay más datos por ahora
            break;
        }
        received += ret;

        // Si el contenido es mayor que nuestro buffer, advierte y trunca
        if (received >= buf_size - 1 && received < content_len) {
            ESP_LOGW(TAG, "Payload truncado a %u bytes (contenido mayor).", (unsigned)received);
            // optar por romper y procesar lo recibido
            break;
        }
    }
    buf[received] = '\0';

    app_wifi_event_t ev;
    ev.type = cmd_type;

    if (cmd_type == WIFI_CMD_SET_SEQUENCE) {
        strncpy(ev.str_val, buf, sizeof(ev.str_val) - 1);
        ev.str_val[sizeof(ev.str_val) - 1] = '\0';
    } else {
        ev.int_val = atoi(buf); // si no es numérico -> 0
    }

    if (xQueueSend(g_main_queue, &ev, pdMS_TO_TICKS(10)) != pdPASS) {
        ESP_LOGW(TAG, "No se pudo enviar evento a la cola (llena?)");
    }

    // Si es secuencia y no está vacía, mandamos señal de START automáticamente
    if (cmd_type == WIFI_CMD_SET_SEQUENCE && strlen(buf) > 0) {
        vTaskDelay(pdMS_TO_TICKS(20));
        app_wifi_event_t ev_start;
        ev_start.type = WIFI_CMD_START;
        if (xQueueSend(g_main_queue, &ev_start, pdMS_TO_TICKS(10)) != pdPASS) {
            ESP_LOGW(TAG, "No se pudo enviar START a la cola");
        }
    }

    free(buf);
    httpd_resp_send(req, "OK", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

// Wrappers
static esp_err_t seq_handler(httpd_req_t *req)    { return generic_post_handler(req, WIFI_CMD_SET_SEQUENCE); }
static esp_err_t mode_handler(httpd_req_t *req)   { return generic_post_handler(req, WIFI_CMD_SET_MODE); }
static esp_err_t smooth_handler(httpd_req_t *req) { return generic_post_handler(req, WIFI_CMD_TOGGLE_SMOOTH); }
static esp_err_t idle_handler(httpd_req_t *req)   { return generic_post_handler(req, WIFI_CMD_TOGGLE_IDLE); }

/* --- INIT / WEB SERVER --- */

static void wifi_event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data) {
    if (event_id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "Estacion conectada al AP");
    } else if (event_id == WIFI_EVENT_AP_STADISCONNECTED) {
        ESP_LOGI(TAG, "Estacion desconectada del AP");
    }
}

static httpd_handle_t start_webserver(void) {
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    httpd_handle_t server = NULL;

    if (httpd_start(&server, &config) == ESP_OK) {
        httpd_uri_t u_root = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = root_get_handler,
            .user_ctx = NULL
        };
        httpd_register_uri_handler(server, &u_root);

        httpd_uri_t u_seq = {
            .uri = "/api/seq",
            .method = HTTP_POST,
            .handler = seq_handler
        };
        httpd_register_uri_handler(server, &u_seq);

        httpd_uri_t u_mode = {
            .uri = "/api/mode",
            .method = HTTP_POST,
            .handler = mode_handler
        };
        httpd_register_uri_handler(server, &u_mode);

        httpd_uri_t u_smooth = {
            .uri = "/api/toggle_smooth",
            .method = HTTP_POST,
            .handler = smooth_handler
        };
        httpd_register_uri_handler(server, &u_smooth);

        httpd_uri_t u_idle = {
            .uri = "/api/toggle_idle",
            .method = HTTP_POST,
            .handler = idle_handler
        };
        httpd_register_uri_handler(server, &u_idle);
    } else {
        ESP_LOGE(TAG, "Failed to start HTTP server");
    }
    return server;
}

void wifi_app_init(QueueHandle_t main_queue) {
    g_main_queue = main_queue;

    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    // registrar handler de eventos wifi
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL, NULL));

    wifi_config_t wifi_config = {
        .ap = {
            .ssid = "ESP32_S3_Generator",
            .ssid_len = 0,
            .channel = 1,
            .password = "12345678",
            .max_connection = 4,
            .authmode = WIFI_AUTH_WPA_WPA2_PSK
        },
    };

    if (strlen("12345678") == 0) {
        wifi_config.ap.authmode = WIFI_AUTH_OPEN;
    }

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    ESP_LOGI(TAG, "Wi-Fi AP Iniciado. SSID: %s Pass: %s", wifi_config.ap.ssid, "12345678");

    start_webserver();
}
