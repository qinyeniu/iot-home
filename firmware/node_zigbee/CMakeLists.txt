cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS
    "../common/iot_sensor_core"
    "../common/iot_i2c_bus"
    "../common/iot_sensor_aht21")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(iot-home-zigbee-node)
