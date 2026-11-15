cmake_minimum_required(VERSION 3.16)
project(iot_actuator_ws2812_host_test C)

enable_testing()

add_executable(test_iot_actuator_ws2812
    test_iot_actuator_ws2812.c
    ../iot_actuator_ws2812.c
    ../../iot_actuator_core/iot_actuator_core.c
    ../../../node_zigbee/tests/host/fakes/fake_gpio.c
    ../../../node_zigbee/tests/host/fakes/fake_rmt.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

target_include_directories(test_iot_actuator_ws2812 PRIVATE
    ../include
    ../../iot_actuator_core/include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_actuator_ws2812 PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_actuator_ws2812 COMMAND test_iot_actuator_ws2812)
