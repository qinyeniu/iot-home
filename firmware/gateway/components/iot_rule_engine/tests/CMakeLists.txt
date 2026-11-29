cmake_minimum_required(VERSION 3.16)
project(iot_rule_engine_host_test C)

enable_testing()

if(NOT DEFINED CJSON_DIR)
    message(FATAL_ERROR "CJSON_DIR is required (ESP-IDF components/json/cJSON)")
endif()

add_executable(test_iot_rule_engine
    test_iot_rule_engine.c
    host_stubs.c
    ../iot_rule_engine.c
    ${CJSON_DIR}/cJSON.c)

target_include_directories(test_iot_rule_engine PRIVATE
    include
    ..
    ../include
    ${CJSON_DIR})

target_compile_options(test_iot_rule_engine PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME iot_rule_engine COMMAND test_iot_rule_engine)
