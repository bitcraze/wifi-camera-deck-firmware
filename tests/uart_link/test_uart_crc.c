#include "test_support.h"
#include "uartlink_crc.h"

static void test_crc_known_check_value(void) {
    const uint8_t data[] = { '1', '2', '3', '4', '5', '6', '7', '8', '9' };
    TEST_ASSERT_EQ_U16(0x29B1, uartlink_calculate_crc16(data, sizeof(data)));
}

static void test_crc_empty_buffer_uses_initial_value(void) {
    TEST_ASSERT_EQ_U16(0xFFFF, uartlink_calculate_crc16(NULL, 0));
}

static void test_crc_incremental_matches_single_pass(void) {
    const uint8_t first[] = { 0x01, 0x02, 0x03 };
    const uint8_t second[] = { 0x04, 0x05 };
    const uint8_t all[] = { 0x01, 0x02, 0x03, 0x04, 0x05 };

    uint16_t crc = uartlink_begin_crc16();
    crc = uartlink_update_crc16(crc, first, sizeof(first));
    crc = uartlink_update_crc16(crc, second, sizeof(second));

    TEST_ASSERT_EQ_U16(uartlink_calculate_crc16(all, sizeof(all)), crc);
}

int main(void) {
    test_crc_known_check_value();
    test_crc_empty_buffer_uses_initial_value();
    test_crc_incremental_matches_single_pass();
    return 0;
}
