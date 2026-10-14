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

# Check the Control Service paths before the firmware is linked.
# If it fails, no image is produced.
# src/main.c is compiled into the ELF target and not into libapp.a, so the
# object files of the ELF target are checked too.
add_custom_command(TARGET ${proj_name}.elf PRE_LINK
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-control-paths.sh
            ${CROSS_COMPILE}readelf $<TARGET_FILE:app>
            $<TARGET_OBJECTS:${proj_name}.elf>
    COMMENT "Checking Control Service paths"
    VERBATIM
    COMMAND_EXPAND_LISTS)

# Write the table of contents of the Control Service paths next to the ELF.
# If it fails, the build fails.
add_custom_command(TARGET ${proj_name}.elf POST_BUILD
    COMMAND python3 ${CMAKE_CURRENT_SOURCE_DIR}/scripts/create-control-service-toc.py
            ${CROSS_COMPILE}readelf $<TARGET_FILE:${proj_name}.elf>
            $<TARGET_FILE_DIR:${proj_name}.elf>/control-service-toc.yaml
    COMMENT "Writing Control Service table of contents"
    VERBATIM)
