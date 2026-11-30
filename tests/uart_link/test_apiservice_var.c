#include "test_support.h"
#include "apiservice.h"
#include "apiservice_error.h"

#include <stdio.h>
#include <string.h>

/* Compare char and uint8_t data with the uint8_t helper. */
#define ASSERT_MEM_EQ(expected, actual, length)                                \
    TEST_ASSERT_BYTES_EQ((const uint8_t *)(expected),                          \
                         (const uint8_t *)(actual), (length))

/* The get and set functions for variables, called directly without the
 * handlers. The cases are the same for every value type, so they are written
 * once and instantiated per type.
 *
 * type_min and type_max are the limits of the C type. The range is range_min
 * to range_max, with below and above just outside it. */
#define DEFINE_VAR_TEST(suffix, ctype, field, type_min, type_max,              \
                        range_min, range_max, below, above)                    \
    static void test_var_##suffix(void)                                        \
    {                                                                          \
        ctype var = (ctype)(range_min);                                        \
        apiservice_value_t value = {0};                                    \
        const apiservice_range_t range = {                                 \
            .var = &var, .min = (range_min), .max = (range_max),               \
        };                                                                     \
        const apiservice_range_t full_range = {                            \
            .var = &var, .min = (type_min), .max = (type_max),                 \
        };                                                                     \
        void *range_ctx = (void *)&range;                                      \
        void *full_range_ctx = (void *)&full_range;                            \
                                                                               \
        /* Plain get returns the variable, plain set stores the value. */      \
        TEST_ASSERT_EQ_INT(0, apiservice_get_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(value.field == (ctype)(range_min));                   \
        value.field = (ctype)(range_max);                                      \
        TEST_ASSERT_EQ_INT(0, apiservice_set_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
                                                                               \
        /* The smallest and largest value survive a set followed by a get. */  \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(0, apiservice_set_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(var == (ctype)(type_min));                            \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(0, apiservice_get_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(value.field == (ctype)(type_min));                    \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(0, apiservice_set_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(var == (ctype)(type_max));                            \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(0, apiservice_get_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(value.field == (ctype)(type_max));                    \
                                                                               \
        /* Range get returns the variable. */                                  \
        var = (ctype)(range_max);                                              \
        value.field = (ctype)(range_min);                                      \
        TEST_ASSERT_EQ_INT(0,                                                  \
            apiservice_get_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(value.field == (ctype)(range_max));                   \
                                                                               \
        /* Range set stores a value on both limits. */                         \
        value.field = (ctype)(range_min);                                      \
        TEST_ASSERT_EQ_INT(0,                                                  \
            apiservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_min));                           \
        value.field = (ctype)(range_max);                                      \
        TEST_ASSERT_EQ_INT(0,                                                  \
            apiservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
                                                                               \
        /* Range set rejects a value outside the range and keeps the old. */   \
        value.field = (ctype)(below);                                          \
        TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,                 \
            apiservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
        value.field = (ctype)(above);                                          \
        TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,                 \
            apiservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,                 \
            apiservice_set_range_##suffix(range_ctx, &value));             \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,                 \
            apiservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
                                                                               \
        /* A range over the whole type accepts its smallest and largest. */    \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(0,                                                  \
            apiservice_set_range_##suffix(full_range_ctx, &value));        \
        TEST_ASSERT_TRUE(var == (ctype)(type_min));                            \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(0,                                                  \
            apiservice_set_range_##suffix(full_range_ctx, &value));        \
        TEST_ASSERT_TRUE(var == (ctype)(type_max));                            \
    }

DEFINE_VAR_TEST(u8, uint8_t, u8, 0, UINT8_MAX, 10, 100, 9, 101)
DEFINE_VAR_TEST(i8, int8_t, i8, INT8_MIN, INT8_MAX, -50, 50, -51, 51)
DEFINE_VAR_TEST(u16, uint16_t, u16, 0, UINT16_MAX, 1000, 2000, 999, 2001)
DEFINE_VAR_TEST(i16, int16_t, i16, INT16_MIN, INT16_MAX, -500, 500, -501, 501)
DEFINE_VAR_TEST(u32, uint32_t, u32, 0, UINT32_MAX,
                10, INT64_C(4000000000), 9, INT64_C(4000000001))
DEFINE_VAR_TEST(i32, int32_t, i32, INT32_MIN, INT32_MAX,
                INT64_C(-2000000000), INT64_C(2000000000),
                INT64_C(-2000000001), INT64_C(2000000001))
DEFINE_VAR_TEST(i64, int64_t, i64, INT64_MIN, INT64_MAX,
                INT64_C(-5000000000), INT64_C(5000000000),
                INT64_C(-5000000001), INT64_C(5000000001))

/* u64 has no range functions, so only the plain functions are tested. */
static void test_var_u64(void)
{
    uint64_t var = 0u;
    apiservice_value_t value = {0};

    value.u64 = UINT64_MAX;
    TEST_ASSERT_EQ_INT(0, apiservice_set_var_u64(&var, &value));
    TEST_ASSERT_TRUE(var == UINT64_MAX);
    value.u64 = 0u;
    TEST_ASSERT_EQ_INT(0, apiservice_get_var_u64(&var, &value));
    TEST_ASSERT_TRUE(value.u64 == UINT64_MAX);

    value.u64 = UINT64_C(0x0123456789abcdef);
    TEST_ASSERT_EQ_INT(0, apiservice_set_var_u64(&var, &value));
    TEST_ASSERT_TRUE(var == UINT64_C(0x0123456789abcdef));
    value.u64 = 0u;
    TEST_ASSERT_EQ_INT(0, apiservice_get_var_u64(&var, &value));
    TEST_ASSERT_TRUE(value.u64 == UINT64_C(0x0123456789abcdef));

    value.u64 = 0u;
    TEST_ASSERT_EQ_INT(0, apiservice_set_var_u64(&var, &value));
    TEST_ASSERT_TRUE(var == 0u);
}

static apiservice_value_t data_value(const char *data, size_t len)
{
    apiservice_value_t value = {0};

    value.len = len;
    value.data = (const uint8_t *)data;
    return value;
}

static void test_string(void)
{
    char buf[8];
    const apiservice_buffer_t buffer = {
        .buf = buf, .capacity = sizeof(buf), .len = NULL,
    };
    void *ctx = (void *)&buffer;
    apiservice_value_t value = {0};
    apiservice_value_t in;

    /* GET sends the characters before the NUL. */
    strcpy(buf, "abc");
    TEST_ASSERT_EQ_INT(0, apiservice_get_string(ctx, &value));
    TEST_ASSERT_EQ_INT(3, value.len);
    ASSERT_MEM_EQ("abc", value.data, 3);
    /* The value is a copy, not the array. */
    TEST_ASSERT_TRUE((const void *)value.data != (const void *)buf);
    buf[0] = 'x';
    ASSERT_MEM_EQ("abc", value.data, 3);

    /* An empty string. */
    buf[0] = '\0';
    TEST_ASSERT_EQ_INT(0, apiservice_get_string(ctx, &value));
    TEST_ASSERT_EQ_INT(0, value.len);

    /* An array with no NUL gives at most the capacity. */
    memcpy(buf, "12345678", 8);
    TEST_ASSERT_EQ_INT(0, apiservice_get_string(ctx, &value));
    TEST_ASSERT_EQ_INT(8, value.len);
    ASSERT_MEM_EQ("12345678", value.data, 8);

    /* SET stores the value followed by a NUL. */
    memset(buf, 'z', sizeof(buf));
    in = data_value("hello", 5);
    TEST_ASSERT_EQ_INT(0, apiservice_set_string(ctx, &in));
    ASSERT_MEM_EQ("hello", buf, 6);

    /* The longest value is one byte shorter than the array. */
    in = data_value("1234567", 7);
    TEST_ASSERT_EQ_INT(0, apiservice_set_string(ctx, &in));
    ASSERT_MEM_EQ("1234567", buf, 8);
    TEST_ASSERT_EQ_INT(0, apiservice_get_string(ctx, &value));
    TEST_ASSERT_EQ_INT(7, value.len);
    ASSERT_MEM_EQ("1234567", value.data, 7);

    /* A longer value fails and leaves the array unchanged. */
    in = data_value("12345678", 8);
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       apiservice_set_string(ctx, &in));
    ASSERT_MEM_EQ("1234567", buf, 8);

    /* An empty value. */
    in = data_value("", 0);
    TEST_ASSERT_EQ_INT(0, apiservice_set_string(ctx, &in));
    TEST_ASSERT_EQ_INT(0, buf[0]);
}

/* The largest string array, 256 bytes, holds a string of 255 bytes, the
 * longest that fits the one-byte length field. */
static void test_string_largest(void)
{
    static char buf[256];
    static char data[256];
    const apiservice_buffer_t buffer = {
        .buf = buf, .capacity = sizeof(buf), .len = NULL,
    };
    void *ctx = (void *)&buffer;
    apiservice_value_t value = {0};
    apiservice_value_t in;

    memset(data, 'q', sizeof(data));
    in = data_value(data, 255);
    TEST_ASSERT_EQ_INT(0, apiservice_set_string(ctx, &in));
    TEST_ASSERT_EQ_INT(0, buf[255]);
    TEST_ASSERT_EQ_INT(0, apiservice_get_string(ctx, &value));
    TEST_ASSERT_EQ_INT(255, value.len);
    ASSERT_MEM_EQ(data, value.data, 255);

    in = data_value(data, 256);
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       apiservice_set_string(ctx, &in));
}

static void test_bytes(void)
{
    uint8_t buf[4];
    uint8_t len = 0u;
    const apiservice_buffer_t buffer = {
        .buf = buf, .capacity = sizeof(buf), .len = &len,
    };
    void *ctx = (void *)&buffer;
    apiservice_value_t value = {0};
    apiservice_value_t in;

    /* GET sends the first len bytes, NUL bytes included. */
    memcpy(buf, "\x01\x00\x02\x03", 4);
    len = 3u;
    TEST_ASSERT_EQ_INT(0, apiservice_get_bytes(ctx, &value));
    TEST_ASSERT_EQ_INT(3, value.len);
    ASSERT_MEM_EQ("\x01\x00\x02", value.data, 3);
    TEST_ASSERT_TRUE((const void *)value.data != (const void *)buf);

    len = 0u;
    TEST_ASSERT_EQ_INT(0, apiservice_get_bytes(ctx, &value));
    TEST_ASSERT_EQ_INT(0, value.len);

    /* A len beyond the array is a fault of the owner. */
    len = 5u;
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INTERNAL_ERROR,
                       apiservice_get_bytes(ctx, &value));

    /* SET stores the value and its length. */
    in = data_value("\xaa\x00", 2);
    TEST_ASSERT_EQ_INT(0, apiservice_set_bytes(ctx, &in));
    TEST_ASSERT_EQ_INT(2, len);
    ASSERT_MEM_EQ("\xaa\x00", buf, 2);

    /* The whole array can be used. */
    in = data_value("\x04\x03\x02\x01", 4);
    TEST_ASSERT_EQ_INT(0, apiservice_set_bytes(ctx, &in));
    TEST_ASSERT_EQ_INT(4, len);
    TEST_ASSERT_EQ_INT(0, apiservice_get_bytes(ctx, &value));
    TEST_ASSERT_EQ_INT(4, value.len);
    ASSERT_MEM_EQ("\x04\x03\x02\x01", value.data, 4);

    /* A longer value fails and leaves the array and len unchanged. */
    in = data_value("\x09\x09\x09\x09\x09", 5);
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       apiservice_set_bytes(ctx, &in));
    TEST_ASSERT_EQ_INT(4, len);
    ASSERT_MEM_EQ("\x04\x03\x02\x01", buf, 4);

    /* An empty value. */
    in = data_value("", 0);
    TEST_ASSERT_EQ_INT(0, apiservice_set_bytes(ctx, &in));
    TEST_ASSERT_EQ_INT(0, len);
}

/* bool has only two values, so no range has a value on both sides of it. */
static void test_var_bool(void)
{
    bool var = false;
    apiservice_value_t value = {0};
    const apiservice_range_t only_true = { .var = &var, .min = 1, .max = 1 };
    const apiservice_range_t only_false = { .var = &var, .min = 0, .max = 0 };
    const apiservice_range_t both = { .var = &var, .min = 0, .max = 1 };

    value.b = true;
    TEST_ASSERT_EQ_INT(0, apiservice_get_var_bool(&var, &value));
    TEST_ASSERT_TRUE(!value.b);
    value.b = true;
    TEST_ASSERT_EQ_INT(0, apiservice_set_var_bool(&var, &value));
    TEST_ASSERT_TRUE(var);
    value.b = false;
    TEST_ASSERT_EQ_INT(0, apiservice_get_var_bool(&var, &value));
    TEST_ASSERT_TRUE(value.b);
    TEST_ASSERT_EQ_INT(0, apiservice_set_var_bool(&var, &(apiservice_value_t){ .b = false }));
    TEST_ASSERT_TRUE(!var);

    value.b = true;
    TEST_ASSERT_EQ_INT(0, apiservice_get_range_bool((void *)&both, &value));
    TEST_ASSERT_TRUE(!value.b);

    /* Below the range. */
    value.b = false;
    var = true;
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       apiservice_set_range_bool((void *)&only_true, &value));
    TEST_ASSERT_TRUE(var);
    /* Above the range. */
    value.b = true;
    var = false;
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       apiservice_set_range_bool((void *)&only_false, &value));
    TEST_ASSERT_TRUE(!var);
    /* On the limits. */
    TEST_ASSERT_EQ_INT(0, apiservice_set_range_bool((void *)&both, &value));
    TEST_ASSERT_TRUE(var);
    value.b = false;
    TEST_ASSERT_EQ_INT(0, apiservice_set_range_bool((void *)&both, &value));
    TEST_ASSERT_TRUE(!var);
    value.b = true;
    TEST_ASSERT_EQ_INT(0, apiservice_set_range_bool((void *)&only_true, &value));
    TEST_ASSERT_TRUE(var);
}

/* Set value with the range function and check that the detail is expected
 * and does not contain the value, which may be secret. */
static void expect_range_detail(const apiservice_range_t *range, int32_t value,
                                const char *expected)
{
    const uint8_t *detail;
    size_t len;
    char value_text[16];
    char text[APISERVICE_ERROR_DETAIL_MAX_BYTES + 1u];

    apiservice_error_detail_begin();
    TEST_ASSERT_EQ_INT(APISERVICE_ERROR_INVALID_VALUE,
                       apiservice_set_range_i32((void *)range,
                                                &(apiservice_value_t){ .i32 = value }));
    len = apiservice_error_detail_get(&detail);
    TEST_ASSERT_EQ_INT(strlen(expected), len);
    ASSERT_MEM_EQ(expected, detail, len);
    memcpy(text, detail, len);
    text[len] = '\0';
    (void)snprintf(value_text, sizeof(value_text), "%ld", (long)value);
    TEST_ASSERT_TRUE(strstr(text, value_text) == NULL);
    apiservice_error_detail_end();
}

/* The detail of a value out of range gives the limit but not the value. */
static void test_range_detail_hides_value(void)
{
    int32_t var = 50;
    const apiservice_range_t range = { .var = &var, .min = 10, .max = 100 };

    expect_range_detail(&range, 987654, "above max 100");
    expect_range_detail(&range, 101, "above max 100");
    expect_range_detail(&range, -987654, "below min 10");
    expect_range_detail(&range, 9, "below min 10");
    TEST_ASSERT_EQ_INT(50, var);
}

int main(void)
{
    test_var_bool();
    test_var_u8();
    test_var_i8();
    test_var_u16();
    test_var_i16();
    test_var_u32();
    test_var_i32();
    test_var_u64();
    test_var_i64();
    test_string();
    test_string_largest();
    test_bytes();
    test_range_detail_hides_value();
    return 0;
}
