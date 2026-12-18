#!/usr/bin/env sh
set -eu
COMMON_FLAGS="-Wall -Wextra -Werror -std=c11 -Isrc/uartlink -Isrc/apiservice -Isrc/consoleservice -Isrc/uartruntime -Itests/uart_link"
# The API Service. apiservice.c references the entry table of the
# linker script, so every test that links it is linked with the fragment, which
# adds the table to the default linker script of the host. Apart from the
# macros test, the tests give the registry a hand-written table.
# apiservice.c also has the API Service task, so the tests that link it are
# built with the FreeRTOS fake headers and linked with working FreeRTOS fakes
# and a response handler that saves the response.
APISERVICE_FLAGS="-Itests/uart_link/fakes -Isrc"
APISERVICE_SOURCES="src/apiservice/apiservice.c src/apiservice/apiservice_error.c src/apiservice/apiservice_notify.c src/apiservice/apiservice_registry.c src/apiservice/apiservice_meta.c src/apiservice/apiservice_value.c tests/uart_link/apiservice_test_table.c tests/uart_link/apiservice_task_fake.c"
APISERVICE_LINK_FLAGS="-no-pie -Wl,-T,tests/uart_link/apiservice_table.ld"
# The UART runtime tests use a mock of the API Service instead.
APISERVICE_MOCK_SOURCES="tests/uart_link/apiservice_mock.c"
cc $COMMON_FLAGS -Isrc tests/uart_link/test_app_config_priorities.c -o /tmp/app_config_priorities_test
cc -Wall -Wextra -Werror -std=gnu99 -Isrc/uartlink tests/uart_link/test_uartlink_header_gnu99.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uartlink_header_gnu99_test
cc $COMMON_FLAGS tests/uart_link/test_uart_crc.c src/uartlink/uartlink_crc.c -o /tmp/camera_deck_uart_crc_test
cc $COMMON_FLAGS tests/uart_link/test_uart_frame.c tests/uart_link/golden_vectors.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c -o /tmp/camera_deck_uart_frame_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link_callback.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_callback_test
cc $COMMON_FLAGS tests/uart_link/test_uartlink_initiator_fixture.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c -o /tmp/uartlink_initiator_fixture_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link_sim.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_sim_test
cc $COMMON_FLAGS $APISERVICE_FLAGS tests/uart_link/test_apiservice.c $APISERVICE_SOURCES $APISERVICE_LINK_FLAGS -o /tmp/apiservice_test
cc $COMMON_FLAGS $APISERVICE_FLAGS tests/uart_link/test_apiservice_var.c $APISERVICE_SOURCES $APISERVICE_LINK_FLAGS -o /tmp/apiservice_var_test
cc $COMMON_FLAGS tests/uart_link/test_uarttransport_rx_ring.c src/uartruntime/uarttransport_rx_ring.c -o /tmp/uarttransport_rx_ring_test
cc $COMMON_FLAGS tests/uart_link/test_uartruntime_core.c tests/uart_link/golden_vectors.c tests/uart_link/runtime_sim.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c src/uartruntime/uartruntime_core.c $APISERVICE_MOCK_SOURCES src/consoleservice/consoleservice.c -o /tmp/uartruntime_core_test
# The only test that uses the entry table of the linker.
cc $COMMON_FLAGS $APISERVICE_FLAGS tests/uart_link/test_apiservice_macros.c $APISERVICE_SOURCES $APISERVICE_LINK_FLAGS -o /tmp/apiservice_macros_test
# The camera paths of camera_api.c, from its registration lines, with the
# camera and streamer functions stubbed.
cc $COMMON_FLAGS $APISERVICE_FLAGS -Isrc/camera -Isrc/mjpegstreamer tests/uart_link/test_camera_api.c src/camera/camera_api.c $APISERVICE_SOURCES $APISERVICE_LINK_FLAGS -o /tmp/camera_api_test
# The scan state that the camera paths answer from while the camera starts.
cc $COMMON_FLAGS $APISERVICE_FLAGS -Isrc/camera tests/uart_link/test_camera_scan_state.c src/camera/camera_scan_state.c $APISERVICE_SOURCES $APISERVICE_LINK_FLAGS -o /tmp/camera_scan_state_test
/tmp/camera_deck_uartlink_header_gnu99_test
/tmp/app_config_priorities_test
/tmp/camera_deck_uart_crc_test
/tmp/camera_deck_uart_frame_test
/tmp/camera_deck_uart_link_test
/tmp/camera_deck_uart_link_callback_test
/tmp/uartlink_initiator_fixture_test
/tmp/camera_deck_uart_link_sim_test
/tmp/apiservice_test
/tmp/apiservice_var_test
/tmp/uarttransport_rx_ring_test
/tmp/uartruntime_core_test
/tmp/apiservice_macros_test
/tmp/camera_api_test
/tmp/camera_scan_state_test
# A sensor function checks the sensor with sensor_check_nt99141(), which also
# answers busy while the camera starts. A direct comparison would skip that.
if grep -nE "s_sensor *[!=]= *SENSOR_" src/camera/*.c; then
    echo "camera_sensor.c: check the sensor with sensor_check_nt99141()" >&2
    exit 1
fi
sh tests/uart_link/test_check_apiservice_paths.sh
sh tests/uart_link/test_apiservice_macro_errors.sh
sh tests/uart_link/test_uartruntime_config.sh

cc $COMMON_FLAGS tests/uart_link/test_console_service.c src/consoleservice/consoleservice.c -o /tmp/consoleservice_test
/tmp/consoleservice_test
# printf() output reaches the console only in debug builds.
cc $COMMON_FLAGS -DCONFIG_CAMERA_DECK_DEBUG=1 tests/uart_link/test_console_service.c src/consoleservice/consoleservice.c -o /tmp/consoleservice_debug_test
/tmp/consoleservice_debug_test
cc $COMMON_FLAGS -Itests/uart_link/fakes -Isrc -Ibsp/camera_deck -DCONFIG_DISABLE_CONSOLE -DCONFIG_CAMERA_DECK_DEBUG=1 tests/uart_link/test_uartruntime_wakeup.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c src/uartruntime/uartruntime.c src/uartruntime/uartruntime_core.c $APISERVICE_MOCK_SOURCES src/consoleservice/consoleservice.c -o /tmp/uartruntime_wakeup_test
/tmp/uartruntime_wakeup_test
