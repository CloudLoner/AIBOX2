idf_component_register(
    SRCS "ui.c" "ui_apps.c" "ui_font_cn.c" "ui_font_ext.c" "ui_font_ipa.c" "ui_font_vocab_cn.c" "ui_pet_sprites.c"
    INCLUDE_DIRS "include"
    REQUIRES board sys_core net_svc ota_svc app_runtime desk_link lvgl esp_lcd esp_timer spi_flash fatfs
)
