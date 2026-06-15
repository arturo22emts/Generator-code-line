idf_component_register(
    SRCS "Codigos_line.c" "main.c"
         "Control_button.c"
         "codigos_line.c"
         "Teclado_Mat.c"
         "wifi_app.c"
         "Switch.c"      # <-- Se agregó este archivo nuevo
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_wifi esp_http_server driver esp_timer
)