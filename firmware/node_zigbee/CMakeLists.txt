cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS
    "../common/iot_sensor_core"
    "../common/iot_i2c_bus"
    "../common/iot_sensor_aht21"
    "../common/iot_sensor_bh1750"
    "../common/iot_sensor_bmp280")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(iot-home-zigbee-node)
