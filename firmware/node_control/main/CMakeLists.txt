idf_component_register(
    SRCS "main.c" "node_control_command.c"
    INCLUDE_DIRS "."
    REQUIRES
        driver
        esp_timer
        nvs_flash
        freertos
        esp_system
        log
        iot_actuator_core
        iot_actuator_relay
        iot_actuator_buzzer
        iot_actuator_fan
        iot_actuator_servo
        iot_actuator_ws2812
        espressif__esp-zigbee-lib)
