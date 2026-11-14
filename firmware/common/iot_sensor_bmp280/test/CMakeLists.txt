cmake_minimum_required(VERSION 3.16)
project(iot_sensor_bmp280_host_test C)

enable_testing()

add_executable(test_iot_sensor_bmp280
    test_iot_sensor_bmp280.c
    ../iot_sensor_bmp280.c
    ../../iot_sensor_core/iot_sensor_core.c)

target_include_directories(test_iot_sensor_bmp280 PRIVATE
    ../include
    ../../iot_sensor_core/include)

target_compile_options(test_iot_sensor_bmp280 PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_sensor_bmp280 COMMAND test_iot_sensor_bmp280)
