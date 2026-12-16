#include "camera.h"

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

#include "apiservice.h"
#include "camera_sensor.h"
#include "mjpegstreamer.h"

#define FRAMING_BYTES 14
#define COLOR_MATRIX_BYTES (CAMERA_SENSOR_COLOR_MATRIX_COUNT * 2)

APISERVICE_CONTRACT("camera", "bcCam.camera", 0, 3, 0);

/* The camera code gives the error detail where it rejects, so the mapping adds none.
 * -EAGAIN (busy) is only for a state that ends by itself, the camera starting or the video
 * restarting: the same request sent again later is no longer answered busy but gets its real
 * answer. A write that
 * the current state forbids until another request changes it is -EPERM (command_rejected). */
static uint8_t set_result(int32_t err)
{
    switch (err) {
    case 0:
        return 0;
    case -EINVAL:
        return APISERVICE_ERROR_INVALID_VALUE;
    case -EAGAIN:
        return APISERVICE_ERROR_BUSY;
    case -EPERM:
        return APISERVICE_ERROR_COMMAND_REJECTED;
    case -ENOTSUP:
        return APISERVICE_ERROR_OPERATION_NOT_SUPPORTED;
    default:
        return APISERVICE_ERROR_INTERNAL_ERROR;
    }
}

/* A get takes no value from the client and changes nothing, so -EINVAL or -EPERM there is a
 * fault in the firmware. */
static uint8_t get_result(int32_t err)
{
    return err == -EINVAL || err == -EPERM ? APISERVICE_ERROR_INTERNAL_ERROR : set_result(err);
}

static uint8_t get_color(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_get_color(&out->b));
}

static uint8_t set_color(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_set_color(in->b));
}

static uint8_t get_jpeg_quality(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_get_jpeg_quality(&out->u8));
}

static uint8_t set_jpeg_quality(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_set_jpeg_quality(in->u8));
}

static uint8_t get_frames_encoded(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_get_frames_encoded(&out->u32));
}

static uint8_t get_frames_sent(const void *ctx, apiservice_value_t *out)
{
    mjpegstreamer_counts_t counts;

    (void)ctx;
    const int32_t err = mjpegstreamer_get_counts(&counts);
    if (err == 0) {
        out->u32 = counts.sent;
    }
    return get_result(err);
}

static uint8_t get_frames_dropped_no_memory(const void *ctx, apiservice_value_t *out)
{
    mjpegstreamer_counts_t counts;

    (void)ctx;
    const int32_t err = mjpegstreamer_get_counts(&counts);
    if (err == 0) {
        out->u32 = counts.dropped_no_memory;
    }
    return get_result(err);
}

static uint8_t get_frames_dropped_link_stalled(const void *ctx, apiservice_value_t *out)
{
    mjpegstreamer_counts_t counts;

    (void)ctx;
    const int32_t err = mjpegstreamer_get_counts(&counts);
    if (err == 0) {
        out->u32 = counts.dropped_link_stalled;
    }
    return get_result(err);
}

static uint8_t get_frames_dropped_send_error(const void *ctx, apiservice_value_t *out)
{
    mjpegstreamer_counts_t counts;

    (void)ctx;
    const int32_t err = mjpegstreamer_get_counts(&counts);
    if (err == 0) {
        out->u32 = counts.dropped_send_error;
    }
    return get_result(err);
}

static uint8_t get_frames_dropped_invalid(const void *ctx, apiservice_value_t *out)
{
    mjpegstreamer_counts_t counts;

    (void)ctx;
    const int32_t err = mjpegstreamer_get_counts(&counts);
    if (err == 0) {
        out->u32 = counts.dropped_invalid;
    }
    return get_result(err);
}

static void put_u16(uint8_t *bytes, uint16_t value)
{
    bytes[0] = value & 0xFF;
    bytes[1] = value >> 8;
}

static uint16_t take_u16(const uint8_t *bytes)
{
    return (uint16_t)(bytes[0] | bytes[1] << 8);
}

static uint8_t get_framing(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_framing_bytes[FRAMING_BYTES];
    camera_framing_t framing;

    (void)ctx;
    int32_t err = camera_get_framing(&framing);
    if (err == 0) {
        put_u16(&s_framing_bytes[0], framing.crop.x);
        put_u16(&s_framing_bytes[2], framing.crop.y);
        put_u16(&s_framing_bytes[4], framing.crop.width);
        put_u16(&s_framing_bytes[6], framing.crop.height);
        s_framing_bytes[8]  = framing.skip.x;
        s_framing_bytes[9]  = framing.skip.y;
        s_framing_bytes[10] = framing.binning.x;
        s_framing_bytes[11] = framing.binning.y;
        s_framing_bytes[12] = framing.scale.x;
        s_framing_bytes[13] = framing.scale.y;
        out->data           = s_framing_bytes;
        out->len            = FRAMING_BYTES;
    }
    return get_result(err);
}

static uint8_t set_framing(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (in->len != FRAMING_BYTES) {
        apiservice_error_detail("framing takes %u bytes, got %u", FRAMING_BYTES, (unsigned)in->len);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    const camera_framing_t framing = {
        .crop    = { take_u16(&in->data[0]), take_u16(&in->data[2]), take_u16(&in->data[4]),
                     take_u16(&in->data[6]) },
        .skip    = { in->data[8], in->data[9] },
        .binning = { in->data[10], in->data[11] },
        .scale   = { in->data[12], in->data[13] },
    };
    return set_result(camera_set_framing(&framing));
}

static uint8_t get_mirror(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_get_mirror(&out->b));
}

static uint8_t set_mirror(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_set_mirror(in->b));
}

static uint8_t get_flip(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_get_flip(&out->b));
}

static uint8_t set_flip(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_set_flip(in->b));
}

static uint8_t get_auto_exposure(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure(&out->b));
}

static uint8_t set_auto_exposure(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_exposure(in->b));
}

static uint8_t get_auto_exposure_target(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure_target(&out->u8));
}

static uint8_t set_auto_exposure_target(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_exposure_target(in->u8));
}

static uint8_t get_auto_exposure_detect_range(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure_detect_range(&out->u8));
}

static uint8_t set_auto_exposure_detect_range(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_exposure_detect_range(in->u8));
}

static uint8_t get_auto_exposure_converge_range(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure_converge_range(&out->u8));
}

static uint8_t set_auto_exposure_converge_range(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_exposure_converge_range(in->u8));
}

static uint8_t get_auto_exposure_speed(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure_speed(&out->u8));
}

static uint8_t set_auto_exposure_speed(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_exposure_speed(in->u8));
}

static uint8_t get_auto_exposure_zone_weights(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_weights[CAMERA_SENSOR_ZONE_COUNT];

    (void)ctx;
    int32_t err = camera_sensor_get_auto_exposure_zone_weights(s_weights);
    if (err == 0) {
        out->data = s_weights;
        out->len  = CAMERA_SENSOR_ZONE_COUNT;
    }
    return get_result(err);
}

static uint8_t set_auto_exposure_zone_weights(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (in->len != CAMERA_SENSOR_ZONE_COUNT) {
        apiservice_error_detail("zone weights take %u bytes, got %u", CAMERA_SENSOR_ZONE_COUNT, (unsigned)in->len);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return set_result(camera_sensor_set_auto_exposure_zone_weights(in->data));
}

static uint8_t get_auto_exposure_max_periods(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure_max_periods(&out->u8));
}

static uint8_t set_auto_exposure_max_periods(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_exposure_max_periods(in->u8));
}

static uint8_t get_auto_exposure_brightness(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_exposure_brightness(&out->u8));
}

static uint8_t get_exposure(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_exposure(&out->u32));
}

/* A longer frame set during a framing change's wait could outlast it. */
static uint8_t set_exposure(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    int32_t err = camera_check_not_restarting();
    if (err == 0) {
        err = camera_sensor_set_exposure(in->u32);
    }
    return set_result(err);
}

static uint8_t get_gain_analog(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_gain_analog(&out->u16));
}

static uint8_t set_gain_analog(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_gain_analog(in->u16));
}

static uint8_t get_gain_digital(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_gain_digital(&out->u8));
}

static uint8_t set_gain_digital(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_gain_digital(in->u8));
}

static uint8_t get_anti_flicker(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_anti_flicker(&out->b));
}

static uint8_t set_anti_flicker(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_anti_flicker(in->b));
}

static uint8_t get_mains_frequency(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_mains_frequency(&out->u8));
}

static uint8_t set_mains_frequency(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_mains_frequency(in->u8));
}

static uint8_t get_anti_flicker_force_min(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_anti_flicker_force_min(&out->b));
}

static uint8_t set_anti_flicker_force_min(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_anti_flicker_force_min(in->b));
}

static uint8_t get_max_frame_rate(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_max_frame_rate(&out->u16));
}

/* A longer frame set during a framing change's wait could outlast it. */
static uint8_t set_max_frame_rate(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    int32_t err = camera_check_not_restarting();
    if (err == 0) {
        err = camera_sensor_set_max_frame_rate(in->u16);
    }
    return set_result(err);
}

static uint8_t get_frame_rate(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_frame_rate(&out->u16));
}

static uint8_t get_auto_white_balance(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_white_balance(&out->b));
}

static uint8_t set_auto_white_balance(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_white_balance(in->b));
}

static uint8_t get_white_balance_red_gain(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_white_balance_red_gain(&out->u16));
}

static uint8_t set_white_balance_red_gain(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_white_balance_red_gain(in->u16));
}

static uint8_t get_white_balance_blue_gain(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_white_balance_blue_gain(&out->u16));
}

static uint8_t set_white_balance_blue_gain(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_white_balance_blue_gain(in->u16));
}

static uint8_t get_auto_white_balance_speed(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_white_balance_speed(&out->u8));
}

static uint8_t set_auto_white_balance_speed(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_white_balance_speed(in->u8));
}

static uint8_t get_auto_white_balance_fine_speed(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_white_balance_fine_speed(&out->u8));
}

static uint8_t set_auto_white_balance_fine_speed(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_white_balance_fine_speed(in->u8));
}

static uint8_t get_auto_white_balance_tolerance(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_white_balance_tolerance(&out->u8));
}

static uint8_t set_auto_white_balance_tolerance(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_white_balance_tolerance(in->u8));
}

static uint8_t get_auto_white_balance_min_brightness(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_white_balance_min_brightness(&out->u8));
}

static uint8_t set_auto_white_balance_min_brightness(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_white_balance_min_brightness(in->u8));
}

static uint8_t get_auto_white_balance_max_brightness(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_auto_white_balance_max_brightness(&out->u8));
}

static uint8_t set_auto_white_balance_max_brightness(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_auto_white_balance_max_brightness(in->u8));
}

static uint8_t get_auto_white_balance_scene_color(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_rgb[CAMERA_SENSOR_COLOR_COUNT];

    (void)ctx;
    int32_t err = camera_sensor_get_auto_white_balance_scene_color(s_rgb);
    if (err == 0) {
        out->data = s_rgb;
        out->len  = CAMERA_SENSOR_COLOR_COUNT;
    }
    return get_result(err);
}

static uint8_t get_color_matrix(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_matrix_bytes[COLOR_MATRIX_BYTES];
    int16_t        matrix[CAMERA_SENSOR_COLOR_MATRIX_COUNT];

    (void)ctx;
    int32_t err = camera_sensor_get_color_matrix(matrix);
    if (err == 0) {
        for (size_t i = 0; i < CAMERA_SENSOR_COLOR_MATRIX_COUNT; i++) {
            put_u16(&s_matrix_bytes[2 * i], (uint16_t)matrix[i]);
        }
        out->data = s_matrix_bytes;
        out->len  = COLOR_MATRIX_BYTES;
    }
    return get_result(err);
}

static uint8_t set_color_matrix(void *ctx, const apiservice_value_t *in)
{
    int16_t matrix[CAMERA_SENSOR_COLOR_MATRIX_COUNT];

    (void)ctx;
    if (in->len != COLOR_MATRIX_BYTES) {
        apiservice_error_detail("color matrix takes %u bytes, got %u", COLOR_MATRIX_BYTES, (unsigned)in->len);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    for (size_t i = 0; i < CAMERA_SENSOR_COLOR_MATRIX_COUNT; i++) {
        matrix[i] = (int16_t)take_u16(&in->data[2 * i]);
    }
    return set_result(camera_sensor_set_color_matrix(matrix));
}

static uint8_t get_saturation(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_saturation(&out->u8));
}

static uint8_t set_saturation(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_saturation(in->u8));
}

static uint8_t get_sharpness(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_sharpness(&out->u16));
}

static uint8_t set_sharpness(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_sharpness(in->u16));
}

static uint8_t get_noise_reduction(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_noise_reduction(&out->b));
}

static uint8_t set_noise_reduction(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_noise_reduction(in->b));
}

static uint8_t get_noise_reduction_strength(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_noise_reduction_strength(&out->u8));
}

static uint8_t set_noise_reduction_strength(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_noise_reduction_strength(in->u8));
}

static uint8_t get_gamma(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_curve[CAMERA_SENSOR_GAMMA_COUNT];

    (void)ctx;
    int32_t err = camera_sensor_get_gamma(s_curve);
    if (err == 0) {
        out->data = s_curve;
        out->len  = CAMERA_SENSOR_GAMMA_COUNT;
    }
    return get_result(err);
}

static uint8_t set_gamma(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (in->len != CAMERA_SENSOR_GAMMA_COUNT) {
        apiservice_error_detail("gamma takes %u bytes, got %u", CAMERA_SENSOR_GAMMA_COUNT, (unsigned)in->len);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return set_result(camera_sensor_set_gamma(in->data));
}

static uint8_t get_lens_shading(const void *ctx, apiservice_value_t *out)
{
    (void)ctx;
    return get_result(camera_sensor_get_lens_shading(&out->b));
}

static uint8_t set_lens_shading(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    return set_result(camera_sensor_set_lens_shading(in->b));
}

static uint8_t get_lens_shading_gains(const void *ctx, apiservice_value_t *out)
{
    /* Static: the handler copies the bytes after this function returns. */
    static uint8_t s_gains[CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT];

    (void)ctx;
    int32_t err = camera_sensor_get_lens_shading_gains(s_gains);
    if (err == 0) {
        out->data = s_gains;
        out->len  = CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT;
    }
    return get_result(err);
}

static uint8_t set_lens_shading_gains(void *ctx, const apiservice_value_t *in)
{
    (void)ctx;
    if (in->len != CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT) {
        apiservice_error_detail("lens shading gains take %u bytes, got %u", CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT,
                                (unsigned)in->len);
        return APISERVICE_ERROR_INVALID_VALUE;
    }
    return set_result(camera_sensor_set_lens_shading_gains(in->data));
}

APISERVICE_STATE_FN("camera.color", APISERVICE_VALUE_TYPE_BOOL, get_color, set_color);
APISERVICE_STATE_FN("camera.jpeg_quality", APISERVICE_VALUE_TYPE_U8, get_jpeg_quality, set_jpeg_quality);
APISERVICE_STATE_FN("camera.frames_encoded", APISERVICE_VALUE_TYPE_U32, get_frames_encoded, NULL);
APISERVICE_STATE_FN("camera.frames_sent", APISERVICE_VALUE_TYPE_U32, get_frames_sent, NULL);
APISERVICE_STATE_FN("camera.frames_dropped_no_memory", APISERVICE_VALUE_TYPE_U32, get_frames_dropped_no_memory,
                    NULL);
APISERVICE_STATE_FN("camera.frames_dropped_link_stalled", APISERVICE_VALUE_TYPE_U32,
                    get_frames_dropped_link_stalled, NULL);
APISERVICE_STATE_FN("camera.frames_dropped_send_error", APISERVICE_VALUE_TYPE_U32, get_frames_dropped_send_error,
                    NULL);
APISERVICE_STATE_FN("camera.frames_dropped_invalid", APISERVICE_VALUE_TYPE_U32, get_frames_dropped_invalid, NULL);
APISERVICE_STATE_FN("camera.framing", APISERVICE_VALUE_TYPE_BYTES, get_framing, set_framing);
APISERVICE_STATE_FN("camera.mirror", APISERVICE_VALUE_TYPE_BOOL, get_mirror, set_mirror);
APISERVICE_STATE_FN("camera.flip", APISERVICE_VALUE_TYPE_BOOL, get_flip, set_flip);
APISERVICE_STATE_FN("camera.auto_exposure", APISERVICE_VALUE_TYPE_BOOL, get_auto_exposure, set_auto_exposure);
APISERVICE_STATE_FN("camera.auto_exposure_target", APISERVICE_VALUE_TYPE_U8, get_auto_exposure_target,
                    set_auto_exposure_target);
APISERVICE_STATE_FN("camera.auto_exposure_detect_range", APISERVICE_VALUE_TYPE_U8, get_auto_exposure_detect_range,
                    set_auto_exposure_detect_range);
APISERVICE_STATE_FN("camera.auto_exposure_converge_range", APISERVICE_VALUE_TYPE_U8, get_auto_exposure_converge_range,
                    set_auto_exposure_converge_range);
APISERVICE_STATE_FN("camera.auto_exposure_speed", APISERVICE_VALUE_TYPE_U8, get_auto_exposure_speed,
                    set_auto_exposure_speed);
APISERVICE_STATE_FN("camera.auto_exposure_zone_weights", APISERVICE_VALUE_TYPE_BYTES, get_auto_exposure_zone_weights,
                    set_auto_exposure_zone_weights);
APISERVICE_STATE_FN("camera.auto_exposure_max_periods", APISERVICE_VALUE_TYPE_U8, get_auto_exposure_max_periods,
                    set_auto_exposure_max_periods);
APISERVICE_STATE_FN("camera.auto_exposure_brightness", APISERVICE_VALUE_TYPE_U8, get_auto_exposure_brightness, NULL);
APISERVICE_STATE_FN("camera.exposure", APISERVICE_VALUE_TYPE_U32, get_exposure, set_exposure);
APISERVICE_STATE_FN("camera.gain_analog", APISERVICE_VALUE_TYPE_U16, get_gain_analog, set_gain_analog);
APISERVICE_STATE_FN("camera.gain_digital", APISERVICE_VALUE_TYPE_U8, get_gain_digital, set_gain_digital);
APISERVICE_STATE_FN("camera.anti_flicker", APISERVICE_VALUE_TYPE_BOOL, get_anti_flicker, set_anti_flicker);
APISERVICE_STATE_FN("camera.mains_frequency", APISERVICE_VALUE_TYPE_U8, get_mains_frequency, set_mains_frequency);
APISERVICE_STATE_FN("camera.anti_flicker_force_min", APISERVICE_VALUE_TYPE_BOOL, get_anti_flicker_force_min,
                    set_anti_flicker_force_min);
APISERVICE_STATE_FN("camera.max_frame_rate", APISERVICE_VALUE_TYPE_U16, get_max_frame_rate, set_max_frame_rate);
APISERVICE_STATE_FN("camera.frame_rate", APISERVICE_VALUE_TYPE_U16, get_frame_rate, NULL);
APISERVICE_STATE_FN("camera.auto_white_balance", APISERVICE_VALUE_TYPE_BOOL, get_auto_white_balance,
                    set_auto_white_balance);
APISERVICE_STATE_FN("camera.white_balance_red_gain", APISERVICE_VALUE_TYPE_U16, get_white_balance_red_gain,
                    set_white_balance_red_gain);
APISERVICE_STATE_FN("camera.white_balance_blue_gain", APISERVICE_VALUE_TYPE_U16, get_white_balance_blue_gain,
                    set_white_balance_blue_gain);
APISERVICE_STATE_FN("camera.auto_white_balance_speed", APISERVICE_VALUE_TYPE_U8, get_auto_white_balance_speed,
                    set_auto_white_balance_speed);
APISERVICE_STATE_FN("camera.auto_white_balance_fine_speed", APISERVICE_VALUE_TYPE_U8,
                    get_auto_white_balance_fine_speed, set_auto_white_balance_fine_speed);
APISERVICE_STATE_FN("camera.auto_white_balance_tolerance", APISERVICE_VALUE_TYPE_U8, get_auto_white_balance_tolerance,
                    set_auto_white_balance_tolerance);
APISERVICE_STATE_FN("camera.auto_white_balance_min_brightness", APISERVICE_VALUE_TYPE_U8,
                    get_auto_white_balance_min_brightness, set_auto_white_balance_min_brightness);
APISERVICE_STATE_FN("camera.auto_white_balance_max_brightness", APISERVICE_VALUE_TYPE_U8,
                    get_auto_white_balance_max_brightness, set_auto_white_balance_max_brightness);
APISERVICE_STATE_FN("camera.auto_white_balance_scene_color", APISERVICE_VALUE_TYPE_BYTES,
                    get_auto_white_balance_scene_color, NULL);
APISERVICE_STATE_FN("camera.color_matrix", APISERVICE_VALUE_TYPE_BYTES, get_color_matrix, set_color_matrix);
APISERVICE_STATE_FN("camera.saturation", APISERVICE_VALUE_TYPE_U8, get_saturation, set_saturation);
APISERVICE_STATE_FN("camera.sharpness", APISERVICE_VALUE_TYPE_U16, get_sharpness, set_sharpness);
APISERVICE_STATE_FN("camera.noise_reduction", APISERVICE_VALUE_TYPE_BOOL, get_noise_reduction, set_noise_reduction);
APISERVICE_STATE_FN("camera.noise_reduction_strength", APISERVICE_VALUE_TYPE_U8, get_noise_reduction_strength,
                    set_noise_reduction_strength);
APISERVICE_STATE_FN("camera.gamma", APISERVICE_VALUE_TYPE_BYTES, get_gamma, set_gamma);
APISERVICE_STATE_FN("camera.lens_shading", APISERVICE_VALUE_TYPE_BOOL, get_lens_shading, set_lens_shading);
APISERVICE_STATE_FN("camera.lens_shading_gains", APISERVICE_VALUE_TYPE_BYTES, get_lens_shading_gains,
                    set_lens_shading_gains);
