cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS
    "../common/iot_actuator_core"
    "../common/iot_actuator_relay"
    "../common/iot_actuator_buzzer"
    "../common/iot_actuator_fan"
    "../common/iot_actuator_servo"
    "../common/iot_actuator_ws2812")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(iot-home-control-node)
