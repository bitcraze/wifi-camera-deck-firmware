#include "camera_sensor.h"
#include "qcc74x_i2c.h"
#include "image_sensor.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include <string.h>
#include <errno.h>
#include <stdio.h>

#include "apiservice.h"
#include "camera_scan_state.h"
#include "consoleservice.h"

#define SENSOR_TRANSFER_MSG_COUNT 2  /* register address, then data */
#define SENSOR_REG_ADDR_MAX_SIZE  2  /* bytes */
#define SENSOR_REG_DATA_SIZE      1  /* bytes; registers are 8 bits */

#define NT99141_REG_MODE_CONTROL_1 0x3201
#define NT99141_AE_EN              0x20
#define NT99141_AWB_EN             0x10
#define NT99141_SCALE_EN           0x40

#define NT99141_REG_EXPOSURE_H     0x3012
#define NT99141_REG_EXPOSURE_L     0x3013
#define NT99141_REG_GAIN_DIGITAL   0x301C
#define NT99141_GAIN_DIGITAL_MASK  0x03
#define NT99141_REG_GAIN_ANALOG    0x301D
#define NT99141_GAIN_ANALOG_MASK   0x7F
#define NT99141_GAIN_ANALOG_FINE   0x0F
#define NT99141_GAIN_ANALOG_MIN    17
#define NT99141_GAIN_ANALOG_MAX    256
#define NT99141_REG_ACTIVATE       0x3060
#define NT99141_ACTIVATE_LOAD      0x01

#define NT99141_REG_AE_ZONE_WEIGHTS 0x32B0
#define NT99141_AE_ZONE_WEIGHT_MAX  3
/* Each range is an upper brightness, then a lower one in the next register. */
#define NT99141_REG_AE_DETECT      0x32B8
#define NT99141_REG_AE_BRIGHTNESS  0x32BA
#define NT99141_REG_AE_CONTROL_0   0x32BB
#define NT99141_ANTI_FLICKER_EN    0x04
#define NT99141_ANTI_FLICKER_MIN   0x08
#define NT99141_AE_SPEED           0xF0
#define NT99141_AE_SPEED_SHIFT     4
#define NT99141_AE_SPEED_MAX       15
#define NT99141_REG_AE_TARGET      0x32BC
#define NT99141_REG_AE_CONVERGE    0x32BD
#define NT99141_AE_RANGE_MAX       127
#define NT99141_REG_AE_MAX_EXPOSURE 0x32C0
#define NT99141_AE_MAX_PERIODS_MIN  1
/* The sensor has every whole number of periods up to here, and only even ones above. */
#define NT99141_AE_MAX_PERIODS_MAX  32
#define NT99141_REG_AE_RESTART      0x32D0
/* The anti-flicker base has 10 bits: the top two bits of the first register, then the second. */
#define NT99141_REG_AE_CONTROL_1   0x32C7
#define NT99141_FLICKER_BASE_H     0xC0
#define NT99141_REG_FLICKER_BASE_L 0x32C8
#define NT99141_FLICKER_BASE_MAX   0x3FF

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
/* With both bits on the picture is upright, so a setting is the opposite of its bit. */
#define NT99141_MIRROR             0x02
#define NT99141_FLIP               0x01
#define NT99141_Y_ODD_INC_SHIFT    5
#define NT99141_X_ODD_INC_SHIFT    2
#define NT99141_ODD_INC_MASK       0x07
#define NT99141_X_BINNING          0x01

/* (0, 0) of the 1280x720 view is sensor column 4, row 4. */
#define NT99141_VIEW_X0            4
#define NT99141_VIEW_Y0            4
#define NT99141_VIEW_WIDTH         1280
#define NT99141_VIEW_HEIGHT        720
#define NT99141_SKIP_MAX           4
/* The init table's line total. Lines of 416 and 128 pixels sent with it carried two output rows
 * or none (640 and wider were fine), so narrower lines get the sent width plus this blanking. */
#define NT99141_LINE_TOTAL_DEFAULT 1660
/* A longer exposure stretches the frame so far that a change that restarts the video waits
 * longer than an API request may take. */
#define NT99141_EXPOSURE_MAX_US    800000U
/* The init table's empty rows after the picture. */
#define NT99141_FRAME_BLANK_ROWS   18
/* At 1 frame per second, a change that restarts the video waits longer than an API request may
 * take. */
#define NT99141_FRAME_RATE_MIN     2
#define NT99141_LONG_LINE_MIN_X    640
#define NT99141_SHORT_LINE_BLANK   236
/* Lines shorter than this came out as a flat gray picture, so the sensor reads a wider window
 * and the caller drops the extra pixels. */
#define NT99141_LINE_MIN_X         256
/* Binning with 4x scaling in x didn't always start at shorter lines (384 failed after a
 * 256-pixel line), so that mode always reads the full width. */
#define NT99141_LINE_BIN_SCALE_4   640

#define NT99141_REG_SCALE_OUT_X_H  0x32E0
#define NT99141_REG_SCALE_OUT_Y_H  0x32E2
/* Whole part of the factor minus one; the next register is the fraction. */
#define NT99141_REG_SCALE_FACTOR_X 0x32E4
#define NT99141_REG_SCALE_FACTOR_Y 0x32E6
#define NT99141_SCALE_FACTOR_MASK  0x1F
#define NT99141_SCALE_MAX          4

#define NT99141_REG_WB_GAIN_R_H    0x3290
#define NT99141_REG_WB_GAIN_B_H    0x3296
#define NT99141_WB_GAIN_MAX        0x3FF
#define NT99141_REG_AWB_SCENE_COLOR 0x3298
#define NT99141_REG_AWB_CONTROL_0  0x329B
#define NT99141_AWB_TOLERANCE      0xF0
#define NT99141_AWB_TOLERANCE_SHIFT 4
#define NT99141_REG_AWB_CONTROL_1  0x329C
#define NT99141_AWB_FINE_SPEED     0x07
#define NT99141_REG_AWB_SPEED      0x32A0
#define NT99141_REG_AWB_MAX_BRIGHTNESS 0x3257
#define NT99141_REG_AWB_MIN_BRIGHTNESS 0x3258
#define NT99141_AWB_MIN_BRIGHTNESS 0x1F

/* Nine 11-bit signed values, each as a high and a low register. */
#define NT99141_REG_COLOR_MATRIX   0x3302
#define NT99141_COLOR_MATRIX_HIGH  0x07
#define NT99141_COLOR_MATRIX_SIGN  0x400
#define NT99141_COLOR_MATRIX_MIN   (-1024)
#define NT99141_COLOR_MATRIX_MAX   1023
#define NT99141_REG_SATURATION     0x32F3

#define NT99141_REG_MODE_CONTROL_0 0x3200
#define NT99141_LENS_SHADING_EN    0x20
#define NT99141_NOISE_REDUCTION_EN 0x08
/* The top two bits of the sharpness, then the noise reduction strength. */
#define NT99141_REG_NOISE_SHARPNESS 0x3300
#define NT99141_SHARPNESS_H        0xC0
#define NT99141_SHARPNESS_H_SHIFT  6
#define NT99141_NOISE_STRENGTH     0x3F
#define NT99141_REG_SHARPNESS_L    0x3301
#define NT99141_SHARPNESS_MAX      0x3FF
#define NT99141_REG_GAMMA          0x3270
/* Four gains per color, the colors in the order the API uses. */
#define NT99141_REG_LENS_SHADING_GAINS 0x3210
#define NT99141_LENS_SHADING_GAIN_MAX  0x7F
#define NT99141_QUADRANT_COUNT     4
/* The vertical centers of the four colors, each a high and a low register. 180 is the middle of
 * the full view. */
#define NT99141_REG_LENS_SHADING_Y 0x3228
#define NT99141_LENS_SHADING_Y_FULL 180
#define NT99141_LENS_SHADING_Y_MAX 0x1FF

static struct qcc74x_device_s *i2c0;
static struct image_sensor_config_s *s_sensor_config = NULL;
static camera_scan_state_t s_scan_state;

/* Columns and rows the sensor reads left, right and below the crop. */
static uint16_t s_pad_left;
static uint16_t s_pad_right;
static uint16_t s_pad_bottom;

/* The manual exposure as it was last set. */
static uint32_t s_exposure_us;

/* The init table's anti-flicker base is for 50 Hz. */
static uint8_t s_mains_hz = 50;

/* The highest value, so no ceiling. */
static uint16_t s_max_frame_rate = UINT16_MAX;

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

int32_t camera_sensor_check_not_started(void)
{
    return camera_scan_state_check_not_started(&s_scan_state);
}

/* The settings are only done for the NT99141. */
static int32_t sensor_check_nt99141(void)
{
    return camera_scan_state_check_nt99141(&s_scan_state);
}

int32_t camera_sensor_init(void)
{
    camera_scan_state_init(&s_scan_state);
    s_sensor_lock = xSemaphoreCreateMutexStatic(&s_sensor_lock_storage);
    if (s_sensor_lock == NULL) {
        CONSOLE_ERROR(CAM, "Failed to create the sensor lock");
        return -1;
    }
    return 0;
}

struct image_sensor_config_s *camera_sensor_scan(void)
{
    struct image_sensor_config_s *config;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    i2c0 = qcc74x_device_get_by_name("i2c0");
    if (image_sensor_scan(i2c0, &config)) {
        s_sensor_config = config;
    }
    xSemaphoreGive(s_sensor_lock);
    camera_scan_state_set_done(&s_scan_state, s_sensor_config != NULL ? s_sensor_config->name : NULL,
                               s_sensor_config != NULL && strcmp(s_sensor_config->name, "NT99141") == 0);
    return s_sensor_config;
}

int32_t camera_sensor_set_auto_exposure(bool enable)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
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
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_MODE_CONTROL_1, NT99141_AE_EN, &ae_en);
    if (err == 0) {
        *enable = ae_en != 0;
    }
    return err;
}

/* Pixels per line before the scaler. The shortest line is rounded up so that it divides by the
 * scale factor into an even width. */
static uint16_t nt99141_line_in_width(const camera_framing_t *framing)
{
    const camera_factor_t *scale   = &framing->scale;
    const uint16_t         cols_in = framing->skip.x * framing->binning.x;
    const uint16_t         min_x   = framing->binning.x == 2 && scale->x == NT99141_SCALE_MAX
                                         ? NT99141_LINE_BIN_SCALE_4
                                         : (NT99141_LINE_MIN_X + 2 * scale->x - 1) / (2 * scale->x) * (2 * scale->x);
    return framing->crop.width / cols_in < min_x ? min_x : framing->crop.width / cols_in;
}

/* With skip N the sensor reads the first two of every 2N rows. If the window started at the crop,
 * the picture would sit N - 1 rows too early. To avoid that, the window starts N - 1 rows later,
 * rounded down to even because the start row must be even: 0 for skip 2, 2 for skip 3 and 4.
 * Columns work the same. */
static uint16_t nt99141_skip_shift(uint8_t skip)
{
    return (skip - 1) & ~1;
}

/* With the scaler on, each output pixel is taken from about one input pixel before its own block.
 * If the window started at the crop, the picture would sit (s + 1) / 2 input pixels too early, on
 * both axes. To reduce that, the window starts 2 pixels later, the most that fits at the edge of
 * the view. With binning only the rows move, as binning already reads a column past the window. */
static int16_t nt99141_scale_shift_x(bool scaling, bool binning, bool mirror)
{
    return scaling && !binning ? (mirror ? 2 : -2) : 0;
}

static int16_t nt99141_scale_shift_y(bool scaling, bool flip)
{
    return scaling ? (flip ? -2 : 2) : 0;
}

static uint16_t nt99141_line_total(uint16_t sent_x)
{
    return sent_x < NT99141_LONG_LINE_MIN_X ? sent_x + NT99141_SHORT_LINE_BLANK : NT99141_LINE_TOTAL_DEFAULT;
}

/* Pixels per second. pixel_clock is the DVP clock, two clocks per pixel. */
static uint32_t nt99141_pixel_rate(void)
{
    return s_sensor_config->pixel_clock / 2;
}

/* The exposure register counts rows of line_total pixels. By the datasheet the sensor exposes
 * for one row more than its value. Gives the nearest value the register can hold. */
static uint16_t nt99141_exposure_to_reg(uint32_t us, uint16_t line_total)
{
    const uint64_t row  = (uint64_t)line_total * 1000000;
    const uint64_t rows = ((uint64_t)us * nt99141_pixel_rate() + row / 2) / row;
    const uint64_t reg  = rows > 0 ? rows - 1 : 0;

    return reg > UINT16_MAX ? UINT16_MAX : reg;
}

static uint32_t nt99141_exposure_from_reg(uint16_t reg, uint16_t line_total)
{
    const uint32_t rate = nt99141_pixel_rate();

    return (((uint64_t)reg + 1) * line_total * 1000000 + rate / 2) / rate;
}

/* The register value that keeps a manual exposure's time when the line total changes. It is
 * counted from the time last set while the register still holds that, so that a time isn't
 * rounded a second time. */
static uint16_t nt99141_exposure_at_line_total(uint16_t reg, uint16_t line_total, uint16_t new_line_total)
{
    if (nt99141_exposure_to_reg(s_exposure_us, line_total) != reg) {
        s_exposure_us = nt99141_exposure_from_reg(reg, line_total);
    }
    return nt99141_exposure_to_reg(s_exposure_us, new_line_total);
}

/* Rows per frame for a ceiling on the frame rate, rounded up so that the rate stays under it.
 * Never fewer than the rows the sensor sends plus the empty ones, so a ceiling the framing can't
 * reach gives the shortest frame. */
static uint16_t nt99141_frame_lines(uint16_t max_frame_rate, uint16_t line_total, uint16_t sent_y)
{
    const uint32_t per_row = (uint32_t)max_frame_rate * line_total;
    const uint32_t rows    = (nt99141_pixel_rate() + per_row - 1) / per_row;
    const uint32_t min     = (uint32_t)sent_y + NT99141_FRAME_BLANK_ROWS;

    return rows < min ? min : rows > UINT16_MAX ? UINT16_MAX : rows;
}

/* The sensor takes the flicker period as a number of rows, so it depends on the line total. */
static int32_t nt99141_set_flicker_base(uint16_t line_total, uint8_t mains_hz)
{
    /* Lights flicker at twice the mains frequency. */
    const uint32_t divisor = 2U * mains_hz * line_total;
    const uint32_t rows    = (nt99141_pixel_rate() + divisor / 2) / divisor;
    const uint16_t base    = rows > NT99141_FLICKER_BASE_MAX ? NT99141_FLICKER_BASE_MAX : rows;
    uint8_t        control;
    int32_t        err;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_AE_CONTROL_1, &control);
    if (err == 0) {
        control = (control & ~NT99141_FLICKER_BASE_H) | ((base >> 2) & NT99141_FLICKER_BASE_H);
        err     = sensor_write_reg(NT99141_REG_AE_CONTROL_1, control);
    }
    if (err == 0) {
        err = sensor_write_reg(NT99141_REG_FLICKER_BASE_L, base & 0xFF);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

/* Checked under its own lock: auto exposure switched on before the write still overwrites the value. */
static int32_t nt99141_check_auto_exposure_off(void)
{
    bool    auto_exposure;
    int32_t err = camera_sensor_get_auto_exposure(&auto_exposure);

    if (err == 0 && auto_exposure) {
        apiservice_error_detail("auto exposure is on, turn it off first");
        err = -EPERM;
    }
    return err;
}

int32_t camera_sensor_set_exposure(uint32_t us)
{
    uint16_t line_total;
    int32_t  err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (us > NT99141_EXPOSURE_MAX_US) {
        apiservice_error_detail("exposure max %u us", NT99141_EXPOSURE_MAX_US);
        return -EINVAL;
    }
    err = nt99141_check_auto_exposure_off();
    if (err != 0) {
        return err;
    }
    err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &line_total);
    if (err != 0) {
        return err;
    }
    const uint16_t reg = nt99141_exposure_to_reg(us, line_total);
    const struct image_sensor_command_s regs[] = {
        { NT99141_REG_EXPOSURE_H, reg >> 8 },
        { NT99141_REG_EXPOSURE_L, reg & 0xFF },
    };
    err = sensor_write_latched(regs, sizeof(regs) / sizeof(regs[0]));
    if (err == 0) {
        s_exposure_us = us;
    }
    return err;
}

int32_t camera_sensor_get_exposure(uint32_t *us)
{
    uint16_t reg;
    uint16_t line_total;
    int32_t  err;

    if (us == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_pair(NT99141_REG_EXPOSURE_H, &reg);
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &line_total);
    }
    if (err == 0) {
        *us = nt99141_exposure_from_reg(reg, line_total);
    }
    return err;
}

/* In sixteenths. The low four bits give 17 to 32 sixteenths, and each of the three bits above
 * them doubles that. */
static uint16_t nt99141_analog_gain_from_reg(uint8_t reg)
{
    uint16_t gain = 17 + (reg & NT99141_GAIN_ANALOG_FINE);

    for (uint8_t bit = 0x10; bit <= 0x40; bit <<= 1) {
        if (reg & bit) {
            gain *= 2;
        }
    }
    return gain;
}

/* The register value of the nearest gain the sensor has. */
static uint8_t nt99141_analog_gain_to_reg(uint16_t gain)
{
    uint8_t  best_reg = 0;
    uint16_t best_off = UINT16_MAX;

    for (uint8_t doublings = 0; doublings <= 3; doublings++) {
        const uint16_t step = 1U << doublings;
        const uint16_t fine = (gain + step / 2) / step;
        const uint8_t  reg  = (uint8_t)((step - 1) << 4) | (fine < 17 ? 0 : fine > 32 ? 15 : fine - 17);
        const uint16_t got  = nt99141_analog_gain_from_reg(reg);
        const uint16_t off  = got > gain ? got - gain : gain - got;

        if (off < best_off) {
            best_reg = reg;
            best_off = off;
        }
    }
    return best_reg;
}

int32_t camera_sensor_set_gain_analog(uint16_t gain)
{
    int32_t err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (gain < NT99141_GAIN_ANALOG_MIN || gain > NT99141_GAIN_ANALOG_MAX) {
        apiservice_error_detail("analog gain must be %u to %u", NT99141_GAIN_ANALOG_MIN, NT99141_GAIN_ANALOG_MAX);
        return -EINVAL;
    }
    err = nt99141_check_auto_exposure_off();
    if (err != 0) {
        return err;
    }
    return sensor_write_masked(NT99141_REG_GAIN_ANALOG, NT99141_GAIN_ANALOG_MASK, nt99141_analog_gain_to_reg(gain));
}

int32_t camera_sensor_get_gain_analog(uint16_t *gain)
{
    uint8_t reg;
    int32_t err;

    if (gain == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_GAIN_ANALOG, NT99141_GAIN_ANALOG_MASK, &reg);
    if (err == 0) {
        *gain = nt99141_analog_gain_from_reg(reg);
    }
    return err;
}

int32_t camera_sensor_set_gain_digital(uint8_t gain)
{
    int32_t err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (gain != 1 && gain != 2 && gain != 4) {
        apiservice_error_detail("digital gain must be 1, 2 or 4");
        return -EINVAL;
    }
    err = nt99141_check_auto_exposure_off();
    if (err != 0) {
        return err;
    }
    /* Each of the two bits doubles the gain. */
    return sensor_write_masked(NT99141_REG_GAIN_DIGITAL, NT99141_GAIN_DIGITAL_MASK, gain - 1);
}

int32_t camera_sensor_get_gain_digital(uint8_t *gain)
{
    uint8_t reg;
    int32_t err;

    if (gain == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_GAIN_DIGITAL, NT99141_GAIN_DIGITAL_MASK, &reg);
    if (err == 0) {
        *gain = ((reg >> 1) + 1) * ((reg & 1) + 1);
    }
    return err;
}

/* The sensor holds a range as the brightness above and below the target where it ends. A range
 * of at most 127 is cut off at 0 or at 255 on one side at most, so the wider side is the range
 * that was set. The caller holds s_sensor_lock. */
static int32_t nt99141_read_ae_range(uint16_t addr, uint8_t target, uint8_t *range)
{
    uint8_t upper;
    uint8_t lower;
    int32_t err = sensor_read_reg(addr, &upper);

    if (err == 0) {
        err = sensor_read_reg(addr + 1, &lower);
    }
    if (err == 0) {
        const uint8_t above = upper > target ? upper - target : 0;
        const uint8_t below = target > lower ? target - lower : 0;

        *range = above > below ? above : below;
    }
    return err;
}

/* The caller holds s_sensor_lock. */
static int32_t nt99141_write_ae_range(uint16_t addr, uint8_t target, uint8_t range)
{
    int32_t err = sensor_write_reg(addr, range > UINT8_MAX - target ? UINT8_MAX : target + range);

    if (err == 0) {
        err = sensor_write_reg(addr + 1, range > target ? 0 : target - range);
    }
    return err;
}

/* Both ranges move with the target: the sensor only brings the brightness to a new target when
 * the ranges lie around it. */
int32_t camera_sensor_set_auto_exposure_target(uint8_t target)
{
    uint8_t old_target;
    uint8_t detect;
    uint8_t converge;
    int32_t err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_AE_TARGET, &old_target);
    if (err == 0) {
        err = nt99141_read_ae_range(NT99141_REG_AE_DETECT, old_target, &detect);
    }
    if (err == 0) {
        err = nt99141_read_ae_range(NT99141_REG_AE_CONVERGE, old_target, &converge);
    }
    if (err == 0) {
        err = sensor_write_reg(NT99141_REG_AE_TARGET, target);
    }
    if (err == 0) {
        err = nt99141_write_ae_range(NT99141_REG_AE_DETECT, target, detect);
    }
    if (err == 0) {
        err = nt99141_write_ae_range(NT99141_REG_AE_CONVERGE, target, converge);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_get_auto_exposure_target(uint8_t *target)
{
    if (target == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return sensor_read_masked(NT99141_REG_AE_TARGET, 0xFF, target);
}

static int32_t nt99141_set_ae_range(uint16_t addr, uint8_t range)
{
    uint8_t target;
    int32_t err;

    if (range > NT99141_AE_RANGE_MAX) {
        apiservice_error_detail("range max %u", NT99141_AE_RANGE_MAX);
        return -EINVAL;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_AE_TARGET, &target);
    if (err == 0) {
        err = nt99141_write_ae_range(addr, target, range);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

static int32_t nt99141_get_ae_range(uint16_t addr, uint8_t *range)
{
    uint8_t target;
    int32_t err;

    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_AE_TARGET, &target);
    if (err == 0) {
        err = nt99141_read_ae_range(addr, target, range);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_set_auto_exposure_detect_range(uint8_t range)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_set_ae_range(NT99141_REG_AE_DETECT, range);
}

int32_t camera_sensor_get_auto_exposure_detect_range(uint8_t *range)
{
    if (range == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_get_ae_range(NT99141_REG_AE_DETECT, range);
}

int32_t camera_sensor_set_auto_exposure_converge_range(uint8_t range)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_set_ae_range(NT99141_REG_AE_CONVERGE, range);
}

int32_t camera_sensor_get_auto_exposure_converge_range(uint8_t *range)
{
    if (range == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_get_ae_range(NT99141_REG_AE_CONVERGE, range);
}

int32_t camera_sensor_set_auto_exposure_speed(uint8_t speed)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (speed > NT99141_AE_SPEED_MAX) {
        apiservice_error_detail("speed max %u", NT99141_AE_SPEED_MAX);
        return -EINVAL;
    }
    return sensor_write_masked(NT99141_REG_AE_CONTROL_0, NT99141_AE_SPEED, speed << NT99141_AE_SPEED_SHIFT);
}

int32_t camera_sensor_get_auto_exposure_speed(uint8_t *speed)
{
    int32_t err;

    if (speed == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_AE_CONTROL_0, NT99141_AE_SPEED, speed);
    if (err == 0) {
        *speed >>= NT99141_AE_SPEED_SHIFT;
    }
    return err;
}

int32_t camera_sensor_set_auto_exposure_zone_weights(const uint8_t *weights)
{
    uint8_t regs[CAMERA_SENSOR_ZONE_COUNT / 4] = { 0 };
    bool    any                                = false;
    int32_t err                                = 0;

    if (weights == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    for (size_t zone = 0; zone < CAMERA_SENSOR_ZONE_COUNT; zone++) {
        if (weights[zone] > NT99141_AE_ZONE_WEIGHT_MAX) {
            apiservice_error_detail("zone weight max %u", NT99141_AE_ZONE_WEIGHT_MAX);
            return -EINVAL;
        }
        /* Four zones per register, the first in the top two bits. */
        regs[zone / 4] |= weights[zone] << (6 - 2 * (zone % 4));
        any = any || weights[zone] != 0;
    }
    /* With every weight at 0 the sensor measures the highest brightness there is. */
    if (!any) {
        apiservice_error_detail("at least one zone needs a weight above 0");
        return -EINVAL;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < sizeof(regs) && err == 0; i++) {
        err = sensor_write_reg(NT99141_REG_AE_ZONE_WEIGHTS + i, regs[i]);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_get_auto_exposure_zone_weights(uint8_t *weights)
{
    uint8_t regs[CAMERA_SENSOR_ZONE_COUNT / 4];
    int32_t err = 0;

    if (weights == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < sizeof(regs) && err == 0; i++) {
        err = sensor_read_reg(NT99141_REG_AE_ZONE_WEIGHTS + i, &regs[i]);
    }
    xSemaphoreGive(s_sensor_lock);
    for (size_t zone = 0; zone < CAMERA_SENSOR_ZONE_COUNT && err == 0; zone++) {
        weights[zone] = (regs[zone / 4] >> (6 - 2 * (zone % 4))) & NT99141_AE_ZONE_WEIGHT_MAX;
    }
    return err;
}

/* The sensor counts the longest exposure in sixteenths of a flicker period: the top four bits of
 * the register double it, from one period at 4, and the low four bits add sixteenths. */
static uint8_t nt99141_max_periods_to_reg(uint8_t periods)
{
    uint8_t doublings = 0;

    while (periods >> (doublings + 1) != 0) {
        doublings++;
    }
    return (uint8_t)((doublings + 4) << 4) | (((uint16_t)periods << 4 >> doublings) - 16);
}

static uint8_t nt99141_max_periods_from_reg(uint8_t reg)
{
    const uint8_t  doublings  = reg >> 4;
    const uint32_t sixteenths = 16 + (reg & 0x0F);
    const uint32_t periods    = (doublings >= 4 ? sixteenths << (doublings - 4) : sixteenths >> (4 - doublings)) / 16;

    return periods > UINT8_MAX ? UINT8_MAX : periods;
}

int32_t camera_sensor_set_auto_exposure_max_periods(uint8_t periods)
{
    int32_t err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (periods < NT99141_AE_MAX_PERIODS_MIN || periods > NT99141_AE_MAX_PERIODS_MAX) {
        apiservice_error_detail("max periods must be %u to %u", NT99141_AE_MAX_PERIODS_MIN,
                                NT99141_AE_MAX_PERIODS_MAX);
        return -EINVAL;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_write_reg(NT99141_REG_AE_MAX_EXPOSURE, nt99141_max_periods_to_reg(periods));
    if (err == 0) {
        /* Without a restart, auto exposure only takes up the new limit the next time it adjusts. */
        err = sensor_write_reg(NT99141_REG_AE_RESTART, 1);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_get_auto_exposure_max_periods(uint8_t *periods)
{
    uint8_t reg;
    int32_t err;

    if (periods == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_AE_MAX_EXPOSURE, 0xFF, &reg);
    if (err == 0) {
        *periods = nt99141_max_periods_from_reg(reg);
    }
    return err;
}

int32_t camera_sensor_get_auto_exposure_brightness(uint8_t *brightness)
{
    if (brightness == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return sensor_read_masked(NT99141_REG_AE_BRIGHTNESS, 0xFF, brightness);
}

int32_t camera_sensor_set_anti_flicker(bool enable)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return sensor_write_masked(NT99141_REG_AE_CONTROL_0, NT99141_ANTI_FLICKER_EN,
                               enable ? NT99141_ANTI_FLICKER_EN : 0);
}

int32_t camera_sensor_get_anti_flicker(bool *enable)
{
    uint8_t anti_flicker_en;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_AE_CONTROL_0, NT99141_ANTI_FLICKER_EN, &anti_flicker_en);
    if (err == 0) {
        *enable = anti_flicker_en != 0;
    }
    return err;
}

int32_t camera_sensor_set_mains_frequency(uint8_t hz)
{
    uint16_t line_total;
    int32_t  err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (hz != 50 && hz != 60) {
        apiservice_error_detail("mains frequency must be 50 or 60");
        return -EINVAL;
    }
    err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &line_total);
    if (err == 0) {
        err = nt99141_set_flicker_base(line_total, hz);
    }
    if (err == 0) {
        s_mains_hz = hz;
    }
    return err;
}

int32_t camera_sensor_get_mains_frequency(uint8_t *hz)
{
    if (hz == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    *hz = s_mains_hz;
    return 0;
}

int32_t camera_sensor_set_anti_flicker_force_min(bool enable)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return sensor_write_masked(NT99141_REG_AE_CONTROL_0, NT99141_ANTI_FLICKER_MIN,
                               enable ? NT99141_ANTI_FLICKER_MIN : 0);
}

int32_t camera_sensor_get_anti_flicker_force_min(bool *enable)
{
    uint8_t force_min;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(NT99141_REG_AE_CONTROL_0, NT99141_ANTI_FLICKER_MIN, &force_min);
    if (err == 0) {
        *enable = force_min != 0;
    }
    return err;
}

int32_t camera_sensor_set_auto_white_balance(bool enable)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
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
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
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
        apiservice_error_detail("gain max %u", NT99141_WB_GAIN_MAX);
        return -EINVAL;
    }
    /* Checked under its own lock: auto white balance switched on before the write still overwrites the value. */
    err = camera_sensor_get_auto_white_balance(&auto_white_balance);
    if (err != 0) {
        return err;
    }
    if (auto_white_balance) {
        apiservice_error_detail("auto white balance is on, turn it off first");
        return -EPERM;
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

int32_t camera_sensor_set_white_balance_red_gain(uint16_t gain)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_set_wb_gain(NT99141_REG_WB_GAIN_R_H, gain);
}

int32_t camera_sensor_get_white_balance_red_gain(uint16_t *gain)
{
    if (gain == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_get_wb_gain(NT99141_REG_WB_GAIN_R_H, gain);
}

int32_t camera_sensor_set_white_balance_blue_gain(uint16_t gain)
{
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_set_wb_gain(NT99141_REG_WB_GAIN_B_H, gain);
}

int32_t camera_sensor_get_white_balance_blue_gain(uint16_t *gain)
{
    if (gain == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    return nt99141_get_wb_gain(NT99141_REG_WB_GAIN_B_H, gain);
}

/* A setting in the bits of mask, which start at bit shift. */
static int32_t nt99141_set_field(uint16_t addr, uint8_t mask, unsigned shift, uint8_t value, const char *name)
{
    const int32_t err = sensor_check_nt99141();

    if (err != 0) {
        return err;
    }
    if (value > mask >> shift) {
        apiservice_error_detail("%s max %u", name, (unsigned)(mask >> shift));
        return -EINVAL;
    }
    return sensor_write_masked(addr, mask, value << shift);
}

static int32_t nt99141_get_field(uint16_t addr, uint8_t mask, unsigned shift, uint8_t *value)
{
    int32_t err;

    if (value == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_masked(addr, mask, value);
    if (err == 0) {
        *value >>= shift;
    }
    return err;
}

int32_t camera_sensor_set_auto_white_balance_speed(uint8_t speed)
{
    return nt99141_set_field(NT99141_REG_AWB_SPEED, 0xFF, 0, speed, "speed");
}

int32_t camera_sensor_get_auto_white_balance_speed(uint8_t *speed)
{
    return nt99141_get_field(NT99141_REG_AWB_SPEED, 0xFF, 0, speed);
}

int32_t camera_sensor_set_auto_white_balance_fine_speed(uint8_t speed)
{
    return nt99141_set_field(NT99141_REG_AWB_CONTROL_1, NT99141_AWB_FINE_SPEED, 0, speed, "fine speed");
}

int32_t camera_sensor_get_auto_white_balance_fine_speed(uint8_t *speed)
{
    return nt99141_get_field(NT99141_REG_AWB_CONTROL_1, NT99141_AWB_FINE_SPEED, 0, speed);
}

int32_t camera_sensor_set_auto_white_balance_tolerance(uint8_t tolerance)
{
    return nt99141_set_field(NT99141_REG_AWB_CONTROL_0, NT99141_AWB_TOLERANCE, NT99141_AWB_TOLERANCE_SHIFT,
                             tolerance, "tolerance");
}

int32_t camera_sensor_get_auto_white_balance_tolerance(uint8_t *tolerance)
{
    return nt99141_get_field(NT99141_REG_AWB_CONTROL_0, NT99141_AWB_TOLERANCE, NT99141_AWB_TOLERANCE_SHIFT,
                             tolerance);
}

int32_t camera_sensor_set_auto_white_balance_min_brightness(uint8_t brightness)
{
    return nt99141_set_field(NT99141_REG_AWB_MIN_BRIGHTNESS, NT99141_AWB_MIN_BRIGHTNESS, 0, brightness,
                             "min brightness");
}

int32_t camera_sensor_get_auto_white_balance_min_brightness(uint8_t *brightness)
{
    return nt99141_get_field(NT99141_REG_AWB_MIN_BRIGHTNESS, NT99141_AWB_MIN_BRIGHTNESS, 0, brightness);
}

int32_t camera_sensor_set_auto_white_balance_max_brightness(uint8_t brightness)
{
    return nt99141_set_field(NT99141_REG_AWB_MAX_BRIGHTNESS, 0xFF, 0, brightness, "max brightness");
}

int32_t camera_sensor_get_auto_white_balance_max_brightness(uint8_t *brightness)
{
    return nt99141_get_field(NT99141_REG_AWB_MAX_BRIGHTNESS, 0xFF, 0, brightness);
}

int32_t camera_sensor_get_auto_white_balance_scene_color(uint8_t *rgb)
{
    int32_t err;

    if (rgb == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < CAMERA_SENSOR_COLOR_COUNT && err == 0; i++) {
        err = sensor_read_reg(NT99141_REG_AWB_SCENE_COLOR + i, &rgb[i]);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_set_color_matrix(const int16_t *matrix)
{
    int32_t err;

    if (matrix == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    for (size_t i = 0; i < CAMERA_SENSOR_COLOR_MATRIX_COUNT; i++) {
        if (matrix[i] < NT99141_COLOR_MATRIX_MIN || matrix[i] > NT99141_COLOR_MATRIX_MAX) {
            apiservice_error_detail("matrix values must be %d to %d", NT99141_COLOR_MATRIX_MIN,
                                    NT99141_COLOR_MATRIX_MAX);
            return -EINVAL;
        }
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < CAMERA_SENSOR_COLOR_MATRIX_COUNT && err == 0; i++) {
        const uint16_t value = (uint16_t)matrix[i];

        err = sensor_write_reg(NT99141_REG_COLOR_MATRIX + 2 * i, (value >> 8) & NT99141_COLOR_MATRIX_HIGH);
        if (err == 0) {
            err = sensor_write_reg(NT99141_REG_COLOR_MATRIX + 2 * i + 1, value & 0xFF);
        }
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_get_color_matrix(int16_t *matrix)
{
    uint8_t high;
    uint8_t low;
    int32_t err;

    if (matrix == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < CAMERA_SENSOR_COLOR_MATRIX_COUNT && err == 0; i++) {
        err = sensor_read_reg(NT99141_REG_COLOR_MATRIX + 2 * i, &high);
        if (err == 0) {
            err = sensor_read_reg(NT99141_REG_COLOR_MATRIX + 2 * i + 1, &low);
        }
        if (err == 0) {
            const int16_t value = (int16_t)((high & NT99141_COLOR_MATRIX_HIGH) << 8 | low);

            matrix[i] = value & NT99141_COLOR_MATRIX_SIGN ? value - 2 * NT99141_COLOR_MATRIX_SIGN : value;
        }
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_set_saturation(uint8_t saturation)
{
    return nt99141_set_field(NT99141_REG_SATURATION, 0xFF, 0, saturation, "saturation");
}

int32_t camera_sensor_get_saturation(uint8_t *saturation)
{
    return nt99141_get_field(NT99141_REG_SATURATION, 0xFF, 0, saturation);
}

int32_t camera_sensor_set_sharpness(uint16_t sharpness)
{
    uint8_t high;
    int32_t err = sensor_check_nt99141();

    if (err != 0) {
        return err;
    }
    if (sharpness > NT99141_SHARPNESS_MAX) {
        apiservice_error_detail("sharpness max %u", NT99141_SHARPNESS_MAX);
        return -EINVAL;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_NOISE_SHARPNESS, &high);
    if (err == 0) {
        high = (high & ~NT99141_SHARPNESS_H) | (sharpness >> 8) << NT99141_SHARPNESS_H_SHIFT;
        err  = sensor_write_reg(NT99141_REG_NOISE_SHARPNESS, high);
    }
    if (err == 0) {
        err = sensor_write_reg(NT99141_REG_SHARPNESS_L, sharpness & 0xFF);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_get_sharpness(uint16_t *sharpness)
{
    uint8_t high;
    uint8_t low;
    int32_t err;

    if (sharpness == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_NOISE_SHARPNESS, &high);
    if (err == 0) {
        err = sensor_read_reg(NT99141_REG_SHARPNESS_L, &low);
    }
    xSemaphoreGive(s_sensor_lock);
    if (err == 0) {
        *sharpness = (uint16_t)((high & NT99141_SHARPNESS_H) >> NT99141_SHARPNESS_H_SHIFT) << 8 | low;
    }
    return err;
}

int32_t camera_sensor_set_noise_reduction(bool enable)
{
    const int32_t err = sensor_check_nt99141();

    if (err != 0) {
        return err;
    }
    return sensor_write_masked(NT99141_REG_MODE_CONTROL_1, NT99141_NOISE_REDUCTION_EN,
                               enable ? NT99141_NOISE_REDUCTION_EN : 0);
}

int32_t camera_sensor_get_noise_reduction(bool *enable)
{
    uint8_t bits;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    err = nt99141_get_field(NT99141_REG_MODE_CONTROL_1, NT99141_NOISE_REDUCTION_EN, 0, &bits);
    if (err == 0) {
        *enable = bits != 0;
    }
    return err;
}

int32_t camera_sensor_set_noise_reduction_strength(uint8_t strength)
{
    return nt99141_set_field(NT99141_REG_NOISE_SHARPNESS, NT99141_NOISE_STRENGTH, 0, strength, "strength");
}

int32_t camera_sensor_get_noise_reduction_strength(uint8_t *strength)
{
    return nt99141_get_field(NT99141_REG_NOISE_SHARPNESS, NT99141_NOISE_STRENGTH, 0, strength);
}

int32_t camera_sensor_set_gamma(const uint8_t *curve)
{
    struct image_sensor_command_s regs[CAMERA_SENSOR_GAMMA_COUNT];
    int32_t                       err;

    if (curve == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    for (size_t i = 0; i < CAMERA_SENSOR_GAMMA_COUNT; i++) {
        regs[i].address  = NT99141_REG_GAMMA + i;
        regs[i].paramete = curve[i];
    }
    return sensor_write_latched(regs, CAMERA_SENSOR_GAMMA_COUNT);
}

int32_t camera_sensor_get_gamma(uint8_t *curve)
{
    int32_t err;

    if (curve == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < CAMERA_SENSOR_GAMMA_COUNT && err == 0; i++) {
        err = sensor_read_reg(NT99141_REG_GAMMA + i, &curve[i]);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_set_lens_shading(bool enable)
{
    const int32_t err = sensor_check_nt99141();

    if (err != 0) {
        return err;
    }
    return sensor_write_masked(NT99141_REG_MODE_CONTROL_0, NT99141_LENS_SHADING_EN,
                               enable ? NT99141_LENS_SHADING_EN : 0);
}

int32_t camera_sensor_get_lens_shading(bool *enable)
{
    uint8_t bits;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    err = nt99141_get_field(NT99141_REG_MODE_CONTROL_0, NT99141_LENS_SHADING_EN, 0, &bits);
    if (err == 0) {
        *enable = bits != 0;
    }
    return err;
}

/* The sensor numbers its quadrants from the bottom right of the picture with mirror and flip off,
 * the API from the top left; both go round the same way. */
static uint16_t nt99141_lens_shading_gain_reg(size_t i)
{
    const size_t color    = i / NT99141_QUADRANT_COUNT;
    const size_t quadrant = (i + NT99141_QUADRANT_COUNT / 2) % NT99141_QUADRANT_COUNT;

    return NT99141_REG_LENS_SHADING_GAINS + color * NT99141_QUADRANT_COUNT + quadrant;
}

int32_t camera_sensor_set_lens_shading_gains(const uint8_t *gains)
{
    int32_t err;

    if (gains == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    for (size_t i = 0; i < CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT; i++) {
        if (gains[i] > NT99141_LENS_SHADING_GAIN_MAX) {
            apiservice_error_detail("gains max %u", NT99141_LENS_SHADING_GAIN_MAX);
            return -EINVAL;
        }
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT && err == 0; i++) {
        err = sensor_write_reg(nt99141_lens_shading_gain_reg(i), gains[i]);
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_get_lens_shading_gains(uint8_t *gains)
{
    int32_t err;

    if (gains == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    for (size_t i = 0; i < CAMERA_SENSOR_LENS_SHADING_GAIN_COUNT && err == 0; i++) {
        err = sensor_read_reg(nt99141_lens_shading_gain_reg(i), &gains[i]);
        gains[i] &= NT99141_LENS_SHADING_GAIN_MAX;
    }
    xSemaphoreGive(s_sensor_lock);
    return err;
}

int32_t camera_sensor_set_max_frame_rate(uint16_t fps)
{
    uint16_t line_total;
    uint16_t sent_y;
    int32_t  err;

    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    if (fps < NT99141_FRAME_RATE_MIN) {
        apiservice_error_detail("max frame rate must be at least %u", NT99141_FRAME_RATE_MIN);
        return -EINVAL;
    }
    err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &line_total);
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_OUTPUT_Y_H, &sent_y);
    }
    if (err != 0) {
        return err;
    }
    const uint16_t frame = nt99141_frame_lines(fps, line_total, sent_y);
    const struct image_sensor_command_s regs[] = {
        { NT99141_REG_FRAME_LINES_H, frame >> 8 },
        { NT99141_REG_FRAME_LINES_H + 1, frame & 0xFF },
    };
    err = sensor_write_latched(regs, sizeof(regs) / sizeof(regs[0]));
    if (err == 0) {
        s_max_frame_rate = fps;
    }
    return err;
}

int32_t camera_sensor_get_max_frame_rate(uint16_t *fps)
{
    if (fps == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    *fps = s_max_frame_rate;
    return 0;
}

int32_t camera_sensor_get_frame_rate(uint16_t *fps)
{
    uint16_t lines;
    uint16_t line_total;
    int32_t  err;

    if (fps == NULL) {
        return -EINVAL;
    }
    err = camera_sensor_get_frame_lines(&lines);
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &line_total);
    }
    if (err == 0) {
        const uint32_t per_frame = (uint32_t)lines * line_total;

        *fps = (nt99141_pixel_rate() + per_frame / 2) / per_frame;
    }
    return err;
}

int32_t camera_sensor_check_framing(const camera_framing_t *framing)
{
    if (framing == NULL) {
        return -EINVAL;
    }
    const int32_t err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }

    const camera_rect_t   *crop    = &framing->crop;
    const camera_factor_t *skip    = &framing->skip;
    const camera_factor_t *binning = &framing->binning;
    const camera_factor_t *scale   = &framing->scale;

    if (skip->x < 1 || skip->x > NT99141_SKIP_MAX || skip->y < 1 || skip->y > NT99141_SKIP_MAX) {
        apiservice_error_detail("skip x and y must each be 1 to %u", NT99141_SKIP_MAX);
        return -EINVAL;
    }
    if (binning->x < 1 || binning->x > 2 || binning->y != 1) {
        apiservice_error_detail("binning x must be 1 or 2, y must be 1");
        return -EINVAL;
    }
    if (binning->x == 2 && skip->x != 1) {
        apiservice_error_detail("binning x 2 needs skip x 1");
        return -EINVAL;
    }
    if (scale->x < 1 || scale->x > NT99141_SCALE_MAX || scale->y < 1 || scale->y > NT99141_SCALE_MAX) {
        apiservice_error_detail("scale x and y must each be 1 to %u", NT99141_SCALE_MAX);
        return -EINVAL;
    }
    if (binning->x == 2 && scale->x == NT99141_SCALE_MAX && crop->x % (4 * NT99141_SCALE_MAX) != 0) {
        /* This mode reads the full width, so the crop can only start on a whole scaled pixel pair. */
        apiservice_error_detail("crop x must be a multiple of %u at binning 2, scale 4", 4 * NT99141_SCALE_MAX);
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
    return 0;
}

int32_t camera_sensor_set_framing(const camera_framing_t *framing, const camera_orientation_t *orientation,
                                  uint16_t *line_width, uint16_t *line_offset, uint16_t *line_count,
                                  uint16_t *line_total)
{
    bool     auto_exposure;
    uint16_t old_exposure = 0;
    uint16_t old_total    = 0;

    int32_t err = camera_sensor_check_framing(framing);
    if (err != 0) {
        return err;
    }
    if (orientation == NULL || line_width == NULL || line_offset == NULL || line_count == NULL ||
        line_total == NULL) {
        return -EINVAL;
    }
    err = camera_sensor_get_auto_exposure(&auto_exposure);
    if (err == 0 && !auto_exposure) {
        err = sensor_read_pair(NT99141_REG_EXPOSURE_H, &old_exposure);
    }
    if (err == 0 && !auto_exposure) {
        err = sensor_read_pair(NT99141_REG_LINE_TOTAL_H, &old_total);
    }
    if (err != 0) {
        return err;
    }

    const camera_rect_t   *crop  = &framing->crop;
    const camera_factor_t *skip  = &framing->skip;
    const camera_factor_t *scale = &framing->scale;
    const bool     binning  = framing->binning.x == 2;
    const bool     scaling  = scale->x > 1 || scale->y > 1;
    /* Sensor columns per pixel before the scaler, and per pixel after it. */
    const uint16_t cols_in  = skip->x * framing->binning.x;
    const uint16_t cols_out = cols_in * scale->x;
    const uint16_t in_y     = crop->height / skip->y;
    const uint16_t out_y    = in_y / scale->y;
    const uint16_t in_x     = nt99141_line_in_width(framing);
    const uint16_t window_x = in_x * cols_in;
    /* A window that would pass the right edge moves left, in steps that keep the columns of
     * the crop and their colours where they were. */
    const uint16_t step     = 2 * cols_out;
    const uint16_t pad_left = crop->x + window_x > NT99141_VIEW_WIDTH
                                  ? (crop->x + window_x - NT99141_VIEW_WIDTH + step - 1) / step * step
                                  : 0;
    /* The sensor's columns run against the picture unless it is mirrored, its rows only when it is
     * flipped. */
    const uint16_t view_x   = crop->x - pad_left;
    /* Without mirror, skipped columns already measured centered on the deck. */
    const uint16_t shift_x  = orientation->mirror ? nt99141_skip_shift(skip->x) : 0;
    const uint16_t x_window = NT99141_VIEW_X0 + (orientation->mirror ? view_x : NT99141_VIEW_WIDTH - view_x - window_x) +
                              (binning ? 1 : 0);
    const int16_t  scale_x  = nt99141_scale_shift_x(scaling, binning, orientation->mirror);
    const uint16_t x_start  = x_window + shift_x + scale_x;
    const uint16_t x_end    = x_window + window_x - 1 + (binning ? 1 : 0) + scale_x;
    const uint16_t crop_start = NT99141_VIEW_Y0 + (orientation->flip ? NT99141_VIEW_HEIGHT - crop->y - crop->height
                                                                     : crop->y);
    const uint16_t shift_y    = nt99141_skip_shift(skip->y);
    const int16_t  scale_y    = nt99141_scale_shift_y(scaling, orientation->flip);
    const uint16_t read_start = crop_start + shift_y + scale_y;
    /* When flipped, the two extra lines of binning come first, so the window takes in the rows
     * below the crop for them. At the bottom of the view fewer rows can be left, and the picture
     * then sits higher by the rows that are missing. */
    const uint16_t bin_rows   = 2 * skip->y;
    const uint16_t pad_bottom = !(binning && orientation->flip) ? 0 : read_start < bin_rows ? read_start : bin_rows;
    const uint16_t y_start    = read_start - pad_bottom;
    const uint16_t y_end      = crop_start + crop->height - 1 + scale_y;
    /* Odd increments 1, 3, 5, 7 read every 1st to 4th row or column. */
    const uint8_t read_mode_1 = (2 * skip->y - 1) << NT99141_Y_ODD_INC_SHIFT |
                                (2 * cols_in - 1) << NT99141_X_ODD_INC_SHIFT | (binning ? NT99141_X_BINNING : 0);
    const uint8_t read_mode_0 = ((cols_in == 1 && skip->y == 1) ? NT99141_READ_MODE_0_1X : NT99141_READ_MODE_0_SKIP) |
                                (orientation->mirror ? 0 : NT99141_MIRROR) | (orientation->flip ? 0 : NT99141_FLIP);
    /* With binning the sensor sends twice the pixels per line. With binning or the scaler the
     * picture is the last part of the line. */
    const uint16_t sent_x     = in_x * framing->binning.x;
    /* With binning the sensor sends one line fewer than its output height, and an odd height
     * gave wrong colours. So it gets two lines more. */
    const uint16_t sent_y     = in_y + (binning ? 2 : 0);
    const uint16_t scaled_x   = in_x / scale->x;
    const uint16_t total      = nt99141_line_total(sent_x);
    const uint16_t frame      = nt99141_frame_lines(s_max_frame_rate, total, sent_y);
    const uint16_t exposure   = auto_exposure ? 0 : nt99141_exposure_at_line_total(old_exposure, old_total, total);
    /* The sensor places the vertical lens shading relative to the rows it reads, so the center
     * moves with the middle of those rows to stay where the lens is. Crops far from the middle
     * get the nearest center the register holds. */
    const int32_t  lsc_y      = NT99141_LENS_SHADING_Y_FULL + (crop_start - NT99141_VIEW_Y0) + crop->height / 2 -
                          NT99141_VIEW_HEIGHT / 2;
    const uint16_t lsc_center =
        lsc_y < 0 ? 0 : lsc_y > NT99141_LENS_SHADING_Y_MAX ? NT99141_LENS_SHADING_Y_MAX : (uint16_t)lsc_y;

    const struct image_sensor_command_s regs[] = {
        { NT99141_REG_READ_MODE_0, read_mode_0 },
        { NT99141_REG_READ_MODE_1, read_mode_1 },
        { NT99141_REG_X_START_H, x_start >> 8 },     { NT99141_REG_X_START_H + 1, x_start & 0xFF },
        { NT99141_REG_Y_START_H, y_start >> 8 },     { NT99141_REG_Y_START_H + 1, y_start & 0xFF },
        { NT99141_REG_X_END_H, x_end >> 8 },         { NT99141_REG_X_END_H + 1, x_end & 0xFF },
        { NT99141_REG_Y_END_H, y_end >> 8 },         { NT99141_REG_Y_END_H + 1, y_end & 0xFF },
        { NT99141_REG_OUTPUT_X_H, in_x >> 8 },       { NT99141_REG_OUTPUT_X_H + 1, in_x & 0xFF },
        { NT99141_REG_OUTPUT_Y_H, sent_y >> 8 },     { NT99141_REG_OUTPUT_Y_H + 1, sent_y & 0xFF },
        { NT99141_REG_LINE_TOTAL_H, total >> 8 },    { NT99141_REG_LINE_TOTAL_H + 1, total & 0xFF },
        { NT99141_REG_FRAME_LINES_H, frame >> 8 },   { NT99141_REG_FRAME_LINES_H + 1, frame & 0xFF },
        { NT99141_REG_SCALE_OUT_X_H, scaled_x >> 8 }, { NT99141_REG_SCALE_OUT_X_H + 1, scaled_x & 0xFF },
        { NT99141_REG_SCALE_OUT_Y_H, out_y >> 8 },    { NT99141_REG_SCALE_OUT_Y_H + 1, out_y & 0xFF },
        { NT99141_REG_SCALE_FACTOR_X, scale->x - 1 }, { NT99141_REG_SCALE_FACTOR_X + 1, 0 },
        { NT99141_REG_SCALE_FACTOR_Y, scale->y - 1 }, { NT99141_REG_SCALE_FACTOR_Y + 1, 0 },
        { NT99141_REG_LENS_SHADING_Y, lsc_center >> 8 },     { NT99141_REG_LENS_SHADING_Y + 1, lsc_center & 0xFF },
        { NT99141_REG_LENS_SHADING_Y + 2, lsc_center >> 8 }, { NT99141_REG_LENS_SHADING_Y + 3, lsc_center & 0xFF },
        { NT99141_REG_LENS_SHADING_Y + 4, lsc_center >> 8 }, { NT99141_REG_LENS_SHADING_Y + 5, lsc_center & 0xFF },
        { NT99141_REG_LENS_SHADING_Y + 6, lsc_center >> 8 }, { NT99141_REG_LENS_SHADING_Y + 7, lsc_center & 0xFF },
        { NT99141_REG_EXPOSURE_H, exposure >> 8 },    { NT99141_REG_EXPOSURE_L, exposure & 0xFF },
    };
    /* The exposure is last so that it can be left out: with auto exposure on, the sensor sets it. */
    err = sensor_write_latched(regs, sizeof(regs) / sizeof(regs[0]) - (auto_exposure ? 2 : 0));
    if (err == 0) {
        err = nt99141_set_flicker_base(total, s_mains_hz);
    }
    if (err == 0) {
        err = sensor_write_masked(NT99141_REG_MODE_CONTROL_1, NT99141_SCALE_EN, scaling ? NT99141_SCALE_EN : 0);
    }
    if (err == 0) {
        s_pad_left   = pad_left;
        s_pad_right  = window_x - crop->width - pad_left;
        s_pad_bottom = pad_bottom;
        *line_width  = sent_x;
        *line_offset = sent_x - scaled_x + pad_left / cols_out;
        /* With the scaler dividing the lines, binning's extra line didn't show up. */
        *line_count  = out_y + (binning && scale->y == 1 ? 1 : 0);
        *line_total  = total;
    }
    return err;
}

int32_t camera_sensor_get_framing(camera_framing_t *framing)
{
    uint16_t x_start;
    uint16_t y_start;
    uint16_t x_end;
    uint16_t y_end;
    uint8_t  read_mode_0;
    uint8_t  read_mode_1;
    uint8_t  scaling;
    uint8_t  factor_x;
    uint8_t  factor_y;
    int32_t  err;

    if (framing == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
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
        err = sensor_read_masked(NT99141_REG_READ_MODE_0, NT99141_MIRROR | NT99141_FLIP, &read_mode_0);
    }
    if (err == 0) {
        err = sensor_read_masked(NT99141_REG_READ_MODE_1, 0xFF, &read_mode_1);
    }
    if (err == 0) {
        err = sensor_read_masked(NT99141_REG_MODE_CONTROL_1, NT99141_SCALE_EN, &scaling);
    }
    if (err == 0) {
        err = sensor_read_masked(NT99141_REG_SCALE_FACTOR_X, NT99141_SCALE_FACTOR_MASK, &factor_x);
    }
    if (err == 0) {
        err = sensor_read_masked(NT99141_REG_SCALE_FACTOR_Y, NT99141_SCALE_FACTOR_MASK, &factor_y);
    }
    if (err != 0) {
        return err;
    }

    const bool    binning = read_mode_1 & NT99141_X_BINNING;
    const uint8_t x_inc   = (((read_mode_1 >> NT99141_X_ODD_INC_SHIFT) & NT99141_ODD_INC_MASK) + 1) / 2;
    const uint8_t y_inc   = (((read_mode_1 >> NT99141_Y_ODD_INC_SHIFT) & NT99141_ODD_INC_MASK) + 1) / 2;

    const bool     mirror   = !(read_mode_0 & NT99141_MIRROR);
    const bool     flip     = !(read_mode_0 & NT99141_FLIP);
    const uint16_t shift_x  = mirror ? nt99141_skip_shift(x_inc) : 0;
    const uint16_t shift_y  = nt99141_skip_shift(y_inc);
    const int16_t  scale_x  = nt99141_scale_shift_x(scaling != 0, binning, mirror);
    const int16_t  scale_y  = nt99141_scale_shift_y(scaling != 0, flip);
    const uint16_t window_x = x_end - x_start + 1 - (binning ? 1 : 0) + shift_x;
    const uint16_t sensor_x = x_start - NT99141_VIEW_X0 - (binning ? 1 : 0) - shift_x - scale_x;
    const uint16_t height   = y_end - y_start + 1 - s_pad_bottom + shift_y;
    const uint16_t sensor_y = y_start - NT99141_VIEW_Y0 + s_pad_bottom - shift_y - scale_y;

    framing->crop.x      = (mirror ? sensor_x : NT99141_VIEW_WIDTH - sensor_x - window_x) + s_pad_left;
    framing->crop.width  = window_x - s_pad_left - s_pad_right;
    framing->crop.height = height;
    framing->crop.y      = flip ? NT99141_VIEW_HEIGHT - sensor_y - height : sensor_y;
    framing->skip.x      = binning ? 1 : x_inc;
    framing->skip.y      = y_inc;
    framing->binning.x   = binning ? 2 : 1;
    framing->binning.y   = 1;
    framing->scale.x     = scaling ? factor_x + 1 : 1;
    framing->scale.y     = scaling ? factor_y + 1 : 1;
    return 0;
}

int32_t camera_sensor_get_orientation(camera_orientation_t *orientation)
{
    uint8_t read_mode_0;
    int32_t err;

    if (orientation == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err == 0) {
        err = sensor_read_masked(NT99141_REG_READ_MODE_0, NT99141_MIRROR | NT99141_FLIP, &read_mode_0);
    }
    if (err == 0) {
        orientation->mirror = !(read_mode_0 & NT99141_MIRROR);
        orientation->flip   = !(read_mode_0 & NT99141_FLIP);
    }
    return err;
}

int32_t camera_sensor_get_frame_lines(uint16_t *lines)
{
    uint16_t frame_length;
    uint16_t exposure;
    int32_t  err;

    if (lines == NULL) {
        return -EINVAL;
    }
    err = sensor_check_nt99141();
    if (err != 0) {
        return err;
    }
    err = sensor_read_pair(NT99141_REG_FRAME_LINES_H, &frame_length);
    if (err == 0) {
        err = sensor_read_pair(NT99141_REG_EXPOSURE_H, &exposure);
    }
    if (err == 0) {
        *lines = exposure > frame_length ? exposure : frame_length;
    }
    return err;
}
