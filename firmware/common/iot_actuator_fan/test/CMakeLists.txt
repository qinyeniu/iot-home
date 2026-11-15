cmake_minimum_required(VERSION 3.16)
project(iot_actuator_fan_host_test C)

enable_testing()

add_executable(test_iot_actuator_fan
    test_iot_actuator_fan.c
    ../iot_actuator_fan.c
    ../../iot_actuator_core/iot_actuator_core.c
    ../../../node_zigbee/tests/host/fakes/fake_gpio.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

target_include_directories(test_iot_actuator_fan PRIVATE
    ../include
    ../../iot_actuator_core/include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_actuator_fan PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_actuator_fan COMMAND test_iot_actuator_fan)
