idf_component_register(
    SRCS "net_svc.c"
    INCLUDE_DIRS "include"
    REQUIRES sys_core ota_svc esp_wifi esp_netif esp_event esp_http_server esp_timer lwip
)
