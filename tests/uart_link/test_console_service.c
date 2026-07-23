#include "consoleservice.h"
#include "test_support.h"

#include <string.h>

static void test_stream_round_trip_and_commit(void)
{
    uint8_t storage[8];
    uint8_t output[8];
    bool marker = true;
    consoleservice_spool_t spool;
    consoleservice_spool_init(&spool, storage, sizeof(storage));
    consoleservice_spool_write(&spool, (const uint8_t *)"abc", 3u);

    TEST_ASSERT_EQ_INT(3u, consoleservice_spool_peek(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_TRUE(!marker);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"abc", output, 3u);
    TEST_ASSERT_EQ_INT(3u, consoleservice_spool_pending(&spool));
    consoleservice_spool_commit(&spool, 2u, false);
    TEST_ASSERT_EQ_INT(1u, consoleservice_spool_pending(&spool));
}

static void test_overflow_keeps_newest_bytes_and_one_marker(void)
{
    uint8_t storage[4];
    uint8_t output[32];
    bool marker = false;
    consoleservice_spool_t spool;
    consoleservice_spool_init(&spool, storage, sizeof(storage));
    consoleservice_spool_write(&spool, (const uint8_t *)"abcdef", 6u);

    TEST_ASSERT_EQ_INT(2u, consoleservice_spool_lost_bytes(&spool));
    TEST_ASSERT_TRUE(consoleservice_spool_peek(&spool, output,
                                               sizeof(output), &marker) > 0u);
    TEST_ASSERT_TRUE(marker);
    consoleservice_spool_commit(&spool, 1u, true);
    TEST_ASSERT_EQ_INT(4u, consoleservice_spool_peek(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_TRUE(!marker);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"cdef", output, 4u);

    consoleservice_spool_write(&spool, (const uint8_t *)"g", 1u);
    TEST_ASSERT_EQ_INT(3u, consoleservice_spool_lost_bytes(&spool));
    TEST_ASSERT_EQ_INT(4u, consoleservice_spool_peek(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_TRUE(!marker);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"defg", output, 4u);

    consoleservice_spool_commit(&spool, 4u, false);
    consoleservice_spool_write(&spool, (const uint8_t *)"hijkl", 5u);
    TEST_ASSERT_TRUE(consoleservice_spool_peek(&spool, output,
                                               sizeof(output), &marker) > 0u);
    TEST_ASSERT_TRUE(marker);
}

static void test_migration_preserves_wrapped_stream_and_positions(void)
{
    uint8_t early[4];
    uint8_t psram[16] = {0};
    uint8_t output[16];
    bool marker = false;
    consoleservice_spool_t spool;
    consoleservice_spool_init(&spool, early, sizeof(early));
    consoleservice_spool_write(&spool, (const uint8_t *)"abcdef", 6u);
    consoleservice_spool_commit(&spool, 1u, true);
    TEST_ASSERT_TRUE(consoleservice_spool_migrate(&spool, psram, sizeof(psram)));
    TEST_ASSERT_EQ_INT(4u, consoleservice_spool_peek(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"cdef", output, 4u);
    TEST_ASSERT_EQ_INT(2u, spool.send_position);
    TEST_ASSERT_EQ_INT(6u, spool.write_position);
}

int main(void)
{
    test_stream_round_trip_and_commit();
    test_overflow_keeps_newest_bytes_and_one_marker();
    test_migration_preserves_wrapped_stream_and_positions();
    return 0;
}
