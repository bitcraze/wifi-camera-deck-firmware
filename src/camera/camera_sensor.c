#include "camera_sensor.h"
#include "qcc74x_i2c.h"
#include "image_sensor.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include <string.h>
#include <errno.h>
#include <stdio.h>

#include "apiservice.h"

#ifdef CONFIG_DISABLE_CONSOLE
#define printf(...) ((void)0)
#endif

#define SENSOR_TRANSFER_MSG_COUNT 2  /* register address, then data */
#define SENSOR_REG_ADDR_MAX_SIZE  2  /* bytes */
#define SENSOR_REG_DATA_SIZE      1  /* bytes; registers are 8 bits */

#define NT99141_REG_MODE_CONTROL_1 0x3201
#define NT99141_AE_EN              0x20
#define NT99141_AWB_EN             0x10

#define NT99141_REG_EXPOSURE_H     0x3012
#define NT99141_REG_EXPOSURE_L     0x3013
#define NT99141_REG_ACTIVATE       0x3060
#define NT99141_ACTIVATE_LOAD      0x01

#define NT99141_REG_X_START_H      0x3002
#define NT99141_REG_Y_START_H      0x3004
#define NT99141_REG_X_END_H        0x3006
#define NT99141_REG_Y_END_H        0x3008
#define NT99141_REG_LINE_TOTAL_H    0x300A
#define NT99141_REG_FRAME_LINES_H   0x300C
#define NT99141_REG_OUTPUT_X_H     0x300E
#define NT99141_REG_OUTPUT_Y_H     0x3010
#define NT99141_REG_READ_MODE_0    0x3022
#define NT99141_REG_READ_MODE_1    0x3023
/* The init table's 1x value. Every skip mode run on the deck uses 0x24 instead. */
#define NT99141_READ_MODE_0_1X     0x28
#define NT99141_READ_MODE_0_SKIP   0x24
#define NT99141_Y_ODD_INC_SHIFT    5
#define NT99141_X_ODD_INC_SHIFT    2
#define NT99141_ODD_INC_MASK       0x07

/* (0, 0) of the 1280x720 view is sensor column 4, row 4. */
#define NT99141_VIEW_X0            4
#define NT99141_VIEW_Y0            4
#define NT99141_VIEW_WIDTH         1280
#define NT99141_VIEW_HEIGHT        720
#define NT99141_SKIP_MAX           4
/* The init table's line total. Lines of 416 and 128 pixels sent with it carried two output rows
 * or none (640 and wider were fine), so narrower lines get the sent width plus this blanking. */
#define NT99141_LINE_TOTAL_DEFAULT 1660
/* Frames longer than this make a change that restarts the video wait longer than an API request
 * may take. */
#define NT99141_FRAME_MAX_MS       800
#define NT99141_LONG_LINE_MIN_X    640
#define NT99141_SHORT_LINE_BLANK   236
/* Lines shorter than this came out as a flat gray picture, so the sensor reads a wider window
 * and the caller drops the extra pixels. */
#define NT99141_LINE_MIN_X         256

#define NT99141_REG_WB_GAIN_R_H    0x3290
#define NT99141_REG_WB_GAIN_B_H    0x3296
#define NT99141_WB_GAIN_MAX        0x3FF

enum camera_sensor { SENSOR_UNKNOWN, SENSOR_NT99141, SENSOR_OV3660 };

static struct qcc74x_device_s *i2c0;
static struct image_sensor_config_s *s_sensor_config = NULL;
static enum camera_sensor s_sensor = SENSOR_UNKNOWN;

/* Columns the sensor reads left and right of the crop. */
static uint16_t s_pad_left;
static uint16_t s_pad_right;

/* Guards i2c0 and the sensor's registers. */
static SemaphoreHandle_t s_sensor_lock;
static StaticSemaphore_t s_sensor_lock_storage;

/* Register access goes straight to qcc74x_i2c_transfer() instead of the SDK's
 * image_sensor_write()/image_sensor_read(), because those discard the I2C
 * error code and a failed write would go unnoticed.
 *
 * One register transfer: the register address, then one data byte.
 * The caller holds s_sensor_lock for the whole change, not per transfer, so
 * a read-modify-write can't interleave with another. Can spin for up to
 * 200 ms on failure: do not call from an interrupt. */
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

static int32_t sensor_write_masked(uint16_t addr, uint8_t mask, uint8_t bits)
{
    uint8_t value;
    int32_t err;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(addr, &value);
    if (err == 0) {
        value = (value & ~mask) | bits;
        err = sensor_write_reg(addr, value);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

static int32_t sensor_write_latched(const struct image_sensor_command_s *regs, size_t count)
{
    int32_t err = 0;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < count && err == 0; i++) {
        err = sensor_write_reg(regs[i].address, regs[i].paramete);
    }
    if (err == 0) {
        err = sensor_write_reg(NT99141_REG_ACTIVATE, NT99141_ACTIVATE_LOAD);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

static int32_t sensor_read_masked(uint16_t addr, uint8_t mask, uint8_t *bits)
{
    uint8_t value;
    int32_t err;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(addr, &value);
    xSemaphoreGive(s_sensor_lock);
    if (err == 0) {
        *bits = value & mask;
    }
    return err;
}

/* High byte at addr, low byte at addr + 1, read under one lock. The high byte is
 * read again, so a value the sensor changes in between doesn't come out torn. */
static int32_t sensor_read_pair(uint16_t addr, uint16_t *value)
{
    uint8_t high;
    uint8_t low;
    uint8_t high_again;
    int32_t err;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    do {
        err = sensor_read_reg(addr, &high);
        if (err == 0) {
            err = sensor_read_reg(addr + 1, &low);
        }
        if (err == 0) {
            err = sensor_read_reg(addr, &high_again);
        }
    } while (err == 0 && high != high_again);
    xSemaphoreGive(s_sensor_lock);
    if (err == 0) {
        *value = (uint16_t)high << 8 | low;
    }
    return err;
}

void camera_sensor_init(void)
{
    s_sensor_lock = xSemaphoreCreateMutexStatic(&s_sensor_lock_storage);
    if (s_sensor_lock == NULL) {
        printf("Failed to create sensor lock!\r\n");
        while (1) {
        }
    }
}

struct image_sensor_config_s *camera_sensor_scan(void)
{
    struct image_sensor_config_s *config;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    i2c0 = qcc74x_device_get_by_name("i2c0");
    if (image_sensor_scan(i2c0, &config)) {
        s_sensor_config = config;
        if (strcmp(config->name, "NT99141") == 0) {
            s_sensor = SENSOR_NT99141;
        } else if (strcmp(config->name, "OV3660") == 0) {
            s_sensor = SENSOR_OV3660;
        }
    }
    xSemaphoreGive(s_sensor_lock);
    return s_sensor_config;
}

int32_t camera_sensor_set_auto_exposure(bool enable)
{
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return sensor_write_masked(NT99141_REG_MODE_CONTROL_1, NT99141_AE_EN, enable ? NT99141_AE_EN : 0);
}

int32_t camera_sensor_get_auto_exposure(bool *enable)
{
    uint8_t ae_en;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    err = sensor_read_masked(NT99141_REG_MODE_CONTROL_1, NT99141_AE_EN, &ae_en);
    if (err == 0) {
        *enable = ae_en != 0;
    }
    return err;
}

/* Pixels per line the sensor sends for this crop and skip. */
static uint16_t nt99141_sent_width(const camera_rect_t *crop, const camera_factor_t *skip)
{
    const uint16_t out_x = crop->width / skip->x;
    return out_x < NT99141_LINE_MIN_X ? NT99141_LINE_MIN_X : out_x;
}

/* Anti-flicker (0x32C7/C8) still assumes the default line total. */
static uint16_t nt99141_line_total(uint16_t sent_x)
{
    return sent_x < NT99141_LONG_LINE_MIN_X ? sent_x + NT99141_SHORT_LINE_BLANK : NT99141_LINE_TOTAL_DEFAULT;
}

static uint32_t nt99141_max_exposure(uint16_t line_total)
{
    /* pixel_clock is the DVP clock, two clocks per pixel. */
    return NT99141_FRAME_MAX_MS * (s_sensor_config->pixel_clock / 2 / 1000) / line_total;
}

int32_t camera_sensor_set_exposure(uint16_t rows)
{
    bool     auto_exposure;
    uint16_t line_total;
    int32_t  err;

    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    /* Checked under its own lock: auto exposure switched on before the write still overwrites the value. */
    err = camera_sensor_get_auto_exposure(&auto_exposure);
    if (err != 0) {
        return err;
    }
    if (auto_exposure) {
        return -EBUSY;
    }
    err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &line_total);
    if (err != 0) {
        return err;
    }
    const uint32_t max_rows = nt99141_max_exposure(line_total);
    if (rows > max_rows) {
        apiservice_error_detail("exposure max %lu rows (%u ms)", (unsigned long)max_rows, NT99141_FRAME_MAX_MS);
        return -EINVAL;
    }
    const struct image_sensor_command_s regs[] = {
        { NT99141_REG_EXPOSURE_H, rows >> 8 },
        { NT99141_REG_EXPOSURE_L, rows & 0xFF },
    };
    return sensor_write_latched(regs, sizeof(regs) / sizeof(regs[0]));
}

int32_t camera_sensor_get_exposure(uint16_t *rows)
{
    if (rows == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return sensor_read_pair(NT99141_REG_EXPOSURE_H, rows);
}

int32_t camera_sensor_set_auto_white_balance(bool enable)
{
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return sensor_write_masked(NT99141_REG_MODE_CONTROL_1, NT99141_AWB_EN, enable ? NT99141_AWB_EN : 0);
}

int32_t camera_sensor_get_auto_white_balance(bool *enable)
{
    uint8_t awb_en;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    err = sensor_read_masked(NT99141_REG_MODE_CONTROL_1, NT99141_AWB_EN, &awb_en);
    if (err == 0) {
        *enable = awb_en != 0;
    }
    return err;
}

static int32_t nt99141_set_wb_gain(uint16_t reg_h, uint16_t gain)
{
    bool auto_white_balance;
    int32_t err;

    if (gain > NT99141_WB_GAIN_MAX) {
        return -EINVAL;
    }
    /* Checked under its own lock: auto white balance switched on before the write still overwrites the value. */
    err = camera_sensor_get_auto_white_balance(&auto_white_balance);
    if (err != 0) {
        return err;
    }
    if (auto_white_balance) {
        return -EBUSY;
    }
    const struct image_sensor_command_s regs[] = {
        { reg_h, gain >> 8 },
        { reg_h + 1, gain & 0xFF },
    };
    return sensor_write_latched(regs, sizeof(regs) / sizeof(regs[0]));
}

static int32_t nt99141_get_wb_gain(uint16_t reg_h, uint16_t *gain)
{
    int32_t err = sensor_read_pair(reg_h, gain);

    if (err == 0) {
        *gain &= NT99141_WB_GAIN_MAX;
    }
    return err;
}

int32_t camera_sensor_set_red_gain(uint16_t gain)
{
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return nt99141_set_wb_gain(NT99141_REG_WB_GAIN_R_H, gain);
}

int32_t camera_sensor_get_red_gain(uint16_t *gain)
{
    if (gain == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return nt99141_get_wb_gain(NT99141_REG_WB_GAIN_R_H, gain);
}

int32_t camera_sensor_set_blue_gain(uint16_t gain)
{
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return nt99141_set_wb_gain(NT99141_REG_WB_GAIN_B_H, gain);
}

int32_t camera_sensor_get_blue_gain(uint16_t *gain)
{
    if (gain == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    return nt99141_get_wb_gain(NT99141_REG_WB_GAIN_B_H, gain);
}

int32_t camera_sensor_check_readout(const camera_rect_t *crop, const camera_factor_t *skip)
{
    bool     auto_exposure;
    uint16_t exposure;
    int32_t  err;

    if (crop == NULL || skip == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    if (skip->x < 1 || skip->x > NT99141_SKIP_MAX || skip->y < 1 || skip->y > NT99141_SKIP_MAX) {
        apiservice_error_detail("skip %ux%u: each must be 1 to %u", skip->x, skip->y, NT99141_SKIP_MAX);
        return -EINVAL;
    }
    if ((crop->x | crop->y | crop->width | crop->height) & 1) {
        apiservice_error_detail("crop x, y, width and height must be even");
        return -EINVAL;
    }
    if (crop->width == 0 || crop->height == 0 || crop->x + crop->width > NT99141_VIEW_WIDTH ||
        crop->y + crop->height > NT99141_VIEW_HEIGHT) {
        apiservice_error_detail("crop must lie within %ux%u", NT99141_VIEW_WIDTH, NT99141_VIEW_HEIGHT);
        return -EINVAL;
    }
    err = camera_sensor_get_auto_exposure(&auto_exposure);
    if (err == 0 && !auto_exposure) {
        err = camera_sensor_get_exposure(&exposure);
    }
    if (err != 0) {
        return err;
    }
    if (!auto_exposure) {
        const uint32_t max_rows = nt99141_max_exposure(nt99141_line_total(nt99141_sent_width(crop, skip)));
        if (exposure > max_rows) {
            apiservice_error_detail("exposure %u rows too long here, max %lu", exposure, (unsigned long)max_rows);
            return -EINVAL;
        }
    }
    return 0;
}

int32_t camera_sensor_set_readout(const camera_rect_t *crop, const camera_factor_t *skip, uint16_t *line_width,
                                  uint16_t *line_offset, uint16_t *line_total)
{
    int32_t err = camera_sensor_check_readout(crop, skip);
    if (err != 0) {
        return err;
    }
    if (line_width == NULL || line_offset == NULL || line_total == NULL) {
        return -EINVAL;
    }

    const uint16_t out_y    = crop->height / skip->y;
    const uint16_t sent_x   = nt99141_sent_width(crop, skip);
    const uint16_t window_x = sent_x * skip->x;
    /* A window that would pass the right edge moves left, in steps that keep the columns of
     * the crop and their colours where they were. */
    const uint16_t step     = 2 * skip->x;
    const uint16_t pad_left = crop->x + window_x > NT99141_VIEW_WIDTH
                                  ? (crop->x + window_x - NT99141_VIEW_WIDTH + step - 1) / step * step
                                  : 0;
    const uint16_t x_start  = NT99141_VIEW_X0 + crop->x - pad_left;
    const uint16_t x_end    = x_start + window_x - 1;
    /* The sensor sends its highest row first, so the top of the view is the last row. */
    const uint16_t y_start  = NT99141_VIEW_Y0 + NT99141_VIEW_HEIGHT - crop->y - crop->height;
    const uint16_t y_end    = y_start + crop->height - 1;
    /* Odd increments 1, 3, 5, 7 read every 1st to 4th row or column. */
    const uint8_t read_mode_1 = (2 * skip->y - 1) << NT99141_Y_ODD_INC_SHIFT |
                                (2 * skip->x - 1) << NT99141_X_ODD_INC_SHIFT;
    const uint8_t read_mode_0 = (skip->x == 1 && skip->y == 1) ? NT99141_READ_MODE_0_1X : NT99141_READ_MODE_0_SKIP;
    const uint16_t total    = nt99141_line_total(sent_x);

    const struct image_sensor_command_s regs[] = {
        { NT99141_REG_READ_MODE_0, read_mode_0 },
        { NT99141_REG_READ_MODE_1, read_mode_1 },
        { NT99141_REG_X_START_H, x_start >> 8 },     { NT99141_REG_X_START_H + 1, x_start & 0xFF },
        { NT99141_REG_Y_START_H, y_start >> 8 },     { NT99141_REG_Y_START_H + 1, y_start & 0xFF },
        { NT99141_REG_X_END_H, x_end >> 8 },         { NT99141_REG_X_END_H + 1, x_end & 0xFF },
        { NT99141_REG_Y_END_H, y_end >> 8 },         { NT99141_REG_Y_END_H + 1, y_end & 0xFF },
        { NT99141_REG_OUTPUT_X_H, sent_x >> 8 },     { NT99141_REG_OUTPUT_X_H + 1, sent_x & 0xFF },
        { NT99141_REG_OUTPUT_Y_H, out_y >> 8 },      { NT99141_REG_OUTPUT_Y_H + 1, out_y & 0xFF },
        { NT99141_REG_LINE_TOTAL_H, total >> 8 },    { NT99141_REG_LINE_TOTAL_H + 1, total & 0xFF },
    };
    err = sensor_write_latched(regs, sizeof(regs) / sizeof(regs[0]));
    if (err == 0) {
        s_pad_left   = pad_left;
        s_pad_right  = window_x - crop->width - pad_left;
        *line_width  = sent_x;
        *line_offset = pad_left / skip->x;
        *line_total  = total;
    }
    return err;
}

int32_t camera_sensor_get_readout(camera_rect_t *crop, camera_factor_t *skip)
{
    uint16_t x_start;
    uint16_t y_start;
    uint16_t x_end;
    uint16_t y_end;
    uint8_t  read_mode_1;
    int32_t  err;

    if (crop == NULL || skip == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    err = sensor_read_pair(NT99141_REG_X_START_H, &x_start);
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_Y_START_H, &y_start);
    }
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_X_END_H, &x_end);
    }
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_Y_END_H, &y_end);
    }
    if (err == 0) {
        err = sensor_read_masked(NT99141_REG_READ_MODE_1, 0xFF, &read_mode_1);
    }
    if (err != 0) {
        return err;
    }
    crop->x      = x_start - NT99141_VIEW_X0 + s_pad_left;
    crop->width  = x_end - x_start + 1 - s_pad_left - s_pad_right;
    crop->height = y_end - y_start + 1;
    crop->y      = NT99141_VIEW_Y0 + NT99141_VIEW_HEIGHT - y_start - crop->height;
    skip->x      = (((read_mode_1 >> NT99141_X_ODD_INC_SHIFT) & NT99141_ODD_INC_MASK) + 1) / 2;
    skip->y      = (((read_mode_1 >> NT99141_Y_ODD_INC_SHIFT) & NT99141_ODD_INC_MASK) + 1) / 2;
    return 0;
}

int32_t camera_sensor_get_frame_lines(uint16_t *lines)
{
    uint16_t frame_length;
    uint16_t exposure;
    int32_t  err;

    if (lines == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    err = sensor_read_pair(NT99141_REG_FRAME_LINES_H, &frame_length);
    if (err == 0) {
        err = camera_sensor_get_exposure(&exposure);
    }
    if (err == 0) {
        *lines = exposure > frame_length ? exposure : frame_length;
    }
    return err;
}
