#include "camera_scan_state.h"

#include <errno.h>
#include <stddef.h>

#include "apiservice.h"

void camera_scan_state_init(camera_scan_state_t *state)
{
    state->sensor_name = NULL;
    state->is_nt99141  = false;
    __atomic_store_n(&state->done, false, __ATOMIC_RELEASE);
}

void camera_scan_state_set_done(camera_scan_state_t *state, const char *sensor_name, bool is_nt99141)
{
    state->sensor_name = sensor_name;
    state->is_nt99141  = is_nt99141;
    /* Release: a reader that sees done also sees the fields above, and the sensor configuration
     * the camera task stored before the call, which the sensor functions use once the check
     * passes. Without it the compiler or the CPU could make done visible first. */
    __atomic_store_n(&state->done, true, __ATOMIC_RELEASE);
}

static int32_t camera_starting(void)
{
    apiservice_error_detail("camera starting");
    return -EAGAIN;
}

int32_t camera_scan_state_check_found(const camera_scan_state_t *state)
{
    /* Acquire, paired with the release in camera_scan_state_set_done(). */
    if (!__atomic_load_n(&state->done, __ATOMIC_ACQUIRE)) {
        return camera_starting();
    }
    if (state->sensor_name == NULL) {
        apiservice_error_detail("no camera sensor found");
        return -ENOTSUP;
    }
    return 0;
}

int32_t camera_scan_state_check_nt99141(const camera_scan_state_t *state)
{
    const int32_t err = camera_scan_state_check_found(state);

    if (err != 0) {
        return err;
    }
    if (!state->is_nt99141) {
        apiservice_error_detail("not supported with the %s sensor", state->sensor_name);
        return -ENOTSUP;
    }
    return 0;
}

int32_t camera_scan_state_check_not_started(const camera_scan_state_t *state)
{
    const int32_t err = camera_scan_state_check_found(state);

    if (err != 0) {
        return err;
    }
    return camera_starting();
}
