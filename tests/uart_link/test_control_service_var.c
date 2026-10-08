#include "test_support.h"
#include "controlservice.h"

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
        controlservice_value_t value = {0};                                    \
        const controlservice_range_t range = {                                 \
            .var = &var, .min = (range_min), .max = (range_max),               \
        };                                                                     \
        const controlservice_range_t full_range = {                            \
            .var = &var, .min = (type_min), .max = (type_max),                 \
        };                                                                     \
        void *range_ctx = (void *)&range;                                      \
        void *full_range_ctx = (void *)&full_range;                            \
                                                                               \
        /* Plain get returns the variable, plain set stores the value. */      \
        TEST_ASSERT_EQ_INT(0, controlservice_get_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(value.field == (ctype)(range_min));                   \
        value.field = (ctype)(range_max);                                      \
        TEST_ASSERT_EQ_INT(0, controlservice_set_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
                                                                               \
        /* The smallest and largest value survive a set followed by a get. */  \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(0, controlservice_set_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(var == (ctype)(type_min));                            \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(0, controlservice_get_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(value.field == (ctype)(type_min));                    \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(0, controlservice_set_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(var == (ctype)(type_max));                            \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(0, controlservice_get_var_##suffix(&var, &value));  \
        TEST_ASSERT_TRUE(value.field == (ctype)(type_max));                    \
                                                                               \
        /* Range get returns the variable. */                                  \
        var = (ctype)(range_max);                                              \
        value.field = (ctype)(range_min);                                      \
        TEST_ASSERT_EQ_INT(0,                                                  \
            controlservice_get_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(value.field == (ctype)(range_max));                   \
                                                                               \
        /* Range set stores a value on both limits. */                         \
        value.field = (ctype)(range_min);                                      \
        TEST_ASSERT_EQ_INT(0,                                                  \
            controlservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_min));                           \
        value.field = (ctype)(range_max);                                      \
        TEST_ASSERT_EQ_INT(0,                                                  \
            controlservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
                                                                               \
        /* Range set rejects a value outside the range and keeps the old. */   \
        value.field = (ctype)(below);                                          \
        TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,                 \
            controlservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
        value.field = (ctype)(above);                                          \
        TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,                 \
            controlservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,                 \
            controlservice_set_range_##suffix(range_ctx, &value));             \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,                 \
            controlservice_set_range_##suffix(range_ctx, &value));             \
        TEST_ASSERT_TRUE(var == (ctype)(range_max));                           \
                                                                               \
        /* A range over the whole type accepts its smallest and largest. */    \
        value.field = (ctype)(type_min);                                       \
        TEST_ASSERT_EQ_INT(0,                                                  \
            controlservice_set_range_##suffix(full_range_ctx, &value));        \
        TEST_ASSERT_TRUE(var == (ctype)(type_min));                            \
        value.field = (ctype)(type_max);                                       \
        TEST_ASSERT_EQ_INT(0,                                                  \
            controlservice_set_range_##suffix(full_range_ctx, &value));        \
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

/* bool has only two values, so no range has a value on both sides of it. */
static void test_var_bool(void)
{
    bool var = false;
    controlservice_value_t value = {0};
    const controlservice_range_t only_true = { .var = &var, .min = 1, .max = 1 };
    const controlservice_range_t only_false = { .var = &var, .min = 0, .max = 0 };
    const controlservice_range_t both = { .var = &var, .min = 0, .max = 1 };

    value.b = true;
    TEST_ASSERT_EQ_INT(0, controlservice_get_var_bool(&var, &value));
    TEST_ASSERT_TRUE(!value.b);
    value.b = true;
    TEST_ASSERT_EQ_INT(0, controlservice_set_var_bool(&var, &value));
    TEST_ASSERT_TRUE(var);
    value.b = false;
    TEST_ASSERT_EQ_INT(0, controlservice_get_var_bool(&var, &value));
    TEST_ASSERT_TRUE(value.b);
    TEST_ASSERT_EQ_INT(0, controlservice_set_var_bool(&var, &(controlservice_value_t){ .b = false }));
    TEST_ASSERT_TRUE(!var);

    value.b = true;
    TEST_ASSERT_EQ_INT(0, controlservice_get_range_bool((void *)&both, &value));
    TEST_ASSERT_TRUE(!value.b);

    /* Below the range. */
    value.b = false;
    var = true;
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,
                       controlservice_set_range_bool((void *)&only_true, &value));
    TEST_ASSERT_TRUE(var);
    /* Above the range. */
    value.b = true;
    var = false;
    TEST_ASSERT_EQ_INT(CONTROLSERVICE_ERROR_INVALID_VALUE,
                       controlservice_set_range_bool((void *)&only_false, &value));
    TEST_ASSERT_TRUE(!var);
    /* On the limits. */
    TEST_ASSERT_EQ_INT(0, controlservice_set_range_bool((void *)&both, &value));
    TEST_ASSERT_TRUE(var);
    value.b = false;
    TEST_ASSERT_EQ_INT(0, controlservice_set_range_bool((void *)&both, &value));
    TEST_ASSERT_TRUE(!var);
    value.b = true;
    TEST_ASSERT_EQ_INT(0, controlservice_set_range_bool((void *)&only_true, &value));
    TEST_ASSERT_TRUE(var);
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
    return 0;
}
