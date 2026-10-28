#include "camera.h"
#include "app_config.h"
#include "qcc74x_mtimer.h"
#include "qcc74x_i2c.h"
#include "qcc74x_cam.h"
#include "qcc74x_mjpeg.h"
#include "image_sensor.h"
#include "jpeg_head.h"
#include "qcc74x_irq.h"
#include "FreeRTOS.h"
#include "task.h"
#include "queue.h"
#include "led.h"
#include <string.h>
#include <stdbool.h>
#include <errno.h>

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

/* The CAM block hands the MJPEG encoder ROW_NUM lines at a time, so the frame
 * height must be a whole number of those chunks: 720 / (8 * BLOCK_NUM) has to
 * be an integer, which allows BLOCK_NUM 1, 2, 3, 5, 6, 9, 10, 15, 18, 30, 45
 * or 90.
 *
 * BLOCK_NUM also sets how much slack the pipeline has. qcc74x_mjpeg_init()
 * writes rows / 8 as the encoder's input block count, so BLOCK_NUM is exactly
 * that number of buffers: at 1 there is no ping-pong at all and the CAM
 * overwrites lines the encoder is still reading. 1280x720 at 20 fps first ran
 * at 2 and the 640x360 mode at 40 fps needed 5. This mode runs 720 * 30 =
 * 21600 lines/s of 1280 pixels, 1.5x the line rate of either, so 5 is kept
 * as the largest tested value that divides 720 (720 = 18 * 40; dvp_buffer is
 * 1280 * 2 * 40 = 100 KB of PSRAM). If the encoder falls behind, 6, 9 or 10
 * are the next legal steps. */
#define BLOCK_NUM             5
#define ROW_NUM               (8 * BLOCK_NUM)
#define CAM_FRAME_COUNT_USE   5
/* 40 rather than 60: at 1280x720 and 30 fps, quality 60 frames (~58 KB) hit
 * the ~11 Mbit/s ceiling of the UDP send path and delivered fps fell to 22-25.
 * Quality 40 frames (~45 KB) stream at the full 30 fps. Measured on hardware. */
#define DEFAULT_MJPEG_QUALITY 40

#define SENSOR_TRANSFER_MSG_COUNT 2  /* register address, then data */
#define SENSOR_REG_ADDR_MAX_SIZE  2  /* bytes */
#define SENSOR_REG_DATA_SIZE      1  /* bytes; registers are 8 bits */

static struct qcc74x_device_s *i2c0;
static struct qcc74x_device_s *cam0;
static struct qcc74x_device_s *mjpeg;

/* Set in camera_task() once image_sensor_scan() has found the sensor; NULL until then. */
static struct image_sensor_config_s *s_sensor_config = NULL;

static volatile uint32_t total_frame_count = 0;
static volatile bool     client_connected  = false;

static QueueHandle_t frame_queue = NULL;

static uint8_t  jpg_head_buf[800] = { 0 };
static uint32_t jpg_head_len;
static struct qcc74x_mjpeg_config_s mjpeg_config;

static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t dvp_buffer[1600 * 2 * ROW_NUM];
static __attribute__((aligned(32))) ATTR_NOINIT_PSRAM_SECTION uint8_t mjpeg_buffer[MAX_JPEG_FRAME_SIZE * CAM_FRAME_COUNT_USE];

static void camera_start_mjpeg(struct qcc74x_mjpeg_config_s *config);
static void camera_restart_mjpeg(struct qcc74x_mjpeg_config_s *config);

/* Register access goes straight to qcc74x_i2c_transfer() instead of the SDK's
 * image_sensor_write()/image_sensor_read(), because those discard the I2C
 * error code and a failed write would go unnoticed.
 *
 * One register transfer: the register address, then one data byte.
 * Only call from the camera task: it is the only user of i2c0, so the bus
 * needs no lock. Can spin for up to 200 ms on failure: do not call from an
 * interrupt. */
static int32_t sensor_transfer(uint16_t addr, uint8_t *data, uint16_t data_flags)
{
    struct qcc74x_i2c_msg_s msgs[SENSOR_TRANSFER_MSG_COUNT];
    uint8_t addr_buf[SENSOR_REG_ADDR_MAX_SIZE];

    if (s_sensor_config == NULL) {
        return -ENODEV;
    }

    if (s_sensor_config->reg_size == 0 || s_sensor_config->reg_size > SENSOR_REG_ADDR_MAX_SIZE) {
        return -EINVAL;
    }

    if (s_sensor_config->reg_size == 1) {
        addr_buf[0] = addr & 0xFF;
    } else {
        addr_buf[0] = addr >> 8;
        addr_buf[1] = addr & 0xFF;
    }

    msgs[0].addr   = s_sensor_config->slave_addr;
    msgs[0].flags  = I2C_M_NOSTOP;
    msgs[0].buffer = addr_buf;
    msgs[0].length = s_sensor_config->reg_size;

    msgs[1].addr   = s_sensor_config->slave_addr;
    msgs[1].flags  = data_flags;
    msgs[1].buffer = data;
    msgs[1].length = SENSOR_REG_DATA_SIZE;

    return qcc74x_i2c_transfer(i2c0, msgs, SENSOR_TRANSFER_MSG_COUNT);
}

static int32_t sensor_write_reg(uint16_t addr, uint8_t value)
{
    return sensor_transfer(addr, &value, I2C_M_WRITE);
}

static int32_t sensor_read_reg(uint16_t addr, uint8_t *value)
{
    if (value == NULL) {
        return -EINVAL;
    }
    return sensor_transfer(addr, value, I2C_M_READ);
}

uint32_t camera_get_total_frames(void)
{
    return total_frame_count;
}

bool camera_receive_frame(frame_info_t *frame_info, uint32_t timeout_ms)
{
    return xQueueReceive(frame_queue, frame_info, pdMS_TO_TICKS(timeout_ms)) == pdTRUE;
}

void camera_discard_pending_frames(void)
{
    frame_info_t discard;
    while (xQueueReceive(frame_queue, &discard, 0) == pdTRUE) {
        camera_pop_frame();
    }
}

void camera_pop_frame(void)
{
    qcc74x_mjpeg_pop_one_frame(mjpeg);
}

void camera_set_client_connected(bool connected)
{
    client_connected = connected;
}

static void mjpeg_isr(int irq, void *arg)
{
    uint8_t *pic;
    uint32_t jpeg_len;
    BaseType_t xHigherPriorityTaskWoken = pdFALSE;

    uint32_t intstatus = qcc74x_mjpeg_get_intstatus(mjpeg);
    if (intstatus & MJPEG_INTSTS_ONE_FRAME) {
        qcc74x_mjpeg_int_clear(mjpeg, MJPEG_INTCLR_ONE_FRAME);

        jpeg_len = qcc74x_mjpeg_get_frame_info(mjpeg, &pic);
        total_frame_count++;

        if (client_connected && jpeg_len > 0 && jpeg_len <= MAX_JPEG_FRAME_SIZE && total_frame_count % 1 == 0) {
            frame_info_t info = { .data = pic, .len = jpeg_len, .frame_number = total_frame_count };
            if (xQueueSendFromISR(frame_queue, &info, &xHigherPriorityTaskWoken) == pdTRUE) {
                /* Consumer task will pop after copying the data */
                portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
                return;
            }
        }

        /* No client, queue full, or invalid frame - pop immediately */
        qcc74x_mjpeg_pop_one_frame(mjpeg);
        portYIELD_FROM_ISR(xHigherPriorityTaskWoken);
    }
}

static void camera_task(void *pvParameters)
{
    led_set_off(LED_SYS);
    struct qcc74x_cam_config_s    cam_config;
    struct image_sensor_config_s *sensor_config;


    printf("\r\nCamera task starting...\r\n");

    i2c0 = qcc74x_device_get_by_name("i2c0");
    cam0 = qcc74x_device_get_by_name("cam0");

    if (image_sensor_scan(i2c0, &sensor_config)) {
        s_sensor_config = sensor_config;
        printf("\r\nSensor name: %s\r\n", sensor_config->name);
        printf("[DEBUG] Resolution: %dx%d\r\n", sensor_config->resolution_x, sensor_config->resolution_y);
        printf("[DEBUG] Pixel clock: %d Hz\r\n", sensor_config->pixel_clock);
        printf("[DEBUG] Output format: %d\r\n", sensor_config->output_format);
    } else {
        printf("\r\nError! Can't identify sensor!\r\n");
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
    mjpeg_config.quality        = DEFAULT_MJPEG_QUALITY;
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

    camera_start_mjpeg(&mjpeg_config);

    while (total_frame_count < CAM_FRAME_COUNT_USE) {
        printf("total frames captured: %d\r\n", total_frame_count);
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    printf("Camera started, now capturing continuously...\r\n");
    led_set_on(LED_SYS);

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void camera_start_mjpeg(struct qcc74x_mjpeg_config_s *config)
{
    qcc74x_mjpeg_init(mjpeg, config);
    printf("[DEBUG] MJPEG initialized\r\n");

    jpg_head_len = jpeg_head_create(YUV_MODE_422, config->quality,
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

uint8_t camera_get_mjpeg_quality(void)
{
    return mjpeg_config.quality;
}

void camera_set_mjpeg_quality(uint8_t quality)
{
    if (quality < 1) {
        quality = 1;
    } else if (quality > 100) {
        quality = 100;
    }

    mjpeg_config.quality = quality;

    camera_restart_mjpeg(&mjpeg_config);
    printf("[CAM] MJPEG quality set to %d\r\n", quality);
}

void camera_init(void)
{
    static StaticQueue_t frame_queue_storage;
    static uint8_t       frame_queue_buffer[FRAME_QUEUE_SIZE * sizeof(frame_info_t)];

    frame_queue = xQueueCreateStatic(FRAME_QUEUE_SIZE, sizeof(frame_info_t),
                                     frame_queue_buffer, &frame_queue_storage);
    if (frame_queue == NULL) {
        printf("Failed to create frame queue!\r\n");
        while (1) {
        }
    }
    printf("[INIT] Frame queue created (size: %d frames)\r\n", FRAME_QUEUE_SIZE);
}

void camera_start(void)
{
    if (xTaskCreate(camera_task, "camera", 2048, NULL, TASK_PRIORITY_CAMERA, NULL) != pdPASS) {
        printf("Failed to create camera task!\r\n");
        while (1) {
        }
    }
}
