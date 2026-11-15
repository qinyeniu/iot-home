idf_component_register(
    SRCS "iot_actuator_buzzer.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_timer iot_actuator_core)
