idf_component_register(SRCS "main.c"
                       INCLUDE_DIRS "."
                       REQUIRES sensors driver esp_timer nvs_flash freertos esp_system log iot_sensor_core espressif__esp-zigbee-lib)
