#!/usr/bin/env sh
set -eu
COMMON_FLAGS="-Wall -Wextra -Werror -std=c11 -Isrc/uartlink -Isrc/controlservice -Isrc/consoleservice -Isrc/uartruntime -Isrc/uarttransport -Itests/uart_link"
# The Control Service. controlservice.c references the entry table of the
# linker script, so every test that links it is linked with the fragment, which
# adds the table to the default linker script of the host. Apart from the
# macros test, the tests give the registry a hand-written table.
# controlservice.c also has the control task, so the tests that link it are
# built with the FreeRTOS fake headers and linked with working FreeRTOS fakes
# and a response handler that saves the response.
CONTROL_FLAGS="-Itests/uart_link/fakes -Isrc"
CONTROL_SOURCES="src/controlservice/controlservice.c src/controlservice/controlservice_error.c src/controlservice/controlservice_notify.c src/controlservice/controlservice_registry.c src/controlservice/controlservice_helpers.c src/controlservice/controlservice_meta.c src/controlservice/controlservice_value.c tests/uart_link/control_test_table.c tests/uart_link/controlservice_task_fake.c"
CONTROL_LINK_FLAGS="-no-pie -Wl,-T,tests/uart_link/control_table.ld"
# The UART runtime tests use a mock of the Control Service instead.
CONTROL_MOCK_SOURCES="tests/uart_link/controlservice_mock.c"
cc $COMMON_FLAGS -Isrc tests/uart_link/test_app_config_priorities.c -o /tmp/app_config_priorities_test
cc -Wall -Wextra -Werror -std=gnu99 -Isrc/uartlink tests/uart_link/test_uartlink_header_gnu99.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uartlink_header_gnu99_test
cc $COMMON_FLAGS tests/uart_link/test_uart_crc.c src/uartlink/uartlink_crc.c -o /tmp/camera_deck_uart_crc_test
cc $COMMON_FLAGS tests/uart_link/test_uart_frame.c tests/uart_link/golden_vectors.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c -o /tmp/camera_deck_uart_frame_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link_callback.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_callback_test
cc $COMMON_FLAGS tests/uart_link/test_uartlink_initiator_fixture.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c -o /tmp/uartlink_initiator_fixture_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link_sim.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_sim_test
cc $COMMON_FLAGS $CONTROL_FLAGS tests/uart_link/test_control_service.c $CONTROL_SOURCES $CONTROL_LINK_FLAGS -o /tmp/controlservice_test
cc $COMMON_FLAGS tests/uart_link/test_control_service_var.c src/controlservice/controlservice_helpers.c src/controlservice/controlservice_error.c -o /tmp/controlservice_var_test
cc $COMMON_FLAGS tests/uart_link/test_uarttransport_rx_ring.c src/uarttransport/uarttransport_rx_ring.c -o /tmp/uarttransport_rx_ring_test
cc $COMMON_FLAGS tests/uart_link/test_uartruntime_core.c tests/uart_link/runtime_sim.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c src/uartruntime/uartruntime_core.c $CONTROL_MOCK_SOURCES src/consoleservice/consoleservice.c -o /tmp/uartruntime_core_test
# The only test that uses the entry table of the linker.
cc $COMMON_FLAGS $CONTROL_FLAGS tests/uart_link/test_control_service_macros.c $CONTROL_SOURCES $CONTROL_LINK_FLAGS -o /tmp/controlservice_macros_test
/tmp/camera_deck_uartlink_header_gnu99_test
/tmp/app_config_priorities_test
/tmp/camera_deck_uart_crc_test
/tmp/camera_deck_uart_frame_test
/tmp/camera_deck_uart_link_test
/tmp/camera_deck_uart_link_callback_test
/tmp/uartlink_initiator_fixture_test
/tmp/camera_deck_uart_link_sim_test
/tmp/controlservice_test
/tmp/controlservice_var_test
/tmp/uarttransport_rx_ring_test
/tmp/uartruntime_core_test
/tmp/controlservice_macros_test
sh tests/uart_link/test_check_control_paths.sh
sh tests/uart_link/test_uartruntime_config.sh

cc $COMMON_FLAGS tests/uart_link/test_console_service.c src/consoleservice/consoleservice.c -o /tmp/consoleservice_test
/tmp/consoleservice_test
cc $COMMON_FLAGS -Itests/uart_link/fakes -Isrc -DCONFIG_DISABLE_CONSOLE tests/uart_link/test_uartruntime_wakeup.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c src/uartruntime/uartruntime.c src/uartruntime/uartruntime_core.c $CONTROL_MOCK_SOURCES src/consoleservice/consoleservice.c -o /tmp/uartruntime_wakeup_test
/tmp/uartruntime_wakeup_test
