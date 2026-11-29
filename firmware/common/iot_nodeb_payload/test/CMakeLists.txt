cmake_minimum_required(VERSION 3.16)
project(iot_nodeb_payload_host_test C)

enable_testing()

if(NOT DEFINED CJSON_DIR)
    message(FATAL_ERROR "CJSON_DIR is required (ESP-IDF components/json/cJSON)")
endif()

add_executable(test_iot_nodeb_payload
    test_iot_nodeb_payload.c
    ../iot_nodeb_payload.c
    ../../../node_control/main/node_control_command.c
    ${CJSON_DIR}/cJSON.c)

target_include_directories(test_iot_nodeb_payload PRIVATE
    ../include
    ../../../node_control/main
    ${CJSON_DIR})

target_compile_options(test_iot_nodeb_payload PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_nodeb_payload COMMAND test_iot_nodeb_payload)
