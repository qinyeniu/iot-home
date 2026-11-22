idf_component_register(
    SRCS "bmp280.c" "ens160.c" "aht21.c" "mpu6050.c" "ld2410c.c" "ld2410c_uart.c" "ssd1306.c"
    INCLUDE_DIRS "include"
    REQUIRES driver
    PRIV_REQUIRES freertos iot_log_throttle esp_timer
)
