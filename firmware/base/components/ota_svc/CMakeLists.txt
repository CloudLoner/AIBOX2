idf_component_register(
    SRCS "ota_svc.c"
    INCLUDE_DIRS "include"
    REQUIRES sys_core esp_https_ota app_update nvs_flash json esp_http_client
    PRIV_REQUIRES mbedtls
)
