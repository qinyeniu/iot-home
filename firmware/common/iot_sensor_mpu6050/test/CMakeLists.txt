cmake_minimum_required(VERSION 3.16)
project(iot_sensor_mpu6050_host_test C)

enable_testing()

add_executable(test_iot_sensor_mpu6050
    test_iot_sensor_mpu6050.c
    ../iot_sensor_mpu6050.c
    ../../iot_sensor_core/iot_sensor_core.c
    ../../iot_i2c_bus/iot_i2c_bus.c
    ../../../node_zigbee/tests/host/fakes/fake_i2c.c
    ../../../node_zigbee/tests/host/fakes/fake_semphr.c
    ../../../node_zigbee/tests/host/fakes/fake_hal.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

target_include_directories(test_iot_sensor_mpu6050 PRIVATE
    ../include
    ../../iot_sensor_core/include
    ../../iot_i2c_bus/include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_sensor_mpu6050 PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_sensor_mpu6050 COMMAND test_iot_sensor_mpu6050)

add_executable(test_iot_sensor_mpu6050_lifecycle
    test_iot_sensor_mpu6050_lifecycle.c
    ../iot_sensor_mpu6050.c
    ../../iot_sensor_core/iot_sensor_core.c
    ../../iot_i2c_bus/iot_i2c_bus.c
    ../../../node_zigbee/tests/host/fakes/fake_i2c.c
    ../../../node_zigbee/tests/host/fakes/fake_semphr.c
    ../../../node_zigbee/tests/host/fakes/fake_hal.c
    ../../../node_zigbee/tests/host/fakes/fake_esp_timer.c)

target_include_directories(test_iot_sensor_mpu6050_lifecycle PRIVATE
    ../include
    ../../iot_sensor_core/include
    ../../iot_i2c_bus/include
    ../../../node_zigbee/tests/host/fakes)

target_compile_options(test_iot_sensor_mpu6050_lifecycle PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_sensor_mpu6050_lifecycle
         COMMAND test_iot_sensor_mpu6050_lifecycle)
