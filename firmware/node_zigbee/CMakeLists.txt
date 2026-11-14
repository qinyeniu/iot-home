cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS "../common/iot_sensor_core")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(iot-home-zigbee-node)
