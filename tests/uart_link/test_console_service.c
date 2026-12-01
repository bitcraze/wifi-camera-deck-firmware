#include "consoleservice.h"
#include "test_support.h"

#include <stdarg.h>
#include <string.h>

static void test_stream_round_trip_and_commit(void)
{
    uint8_t storage[8];
    uint8_t output[8];
    bool marker = true;
    consoleservice_spool_t spool;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    consoleservice_write_spool(&spool, (const uint8_t *)"abc", 3u);

    TEST_ASSERT_EQ_INT(3u, consoleservice_peek_spool(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_TRUE(!marker);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"abc", output, 3u);
    TEST_ASSERT_EQ_INT(3u, consoleservice_get_spool_pending_size(&spool));
    consoleservice_commit_spool(&spool, 2u, false);
    TEST_ASSERT_EQ_INT(1u, consoleservice_get_spool_pending_size(&spool));
}

static void test_overflow_keeps_newest_bytes_and_one_marker(void)
{
    uint8_t storage[4];
    uint8_t output[32];
    bool marker = false;
    consoleservice_spool_t spool;
    consoleservice_init_spool(&spool, storage, sizeof(storage));
    consoleservice_write_spool(&spool, (const uint8_t *)"abcdef", 6u);

    TEST_ASSERT_EQ_INT(2u, consoleservice_get_spool_lost_bytes(&spool));
    TEST_ASSERT_TRUE(consoleservice_peek_spool(&spool, output,
                                               sizeof(output), &marker) > 0u);
    TEST_ASSERT_TRUE(marker);
    consoleservice_commit_spool(&spool, 1u, true);
    TEST_ASSERT_EQ_INT(4u, consoleservice_peek_spool(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_TRUE(!marker);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"cdef", output, 4u);

    consoleservice_write_spool(&spool, (const uint8_t *)"g", 1u);
    TEST_ASSERT_EQ_INT(3u, consoleservice_get_spool_lost_bytes(&spool));
    TEST_ASSERT_EQ_INT(4u, consoleservice_peek_spool(&spool, output,
                                                     sizeof(output), &marker));
    TEST_ASSERT_TRUE(!marker);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)"defg", output, 4u);

    consoleservice_commit_spool(&spool, 4u, false);
    consoleservice_write_spool(&spool, (const uint8_t *)"hijkl", 5u);
    TEST_ASSERT_TRUE(consoleservice_peek_spool(&spool, output,
                                               sizeof(output), &marker) > 0u);
    TEST_ASSERT_TRUE(marker);
}

static size_t format_line(char *line, uint64_t uptime_us,
                          consoleservice_level_t level,
                          consoleservice_tag_t tag, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    const size_t length =
        consoleservice_format_line(line, uptime_us, level, tag, fmt, args);
    va_end(args);
    return length;
}

static void assert_line(const char *expected, const char *line, size_t length)
{
    TEST_ASSERT_EQ_INT(strlen(expected), length);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)expected, (const uint8_t *)line,
                         length);
}

static void test_log_line_format(void)
{
    char line[CONSOLESERVICE_LINE_MAX + 1u];
    size_t length;

    length = format_line(line, 12345678u, CONSOLESERVICE_LEVEL_INFO,
                         CONSOLESERVICE_TAG_CAM, "Camera sensor %s", "OV3660");
    assert_line("[  12.345] CAM    Camera sensor OV3660\r\n", line, length);

    length = format_line(line, 140531000u, CONSOLESERVICE_LEVEL_WARN,
                         CONSOLESERVICE_TAG_STREAM, "Low frame rate");
    assert_line("[ 140.531] STREAM WARN  Low frame rate\r\n", line, length);

    length = format_line(line, 402000u, CONSOLESERVICE_LEVEL_ERROR,
                         CONSOLESERVICE_TAG_WIFI, "Not found");
    assert_line("[   0.402] WIFI   ERROR Not found\r\n", line, length);

    length = format_line(line, 12000u, CONSOLESERVICE_LEVEL_INFO,
                         CONSOLESERVICE_TAG_NONE, "Camera Deck firmware");
    assert_line("[   0.012] Camera Deck firmware\r\n", line, length);
}

static void test_log_line_is_cut_with_line_ending(void)
{
    char line[CONSOLESERVICE_LINE_MAX + 1u];
    char message[2u * CONSOLESERVICE_LINE_MAX];
    memset(message, 'x', sizeof(message) - 1u);
    message[sizeof(message) - 1u] = '\0';

    const size_t length = format_line(line, 0u, CONSOLESERVICE_LEVEL_INFO,
                                      CONSOLESERVICE_TAG_SYS, "%s", message);
    TEST_ASSERT_EQ_INT(CONSOLESERVICE_LINE_MAX, length);
    TEST_ASSERT_TRUE(line[length - 2u] == '\r');
    TEST_ASSERT_TRUE(line[length - 1u] == '\n');
}

static void test_printf_output_only_in_debug_builds(void)
{
    consoleservice_init();
    qcc74x_console_write((const uint8_t *)"debug", 5u);
#ifdef CONFIG_CAMERA_DECK_DEBUG
    TEST_ASSERT_EQ_INT(5u, consoleservice_get_spool_pending_size(
                               consoleservice_get_spool()));
#else
    TEST_ASSERT_EQ_INT(0u, consoleservice_get_spool_pending_size(
                               consoleservice_get_spool()));
#endif
}

static void test_log_line_reaches_spool_in_all_builds(void)
{
    consoleservice_init();
    CONSOLE_INFO(SYS, "hello");
    TEST_ASSERT_EQ_INT(strlen("[   0.000] SYS    hello\r\n"),
                       consoleservice_get_spool_pending_size(
                           consoleservice_get_spool()));
}

static void test_migration_preserves_wrapped_stream_and_positions(void)
{
    uint8_t early[4];
    uint8_t psram[16] = {0};
    uint8_t output[16];
    bool marker = false;
    consoleservice_spool_t spool;
    consoleservice_init_spool(&spool, early, sizeof(early));
    consoleservice_write_spool(&spool, (const uint8_t *)"abcdef", 6u);
    consoleservice_commit_spool(&spool, 1u, true);
    TEST_ASSERT_TRUE(consoleservice_migrate_spool(&spool, psram, sizeof(psram)));
    TEST_ASSERT_EQ_INT(4u, consoleservice_peek_spool(&spool, output,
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
    test_log_line_format();
    test_log_line_is_cut_with_line_ending();
    test_printf_output_only_in_debug_builds();
    test_log_line_reaches_spool_in_all_builds();
    return 0;
}
