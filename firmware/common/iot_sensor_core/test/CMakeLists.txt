cmake_minimum_required(VERSION 3.16)
project(iot_sensor_core_host_test C)

enable_testing()

add_executable(test_iot_sensor_core
    test_iot_sensor_core.c
    ../iot_sensor_core.c)

target_include_directories(test_iot_sensor_core PRIVATE ../include)

target_compile_options(test_iot_sensor_core PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_sensor_core COMMAND test_iot_sensor_core)
