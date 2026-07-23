#include "test_support.h"
#include "uarttransport_rx_ring.h"

#include <string.h>

static void test_ring_preserves_byte_order_until_empty(void)
{
    uint8_t storage[8];
    uarttransport_rx_ring_t ring;
    uint8_t byte = 0u;

    uarttransport_rx_ring_init(&ring, storage, sizeof(storage));

    TEST_ASSERT_TRUE(uarttransport_rx_ring_push(&ring, 0x11));
    TEST_ASSERT_TRUE(uarttransport_rx_ring_push(&ring, 0x22));
    TEST_ASSERT_TRUE(uarttransport_rx_ring_push(&ring, 0x33));

    TEST_ASSERT_TRUE(uarttransport_rx_ring_pop(&ring, &byte));
    TEST_ASSERT_EQ_INT(0x11, byte);
    TEST_ASSERT_TRUE(uarttransport_rx_ring_pop(&ring, &byte));
    TEST_ASSERT_EQ_INT(0x22, byte);
    TEST_ASSERT_TRUE(uarttransport_rx_ring_pop(&ring, &byte));
    TEST_ASSERT_EQ_INT(0x33, byte);
    TEST_ASSERT_TRUE(!uarttransport_rx_ring_pop(&ring, &byte));
}

static void test_ring_records_external_overflow_events(void)
{
    uint8_t storage[4];
    uarttransport_rx_ring_t ring;

    uarttransport_rx_ring_init(&ring, storage, sizeof(storage));

    uarttransport_rx_ring_note_overflow(&ring);
    uarttransport_rx_ring_note_overflow(&ring);

    TEST_ASSERT_EQ_INT(2, uarttransport_rx_ring_get_overflows(&ring));
}

static void test_ring_reports_overflow_and_preserves_existing_bytes(void)
{
    uint8_t storage[4];
    uarttransport_rx_ring_t ring;
    uint8_t byte = 0u;

    uarttransport_rx_ring_init(&ring, storage, sizeof(storage));

    TEST_ASSERT_TRUE(uarttransport_rx_ring_push(&ring, 0xA0));
    TEST_ASSERT_TRUE(uarttransport_rx_ring_push(&ring, 0xA1));
    TEST_ASSERT_TRUE(uarttransport_rx_ring_push(&ring, 0xA2));
    TEST_ASSERT_TRUE(!uarttransport_rx_ring_push(&ring, 0xFF));
    TEST_ASSERT_EQ_INT(1, uarttransport_rx_ring_get_overflows(&ring));

    TEST_ASSERT_TRUE(uarttransport_rx_ring_pop(&ring, &byte));
    TEST_ASSERT_EQ_INT(0xA0, byte);
    TEST_ASSERT_TRUE(uarttransport_rx_ring_pop(&ring, &byte));
    TEST_ASSERT_EQ_INT(0xA1, byte);
    TEST_ASSERT_TRUE(uarttransport_rx_ring_pop(&ring, &byte));
    TEST_ASSERT_EQ_INT(0xA2, byte);
    TEST_ASSERT_TRUE(!uarttransport_rx_ring_pop(&ring, &byte));
}

int main(void)
{
    test_ring_preserves_byte_order_until_empty();
    test_ring_records_external_overflow_events();
    test_ring_reports_overflow_and_preserves_existing_bytes();
    return 0;
}
