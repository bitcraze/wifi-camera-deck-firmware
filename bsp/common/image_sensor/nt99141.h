#ifndef __NT99141_H__
#define __NT99141_H__

#include "image_sensor.h"

/* Novatek NT99141: 1 MP (1280x720) HD sensor, 8-bit parallel DVP output.
 *
 * Configured here for the full 1280x720 YUV422 YUYV readout at ~30 fps, which
 * the Camera Deck feeds straight into the QCC743 CAM + MJPEG hardware encoder.
 *
 * This is the sensor's native 1:1 readout: no skipping, no binning, scaler
 * off. Every output pixel is one photosite and the frame is the whole array,
 * so it is the reference mode for judging image quality. The 640x360 mode this
 * replaces was a 2x2-skipped readout of the same window (0x3023 = 0x6C with
 * HTS 1020 / VTS 600 at ~40 fps); it kept the field of view but discarded
 * three quarters of the photosites, which is one candidate for the grain seen
 * in that mode.
 *
 * Register data is taken from the sunxi-vfe NT99141 V4L2 driver
 * (sensor_default_regs + sensor_720P_regs_20fps), which targets a 24 MHz
 * sensor master clock. That matches the Camera Deck, where board.c sets
 * GLB_Set_CAM_CLK(ENABLE, GLB_CAM_CLK_WIFIPLL_96M, 3) = 96 MHz / 4 = 24 MHz.
 *
 * Clocking
 * --------
 * HTS (0x300A/0x300B) and VTS (0x300C/0x300D) count sensor pixels, not DVP
 * byte clocks, so for YUV422 the DVP byte clock runs at twice the pixel rate:
 *
 *   pixel rate = HTS * VTS * fps = 1660 * 738 * 30 = 37 Mpixel/s
 *   DVP clock  = 2 * 37 MHz      = 74 MHz
 *
 * VTS cannot go below the 720 active lines plus a few blanking lines, so the
 * frame rate of the full readout is set by the pixel rate, i.e. by the PLL.
 * The datasheet rates the sensor for 40 Mpixel/s and an 80 MHz PCLK and
 * quotes 30 fps at 720p, which is where this configuration sits. It does not
 * give the PLL formula, so the register triplets at 0x3028/0x3029/0x302A come
 * from the sunxi-vfe driver, all for a 24 MHz XCLK:
 *
 *   0x12, 0x12, 0x00 -> 19.0 Mpixel/s (38 MHz DVP)
 *   0x30, 0x32, 0x00 -> 24.5 Mpixel/s (49 MHz DVP)  -> ~20 fps at VTS 738
 *   0x1E, 0x20, 0x04 -> 31.0 Mpixel/s (62 MHz DVP)  -> ~25 fps at VTS 738
 *   0x24, 0x20, 0x04 -> 37.0 Mpixel/s (74 MHz DVP)  -> ~30 fps at VTS 738 (used)
 *
 * Reading the fields from the datasheet, 0x24/0x20/0x04 is PLL_M 36, PLL_N 2,
 * PLL_P 0 with PCLK = PLL_CKOUT / 2, against PLL_M 48, PLL_N 3, PLL_P 2 and an
 * undivided PCLK for the 24.5 Mpixel/s setting. Only the ratio matters here:
 * the new setting is 1.5x the proven one, which has been measured at ~20 fps
 * in this mode, so expect ~30 fps.
 *
 * Measured on hardware: 29 to 30 fps delivered over UDP at MJPEG quality 40
 * (~45 KB frames). At quality 60 (~58 KB frames) the same build delivered
 * only 22 to 25 fps, with fps moving inversely with frame size: the UDP send
 * path tops out near 11 Mbit/s of payload, so the streamer, not the sensor,
 * was the limit there. camera.c defaults to quality 40 for that reason.
 * If the frame is torn or the CAM overruns, drop back to 0x1E/0x20/0x04 for
 * ~25 fps before blaming the geometry.
 *
 * The fps = pixel rate / (HTS * VTS) relation still holds, so at this PLL:
 *
 *   VTS 0x02E2 (738) -> ~30 fps  (used)
 *   VTS 0x0320 (800) -> ~28 fps
 *   VTS 0x0450 (1104) -> ~20 fps
 *
 * Output format
 * -------------
 * 0x32F0 selects the output format. 0x01 is YUV422 YUYV, which is what the
 * MJPEG encoder expects (MJPEG_FORMAT_YUV422_YUYV). The other orders are
 * 0x00 UYVY, 0x02 VYUY, 0x03 YVYU, and 0x50 raw Bayer.
 *
 * Do not "correct" this against esp32-camera, whose sensor_fmt_* tables label
 * 0x00 as YUV422 and 0x01 as RGB. Those comments are wrong: its JPEG table is
 * also commented YUV422, and its own defaults write 0x01. The sunxi driver
 * names the values individually (sensor_fmt_yuv422_yuyv = 0x01, _uyvy = 0x00,
 * _vyuy = 0x02, _yvyu = 0x03), and the Nuvoton NUC970/NUC980/M480 drivers all
 * write 0x01 for YUYV capture.
 *
 * No delays
 * ---------
 * The SDK writes init_list as one uninterrupted I2C burst, so this table must
 * not need inter-register delays. The sunxi tables do not: they rely on the
 * power-on reset rather than a software reset, and contain no delay markers.
 * Do not port the ESP32 esp32-camera tables here without handling the 100 ms
 * delay they require after the 0x3021 software reset.
 *
 * Cross-checks
 * ------------
 * esp32-camera confirms the identity fields: NT99141_PID = 0x1410 read as
 * 0x3000 << 8 | 0x3001, and NT99141_SCCB_ADDR = 0x2A. Its own 720p table is
 * not usable here; it targets a 20 MHz sensor clock and runs 8.18 fps, where
 * this board clocks the sensor at 24 MHz.
 */
static struct image_sensor_command_s nt99141_init_list[] = {
    /* ---------- Sensor defaults ---------- */
    /* Output interface, data format and I/O drive */
    {0x3069, 0x02}, {0x306A, 0x03}, {0x320A, 0xB2}, {0x3109, 0x04}, {0x3040, 0x04},
    {0x3041, 0x02}, {0x3055, 0x40}, {0x3054, 0x00}, {0x3042, 0xFF}, {0x3043, 0x08},
    {0x3052, 0xE0}, {0x305F, 0x11}, {0x3100, 0x0F}, {0x3106, 0x03}, {0x3105, 0x01},
    {0x3108, 0x05}, {0x3110, 0x22}, {0x3111, 0x57}, {0x3112, 0x22}, {0x3113, 0x55},
    {0x3114, 0x05}, {0x3135, 0x00}, {0x32F0, 0x01}, {0x32F2, 0x80}, {0x32FC, 0x00},

    /* Initial AWB gain */
    {0x3290, 0x01}, {0x3291, 0x88}, {0x3296, 0x01}, {0x3297, 0x71},

    /* Colour-adjustment ratio and AWB limits */
    {0x3250, 0xC0}, {0x3251, 0x00}, {0x3252, 0xDF}, {0x3253, 0x95}, {0x3254, 0x00},
    {0x3255, 0xCB}, {0x3256, 0x8A}, {0x3257, 0x40}, {0x3258, 0x0A}, {0x329B, 0x01},
    {0x32A1, 0x00}, {0x32A2, 0xA0}, {0x32A3, 0x01}, {0x32A4, 0xC8}, {0x32A5, 0x01},
    {0x32A6, 0x28}, {0x32A7, 0x01}, {0x32A8, 0xFC}, {0x32A9, 0x11}, {0x32B0, 0x55},
    {0x32B1, 0x69}, {0x32B2, 0xBE}, {0x32B3, 0x7D},

    /* Lens shading correction */
    {0x3210, 0x18}, {0x3211, 0x1B}, {0x3212, 0x1B}, {0x3213, 0x1A}, {0x3214, 0x17},
    {0x3215, 0x18}, {0x3216, 0x19}, {0x3217, 0x18}, {0x3218, 0x17}, {0x3219, 0x18},
    {0x321A, 0x19}, {0x321B, 0x18}, {0x321C, 0x16}, {0x321D, 0x16}, {0x321E, 0x16},
    {0x321F, 0x15}, {0x3231, 0x50}, {0x3232, 0xC5},

    /* Gamma table */
    {0x3270, 0x00}, {0x3271, 0x0A}, {0x3272, 0x12}, {0x3273, 0x29}, {0x3274, 0x3D},
    {0x3275, 0x57}, {0x3276, 0x72}, {0x3277, 0x8C}, {0x3278, 0xA7}, {0x3279, 0xBC},
    {0x327A, 0xDC}, {0x327B, 0xF0}, {0x327C, 0xFA}, {0x327D, 0xFE}, {0x327E, 0xFF},

    /* Colour correction matrix */
    {0x3302, 0x00}, {0x3303, 0x81}, {0x3304, 0x00}, {0x3305, 0x4D}, {0x3306, 0x00},
    {0x3307, 0x31}, {0x3308, 0x07}, {0x3309, 0xCA}, {0x330A, 0x07}, {0x330B, 0x02},
    {0x330C, 0x01}, {0x330D, 0x34}, {0x330E, 0x01}, {0x330F, 0x50}, {0x3310, 0x06},
    {0x3311, 0xCE}, {0x3312, 0x07}, {0x3313, 0xE2},

    /* Edge enhancement and noise reduction */
    {0x3326, 0x03}, {0x3327, 0x0A}, {0x3328, 0x0A}, {0x3329, 0x06}, {0x332A, 0x06},
    {0x332B, 0x1C}, {0x332C, 0x1C}, {0x332D, 0x00}, {0x332E, 0x1D}, {0x332F, 0x1F},
    {0x32F6, 0xCF}, {0x32F9, 0x62}, {0x32FA, 0x26}, {0x3325, 0x5F}, {0x3330, 0x00},
    {0x3331, 0x0A}, {0x3332, 0xDC}, {0x3338, 0x18}, {0x3339, 0xA4}, {0x333A, 0x4A},
    {0x333F, 0x07},

    /* Auto exposure and auto gain control curves */
    {0x3360, 0x0C}, {0x3361, 0x14}, {0x3362, 0x1F}, {0x3363, 0x37}, {0x3364, 0x98},
    {0x3365, 0x88}, {0x3366, 0x70}, {0x3367, 0x60}, {0x3368, 0x76}, {0x3369, 0x60},
    {0x336A, 0x50}, {0x336B, 0x32}, {0x336C, 0x00}, {0x336D, 0x20}, {0x336E, 0x1C},
    {0x336F, 0x18}, {0x3370, 0x0F}, {0x3371, 0x28}, {0x3372, 0x30}, {0x3373, 0x38},
    {0x3374, 0x3F}, {0x3375, 0x06}, {0x3376, 0x06}, {0x3377, 0x06}, {0x3378, 0x0A},
    {0x338A, 0x34}, {0x338B, 0x7F}, {0x338C, 0x10}, {0x338D, 0x23}, {0x338E, 0x7F},
    {0x338F, 0x14},

    /* Auto exposure target */
    {0x3053, 0x4F}, {0x32B8, 0x3F}, {0x32B9, 0x31}, {0x32BC, 0x38}, {0x32BD, 0x3C},
    {0x32BE, 0x34},

    /* Commit the shadowed registers */
    {0x3060, 0x01},

    /* ---------- 1280x720 YUV422 YUYV @ ~30 fps ---------- */
    /* Pin the frame rate. The defaults above leave auto frame rate enabled
     * (0x320A = 0xB2), which lets the sensor stretch VTS in low light and drop
     * below the 30 fps this mode is timed for. */
    {0x320A, 0x00},

    /* Per-mode AE limits and anti-flicker tables, from the sunxi 720p table.
     *
     * The anti-flicker base 0x32C7[7:6]:0x32C8 is documented as the mains
     * half-period in line times. The sunxi value 0x94 (148 lines) is 1/100 s
     * at 24.5 Mpixel/s (148 * 1660 / 24.5e6 = 10.0 ms). At 37 Mpixel/s a line
     * is 44.9 us, so 1/100 s is 223 lines = 0x0DF. Without this, the AE would
     * step exposure in 6.6 ms units and 50 Hz banding would show up.
     *
     * The other line-count style AE limits (0x32BF..0x32C2) are carried over
     * unchanged. Their units are not documented and they were not rescaled for
     * the 640x360 mode either; if the AE behaves differently at this clock,
     * these are the first suspects. */
    {0x32BF, 0x60}, {0x32C0, 0x63}, {0x32C1, 0x64}, {0x32C2, 0x64}, {0x32C3, 0x00},
    {0x32C4, 0x27}, {0x32C5, 0x20}, {0x32C6, 0x20}, {0x32C7, 0x00}, {0x32C8, 0xDF},
    {0x32C9, 0x64}, {0x32CA, 0x84}, {0x32CB, 0x84}, {0x32CC, 0x84}, {0x32CD, 0x83},
    {0x32DB, 0x72},

    /* Scaler: 1280x720 out, 1:1 (0x32E4..0x32E7 = 0 disables scaling). */
    {0x32E0, 0x05}, {0x32E1, 0x00}, {0x32E2, 0x02}, {0x32E3, 0xD0}, {0x32E4, 0x00},
    {0x32E5, 0x00}, {0x32E6, 0x00}, {0x32E7, 0x00},

    /* Enable ISP blocks; hold AE off while the timing changes */
    {0x3200, 0x3E}, {0x3201, 0x0F},

    /* PLL: 24 MHz XCLK -> 37 Mpixel/s (74 MHz DVP byte clock), 1.5x the
     * proven 0x30/0x32/0x00 setting. See the clocking note above. */
    {0x3028, 0x24}, {0x3029, 0x20}, {0x302A, 0x04},

    /* Readout mode; 0x3022 bit0 = vflip, bit1 = hmirror (both off).
     * 0x3023 = 0x24 is the unskipped 1:1 readout with X binning off (bit 0);
     * 0x6C is the 2x2 skip the 640x360 mode used.
     *
     * The two registers are a pair: every sunxi table that reads out 1:1
     * (720p, VGA, XGA) uses 0x3022 = 0x28, and that pairing is what ran on
     * this board before. The datasheet describes 0x28 as X_Even_Inc = 2, which
     * it does not document as a valid value, but 0x28/0x24 is the proven 1:1
     * combination. Only the skipped modes pair 0x24 with 0x6C. */
    {0x3022, 0x28}, {0x3023, 0x24},

    /* Readout window: x 4..1283, y 4..723, the full 1280x720 array. */
    {0x3002, 0x00}, {0x3003, 0x04}, {0x3004, 0x00}, {0x3005, 0x04}, {0x3006, 0x05},
    {0x3007, 0x03}, {0x3008, 0x02}, {0x3009, 0xD3},

    /* Line/frame totals: HTS = 1660, VTS = 738, so
     * 37e6 / (1660 * 738) = ~30 fps. */
    {0x300A, 0x06}, {0x300B, 0x7C}, {0x300C, 0x02}, {0x300D, 0xE2},

    /* Output size: 1280x720 */
    {0x300E, 0x05}, {0x300F, 0x00}, {0x3010, 0x02}, {0x3011, 0xD0},

    /* Restore AE */
    {0x32BB, 0x87}, {0x3201, 0x7F},

    /* Leave standby and start streaming */
    {0x3021, 0x06},

    /* Commit the shadowed registers */
    {0x3060, 0x01},
};

static struct image_sensor_config_s nt99141_config = {
    .name = "NT99141",
    .output_format = IMAGE_SENSOR_FORMAT_YUV422_YUYV,
    /* 7-bit address; the datasheet and vendor drivers quote the 8-bit 0x54. */
    .slave_addr = 0x2A,
    .id_size = 2,
    .reg_size = 2,
    /* HTS - active width = 1660 - 1280, in sensor pixels. Only used to bias
     * the DVP-to-AXI FIFO threshold in qcc74x_cam_init(). */
    .h_blank = 380,
    .resolution_x = 1280,
    .resolution_y = 720,
    /* DVP byte clock, see the clocking note above. The SDK uses this as the
     * DVP pin clock when sizing the DVP-to-AXI FIFO threshold. */
    .pixel_clock = 74000000,
    /* Chip version: 0x3000 = 0x14, 0x3001 = 0x10. The scanner reads the low
     * half of id_addr first and matches it against the low byte of id_value. */
    .id_addr = 0x30013000,
    .id_value = 0x1014,
    .init_list_len = sizeof(nt99141_init_list) / sizeof(nt99141_init_list[0]),
    .init_list = nt99141_init_list,
};

#endif /* __NT99141_H__ */
