idf_component_register(
    SRCS "iot_actuator_relay.c"
    INCLUDE_DIRS "include"
    REQUIRES driver esp_timer iot_actuator_core)
