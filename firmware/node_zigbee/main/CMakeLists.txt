idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES sensors driver esp_timer nvs_flash freertos esp_system log iot_sensor_core iot_i2c_bus iot_sensor_aht21 iot_sensor_bh1750 iot_sensor_bmp280 iot_sensor_mpu6050 iot_sensor_ens160 iot_sensor_ld2410c iot_actuator_relay iot_usb_serial_jtag iot_log_throttle espressif__esp-zigbee-lib)
