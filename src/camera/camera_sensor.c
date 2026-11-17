#include "camera_sensor.h"
#include "qcc74x_i2c.h"
#include "image_sensor.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include <string.h>
#include <errno.h>
#include <stdio.h>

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

#define NT99141_REG_WB_GAIN_R_H    0x3290
#define NT99141_REG_WB_GAIN_B_H    0x3296
#define NT99141_WB_GAIN_MAX        0x3FF

enum camera_sensor { SENSOR_UNKNOWN, SENSOR_NT99141, SENSOR_OV3660 };

static struct qcc74x_device_s *i2c0;
static struct image_sensor_config_s *s_sensor_config = NULL;
static enum camera_sensor s_sensor = SENSOR_UNKNOWN;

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

int32_t camera_sensor_set_exposure(uint16_t rows)
{
    bool auto_exposure;
    int32_t err;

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
