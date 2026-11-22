cmake_minimum_required(VERSION 3.16)
project(iot_node_zigbee_host_tests C)

enable_testing()

add_executable(test_ld2410c_uart_parser
    test_ld2410c_uart_parser.c
    fakes/fake_hal.c)

target_include_directories(test_ld2410c_uart_parser PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/fakes
    ${CMAKE_CURRENT_SOURCE_DIR}/../../components/sensors/include)

target_compile_options(test_ld2410c_uart_parser PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME ld2410c_uart_parser COMMAND test_ld2410c_uart_parser)

add_executable(test_bmp280_contract
    test_bmp280_contract.c
    ../../components/sensors/bmp280.c
    fakes/fake_hal.c
    fakes/fake_i2c.c)
add_executable(test_ens160_contract
    test_ens160_contract.c
    ../../components/sensors/ens160.c
    fakes/fake_hal.c
    fakes/fake_i2c.c)
add_executable(test_mpu6050_contract
    test_mpu6050_contract.c
    ../../components/sensors/mpu6050.c
    fakes/fake_hal.c
    fakes/fake_i2c.c)
add_executable(test_aht21_contract
    test_aht21_contract.c
    ../../components/sensors/aht21.c
    fakes/fake_hal.c
    fakes/fake_i2c.c)

foreach(target IN ITEMS
        test_bmp280_contract
        test_ens160_contract
        test_mpu6050_contract
        test_aht21_contract)
    target_include_directories(${target} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/fakes
        ${CMAKE_CURRENT_SOURCE_DIR}/../../components/sensors/include)
    target_compile_options(${target} PRIVATE
        -Wall
        -Wextra
        -Werror)
endforeach()

add_test(NAME bmp280_contract COMMAND test_bmp280_contract)
add_test(NAME ens160_contract COMMAND test_ens160_contract)
add_test(NAME mpu6050_contract COMMAND test_mpu6050_contract)
add_test(NAME aht21_contract COMMAND test_aht21_contract)

# 旧回退驱动的 contract 测试不再使用 WILL_FAIL：
# 错误 ID、未校准、CRC 错误和无效状态都必须让测试以 0 退出。
