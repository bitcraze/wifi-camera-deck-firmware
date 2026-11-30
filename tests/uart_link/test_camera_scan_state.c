#include "test_support.h"
#include "apiservice_error.h"
#include "camera_scan_state.h"

#include <errno.h>
#include <string.h>

/* The answers of the camera paths before, during and after the sensor scan. */

/* Runs one check as in a request, and checks its result and detail. */
static void expect(int32_t (*check)(const camera_scan_state_t *), const camera_scan_state_t *state,
                   int32_t expected, const char *detail)
{
    const uint8_t *text = NULL;

    apiservice_error_detail_begin();
    TEST_ASSERT_EQ_INT(expected, check(state));
    const size_t len = apiservice_error_detail_get(&text);
    TEST_ASSERT_EQ_INT(strlen(detail), len);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)detail, text, len);
    apiservice_error_detail_end();
}

static void test_before_the_scan_the_camera_is_starting(void)
{
    camera_scan_state_t state;

    camera_scan_state_init(&state);
    expect(camera_scan_state_check_found, &state, -EAGAIN, "camera starting");
    expect(camera_scan_state_check_nt99141, &state, -EAGAIN, "camera starting");
    expect(camera_scan_state_check_not_started, &state, -EAGAIN, "camera starting");
}

static void test_no_sensor_is_not_supported(void)
{
    camera_scan_state_t state;

    camera_scan_state_init(&state);
    camera_scan_state_set_done(&state, NULL, false);
    expect(camera_scan_state_check_found, &state, -ENOTSUP, "no camera sensor found");
    expect(camera_scan_state_check_nt99141, &state, -ENOTSUP, "no camera sensor found");
    expect(camera_scan_state_check_not_started, &state, -ENOTSUP, "no camera sensor found");
}

/* Paths that need the NT99141 are not supported; the video still starts. */
static void test_another_sensor(void)
{
    camera_scan_state_t state;

    camera_scan_state_init(&state);
    camera_scan_state_set_done(&state, "OV3660", false);
    expect(camera_scan_state_check_found, &state, 0, "");
    expect(camera_scan_state_check_nt99141, &state, -ENOTSUP, "not supported with the OV3660 sensor");
    expect(camera_scan_state_check_not_started, &state, -EAGAIN, "camera starting");
}

/* Found: the sensor paths work, and the video paths wait for the video. */
static void test_nt99141_found(void)
{
    camera_scan_state_t state;

    camera_scan_state_init(&state);
    camera_scan_state_set_done(&state, "NT99141", true);
    expect(camera_scan_state_check_found, &state, 0, "");
    expect(camera_scan_state_check_nt99141, &state, 0, "");
    expect(camera_scan_state_check_not_started, &state, -EAGAIN, "camera starting");
}

int main(void)
{
    test_before_the_scan_the_camera_is_starting();
    test_no_sensor_is_not_supported();
    test_another_sensor();
    test_nt99141_found();
    return 0;
}
