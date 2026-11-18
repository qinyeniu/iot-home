cmake_minimum_required(VERSION 3.16)
project(iot_usb_serial_jtag_host_test C)

enable_testing()

add_executable(test_iot_usb_sleep_policy
    test_iot_usb_sleep_policy.c
    ../iot_usb_sleep_policy.c)

target_include_directories(test_iot_usb_sleep_policy PRIVATE
    ../include)

target_compile_options(test_iot_usb_sleep_policy PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_usb_sleep_policy COMMAND test_iot_usb_sleep_policy)
