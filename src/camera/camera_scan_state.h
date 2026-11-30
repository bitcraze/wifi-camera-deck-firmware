#pragma once

#include <stdbool.h>
#include <stdint.h>

/* The result of the sensor scan, as the camera paths see it. The camera task
 * scans once, after the API Service may already take requests, so a path can
 * be asked before, during or after the scan. Written once by the camera task,
 * read by the API Service task. */
typedef struct camera_scan_state_t {
    /* Set last, with release order: see camera_scan_state_set_done(). */
    bool        done;
    /* NULL when the scan found no sensor. */
    const char *sensor_name;
    bool        is_nt99141;
} camera_scan_state_t;

void    camera_scan_state_init(camera_scan_state_t *state);

/* Records the result of the scan, once. Everything the camera task wrote before
 * this call is visible to a task that then sees the scan done. */
void    camera_scan_state_set_done(camera_scan_state_t *state, const char *sensor_name, bool is_nt99141);

/* 0 once the scan found a sensor. Otherwise sets the error detail and returns -EAGAIN while
 * the scan has not finished ("camera starting"), or -ENOTSUP when it found no sensor. */
int32_t camera_scan_state_check_found(const camera_scan_state_t *state);

/* As camera_scan_state_check_found(), and -ENOTSUP for a sensor other than the NT99141. */
int32_t camera_scan_state_check_nt99141(const camera_scan_state_t *state);

/* The answer of a path that needs the video, asked while the video does not run: the error of
 * camera_scan_state_check_found(), or -EAGAIN ("camera starting") when a sensor was found
 * and the video is still starting. */
int32_t camera_scan_state_check_not_started(const camera_scan_state_t *state);
