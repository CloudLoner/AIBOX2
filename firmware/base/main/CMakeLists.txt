idf_component_register(
    SRCS "main.c"
    INCLUDE_DIRS "."
    REQUIRES board sys_core net_svc ota_svc app_runtime ui desk_link
)
