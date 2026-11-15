idf_component_register(
    SRCS "iot_actuator_ws2812.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_timer iot_actuator_core)
