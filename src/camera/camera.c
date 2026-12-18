#include "camera.h"
#include "app_config.h"
#include "qcc74x_mtimer.h"
#include "camera_sensor.h"
#include "qcc74x_cam.h"
#include "qcc74x_mjpeg.h"
#include "hardware/mjpeg_reg.h"
#include "image_sensor.h"
#include "jpeg_head.h"
#include "qcc74x_irq.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "semphr.h"
#include "apiservice.h"
#include "consoleservice.h"
#include <string.h>
#include <stdbool.h>
#include <errno.h>

/* BLOCK_NUM sets how much slack the pipeline has. qcc74x_mjpeg_init()
 * writes rows / 8 as the encoder's input block count, so BLOCK_NUM is exactly
 * that number of buffers: at 1 there is no ping-pong at all and the CAM
 * overwrites lines the encoder is still reading. 1280x720 at 20 fps first ran
 * at 2 and the 640x360 mode at 40 fps needed 5. This mode runs 720 * 30 =
 * 21600 lines/s of 1280 pixels, 1.5x the line rate of either, so 5 is kept
 * (dvp_buffer is 1280 * 2 * 40 = 100 KB of PSRAM). The frame height doesn't
 * have to be a multiple of ROW_NUM: 1280x712 runs cleanly. */
#define BLOCK_NUM             5
#define ROW_NUM               (8 * BLOCK_NUM)
#define CAM_FRAME_COUNT_USE   5
/* Room for the largest frame the encoder makes (about 0.9 MB seen, at quality 100 on a noisy
 * picture) and the next one. A frame that doesn't fit stops the encoder, without an error, until
 * it is restarted, whatever size the streamer sends. */
#define JPEG_AREA_SIZE        (2 * 1024 * 1024)
/* A middle value: frame size follows the scene, and on a busy scene at 1280x720 the WiFi already
 * limits the frame rate at this quality. */
#define DEFAULT_JPEG_QUALITY  50
#define JPEG_QUALITY_MIN      1
#define JPEG_QUALITY_MAX      100

/* 0: the streamer only gets the newest frame, older ones are dropped. A higher value keeps that
 * many older frames for it to send first. The encoder lists at most 4 frames and loses a frame
 * that finishes while 4 are listed, and one more can finish during a copy, so at most 2. */
#define FRAMES_BEHIND_MAX     0
_Static_assert(FRAMES_BEHIND_MAX <= 2, "FRAMES_BEHIND_MAX above 2 can lose the newest frame");

/* The encoder counts waiting frames in 5 bits, so a drain never needs more pops.
 * The cap only ends the loop if pops have no effect. */
#define RESTART_DRAIN_MAX_POPS (MJPEG_FRAME_VALID_CNT_MASK >> MJPEG_FRAME_VALID_CNT_SHIFT)

/* After the writes the sensor can still send frames of the old size for up to two frames, and the
 * CAM block started during one of them left the picture rolled, or got no frames until a
 * restart. So the restart waits two frames plus a margin, at least READOUT_SETTLE_MS. */
#define READOUT_SETTLE_MS      300
#define READOUT_MARGIN_MS      50

static struct qcc74x_device_s *cam0;
static struct qcc74x_device_s *mjpeg;

static volatile uint32_t total_frame_count = 0;
static volatile bool     client_connected  = false;
static volatile camera_state_t s_state      = CAMERA_STATE_STARTING;

/* Given by the encoder interrupt for each finished frame while a client is connected. */
static SemaphoreHandle_t s_frame_ready;
static StaticSemaphore_t s_frame_ready_storage;
/* Set while a task picks, copies or drops listed frames, so the encoder interrupt leaves them. */
static volatile bool     s_frames_busy;

static uint8_t  jpg_head_buf[800] = { 0 };
static uint32_t jpg_head_len;
static struct qcc74x_mjpeg_config_s mjpeg_config;
static struct qcc74x_cam_config_s   cam_config;

static bool              s_pipeline_started = false;

/* Set from a framing change until the camera task restarts the pipeline at s_restart_at, so the
 * request can answer without waiting for the sensor. */
static bool              s_restart_pending = false;
static TickType_t        s_restart_at;
static TaskHandle_t      s_camera_task;

/* Guards the CAM block, the encoder and its pops against a restart. */
static SemaphoreHandle_t s_pipeline_lock;
static StaticSemaphore_t s_pipeline_lock_storage;

static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t dvp_buffer[1600 * 2 * ROW_NUM];
static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t mjpeg_buffer[JPEG_AREA_SIZE];

static void camera_start_mjpeg(struct qcc74x_mjpeg_config_s *config);
static void camera_restart_mjpeg(struct qcc74x_mjpeg_config_s *config);
static void camera_start_pipeline(void);

uint32_t camera_get_total_frames(void)
{
    return total_frame_count;
}

/* Caller holds s_pipeline_lock. */
static uint8_t camera_frames_waiting(void)
{
    return s_pipeline_started ? qcc74x_mjpeg_get_frame_count(mjpeg) : 0;
}

/* Keeps the newest frame and FRAMES_BEHIND_MAX older ones listed, so the list never fills. */
static void camera_drop_older_frames(void)
{
    for (int i = 0; i < RESTART_DRAIN_MAX_POPS && qcc74x_mjpeg_get_frame_count(mjpeg) > 1 + FRAMES_BEHIND_MAX;
         i++) {
        qcc74x_mjpeg_pop_one_frame(mjpeg);
    }
}

/* The encoder's frame list only gives the oldest waiting frame, and a pop only removes the oldest,
 * so frames are picked here, under the pipeline lock, at the moment the caller is ready. */
int32_t camera_take_frame(uint8_t *buf, uint32_t buf_size, uint32_t *len, uint32_t *frame_number,
                          uint32_t timeout_ms)
{
    uint8_t *pic;
    uint8_t  waiting;
    uint32_t total;
    int32_t  err = 0;

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    /* A nudge from before this check is for a frame that is listed now or already dropped. */
    xSemaphoreTake(s_frame_ready, 0);
    if (camera_frames_waiting() == 0) {
        xSemaphoreGive(s_pipeline_lock);
        if (xSemaphoreTake(s_frame_ready, pdMS_TO_TICKS(timeout_ms)) != pdTRUE) {
            return -EAGAIN;
        }
        xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    }
    s_frames_busy = true;

    /* Read together, so the frame number matches the frames counted as listed. */
    taskENTER_CRITICAL();
    waiting = camera_frames_waiting();
    total   = total_frame_count;
    taskEXIT_CRITICAL();

    if (waiting == 0) {
        err = -EAGAIN;
    } else {
        const uint8_t behind = waiting - 1 > FRAMES_BEHIND_MAX ? FRAMES_BEHIND_MAX : waiting - 1;
        for (uint8_t i = 0; i < waiting - 1 - behind; i++) {
            qcc74x_mjpeg_pop_one_frame(mjpeg);
        }

        *len          = qcc74x_mjpeg_get_frame_info(mjpeg, &pic);
        *frame_number = total - behind;
        if (*len == 0 || *len > buf_size) {
            err = -EMSGSIZE;
        } else {
            /* The encoder writes frames one after another and continues at the start of its buffer. */
            const uint32_t room  = (uint32_t)(mjpeg_buffer + sizeof(mjpeg_buffer) - pic);
            const uint32_t first = *len < room ? *len : room;
            memcpy(buf, pic, first);
            memcpy(buf + first, mjpeg_buffer, *len - first);
        }
        qcc74x_mjpeg_pop_one_frame(mjpeg);
    }
    s_frames_busy = false;
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

void camera_discard_pending_frames(void)
{
    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    s_frames_busy         = true;
    const uint8_t waiting = camera_frames_waiting();
    for (uint8_t i = 0; i < waiting; i++) {
        qcc74x_mjpeg_pop_one_frame(mjpeg);
    }
    s_frames_busy = false;
    xSemaphoreGive(s_pipeline_lock);
}

void camera_set_client_connected(bool connected)
{
    client_connected = connected;
}

camera_state_t camera_get_state(void)
{
    return s_state;
}

static void mjpeg_isr(int irq, void *arg)
{
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    uint32_t intstatus = qcc74x_mjpeg_get_intstatus(mjpeg);
    if (intstatus & MJPEG_INTSTS_ONE_FRAME) {
        qcc74x_mjpeg_int_clear(mjpeg, MJPEG_INTCLR_ONE_FRAME);
        total_frame_count++;

        if (client_connected) {
            if (!s_frames_busy) {
                camera_drop_older_frames();
            }
            xSemaphoreGiveFromISR(s_frame_ready, &xHigherPriorityTaskWoken);
        } else {
            qcc74x_mjpeg_pop_one_frame(mjpeg);
        }
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

/* Restarts the pipeline once the wait of a framing change has passed. */
static void camera_finish_restart(void)
{
    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    if (s_restart_pending) {
        /* No new framing change can move s_restart_at while one is pending. */
        const int32_t left = (int32_t)(s_restart_at - xTaskGetTickCount());
        if (left > 0) {
            xSemaphoreGive(s_pipeline_lock);
            vTaskDelay((TickType_t)left);
            xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
        }
        camera_start_pipeline();
        s_restart_pending = false;
    }
    xSemaphoreGive(s_pipeline_lock);
}

static void camera_task(void *pvParameters)
{
    struct image_sensor_config_s *sensor_config;


    printf("\r\nCamera task starting...\r\n");

    cam0 = qcc74x_device_get_by_name("cam0");

    sensor_config = camera_sensor_scan();
    if (sensor_config != NULL) {
        printf("[DEBUG] Sensor name: %s\r\n", sensor_config->name);
        printf("[DEBUG] Resolution: %dx%d\r\n", sensor_config->resolution_x, sensor_config->resolution_y);
        printf("[DEBUG] Pixel clock: %d Hz\r\n", sensor_config->pixel_clock);
        printf("[DEBUG] Output format: %d\r\n", sensor_config->output_format);
    } else {
        CONSOLE_ERROR(CAM, "Camera sensor not detected");
        s_state = CAMERA_STATE_ERROR;
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    memcpy(&cam_config, sensor_config, IMAGE_SENSOR_INFO_COPY_SIZE);
    cam_config.with_mjpeg     = true;
    cam_config.input_source   = CAM_INPUT_SOURCE_DVP;
    cam_config.output_format  = CAM_OUTPUT_FORMAT_AUTO;
    cam_config.output_bufaddr = (uint32_t)dvp_buffer;
    cam_config.output_bufsize = cam_config.resolution_x * 2 * ROW_NUM;

    printf("[DEBUG] DVP buffer size: %d bytes (for %dx%d, ROW_NUM=%d)\r\n",
           cam_config.output_bufsize, cam_config.resolution_x, cam_config.resolution_y, ROW_NUM);

    qcc74x_cam_init(cam0, &cam_config);
    printf("[DEBUG] Camera initialized\r\n");
    qcc74x_cam_start(cam0);
    printf("[DEBUG] Camera started\r\n");

    mjpeg = qcc74x_device_get_by_name("mjpeg");

    mjpeg_config.format         = MJPEG_FORMAT_YUV422_YUYV;
    mjpeg_config.quality        = DEFAULT_JPEG_QUALITY;
    mjpeg_config.rows           = ROW_NUM;
    mjpeg_config.resolution_x   = cam_config.resolution_x;
    mjpeg_config.resolution_y   = cam_config.resolution_y;
    mjpeg_config.input_bufaddr0 = (uint32_t)dvp_buffer;
    mjpeg_config.input_bufaddr1 = 0;
    mjpeg_config.output_bufaddr = (uint32_t)mjpeg_buffer;
    mjpeg_config.output_bufsize = sizeof(mjpeg_buffer);
    mjpeg_config.input_yy_table = NULL; /* use default table */
    mjpeg_config.input_uv_table = NULL; /* use default table */

    printf("[DEBUG] MJPEG config: %dx%d, quality=%d, format=%d\r\n",
           mjpeg_config.resolution_x, mjpeg_config.resolution_y, mjpeg_config.quality, mjpeg_config.format);
    CONSOLE_INFO(CAM, "Camera sensor %s, %ux%u, quality %u", sensor_config->name,
                 (unsigned)mjpeg_config.resolution_x, (unsigned)mjpeg_config.resolution_y,
                 (unsigned)mjpeg_config.quality);

    camera_start_mjpeg(&mjpeg_config);

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    s_pipeline_started = true;
    xSemaphoreGive(s_pipeline_lock);

    while (total_frame_count < CAM_FRAME_COUNT_USE) {
        printf("total frames captured: %d\r\n", total_frame_count);
        /* A framing change can come already, and no frames come until its restart. */
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(200));
        camera_finish_restart();
    }

    printf("Camera started, now capturing continuously...\r\n");
    s_state = CAMERA_STATE_CAPTURING;

    while (1) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        camera_finish_restart();
    }
}

static void camera_start_mjpeg(struct qcc74x_mjpeg_config_s *config)
{
    qcc74x_mjpeg_init(mjpeg, config);
    if (config->format == MJPEG_FORMAT_GRAY) {
        /* The SDK sets this at heights that aren't a multiple of 16; it shifts the gray picture. */
        uint32_t control = getreg32(mjpeg->reg_base + MJPEG_CONTROL_1_OFFSET);
        putreg32(control & ~MJPEG_REG_LAST_HF_HBLK_DMY, mjpeg->reg_base + MJPEG_CONTROL_1_OFFSET);
    }
    printf("[DEBUG] MJPEG initialized\r\n");

    jpg_head_len = jpeg_head_create(config->format == MJPEG_FORMAT_GRAY ? YUV_MODE_400 : YUV_MODE_422,
                                  config->quality,
                                  config->resolution_x, config->resolution_y,
                                  jpg_head_buf);
    printf("[DEBUG] JPEG header created, length=%d\r\n", jpg_head_len);
    qcc74x_mjpeg_fill_jpeg_header_tail(mjpeg, jpg_head_buf, jpg_head_len);

    qcc74x_mjpeg_tcint_mask(mjpeg, false);
    qcc74x_irq_attach(mjpeg->irq_num, mjpeg_isr, NULL);
    qcc74x_irq_enable(mjpeg->irq_num);
    printf("[DEBUG] MJPEG interrupts enabled\r\n");

    qcc74x_mjpeg_start(mjpeg);
    printf("[DEBUG] MJPEG started\r\n");
}

static void camera_restart_mjpeg(struct qcc74x_mjpeg_config_s *config)
{
    qcc74x_irq_disable(mjpeg->irq_num);
    qcc74x_mjpeg_stop(mjpeg);
    camera_start_mjpeg(config);
}

/* Caller holds s_pipeline_lock. */
static void camera_stop_pipeline(void)
{
    qcc74x_irq_disable(mjpeg->irq_num);
    qcc74x_mjpeg_stop(mjpeg);
    qcc74x_cam_stop(cam0);
    for (int i = 0; i < RESTART_DRAIN_MAX_POPS && qcc74x_mjpeg_get_frame_count(mjpeg) > 0; i++) {
        qcc74x_mjpeg_pop_one_frame(mjpeg);
    }
}

/* Caller holds s_pipeline_lock. */
static void camera_start_pipeline(void)
{
    qcc74x_cam_init(cam0, &cam_config);
    qcc74x_cam_start(cam0);
    camera_start_mjpeg(&mjpeg_config);
}

/* Caller holds s_pipeline_lock. */
static void camera_restart_pipeline(void)
{
    camera_stop_pipeline();
    camera_start_pipeline();
}

/* Caller holds s_pipeline_lock. */
static int32_t camera_restart_pending_error(void)
{
    if (s_restart_pending) {
        apiservice_error_detail("video restarting");
        return -EAGAIN;
    }
    return 0;
}

int32_t camera_check_not_restarting(void)
{
    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    const int32_t err = camera_restart_pending_error();
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

/* Caller holds s_pipeline_lock. Answers before the video runs again: everything that can fail is
 * done by then, and the camera task restarts the pipeline. */
static int32_t camera_apply_framing(const camera_framing_t *framing, const camera_orientation_t *orientation)
{
    uint16_t line_total;
    uint16_t line_width;
    uint16_t line_offset;
    uint16_t line_count;
    uint16_t frame_lines;
    uint32_t settle_ms = READOUT_SETTLE_MS;
    int32_t  err;

    if (!s_pipeline_started) {
        return camera_sensor_check_not_started();
    }
    err = camera_restart_pending_error();
    if (err != 0) {
        return err;
    }
    err = camera_sensor_check_framing(framing);
    if (err != 0) {
        return err;
    }

    const camera_rect_t *crop  = &framing->crop;
    const uint16_t       div_x = framing->skip.x * framing->binning.x * framing->scale.x;
    const uint16_t       div_y = framing->skip.y * framing->binning.y * framing->scale.y;

    /* The encoder takes blocks of 16x8 pixels. */
    if (crop->width % (16 * div_x) != 0 || crop->height % (8 * div_y) != 0) {
        apiservice_error_detail("crop size must be multiples of 16x8*skip*bin*scale");
        return -EINVAL;
    }

    if (camera_sensor_get_frame_lines(&frame_lines) == 0) {
        /* pixel_clock is the DVP clock, two clocks per pixel. */
        const uint32_t frame_ms = (uint32_t)frame_lines * (cam_config.resolution_x + cam_config.h_blank) /
                                  (cam_config.pixel_clock / 2 / 1000);
        if (2 * frame_ms + READOUT_MARGIN_MS > settle_ms) {
            settle_ms = 2 * frame_ms + READOUT_MARGIN_MS;
        }
    }

    camera_stop_pipeline();
    err = camera_sensor_set_framing(framing, orientation, &line_width, &line_offset, &line_count, &line_total);
    if (err == 0) {
        mjpeg_config.resolution_x = crop->width / div_x;
        mjpeg_config.resolution_y = crop->height / div_y;
        cam_config.resolution_x   = line_width;
        cam_config.resolution_y   = line_count;
        cam_config.h_blank        = line_total - line_width;
        cam_config.output_bufsize = mjpeg_config.resolution_x * (mjpeg_config.format == MJPEG_FORMAT_GRAY ? 1 : 2) *
                                    ROW_NUM;
        qcc74x_cam_crop_hsync(cam0, line_offset, line_offset + mjpeg_config.resolution_x);
        qcc74x_cam_crop_vsync(cam0, 0, mjpeg_config.resolution_y);
        s_restart_at      = xTaskGetTickCount() + pdMS_TO_TICKS(settle_ms);
        s_restart_pending = true;
        xTaskNotifyGive(s_camera_task);
    } else {
        camera_start_pipeline();
    }
    return err;
}

int32_t camera_set_framing(const camera_framing_t *framing)
{
    camera_orientation_t orientation;
    int32_t              err;

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    err = camera_sensor_get_orientation(&orientation);
    if (err == 0) {
        err = camera_apply_framing(framing, &orientation);
    }
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

int32_t camera_get_framing(camera_framing_t *framing)
{
    int32_t err;

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    err = camera_sensor_get_framing(framing);
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

/* NULL leaves that one as it is. */
static int32_t camera_set_orientation(const bool *mirror, const bool *flip)
{
    camera_framing_t     framing;
    camera_orientation_t orientation;
    int32_t              err;

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    err = camera_sensor_get_framing(&framing);
    if (err == 0) {
        err = camera_sensor_get_orientation(&orientation);
    }
    if (err == 0) {
        if (mirror != NULL) {
            orientation.mirror = *mirror;
        }
        if (flip != NULL) {
            orientation.flip = *flip;
        }
        err = camera_apply_framing(&framing, &orientation);
    }
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

int32_t camera_set_mirror(bool enable)
{
    return camera_set_orientation(&enable, NULL);
}

int32_t camera_get_mirror(bool *enable)
{
    camera_orientation_t orientation;

    if (enable == NULL) {
        return -EINVAL;
    }
    const int32_t err = camera_sensor_get_orientation(&orientation);
    if (err == 0) {
        *enable = orientation.mirror;
    }
    return err;
}

int32_t camera_set_flip(bool enable)
{
    return camera_set_orientation(NULL, &enable);
}

int32_t camera_get_flip(bool *enable)
{
    camera_orientation_t orientation;

    if (enable == NULL) {
        return -EINVAL;
    }
    const int32_t err = camera_sensor_get_orientation(&orientation);
    if (err == 0) {
        *enable = orientation.flip;
    }
    return err;
}

int32_t camera_set_color(bool enable)
{
    int32_t err = 0;

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    if (!s_pipeline_started) {
        err = camera_sensor_check_not_started();
    } else {
        err = camera_restart_pending_error();
    }
    if (err == 0 && enable != (mjpeg_config.format != MJPEG_FORMAT_GRAY)) {
        cam_config.output_format  = enable ? CAM_OUTPUT_FORMAT_AUTO : CAM_OUTPUT_FORMAT_GRAY;
        cam_config.output_bufsize = mjpeg_config.resolution_x * (enable ? 2 : 1) * ROW_NUM;
        mjpeg_config.format       = enable ? MJPEG_FORMAT_YUV422_YUYV : MJPEG_FORMAT_GRAY;
        camera_restart_pipeline();
    }
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

int32_t camera_get_color(bool *enable)
{
    int32_t err = 0;

    if (enable == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    if (!s_pipeline_started) {
        err = camera_sensor_check_not_started();
    } else {
        *enable = mjpeg_config.format != MJPEG_FORMAT_GRAY;
    }
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

int32_t camera_set_jpeg_quality(uint8_t quality)
{
    int32_t err = 0;

    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    if (!s_pipeline_started) {
        err = camera_sensor_check_not_started();
    } else if (quality < JPEG_QUALITY_MIN || quality > JPEG_QUALITY_MAX) {
        apiservice_error_detail("quality must be %u to %u", JPEG_QUALITY_MIN, JPEG_QUALITY_MAX);
        err = -EINVAL;
    } else {
        err = camera_restart_pending_error();
    }
    if (err == 0 && quality != mjpeg_config.quality) {
        mjpeg_config.quality = quality;
        camera_restart_mjpeg(&mjpeg_config);
    }
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

int32_t camera_get_jpeg_quality(uint8_t *quality)
{
    int32_t err = 0;

    if (quality == NULL) {
        return -EINVAL;
    }
    xSemaphoreTake(s_pipeline_lock, portMAX_DELAY);
    if (!s_pipeline_started) {
        err = camera_sensor_check_not_started();
    } else {
        *quality = mjpeg_config.quality;
    }
    xSemaphoreGive(s_pipeline_lock);
    return err;
}

int32_t camera_get_frames_encoded(uint32_t *count)
{
    if (count == NULL) {
        return -EINVAL;
    }
    *count = total_frame_count;
    return 0;
}

int32_t camera_init(void)
{
    /* Created first: other tasks take them even when the camera fails to start. */
    s_pipeline_lock = xSemaphoreCreateMutexStatic(&s_pipeline_lock_storage);
    if (s_pipeline_lock == NULL) {
        CONSOLE_ERROR(CAM, "Failed to create the pipeline lock");
        return -1;
    }

    s_frame_ready = xSemaphoreCreateBinaryStatic(&s_frame_ready_storage);
    if (s_frame_ready == NULL) {
        CONSOLE_ERROR(CAM, "Failed to create the frame signal");
        return -1;
    }

    if (camera_sensor_init() != 0) {
        return -1;
    }

    if (xTaskCreate(camera_task, "camera", 2048, NULL, TASK_PRIORITY_CAMERA, &s_camera_task) != pdPASS) {
        CONSOLE_ERROR(CAM, "Failed to create the camera task");
        return -1;
    }
    return 0;
}
