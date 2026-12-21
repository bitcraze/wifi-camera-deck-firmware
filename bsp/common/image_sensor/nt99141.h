#ifndef __NT99141_H__
#define __NT99141_H__

#include "image_sensor.h"

/* Novatek NT99141 default configuration: 1280x720 YUV422 YUYV at ~30 fps,
 * full array at 1:1, from a 24 MHz XCLK. Image tuning is at reset values
 * except AE/AWB, which are enabled, and the colour matrix.
 */
static struct image_sensor_command_s nt99141_init_list[] = {
    /* I/O drive: data 6 mA, PCLK 8 mA, needed at the 74 MHz DVP clock. */
    {0x3069, 0x02}, {0x306A, 0x03},

    /* Undocumented sensor setup, kept from the previous init table. Not
     * tested without them. */
    {0x3109, 0x04}, {0x3055, 0x40}, {0x305F, 0x11}, {0x3100, 0x0F}, {0x3106, 0x03},
    {0x3105, 0x01}, {0x3108, 0x05}, {0x3110, 0x22}, {0x3111, 0x57}, {0x3112, 0x22},
    {0x3113, 0x55}, {0x3114, 0x05}, {0x3135, 0x00},

    /* Output format: 0x01 = YUV422 YUYV */
    {0x32F0, 0x01},

    /* Commit the shadowed registers */
    {0x3060, 0x01},

    /* Undocumented. Turns off auto frame rate, which would otherwise stretch
     * VTS in low light and drop below 30 fps. */
    {0x320A, 0x00},

    /* Anti-flicker base: 1/100 s (50 Hz mains) in line times = 223 */
    {0x32C7, 0x00}, {0x32C8, 0xDF},

    /* ISP: gamma, colour gain and the AE/AWB statistics; lens shading off.
     * Hold AE/AWB off while the timing changes. */
    {0x3200, 0x1E}, {0x3201, 0x0F},

    /* Black level calibration's top threshold. At the reset value 0x50 the calibration failed
     * once its black level average came near 0x50, at analog gains above about 10x or long
     * exposures: the offsets fell to 0x100 and the picture stayed gray or white until an
     * exposure was set at a lower gain. At 0xFF it held over the whole gain and exposure range. */
    {0x3042, 0xFF},

    /* Auto exposure target 32 for a higher frame rate in dim scenes, with the ranges moved along. */
    {0x32BC, 0x20}, {0x32B8, 0x28}, {0x32B9, 0x18}, {0x32BD, 0x24}, {0x32BE, 0x1C},

    /* Longest auto exposure 8 flicker periods, 12.5 fps at 50 Hz. */
    {0x32C0, 0x70},

    /* Colour matrix: the two colour rows at 3x their reset values, because
     * the picture is too pale at reset. */
    {0x3308, 0x07}, {0x3309, 0x7F}, {0x330A, 0x07}, {0x330B, 0x01},
    {0x330C, 0x01}, {0x330D, 0x80}, {0x330E, 0x01}, {0x330F, 0x80},
    {0x3310, 0x06}, {0x3311, 0xBF}, {0x3312, 0x07}, {0x3313, 0xC1},

    /* Color component adjustment on, for the saturation setting. At its
     * reset value it leaves the picture as it is. */
    {0x32F6, 0x08},

    /* PLL: 37 Mpixel/s */
    {0x3028, 0x24}, {0x3029, 0x20}, {0x302A, 0x04},

    /* Readout mode: 1:1, mirrored and flipped */
    {0x3022, 0x2B}, {0x3023, 0x24},

    /* Readout window: x 4..1283, y 4..723, the full 1280x720 array. */
    {0x3002, 0x00}, {0x3003, 0x04}, {0x3004, 0x00}, {0x3005, 0x04}, {0x3006, 0x05},
    {0x3007, 0x03}, {0x3008, 0x02}, {0x3009, 0xD3},

    /* Line/frame totals: HTS = 1660, VTS = 738, so
     * 37e6 / (1660 * 738) = ~30 fps. */
    {0x300A, 0x06}, {0x300B, 0x7C}, {0x300C, 0x02}, {0x300D, 0xE2},

    /* Output size: 1280x720 */
    {0x300E, 0x05}, {0x300F, 0x00}, {0x3010, 0x02}, {0x3011, 0xD0},

    /* Enable AE (bit5) and AWB (bit4) */
    {0x3201, 0x3F},

    /* Leave standby and start streaming */
    {0x3021, 0x06},

    /* Commit the shadowed registers */
    {0x3060, 0x01},
};

static struct image_sensor_config_s nt99141_config = {
    .name = "NT99141",
    .output_format = IMAGE_SENSOR_FORMAT_YUV422_YUYV,
    /* 7-bit address (0x54 in 8-bit form) */
    .slave_addr = 0x2A,
    .id_size = 2,
    .reg_size = 2,
    /* HTS - active width. Used to size the DVP-to-AXI FIFO threshold. */
    .h_blank = 380,
    .resolution_x = 1280,
    .resolution_y = 720,
    /* DVP clock = 2 * pixel rate. Used to size the DVP-to-AXI FIFO threshold. */
    .pixel_clock = 74000000,
    /* Chip version: 0x3000 = 0x14, 0x3001 = 0x10. The scanner reads the low
     * half of id_addr first and matches it against the low byte of id_value. */
    .id_addr = 0x30013000,
    .id_value = 0x1014,
    .init_list_len = sizeof(nt99141_init_list) / sizeof(nt99141_init_list[0]),
    .init_list = nt99141_init_list,
};

#endif /* __NT99141_H__ */
