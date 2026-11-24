get_filename_component(PROJECT_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
include("${PROJECT_ROOT}/proj.conf")

# The SDK UART console is not supported: stdout reaches the Crazyflie through
# the bitcraze.console service.
if(NOT CONFIG_DISABLE_CONSOLE)
    message(FATAL_ERROR "SDK UART console must be disabled")
endif()
