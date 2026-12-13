idf_component_register(
    SRCS "desk_link.c"
    INCLUDE_DIRS "include"
    REQUIRES driver sys_core board json app_update mbedtls
)
