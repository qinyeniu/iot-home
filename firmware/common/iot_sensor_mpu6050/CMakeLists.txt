idf_component_register(SRCS "iot_sensor_mpu6050.c"
                       INCLUDE_DIRS "include"
                       REQUIRES iot_sensor_core iot_i2c_bus esp_timer freertos log)
