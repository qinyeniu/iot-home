cmake_minimum_required(VERSION 3.16)
project(iot_sensor_bh1750_host_test C)

enable_testing()

add_executable(test_iot_sensor_bh1750
    test_iot_sensor_bh1750.c
    ../iot_sensor_bh1750.c)

target_include_directories(test_iot_sensor_bh1750 PRIVATE
    ../include
    ../../iot_sensor_core/include)

target_compile_options(test_iot_sensor_bh1750 PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_sensor_bh1750 COMMAND test_iot_sensor_bh1750)
