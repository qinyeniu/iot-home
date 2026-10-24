idf_component_register(
    SRCS "bmp280.c" "ens160.c" "aht21.c" "mpu6050.c" "ld2410c.c"
    INCLUDE_DIRS "include"
    REQUIRES driver
    PRIV_REQUIRES freertos
)