#include "test_support.h"
#include "apiservice.h"
#include "apiservice_protocol.h"
#include "apiservice_registry.h"
#include "camera.h"
#include "camera_sensor.h"
#include "mjpegstreamer.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

/* The camera paths of camera_api.c, through the API Service handler, as a
 * client sees them. The camera and streamer functions are stubs that record which one ran
 * and return s_err. This test is linked with apiservice_table.ld, so the paths
 * come from the registration lines of camera_api.c. */

static int32_t s_err;
static const char *s_called;
static uint32_t s_set_arg;
static camera_framing_t s_set_framing;
static uint8_t s_set_zone_weights[CAMERA_SENSOR_ZONE_COUNT];
static int16_t s_set_matrix[CAMERA_SENSOR_COLOR_MATRIX_COUNT];
static uint8_t s_set_gamma[CAMERA_SENSOR_GAMMA_COUNT];
static uint8_t s_set_lens_shading_gains[CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT];

static const char k_detail[] = "why";
static const uint8_t k_zone_weights[CAMERA_SENSOR_ZONE_COUNT] = { 0u, 1u, 2u, 3u, 3u, 2u, 1u, 0u,
                                                                  1u, 1u, 2u, 2u, 3u, 3u, 0u, 1u };
/* Signed values, the extremes included, little-endian. */
static const int16_t k_matrix[CAMERA_SENSOR_COLOR_MATRIX_COUNT] = { 77, 150, 29, -129, -255, 384, -1024, 1023, -1 };
static const uint8_t k_matrix_bytes[CAMERA_SENSOR_COLOR_MATRIX_COUNT * 2] = {
    0x4Du, 0x00u, 0x96u, 0x00u, 0x1Du, 0x00u, 0x7Fu, 0xFFu, 0x01u, 0xFFu, 0x80u, 0x01u, 0x00u, 0xFCu, 0xFFu, 0x03u,
    0xFFu, 0xFFu
};
static const uint8_t k_scene_color[CAMERA_SENSOR_COLOR_COUNT] = { 0x12u, 0x34u, 0x56u };
static const uint8_t k_gamma[CAMERA_SENSOR_GAMMA_COUNT] = { 0x00u, 0x1Fu, 0x2Du, 0x3Fu, 0x4Eu, 0x5Au, 0x6Eu, 0x7Eu,
                                                            0x8Eu, 0x9Cu, 0xB4u, 0xC9u, 0xDDu, 0xEEu, 0xFFu };
static const uint8_t k_lens_shading_gains[CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT] = { 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u,
                                                                                     8u, 9u, 10u, 11u, 12u, 13u, 14u,
                                                                                     0x7Fu };

static int32_t stub(const char *name)
{
    s_called = name;
    if (s_err != 0) {
        apiservice_error_detail("%s", k_detail);
    }
    return s_err;
}

int32_t camera_get_color(bool *enable) { *enable = true; return stub("get_color"); }
int32_t camera_set_color(bool enable) { s_set_arg = enable; return stub("set_color"); }
int32_t camera_get_jpeg_quality(uint8_t *quality) { *quality = 0x5Au; return stub("get_jpeg_quality"); }
int32_t camera_set_jpeg_quality(uint8_t quality) { s_set_arg = quality; return stub("set_jpeg_quality"); }
int32_t camera_get_frames_encoded(uint32_t *count) { *count = 0x12345678u; return stub("get_frames_encoded"); }
int32_t camera_check_not_restarting(void) { return 0; }
int32_t mjpegstreamer_get_counts(mjpegstreamer_counts_t *counts)
{
    *counts = (mjpegstreamer_counts_t){ 0x12345678u, 0x12345678u, 0x12345678u, 0x12345678u, 0x12345678u };
    return stub("get_counts");
}
int32_t camera_get_framing(camera_framing_t *framing)
{
    *framing = (camera_framing_t){ { 0x0102u, 0x0304u, 0x0506u, 0x0708u }, { 1u, 2u }, { 3u, 4u }, { 1u, 2u } };
    return stub("get_framing");
}
int32_t camera_set_framing(const camera_framing_t *framing)
{
    s_set_framing = *framing;
    return stub("set_framing");
}
int32_t camera_get_mirror(bool *enable) { *enable = true; return stub("get_mirror"); }
int32_t camera_set_mirror(bool enable) { s_set_arg = enable; return stub("set_mirror"); }
int32_t camera_get_flip(bool *enable) { *enable = true; return stub("get_flip"); }
int32_t camera_set_flip(bool enable) { s_set_arg = enable; return stub("set_flip"); }
int32_t camera_sensor_get_auto_exposure(bool *enable) { *enable = true; return stub("get_auto_exposure"); }
int32_t camera_sensor_set_auto_exposure(bool enable) { s_set_arg = enable; return stub("set_auto_exposure"); }
int32_t camera_sensor_get_auto_exposure_target(uint8_t *target)
{
    *target = 0x5Au;
    return stub("get_auto_exposure_target");
}
int32_t camera_sensor_set_auto_exposure_target(uint8_t target)
{
    s_set_arg = target;
    return stub("set_auto_exposure_target");
}
int32_t camera_sensor_get_auto_exposure_detect_range(uint8_t *range)
{
    *range = 0x5Au;
    return stub("get_auto_exposure_detect_range");
}
int32_t camera_sensor_set_auto_exposure_detect_range(uint8_t range)
{
    s_set_arg = range;
    return stub("set_auto_exposure_detect_range");
}
int32_t camera_sensor_get_auto_exposure_converge_range(uint8_t *range)
{
    *range = 0x5Au;
    return stub("get_auto_exposure_converge_range");
}
int32_t camera_sensor_set_auto_exposure_converge_range(uint8_t range)
{
    s_set_arg = range;
    return stub("set_auto_exposure_converge_range");
}
int32_t camera_sensor_get_auto_exposure_speed(uint8_t *speed)
{
    *speed = 0x5Au;
    return stub("get_auto_exposure_speed");
}
int32_t camera_sensor_set_auto_exposure_speed(uint8_t speed)
{
    s_set_arg = speed;
    return stub("set_auto_exposure_speed");
}
int32_t camera_sensor_get_auto_exposure_zone_weights(uint8_t *weights)
{
    memcpy(weights, k_zone_weights, sizeof(k_zone_weights));
    return stub("get_auto_exposure_zone_weights");
}
int32_t camera_sensor_set_auto_exposure_zone_weights(const uint8_t *weights)
{
    memcpy(s_set_zone_weights, weights, sizeof(s_set_zone_weights));
    return stub("set_auto_exposure_zone_weights");
}
int32_t camera_sensor_get_auto_exposure_max_periods(uint8_t *periods)
{
    *periods = 0x5Au;
    return stub("get_auto_exposure_max_periods");
}
int32_t camera_sensor_set_auto_exposure_max_periods(uint8_t periods)
{
    s_set_arg = periods;
    return stub("set_auto_exposure_max_periods");
}
int32_t camera_sensor_get_auto_exposure_brightness(uint8_t *brightness)
{
    *brightness = 0x5Au;
    return stub("get_auto_exposure_brightness");
}
int32_t camera_sensor_get_exposure(uint32_t *us) { *us = 0x12345678u; return stub("get_exposure"); }
int32_t camera_sensor_set_exposure(uint32_t us) { s_set_arg = us; return stub("set_exposure"); }
int32_t camera_sensor_get_gain_analog(uint16_t *gain) { *gain = 0x1234u; return stub("get_gain_analog"); }
int32_t camera_sensor_set_gain_analog(uint16_t gain) { s_set_arg = gain; return stub("set_gain_analog"); }
int32_t camera_sensor_get_gain_digital(uint8_t *gain) { *gain = 0x5Au; return stub("get_gain_digital"); }
int32_t camera_sensor_set_gain_digital(uint8_t gain) { s_set_arg = gain; return stub("set_gain_digital"); }
int32_t camera_sensor_get_anti_flicker(bool *enable) { *enable = true; return stub("get_anti_flicker"); }
int32_t camera_sensor_set_anti_flicker(bool enable) { s_set_arg = enable; return stub("set_anti_flicker"); }
int32_t camera_sensor_get_mains_frequency(uint8_t *hz) { *hz = 0x5Au; return stub("get_mains_frequency"); }
int32_t camera_sensor_set_mains_frequency(uint8_t hz) { s_set_arg = hz; return stub("set_mains_frequency"); }
int32_t camera_sensor_get_anti_flicker_force_min(bool *enable)
{
    *enable = true;
    return stub("get_anti_flicker_force_min");
}
int32_t camera_sensor_set_anti_flicker_force_min(bool enable)
{
    s_set_arg = enable;
    return stub("set_anti_flicker_force_min");
}
int32_t camera_sensor_get_max_frame_rate(uint16_t *fps) { *fps = 0x1234u; return stub("get_max_frame_rate"); }
int32_t camera_sensor_set_max_frame_rate(uint16_t fps) { s_set_arg = fps; return stub("set_max_frame_rate"); }
int32_t camera_sensor_get_frame_rate(uint16_t *fps) { *fps = 0x1234u; return stub("get_frame_rate"); }
int32_t camera_sensor_get_auto_white_balance(bool *enable) { *enable = true; return stub("get_auto_white_balance"); }
int32_t camera_sensor_set_auto_white_balance(bool enable) { s_set_arg = enable; return stub("set_auto_white_balance"); }
int32_t camera_sensor_get_white_balance_red_gain(uint16_t *gain) { *gain = 0x1234u; return stub("get_white_balance_red_gain"); }
int32_t camera_sensor_set_white_balance_red_gain(uint16_t gain) { s_set_arg = gain; return stub("set_white_balance_red_gain"); }
int32_t camera_sensor_get_white_balance_blue_gain(uint16_t *gain) { *gain = 0x1234u; return stub("get_white_balance_blue_gain"); }
int32_t camera_sensor_set_white_balance_blue_gain(uint16_t gain) { s_set_arg = gain; return stub("set_white_balance_blue_gain"); }
int32_t camera_sensor_get_auto_white_balance_speed(uint8_t *value) { *value = 0x5Au; return stub("get_auto_white_balance_speed"); }
int32_t camera_sensor_set_auto_white_balance_speed(uint8_t value) { s_set_arg = value; return stub("set_auto_white_balance_speed"); }
int32_t camera_sensor_get_auto_white_balance_fine_speed(uint8_t *value) { *value = 0x5Au; return stub("get_auto_white_balance_fine_speed"); }
int32_t camera_sensor_set_auto_white_balance_fine_speed(uint8_t value) { s_set_arg = value; return stub("set_auto_white_balance_fine_speed"); }
int32_t camera_sensor_get_auto_white_balance_tolerance(uint8_t *value) { *value = 0x5Au; return stub("get_auto_white_balance_tolerance"); }
int32_t camera_sensor_set_auto_white_balance_tolerance(uint8_t value) { s_set_arg = value; return stub("set_auto_white_balance_tolerance"); }
int32_t camera_sensor_get_auto_white_balance_min_brightness(uint8_t *value) { *value = 0x5Au; return stub("get_auto_white_balance_min_brightness"); }
int32_t camera_sensor_set_auto_white_balance_min_brightness(uint8_t value) { s_set_arg = value; return stub("set_auto_white_balance_min_brightness"); }
int32_t camera_sensor_get_auto_white_balance_max_brightness(uint8_t *value) { *value = 0x5Au; return stub("get_auto_white_balance_max_brightness"); }
int32_t camera_sensor_set_auto_white_balance_max_brightness(uint8_t value) { s_set_arg = value; return stub("set_auto_white_balance_max_brightness"); }
int32_t camera_sensor_get_auto_white_balance_scene_color(uint8_t *rgb)
{
    memcpy(rgb, k_scene_color, sizeof(k_scene_color));
    return stub("get_auto_white_balance_scene_color");
}
int32_t camera_sensor_get_color_matrix(int16_t *matrix)
{
    memcpy(matrix, k_matrix, sizeof(k_matrix));
    return stub("get_color_matrix");
}
int32_t camera_sensor_set_color_matrix(const int16_t *matrix)
{
    memcpy(s_set_matrix, matrix, sizeof(s_set_matrix));
    return stub("set_color_matrix");
}
int32_t camera_sensor_get_saturation(uint8_t *value) { *value = 0x5Au; return stub("get_saturation"); }
int32_t camera_sensor_set_saturation(uint8_t value) { s_set_arg = value; return stub("set_saturation"); }
int32_t camera_sensor_get_sharpness(uint16_t *value) { *value = 0x1234u; return stub("get_sharpness"); }
int32_t camera_sensor_set_sharpness(uint16_t value) { s_set_arg = value; return stub("set_sharpness"); }
int32_t camera_sensor_get_noise_reduction(bool *enable) { *enable = true; return stub("get_noise_reduction"); }
int32_t camera_sensor_set_noise_reduction(bool enable) { s_set_arg = enable; return stub("set_noise_reduction"); }
int32_t camera_sensor_get_noise_reduction_strength(uint8_t *value) { *value = 0x5Au; return stub("get_noise_reduction_strength"); }
int32_t camera_sensor_set_noise_reduction_strength(uint8_t value) { s_set_arg = value; return stub("set_noise_reduction_strength"); }
int32_t camera_sensor_get_gamma(uint8_t *curve)
{
    memcpy(curve, k_gamma, sizeof(k_gamma));
    return stub("get_gamma");
}
int32_t camera_sensor_set_gamma(const uint8_t *curve)
{
    memcpy(s_set_gamma, curve, sizeof(s_set_gamma));
    return stub("set_gamma");
}
int32_t camera_sensor_get_lens_shading(bool *enable) { *enable = true; return stub("get_lens_shading"); }
int32_t camera_sensor_set_lens_shading(bool enable) { s_set_arg = enable; return stub("set_lens_shading"); }
int32_t camera_sensor_get_lens_shading_gains(uint8_t *gains)
{
    memcpy(gains, k_lens_shading_gains, sizeof(k_lens_shading_gains));
    return stub("get_lens_shading_gains");
}
int32_t camera_sensor_set_lens_shading_gains(const uint8_t *gains)
{
    memcpy(s_set_lens_shading_gains, gains, sizeof(s_set_lens_shading_gains));
    return stub("set_lens_shading_gains");
}

/* The value each path is set to and read back: a bool true, the u8 0x5A, the u16
 * 0x1234, the u32 0x12345678, the 14 framing bytes or the 16 zone weights. The get
 * stubs return the same value. */
static const uint8_t k_bool[] = { 0x01u };
static const uint8_t k_u8[] = { 0x5Au };
static const uint8_t k_u16[] = { 0x34u, 0x12u };
static const uint8_t k_u32[] = { 0x78u, 0x56u, 0x34u, 0x12u };
static const uint8_t k_framing[] = { 0x02u, 0x01u, 0x04u, 0x03u, 0x06u, 0x05u, 0x08u, 0x07u,
                                     1u, 2u, 3u, 4u, 1u, 2u };

typedef struct {
    const char    *path;
    uint8_t        type;
    const uint8_t *value;
    uint8_t        value_len;
    /* The number the set function receives, for a bool or an integer. */
    uint32_t       number;
    const char    *get_fn;
    /* NULL for a read-only path. */
    const char    *set_fn;
} camera_path_t;

static const camera_path_t k_paths[] = {
    { "camera.color", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_color", "set_color" },
    { "camera.framing", APISERVICE_VALUE_TYPE_BYTES, k_framing, sizeof(k_framing), 0u, "get_framing",
      "set_framing" },
    { "camera.mirror", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_mirror", "set_mirror" },
    { "camera.flip", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_flip", "set_flip" },
    { "camera.auto_exposure", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_auto_exposure",
      "set_auto_exposure" },
    { "camera.auto_exposure_target", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au, "get_auto_exposure_target",
      "set_auto_exposure_target" },
    { "camera.auto_exposure_detect_range", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_exposure_detect_range", "set_auto_exposure_detect_range" },
    { "camera.auto_exposure_converge_range", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_exposure_converge_range", "set_auto_exposure_converge_range" },
    { "camera.auto_exposure_speed", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au, "get_auto_exposure_speed",
      "set_auto_exposure_speed" },
    { "camera.auto_exposure_zone_weights", APISERVICE_VALUE_TYPE_BYTES, k_zone_weights, sizeof(k_zone_weights), 0u,
      "get_auto_exposure_zone_weights", "set_auto_exposure_zone_weights" },
    { "camera.auto_exposure_max_periods", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_exposure_max_periods", "set_auto_exposure_max_periods" },
    { "camera.auto_exposure_brightness", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0u,
      "get_auto_exposure_brightness", NULL },
    /* Microseconds, the whole u32 range through the handler. */
    { "camera.exposure", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0x12345678u, "get_exposure",
      "set_exposure" },
    { "camera.gain_analog", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0x1234u, "get_gain_analog",
      "set_gain_analog" },
    { "camera.gain_digital", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au, "get_gain_digital",
      "set_gain_digital" },
    { "camera.anti_flicker", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_anti_flicker",
      "set_anti_flicker" },
    { "camera.mains_frequency", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au, "get_mains_frequency",
      "set_mains_frequency" },
    { "camera.anti_flicker_force_min", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u,
      "get_anti_flicker_force_min", "set_anti_flicker_force_min" },
    { "camera.max_frame_rate", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0x1234u, "get_max_frame_rate",
      "set_max_frame_rate" },
    { "camera.frame_rate", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0u, "get_frame_rate", NULL },
    { "camera.auto_white_balance", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u,
      "get_auto_white_balance", "set_auto_white_balance" },
    { "camera.white_balance_red_gain", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0x1234u,
      "get_white_balance_red_gain", "set_white_balance_red_gain" },
    { "camera.white_balance_blue_gain", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0x1234u,
      "get_white_balance_blue_gain", "set_white_balance_blue_gain" },
    { "camera.auto_white_balance_speed", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_white_balance_speed", "set_auto_white_balance_speed" },
    { "camera.auto_white_balance_fine_speed", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_white_balance_fine_speed", "set_auto_white_balance_fine_speed" },
    { "camera.auto_white_balance_tolerance", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_white_balance_tolerance", "set_auto_white_balance_tolerance" },
    { "camera.auto_white_balance_min_brightness", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_white_balance_min_brightness", "set_auto_white_balance_min_brightness" },
    { "camera.auto_white_balance_max_brightness", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_auto_white_balance_max_brightness", "set_auto_white_balance_max_brightness" },
    { "camera.auto_white_balance_scene_color", APISERVICE_VALUE_TYPE_BYTES, k_scene_color, sizeof(k_scene_color),
      0u, "get_auto_white_balance_scene_color", NULL },
    { "camera.color_matrix", APISERVICE_VALUE_TYPE_BYTES, k_matrix_bytes, sizeof(k_matrix_bytes), 0u,
      "get_color_matrix", "set_color_matrix" },
    { "camera.saturation", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au, "get_saturation", "set_saturation" },
    { "camera.sharpness", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0x1234u, "get_sharpness", "set_sharpness" },
    { "camera.noise_reduction", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_noise_reduction",
      "set_noise_reduction" },
    { "camera.noise_reduction_strength", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au,
      "get_noise_reduction_strength", "set_noise_reduction_strength" },
    { "camera.gamma", APISERVICE_VALUE_TYPE_BYTES, k_gamma, sizeof(k_gamma), 0u, "get_gamma", "set_gamma" },
    { "camera.lens_shading", APISERVICE_VALUE_TYPE_BOOL, k_bool, sizeof(k_bool), 1u, "get_lens_shading",
      "set_lens_shading" },
    { "camera.lens_shading_gains", APISERVICE_VALUE_TYPE_BYTES, k_lens_shading_gains, sizeof(k_lens_shading_gains),
      0u, "get_lens_shading_gains", "set_lens_shading_gains" },
    { "camera.jpeg_quality", APISERVICE_VALUE_TYPE_U8, k_u8, sizeof(k_u8), 0x5Au, "get_jpeg_quality",
      "set_jpeg_quality" },
    { "camera.frames_encoded", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0u, "get_frames_encoded", NULL },
    { "camera.frames_sent", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0u, "get_counts", NULL },
    { "camera.frames_dropped_no_memory", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0u, "get_counts", NULL },
    { "camera.frames_dropped_link_stalled", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0u, "get_counts",
      NULL },
    { "camera.frames_dropped_send_error", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0u, "get_counts", NULL },
    { "camera.frames_dropped_invalid", APISERVICE_VALUE_TYPE_U32, k_u32, sizeof(k_u32), 0u, "get_counts", NULL },
};

#define PATH_COUNT (sizeof(k_paths) / sizeof(k_paths[0]))

/* What a GET and a SET are answered for each error of a camera function. */
typedef struct {
    int32_t err;
    uint8_t get_code;
    uint8_t set_code;
} error_mapping_t;

static const error_mapping_t k_errors[] = {
    /* The camera starting ends by itself. */
    { -EAGAIN, APISERVICE_ERROR_BUSY, APISERVICE_ERROR_BUSY },
    /* An auto mode on: only another SET ends it. A GET never answers it. */
    { -EPERM, APISERVICE_ERROR_INTERNAL_ERROR, APISERVICE_ERROR_COMMAND_REJECTED },
    /* No sensor, or not the NT99141. */
    { -ENOTSUP, APISERVICE_ERROR_OPERATION_NOT_SUPPORTED, APISERVICE_ERROR_OPERATION_NOT_SUPPORTED },
    /* A GET takes no value, so -EINVAL there is a fault in the firmware. */
    { -EINVAL, APISERVICE_ERROR_INTERNAL_ERROR, APISERVICE_ERROR_INVALID_VALUE },
    /* None of these ends by itself, so none is busy. */
    { -ENODEV, APISERVICE_ERROR_INTERNAL_ERROR, APISERVICE_ERROR_INTERNAL_ERROR },
    { -EBUSY, APISERVICE_ERROR_INTERNAL_ERROR, APISERVICE_ERROR_INTERNAL_ERROR },
    { -EIO, APISERVICE_ERROR_INTERNAL_ERROR, APISERVICE_ERROR_INTERNAL_ERROR },
};

#define REQUEST_ID 0x42u

static size_t make_request(uint8_t op, const camera_path_t *path, const uint8_t *value, uint8_t value_len,
                           uint8_t *request)
{
    const size_t path_len = strlen(path->path);
    size_t len = 0u;

    request[len++] = op;
    request[len++] = REQUEST_ID;
    request[len++] = (uint8_t)path_len;
    memcpy(&request[len], path->path, path_len);
    len += path_len;
    if (op == APISERVICE_OP_SET) {
        request[len++] = path->type;
        request[len++] = value_len;
        memcpy(&request[len], value, value_len);
        len += value_len;
    }
    return len;
}

static size_t handle(const uint8_t *request, size_t request_len, uint8_t *response)
{
    size_t response_len = 0u;

    s_called = NULL;
    TEST_ASSERT_TRUE(apiservice_handle_request_message(request, request_len, response,
                                                       APISERVICE_MAX_MESSAGE_BYTES, &response_len));
    return response_len;
}

static void expect_called(const char *expected)
{
    TEST_ASSERT_TRUE(s_called != NULL);
    TEST_ASSERT_TRUE(strcmp(expected, s_called) == 0);
}

static void expect_error(const uint8_t *response, size_t len, uint8_t code, const char *detail)
{
    TEST_ASSERT_EQ_INT(4u + strlen(detail), len);
    TEST_ASSERT_EQ_INT(APISERVICE_OP_ERROR, response[0]);
    TEST_ASSERT_EQ_INT(REQUEST_ID, response[1]);
    TEST_ASSERT_EQ_INT(code, response[2]);
    TEST_ASSERT_EQ_INT(strlen(detail), response[3]);
    TEST_ASSERT_BYTES_EQ((const uint8_t *)detail, &response[4], strlen(detail));
}

/* A SET of a read-only path is answered operation_not_supported, without a
 * detail and without calling the camera. */
static void expect_read_only(const camera_path_t *path)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];

    const size_t len =
        handle(request, make_request(APISERVICE_OP_SET, path, path->value, path->value_len, request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_OPERATION_NOT_SUPPORTED, "");
}

/* The registered paths are exactly those of the table, so a path added to
 * camera_api.c without a line here fails. */
static void test_every_camera_path_is_tested(void)
{
    size_t registered = 0u;

    for (size_t e = 0u; e < apiservice_state_entry_count(); e++) {
        const apiservice_state_entry_t *entry = apiservice_state_entry_at(e);

        if (strncmp(entry->path, "camera.", strlen("camera.")) != 0) {
            continue;
        }
        registered++;
        bool found = false;
        for (size_t i = 0u; i < PATH_COUNT; i++) {
            if (strcmp(entry->path, k_paths[i].path) == 0) {
                TEST_ASSERT_EQ_INT(k_paths[i].type, entry->type);
                TEST_ASSERT_EQ_INT(k_paths[i].set_fn != NULL, entry->set_fn != NULL);
                found = true;
            }
        }
        if (!found) {
            fprintf(stderr, "%s is not in k_paths\n", entry->path);
        }
        TEST_ASSERT_TRUE(found);
    }
    TEST_ASSERT_EQ_INT(PATH_COUNT, registered);
}

/* Each path calls its own get and set function, and sends the value unchanged. */
static void test_success_on_every_path(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];

    s_err = 0;
    for (size_t i = 0u; i < PATH_COUNT; i++) {
        const camera_path_t *path = &k_paths[i];

        size_t len = handle(request, make_request(APISERVICE_OP_GET, path, NULL, 0u, request), response);
        expect_called(path->get_fn);
        TEST_ASSERT_EQ_INT(4u + path->value_len, len);
        TEST_ASSERT_EQ_INT(APISERVICE_OP_VALUE, response[0]);
        TEST_ASSERT_EQ_INT(path->type, response[2]);
        TEST_ASSERT_EQ_INT(path->value_len, response[3]);
        TEST_ASSERT_BYTES_EQ(path->value, &response[4], path->value_len);

        if (path->set_fn == NULL) {
            expect_read_only(path);
            continue;
        }
        s_set_arg = 0u;
        memset(&s_set_framing, 0, sizeof(s_set_framing));
        memset(s_set_zone_weights, 0, sizeof(s_set_zone_weights));
        memset(s_set_matrix, 0, sizeof(s_set_matrix));
        memset(s_set_gamma, 0, sizeof(s_set_gamma));
        memset(s_set_lens_shading_gains, 0, sizeof(s_set_lens_shading_gains));
        len = handle(request, make_request(APISERVICE_OP_SET, path, path->value, path->value_len, request),
                     response);
        expect_called(path->set_fn);
        TEST_ASSERT_EQ_INT(2u, len);
        TEST_ASSERT_EQ_INT(APISERVICE_OP_OK, response[0]);
        if (path->type != APISERVICE_VALUE_TYPE_BYTES) {
            TEST_ASSERT_EQ_INT(path->number, s_set_arg);
        } else if (path->value == k_zone_weights) {
            TEST_ASSERT_BYTES_EQ(k_zone_weights, s_set_zone_weights, sizeof(k_zone_weights));
        } else if (path->value == k_matrix_bytes) {
            TEST_ASSERT_BYTES_EQ((const uint8_t *)k_matrix, (const uint8_t *)s_set_matrix, sizeof(k_matrix));
        } else if (path->value == k_gamma) {
            TEST_ASSERT_BYTES_EQ(k_gamma, s_set_gamma, sizeof(k_gamma));
        } else if (path->value == k_lens_shading_gains) {
            TEST_ASSERT_BYTES_EQ(k_lens_shading_gains, s_set_lens_shading_gains, sizeof(k_lens_shading_gains));
        } else {
            TEST_ASSERT_EQ_INT(0x0102u, s_set_framing.crop.x);
            TEST_ASSERT_EQ_INT(0x0304u, s_set_framing.crop.y);
            TEST_ASSERT_EQ_INT(0x0506u, s_set_framing.crop.width);
            TEST_ASSERT_EQ_INT(0x0708u, s_set_framing.crop.height);
            TEST_ASSERT_EQ_INT(1u, s_set_framing.skip.x);
            TEST_ASSERT_EQ_INT(2u, s_set_framing.skip.y);
            TEST_ASSERT_EQ_INT(3u, s_set_framing.binning.x);
            TEST_ASSERT_EQ_INT(4u, s_set_framing.binning.y);
            TEST_ASSERT_EQ_INT(1u, s_set_framing.scale.x);
            TEST_ASSERT_EQ_INT(2u, s_set_framing.scale.y);
        }
    }
}

/* Every error of every get and set function gets its code, with the detail of the function. */
static void test_errors_on_every_path(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];

    for (size_t e = 0u; e < sizeof(k_errors) / sizeof(k_errors[0]); e++) {
        s_err = k_errors[e].err;
        for (size_t i = 0u; i < PATH_COUNT; i++) {
            const camera_path_t *path = &k_paths[i];

            size_t len = handle(request, make_request(APISERVICE_OP_GET, path, NULL, 0u, request), response);
            expect_called(path->get_fn);
            expect_error(response, len, k_errors[e].get_code, k_detail);

            if (path->set_fn == NULL) {
                expect_read_only(path);
                continue;
            }
            len = handle(request, make_request(APISERVICE_OP_SET, path, path->value, path->value_len, request),
                         response);
            expect_called(path->set_fn);
            expect_error(response, len, k_errors[e].set_code, k_detail);
        }
    }
}

/* camera.framing takes exactly 14 bytes, checked before the camera is asked. */
static void test_framing_length_is_checked(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    const camera_path_t *framing = &k_paths[1];

    s_err = 0;
    size_t len = handle(request, make_request(APISERVICE_OP_SET, framing, k_framing, 13u, request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "framing takes 14 bytes, got 13");

    static const uint8_t too_long[15] = { 0 };
    len = handle(request, make_request(APISERVICE_OP_SET, framing, too_long, sizeof(too_long), request),
                 response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "framing takes 14 bytes, got 15");
}

/* camera.auto_exposure_zone_weights takes exactly 16 bytes, checked before the camera is asked. */
static void test_zone_weights_length_is_checked(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    const camera_path_t zones = { "camera.auto_exposure_zone_weights", APISERVICE_VALUE_TYPE_BYTES, k_zone_weights,
                                  sizeof(k_zone_weights), 0u, NULL, NULL };

    s_err = 0;
    size_t len = handle(request, make_request(APISERVICE_OP_SET, &zones, k_zone_weights, 15u, request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "zone weights take 16 bytes, got 15");

    static const uint8_t too_long[17] = { 0 };
    len = handle(request, make_request(APISERVICE_OP_SET, &zones, too_long, sizeof(too_long), request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "zone weights take 16 bytes, got 17");
}

/* camera.color_matrix takes exactly 18 bytes, checked before the camera is asked. */
static void test_color_matrix_length_is_checked(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    const camera_path_t matrix = { "camera.color_matrix", APISERVICE_VALUE_TYPE_BYTES, k_matrix_bytes,
                                   sizeof(k_matrix_bytes), 0u, NULL, NULL };

    s_err = 0;
    size_t len = handle(request, make_request(APISERVICE_OP_SET, &matrix, k_matrix_bytes, 17u, request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "color matrix takes 18 bytes, got 17");

    static const uint8_t too_long[19] = { 0 };
    len = handle(request, make_request(APISERVICE_OP_SET, &matrix, too_long, sizeof(too_long), request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "color matrix takes 18 bytes, got 19");
}

/* camera.gamma takes exactly 15 bytes, checked before the camera is asked. */
static void test_gamma_length_is_checked(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    const camera_path_t gamma = { "camera.gamma", APISERVICE_VALUE_TYPE_BYTES, k_gamma, sizeof(k_gamma), 0u, NULL,
                                  NULL };

    s_err = 0;
    size_t len = handle(request, make_request(APISERVICE_OP_SET, &gamma, k_gamma, 14u, request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "gamma takes 15 bytes, got 14");

    static const uint8_t too_long[16] = { 0 };
    len = handle(request, make_request(APISERVICE_OP_SET, &gamma, too_long, sizeof(too_long), request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "gamma takes 15 bytes, got 16");
}

/* camera.lens_shading_gains takes exactly 16 bytes, checked before the camera is asked. */
static void test_lens_shading_gains_length_is_checked(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    const camera_path_t gains = { "camera.lens_shading_gains", APISERVICE_VALUE_TYPE_BYTES, k_lens_shading_gains,
                                  sizeof(k_lens_shading_gains), 0u, NULL, NULL };

    s_err = 0;
    size_t len = handle(request, make_request(APISERVICE_OP_SET, &gains, k_lens_shading_gains, 15u, request),
                        response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "lens shading gains take 16 bytes, got 15");

    static const uint8_t too_long[17] = { 0 };
    len = handle(request, make_request(APISERVICE_OP_SET, &gains, too_long, sizeof(too_long), request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_INVALID_VALUE, "lens shading gains take 16 bytes, got 17");
}

/* camera.exposure is a u32 of microseconds: a client that still sends the
 * former u16 is refused before the camera is asked. */
static void test_exposure_takes_a_u32(void)
{
    uint8_t request[APISERVICE_MAX_MESSAGE_BYTES];
    uint8_t response[APISERVICE_MAX_MESSAGE_BYTES];
    const camera_path_t u16_exposure = { "camera.exposure", APISERVICE_VALUE_TYPE_U16, k_u16, sizeof(k_u16), 0u,
                                         NULL, NULL };

    s_err = 0;
    const size_t len =
        handle(request, make_request(APISERVICE_OP_SET, &u16_exposure, k_u16, sizeof(k_u16), request), response);
    TEST_ASSERT_TRUE(s_called == NULL);
    expect_error(response, len, APISERVICE_ERROR_UNSUPPORTED_VALUE_TYPE, "expected u32, got u16");
}

int main(void)
{
    apiservice_init();

    test_every_camera_path_is_tested();
    test_success_on_every_path();
    test_errors_on_every_path();
    test_framing_length_is_checked();
    test_zone_weights_length_is_checked();
    test_color_matrix_length_is_checked();
    test_gamma_length_is_checked();
    test_lens_shading_gains_length_is_checked();
    test_exposure_takes_a_u32();
    return 0;
}
