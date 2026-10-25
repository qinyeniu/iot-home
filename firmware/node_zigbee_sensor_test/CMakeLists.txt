cmake_minimum_required(VERSION 3.16)

# 复用 node_zigbee 的独立传感器组件（保持单份源码）
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../node_zigbee/components")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(iot-home-sensor-test)