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
