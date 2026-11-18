cmake_minimum_required(VERSION 3.16)
project(iot_log_throttle_host_test C)

enable_testing()

add_executable(test_iot_log_throttle
    test_iot_log_throttle.c
    ../iot_log_throttle.c)

target_include_directories(test_iot_log_throttle PRIVATE
    ../include)

target_compile_options(test_iot_log_throttle PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_log_throttle COMMAND test_iot_log_throttle)
