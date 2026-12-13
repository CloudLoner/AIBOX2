idf_component_register(
    SRCS "recovery_main.c"
    INCLUDE_DIRS "."
    REQUIRES nvs_flash esp_wifi esp_netif esp_http_server esp_https_ota app_update esp_timer esp-tls
)
