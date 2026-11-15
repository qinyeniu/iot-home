idf_component_register(SRCS "iot_sensor_ld2410c.c"
                       INCLUDE_DIRS "include"
                       REQUIRES iot_sensor_core driver esp_timer freertos)
