#pragma once

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_ASSERT_EQ_U16(expected, actual) \
    do { \
        uint16_t expected_value = (uint16_t)(expected); \
        uint16_t actual_value = (uint16_t)(actual); \
        if (expected_value != actual_value) { \
            fprintf(stderr, "%s:%d expected 0x%04X got 0x%04X\n", \
                    __FILE__, __LINE__, expected_value, actual_value); \
            exit(1); \
        } \
    } while (0)

#define TEST_ASSERT_EQ_INT(expected, actual) \
    do { \
        int expected_value = (int)(expected); \
        int actual_value = (int)(actual); \
        if (expected_value != actual_value) { \
            fprintf(stderr, "%s:%d expected %d got %d\n", \
                    __FILE__, __LINE__, expected_value, actual_value); \
            exit(1); \
        } \
    } while (0)

#define TEST_ASSERT_TRUE(condition) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "%s:%d assertion failed: %s\n", \
                    __FILE__, __LINE__, #condition); \
            exit(1); \
        } \
    } while (0)

static inline void test_assert_bytes_eq(const uint8_t *expected,
                                        const uint8_t *actual,
                                        size_t length,
                                        const char *file,
                                        int line) {
    if (memcmp(expected, actual, length) != 0) {
        fprintf(stderr, "%s:%d byte arrays differ\n", file, line);
        for (size_t i = 0; i < length; i++) {
            fprintf(stderr, "  [%zu] expected 0x%02X got 0x%02X\n",
                    i, expected[i], actual[i]);
        }
        exit(1);
    }
}

#define TEST_ASSERT_BYTES_EQ(expected, actual, length) \
    test_assert_bytes_eq((expected), (actual), (length), __FILE__, __LINE__)
