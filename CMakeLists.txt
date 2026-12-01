cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "components/fan_timing"
    "components/fan_controller"
    "components/fan_ledc"
    "components/fan_tach"
    "components/fan_hub_spi"
)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(fan_array_hub)
