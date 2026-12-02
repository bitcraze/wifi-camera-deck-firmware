#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "camera.h"

struct image_sensor_config_s;

#define CAMERA_SENSOR_ZONE_COUNT 16
#define CAMERA_SENSOR_COLOR_COUNT 3
#define CAMERA_SENSOR_COLOR_MATRIX_COUNT 9
#define CAMERA_SENSOR_GAMMA_COUNT 15
#define CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT 16

/* Relative to the upright picture. */
typedef struct {
    bool mirror;
    bool flip;
} camera_orientation_t;

/* Creates the sensor lock. 0 on success. */
int32_t                       camera_sensor_init(void);
struct image_sensor_config_s *camera_sensor_scan(void);
/* The answer of a path that needs the video, asked while the video does not run yet, with the
 * error detail: -EAGAIN while the camera is starting, -ENOTSUP when the scan found no sensor.
 * Every function below also returns -EAGAIN before the scan has finished, and -ENOTSUP without
 * an NT99141. */
int32_t                       camera_sensor_check_not_started(void);
int32_t                       camera_sensor_set_auto_exposure(bool enable);
int32_t                       camera_sensor_get_auto_exposure(bool *enable);
/* The exposure in use, in microseconds. The sensor counts it in whole rows, so a set is rounded to
 * the nearest row, at least one, and a get returns what was applied. Setting it returns -EPERM
 * while auto exposure is on, and -EINVAL above 800 ms. */
int32_t                       camera_sensor_set_exposure(uint32_t us);
int32_t                       camera_sensor_get_exposure(uint32_t *us);
/* The analogue gain in sixteenths, so 16 is 1x. A set is rounded to the nearest gain the sensor
 * has, and a get returns the gain in use. Setting either gain returns -EPERM while auto exposure
 * is on. */
int32_t                       camera_sensor_set_gain_analog(uint16_t gain);
int32_t                       camera_sensor_get_gain_analog(uint16_t *gain);
int32_t                       camera_sensor_set_gain_digital(uint8_t gain);
int32_t                       camera_sensor_get_gain_digital(uint8_t *gain);
/* The brightness that auto exposure steers to. It starts adjusting when the brightness is
 * further from the target than the detect range, and stops once it is within the converge range.
 * Both ranges are distances from the target and follow it when the target is set. A converge
 * range wider than the detect range decides both. */
int32_t                       camera_sensor_set_auto_exposure_target(uint8_t target);
int32_t                       camera_sensor_get_auto_exposure_target(uint8_t *target);
int32_t                       camera_sensor_set_auto_exposure_detect_range(uint8_t range);
int32_t                       camera_sensor_get_auto_exposure_detect_range(uint8_t *range);
int32_t                       camera_sensor_set_auto_exposure_converge_range(uint8_t range);
int32_t                       camera_sensor_get_auto_exposure_converge_range(uint8_t *range);
/* The sensor's own scale; a higher value adjusts faster. */
int32_t                       camera_sensor_set_auto_exposure_speed(uint8_t speed);
int32_t                       camera_sensor_get_auto_exposure_speed(uint8_t *speed);
/* CAMERA_SENSOR_ZONE_COUNT weights, one per zone of a 4 x 4 grid, row by row from the top left.
 * The grid lies over the lines the sensor sends, so it is wider than the picture for a crop that
 * is narrower than those lines. Only the ratio between the weights counts. */
int32_t                       camera_sensor_set_auto_exposure_zone_weights(const uint8_t *weights);
int32_t                       camera_sensor_get_auto_exposure_zone_weights(uint8_t *weights);
/* The longest exposure that auto exposure uses, in flicker periods. A period follows the mains
 * frequency, also while anti-flicker is off. */
int32_t                       camera_sensor_set_auto_exposure_max_periods(uint8_t periods);
int32_t                       camera_sensor_get_auto_exposure_max_periods(uint8_t *periods);
/* The brightness the sensor measures, on the scale of the target and weighted by the zones. It
 * keeps measuring while auto exposure is off. */
int32_t                       camera_sensor_get_auto_exposure_brightness(uint8_t *brightness);
int32_t                       camera_sensor_set_anti_flicker(bool enable);
int32_t                       camera_sensor_get_anti_flicker(bool *enable);
/* 50 or 60 Hz, -EINVAL otherwise. Only anti-flicker uses it; it can be set while that is off. */
int32_t                       camera_sensor_set_mains_frequency(uint8_t hz);
int32_t                       camera_sensor_get_mains_frequency(uint8_t *hz);
/* By the datasheet, one flicker period then is the shortest exposure that auto exposure picks. */
int32_t                       camera_sensor_set_anti_flicker_force_min(bool enable);
int32_t                       camera_sensor_get_anti_flicker_force_min(bool *enable);
/* A ceiling on the sensor's frame rate, in frames per second. The sensor runs slower when the
 * framing can't go that fast or the exposure is longer than a frame, so a high value means no
 * ceiling. A get returns the ceiling that was set. */
int32_t                       camera_sensor_set_max_frame_rate(uint16_t fps);
int32_t                       camera_sensor_get_max_frame_rate(uint16_t *fps);
/* The frame rate the sensor runs at, to the nearest frame per second, worked out from its line
 * length, frame length and exposure. */
int32_t                       camera_sensor_get_frame_rate(uint16_t *fps);
int32_t                       camera_sensor_set_auto_white_balance(bool enable);
int32_t                       camera_sensor_get_auto_white_balance(bool *enable);
/* Raw 10-bit gains, relative to green (reset value 0x100). Setting one returns -EPERM
 * while auto white balance is on, and -EINVAL above 0x3FF. */
int32_t                       camera_sensor_set_white_balance_red_gain(uint16_t gain);
int32_t                       camera_sensor_get_white_balance_red_gain(uint16_t *gain);
int32_t                       camera_sensor_set_white_balance_blue_gain(uint16_t gain);
int32_t                       camera_sensor_get_white_balance_blue_gain(uint16_t *gain);
/* How auto white balance moves the gains: in fast steps while red or blue is far from green, in
 * fine steps close to it, and not at all once both are within the tolerance. The sensor's own
 * scales; a higher step is faster. */
int32_t                       camera_sensor_set_auto_white_balance_speed(uint8_t speed);
int32_t                       camera_sensor_get_auto_white_balance_speed(uint8_t *speed);
int32_t                       camera_sensor_set_auto_white_balance_fine_speed(uint8_t speed);
int32_t                       camera_sensor_get_auto_white_balance_fine_speed(uint8_t *speed);
int32_t                       camera_sensor_set_auto_white_balance_tolerance(uint8_t tolerance);
int32_t                       camera_sensor_get_auto_white_balance_tolerance(uint8_t *tolerance);
/* Only pixels between these brightnesses count for auto white balance and the scene color. */
int32_t                       camera_sensor_set_auto_white_balance_min_brightness(uint8_t brightness);
int32_t                       camera_sensor_get_auto_white_balance_min_brightness(uint8_t *brightness);
int32_t                       camera_sensor_set_auto_white_balance_max_brightness(uint8_t brightness);
int32_t                       camera_sensor_get_auto_white_balance_max_brightness(uint8_t *brightness);
/* The average red, green and blue that auto white balance steers by, before the white balance
 * gains. The sensor keeps measuring while auto white balance is off. */
int32_t                       camera_sensor_get_auto_white_balance_scene_color(uint8_t *rgb);
/* Turns red, green and blue into brightness, blue difference and red difference: one row of
 * three per output, 256 is 1. A difference row that does not add up to 0 tints gray. */
int32_t                       camera_sensor_set_color_matrix(const int16_t *matrix);
int32_t                       camera_sensor_get_color_matrix(int16_t *matrix);
/* Scales the color after the matrix: 128 leaves it as it is, 0 is gray. */
int32_t                       camera_sensor_set_saturation(uint8_t saturation);
int32_t                       camera_sensor_get_saturation(uint8_t *saturation);
/* 0 gives the same picture as no sharpening. */
int32_t                       camera_sensor_set_sharpness(uint16_t sharpness);
int32_t                       camera_sensor_get_sharpness(uint16_t *sharpness);
/* Strength 0 still smooths a little: only off leaves the pixels unfiltered. */
int32_t                       camera_sensor_set_noise_reduction(bool enable);
int32_t                       camera_sensor_get_noise_reduction(bool *enable);
int32_t                       camera_sensor_set_noise_reduction_strength(uint8_t strength);
int32_t                       camera_sensor_get_noise_reduction_strength(uint8_t *strength);
/* The outputs for the sensor values 0, 16, 32, 64, 96, 128, 192, 256, 320, 384, 512, 640, 768, 896
 * and 1023. A straight line gives the same picture as no curve. Auto exposure measures the
 * brightness before the curve, so a curve changes the brightness of the picture. */
int32_t                       camera_sensor_set_gamma(const uint8_t *curve);
int32_t                       camera_sensor_get_gamma(uint8_t *curve);
int32_t                       camera_sensor_set_lens_shading(bool enable);
int32_t                       camera_sensor_get_lens_shading(bool *enable);
/* Four gains for each of the sensor's colors R, Gr, Gb and B, one per quadrant around the middle
 * of the view: top left, top right, bottom right, bottom left with mirror and flip off. They brighten
 * their quadrant more the further from the middle. Mirror and flip don't change which part of the
 * sensor a gain covers, so a calibration stays right for the lens. */
int32_t                       camera_sensor_set_lens_shading_gains(const uint8_t *gains);
int32_t                       camera_sensor_get_lens_shading_gains(uint8_t *gains);

/* Crop, skipping, binning and scaling are set together. -EINVAL if the sensor can't do it.
 * A manual exposure keeps its time, rounded to the rows of the new framing, so the exposure that
 * a get returns can shift by up to half a row.
 * The sensor then sends line_count lines of line_width pixels with line_total clocks per line
 * (HTS). The picture starts at pixel line_offset of each line and is the first lines of the
 * frame. */
int32_t                       camera_sensor_check_framing(const camera_framing_t *framing);
int32_t                       camera_sensor_set_framing(const camera_framing_t *framing,
                                                        const camera_orientation_t *orientation,
                                                        uint16_t *line_width, uint16_t *line_offset,
                                                        uint16_t *line_count, uint16_t *line_total);
int32_t                       camera_sensor_get_framing(camera_framing_t *framing);
int32_t                       camera_sensor_get_orientation(camera_orientation_t *orientation);
/* Lines per frame (VTS), or the exposure when that is longer, since it stretches the frame. */
int32_t                       camera_sensor_get_frame_lines(uint16_t *lines);
