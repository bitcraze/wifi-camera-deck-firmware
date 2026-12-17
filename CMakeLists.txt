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

# Debug build, set by `just build-debug`. An environment variable is used
# because the SDK's project.build passes only a fixed list of -D options from
# make to CMake. CMake is configured on every make, so it is read on every
# build.
if("$ENV{CAMERA_DECK_DEBUG}" STREQUAL "1")
    message(STATUS "Camera Deck debug build")
    sdk_add_compile_definitions(-DCONFIG_CAMERA_DECK_DEBUG=1)
endif()

# The firmware version header, regenerated on every build.
set(CAMERA_DECK_VERSION_DIR ${CMAKE_BINARY_DIR}/camera_deck_version)
add_custom_target(camera_deck_version
    COMMAND ${CMAKE_COMMAND}
            -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
            -DOUTPUT=${CAMERA_DECK_VERSION_DIR}/camera_deck_version.h
            -P ${CMAKE_CURRENT_SOURCE_DIR}/scripts/generate-version-header.cmake
    BYPRODUCTS ${CAMERA_DECK_VERSION_DIR}/camera_deck_version.h
    COMMENT "Generating the firmware version header"
    VERBATIM)
add_dependencies(app camera_deck_version)
sdk_add_include_directories(${CAMERA_DECK_VERSION_DIR})

# src/wifi/wifi_scan_hook.c reads the channel width of the APs found by a scan
# from the beacons that the WiFi library of the SDK handles.
sdk_add_link_options(-Wl,--wrap=rxu_mgt_ind_get_rssi
                     -Wl,--wrap=wifi_mgmr_scan_beacon_save)

# src/wifi/wifi_auth_hook.c sees the answer of an AP to a WPA3 password.
sdk_add_link_options(-Wl,--wrap=sme_external_auth_mgmt_rx)

sdk_set_main_file(src/main.c)

project(camera_deck_firmware)

# Check the API Service paths before the firmware is linked.
# If it fails, no image is produced.
# src/main.c is compiled into the ELF target and not into libapp.a, so the
# object files of the ELF target are checked too.
# 24 is sizeof(apiservice_state_entry_t), 16 is sizeof(apiservice_cmd_entry_t)
# and 20 is sizeof(apiservice_contract_entry_t), checked by _Static_asserts in
# src/apiservice/apiservice_registry.c.
add_custom_command(TARGET ${proj_name}.elf PRE_LINK
    COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-apiservice-paths.sh
            ${CROSS_COMPILE}readelf 24 16 20 $<TARGET_FILE:app>
            $<TARGET_OBJECTS:${proj_name}.elf>
    COMMENT "Checking API Service paths"
    VERBATIM
    COMMAND_EXPAND_LISTS)
