cmake_minimum_required(VERSION 3.16)
project(iot_sensor_ld2410c_host_test C)

enable_testing()

set(LD2410C_TEST_SOURCES
    ../iot_sensor_ld2410c.c
    ../../iot_sensor_core/iot_sensor_core.c
    ../../../node_zigbee/tests/host/fakes/fake_hal.c
    ../../../node_zigbee/tests/host/fakes/fake_gpio.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

add_executable(test_iot_sensor_ld2410c
    test_iot_sensor_ld2410c.c
    ${LD2410C_TEST_SOURCES})

add_executable(test_iot_sensor_ld2410c_lifecycle
    test_iot_sensor_ld2410c_lifecycle.c
    ${LD2410C_TEST_SOURCES})

foreach(target IN ITEMS
        test_iot_sensor_ld2410c
        test_iot_sensor_ld2410c_lifecycle)
    target_include_directories(${target} PRIVATE
        ../include
        ../../iot_sensor_core/include
        ../../../node_zigbee/tests/host/fakes)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Werror)
endforeach()

add_test(NAME iot_sensor_ld2410c COMMAND test_iot_sensor_ld2410c)
add_test(NAME iot_sensor_ld2410c_lifecycle
         COMMAND test_iot_sensor_ld2410c_lifecycle)
