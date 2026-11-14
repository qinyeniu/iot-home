cmake_minimum_required(VERSION 3.16)
project(iot_sensor_bh1750_host_test C)

enable_testing()

add_executable(test_iot_sensor_bh1750
    test_iot_sensor_bh1750.c
    ../iot_sensor_bh1750.c
    ../../iot_sensor_core/iot_sensor_core.c
    ../../iot_i2c_bus/iot_i2c_bus.c
    ../../../node_zigbee/tests/host/fakes/fake_i2c.c
    ../../../node_zigbee/tests/host/fakes/fake_semphr.c
    ../../../node_zigbee/tests/host/fakes/fake_hal.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

target_include_directories(test_iot_sensor_bh1750 PRIVATE
    ../include
    ../../iot_sensor_core/include
    ../../iot_i2c_bus/include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_sensor_bh1750 PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_sensor_bh1750 COMMAND test_iot_sensor_bh1750)
