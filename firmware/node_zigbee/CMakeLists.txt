cmake_minimum_required(VERSION 3.16)

list(APPEND EXTRA_COMPONENT_DIRS
    "../common/iot_driver_base"
    "../common/iot_usb_serial_jtag"
    "../common/iot_log_throttle"
    "../common/iot_sensor_core"
    "../common/iot_i2c_bus"
    "../common/iot_sensor_aht21"
    "../common/iot_sensor_bh1750"
    "../common/iot_sensor_bmp280"
    "../common/iot_sensor_mpu6050"
    "../common/iot_sensor_ens160"
    "../common/iot_sensor_ld2410c"
    "../common/iot_actuator_core"
    "../common/iot_actuator_relay")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(iot-home-zigbee-node)
