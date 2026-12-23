cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(box3_hub)
# Idle skull art (spiffs/idle_*.jpg, 320x240) flashes with firmware.
spiffs_create_partition_image(spiffs spiffs FLASH_IN_PROJECT)
