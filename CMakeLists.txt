cmake_minimum_required(VERSION 3.15)

include(proj.conf)

find_package(qcc74x_sdk REQUIRED HINTS $ENV{QCC74x_SDK_BASE})

file(GLOB_RECURSE APP_SOURCES src/*.c)
list(FILTER APP_SOURCES EXCLUDE REGEX ".*/main\\.c$")
target_sources(app PRIVATE ${APP_SOURCES})

file(GLOB APP_SUBDIR_CANDIDATES LIST_DIRECTORIES true src/*)
set(APP_SUBDIRS "")
foreach(item ${APP_SUBDIR_CANDIDATES})
    if(IS_DIRECTORY ${item})
        list(APPEND APP_SUBDIRS ${item})
    endif()
endforeach()

sdk_add_include_directories(. src ${APP_SUBDIRS} config bsp/common/image_sensor)

if(CONFIG_ENABLE_UART_RUNTIME)
    sdk_add_compile_definitions(-DCONFIG_ENABLE_UART_RUNTIME=1)
endif()

if(CONFIG_DISABLE_CONSOLE)
    sdk_add_compile_definitions(-DCONFIG_DISABLE_CONSOLE=1)
endif()

sdk_set_main_file(src/main.c)

project(camera_deck_firmware)

# Check the Control Service paths before the firmware is linked. A bad or
# duplicate path fails the build, so no image is produced.
add_custom_command(TARGET ${proj_name}.elf PRE_LINK
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-control-paths.sh
            ${CROSS_COMPILE}readelf $<TARGET_FILE:app>
    COMMENT "Checking Control Service paths"
    VERBATIM)
