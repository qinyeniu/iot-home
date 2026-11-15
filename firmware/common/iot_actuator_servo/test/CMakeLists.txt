cmake_minimum_required(VERSION 3.16)
project(iot_actuator_servo_host_test C)

enable_testing()

add_executable(test_iot_actuator_servo
    test_iot_actuator_servo.c
    ../iot_actuator_servo.c
    ../../iot_actuator_core/iot_actuator_core.c
    ../../../node_zigbee/tests/host/fakes/fake_gpio.c
    ../../../node_zigbee/tests/host/fakes/fake_ledc.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

target_include_directories(test_iot_actuator_servo PRIVATE
    ../include
    ../../iot_actuator_core/include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_actuator_servo PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_actuator_servo COMMAND test_iot_actuator_servo)
