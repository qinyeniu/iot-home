cmake_minimum_required(VERSION 3.16)
project(iot_i2c_bus_host_test C)

enable_testing()

add_executable(test_iot_i2c_bus
    test_iot_i2c_bus.c
    ../iot_i2c_bus.c
    ../../../node_zigbee/tests/host/fakes/fake_i2c.c
    ../../../node_zigbee/tests/host/fakes/fake_semphr.c)

target_include_directories(test_iot_i2c_bus PRIVATE
    ../include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_i2c_bus PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_i2c_bus COMMAND test_iot_i2c_bus)
