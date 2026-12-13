idf_component_register(
    SRCS "board.c" "board_ioex.c" "board_lcd.c" "board_power.c" "board_imu.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_lcd esp_adc esp_timer
)
