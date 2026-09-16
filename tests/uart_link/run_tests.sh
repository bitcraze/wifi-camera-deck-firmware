#!/usr/bin/env sh
set -eu
COMMON_FLAGS="-Wall -Wextra -Werror -std=c11 -Isrc/uartlink -Isrc/controlservice -Isrc/consoleservice -Isrc/uartruntime -Isrc/uarttransport -Itests/uart_link"
cc $COMMON_FLAGS -Isrc tests/uart_link/test_app_config_priorities.c -o /tmp/app_config_priorities_test
cc -Wall -Wextra -Werror -std=gnu99 -Isrc/uartlink tests/uart_link/test_uartlink_header_gnu99.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uartlink_header_gnu99_test
cc $COMMON_FLAGS tests/uart_link/test_uart_crc.c src/uartlink/uartlink_crc.c -o /tmp/camera_deck_uart_crc_test
cc $COMMON_FLAGS tests/uart_link/test_uart_frame.c tests/uart_link/golden_vectors.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c -o /tmp/camera_deck_uart_frame_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link_callback.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_callback_test
cc $COMMON_FLAGS tests/uart_link/test_uartlink_initiator_fixture.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c -o /tmp/uartlink_initiator_fixture_test
cc $COMMON_FLAGS tests/uart_link/test_uart_link_sim.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c -o /tmp/camera_deck_uart_link_sim_test
cc $COMMON_FLAGS tests/uart_link/test_control_service.c src/controlservice/controlservice.c -o /tmp/controlservice_test
cc $COMMON_FLAGS tests/uart_link/test_uarttransport_rx_ring.c src/uarttransport/uarttransport_rx_ring.c -o /tmp/uarttransport_rx_ring_test
cc $COMMON_FLAGS tests/uart_link/test_uartruntime_core.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c src/uartruntime/uartruntime_core.c src/controlservice/controlservice.c src/consoleservice/consoleservice.c -o /tmp/uartruntime_core_test
/tmp/camera_deck_uartlink_header_gnu99_test
/tmp/app_config_priorities_test
/tmp/camera_deck_uart_crc_test
/tmp/camera_deck_uart_frame_test
/tmp/camera_deck_uart_link_test
/tmp/camera_deck_uart_link_callback_test
/tmp/uartlink_initiator_fixture_test
/tmp/camera_deck_uart_link_sim_test
/tmp/controlservice_test
/tmp/uarttransport_rx_ring_test
/tmp/uartruntime_core_test
sh tests/uart_link/test_uartruntime_config.sh

cc $COMMON_FLAGS tests/uart_link/test_console_service.c src/consoleservice/consoleservice.c -o /tmp/consoleservice_test
/tmp/consoleservice_test
cc $COMMON_FLAGS -Itests/uart_link/fakes -Isrc -DCONFIG_DISABLE_CONSOLE tests/uart_link/test_uartruntime_wakeup.c tests/uart_link/uartlink_initiator_fixture.c src/uartlink/uartlink_crc.c src/uartlink/uartlink_frame.c src/uartlink/uartlink.c src/uartruntime/uartruntime.c src/uartruntime/uartruntime_core.c src/controlservice/controlservice.c src/consoleservice/consoleservice.c -o /tmp/uartruntime_wakeup_test
/tmp/uartruntime_wakeup_test
