cmake_minimum_required(VERSION 3.15)

include(proj.conf)

find_package(qcc74x_sdk REQUIRED HINTS $ENV{QCC74x_SDK_BASE})

target_sources(app PRIVATE
    src/camera.c
    src/jpeg_head.c
    src/led.c
    src/udp_server.c
)

sdk_add_include_directories(. src config bsp/common/image_sensor)

sdk_set_main_file(src/main.c)

project(camera_deck_firmware)
