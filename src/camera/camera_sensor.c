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

#define NT99141_REG_SPECIAL_EFFECT 0x32F1
#define NT99141_EFFECT_MASK        0x07
#define NT99141_EFFECT_NORMAL      0x00
#define NT99141_EFFECT_BW          0x01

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

static int32_t sensor_update_bits(uint16_t addr, uint8_t mask, uint8_t bits)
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

int32_t camera_sensor_set_color(bool enable)
{
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    uint8_t effect = enable ? NT99141_EFFECT_NORMAL : NT99141_EFFECT_BW;
    return sensor_update_bits(NT99141_REG_SPECIAL_EFFECT, NT99141_EFFECT_MASK, effect);
}

int32_t camera_sensor_get_color(bool *enable)
{
    uint8_t value;
    int32_t err;

    if (enable == NULL) {
        return -EINVAL;
    }
    if (s_sensor != SENSOR_NT99141) {
        return -ENOTSUP;
    }
    xSemaphoreTake(s_sensor_lock, portMAX_DELAY);
    err = sensor_read_reg(NT99141_REG_SPECIAL_EFFECT, &value);
    xSemaphoreGive(s_sensor_lock);
    if (err == 0) {
        *enable = (value & NT99141_EFFECT_MASK) == NT99141_EFFECT_NORMAL;
    }
    return err;
}
