cmake_minimum_required(VERSION 3.16)
project(node_control_host_test C)

enable_testing()

add_executable(test_node_control_command
    test_node_control_command.c
    ../../main/node_control_command.c)

target_include_directories(test_node_control_command PRIVATE
    ../../main)

target_compile_options(test_node_control_command PRIVATE
    -Wall
    -Wextra
    -Werror)

add_test(NAME node_control_command COMMAND test_node_control_command)
