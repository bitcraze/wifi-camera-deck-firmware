#ifndef __NT99141_H__
#define __NT99141_H__

#include "image_sensor.h"

/* Novatek NT99141: 1 MP (1280x720) HD sensor, 8-bit parallel DVP output.
 *
 * Configured here for 640x360 YUV422 YUYV at ~40 fps, which the Camera Deck
 * feeds straight into the QCC743 CAM + MJPEG hardware encoder.
 *
 * 640x360 is the sensor's own 2x2-skipped output. The array is 16:9 and has no
 * 4:3 readout, so this is the VGA-class mode that keeps the full field of view;
 * a true 640x480 would have to crop or scale the frame and give up FOV.
 *
 * Register data is taken from the sunxi-vfe NT99141 V4L2 driver
 * (sensor_default_regs + sensor_720P_regs_20fps), which targets a 24 MHz
 * sensor master clock. That matches the Camera Deck, where board.c sets
 * GLB_Set_CAM_CLK(ENABLE, GLB_CAM_CLK_WIFIPLL_96M, 3) = 96 MHz / 4 = 24 MHz.
 * The skip geometry - 0x3023, the output size and HTS - comes from the
 * esp32-camera sensor_framesize_VGA_xyskip table, which skips the same full
 * 1280x720 window down to 640x360.
 *
 * Clocking
 * --------
 * HTS (0x300A/0x300B) and VTS (0x300C/0x300D) count sensor pixels, not DVP
 * byte clocks, so for YUV422 the DVP byte clock runs at twice the pixel rate.
 * Both totals are counted after skipping, so they shrink with the output size
 * while the pixel rate stays where the PLL puts it:
 *
 *   pixel rate = HTS * VTS * fps = 1020 * 600 * 40 = 24.5 Mpixel/s
 *   DVP clock  = 2 * 24.5 MHz    = 49 MHz
 *
 * That is the same 24.5 Mpixel/s the 720p mode ran at, so the PLL triplet and
 * the 49 MHz DVP clock are unchanged from what this board has already been
 * running; only the readout geometry and the frame totals move. The frame rate
 * is then set by VTS alone:
 *
 *   fps = 24.5e6 / (1020 * VTS)
 *
 *   VTS 0x0188 (392) -> ~61 fps  (the esp32-camera value; little AE headroom)
 *   VTS 0x0258 (600) -> ~40 fps  (used)
 *   VTS 0x0320 (800) -> ~30 fps
 *
 * 49 MHz is close to the 48 MHz the OV3660 configuration already runs at on
 * this board. If a mode ever needs more pixel rate than VTS can give back, the
 * other sunxi PLL triplets at 0x3028/0x3029/0x302A for a 24 MHz XCLK are:
 *
 *   0x12, 0x12, 0x00 -> 19.0 Mpixel/s (38 MHz DVP)
 *   0x30, 0x32, 0x00 -> 24.5 Mpixel/s (49 MHz DVP)  (used)
 *   0x1E, 0x20, 0x04 -> 31.0 Mpixel/s (62 MHz DVP)
 *   0x24, 0x20, 0x04 -> 37.0 Mpixel/s (74 MHz DVP)
 *
 * Only 49 MHz has ever been run on this board; the faster two are untested.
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

    /* ---------- 640x360 YUV422 YUYV @ ~40 fps ---------- */
    /* Pin the frame rate. The defaults above leave auto frame rate enabled
     * (0x320A = 0xB2), which lets the sensor stretch VTS in low light and drop
     * well below the 40 fps this mode is timed for. */
    {0x320A, 0x00},

    /* Per-mode AE weighting and anti-flicker tables. Carried over unchanged
     * from the 720p timing: these step counts derive from the line time, which
     * skipping shortens from HTS 1660 to HTS 1020, so the 50/60 Hz banding
     * steps may need re-tuning if banding shows up under mains lighting. */
    {0x32BF, 0x60}, {0x32C0, 0x63}, {0x32C1, 0x64}, {0x32C2, 0x64}, {0x32C3, 0x00},
    {0x32C4, 0x27}, {0x32C5, 0x20}, {0x32C6, 0x20}, {0x32C7, 0x00}, {0x32C8, 0x94},
    {0x32C9, 0x64}, {0x32CA, 0x84}, {0x32CB, 0x84}, {0x32CC, 0x84}, {0x32CD, 0x83},
    {0x32DB, 0x72},

    /* Scaler: 640x360 out, 1:1 (0x32E4..0x32E7 = 0 disables scaling). The
     * downsize is done by skipping in the readout, not by the scaler. */
    {0x32E0, 0x02}, {0x32E1, 0x80}, {0x32E2, 0x01}, {0x32E3, 0x68}, {0x32E4, 0x00},
    {0x32E5, 0x00}, {0x32E6, 0x00}, {0x32E7, 0x00},

    /* Enable ISP blocks; hold AE off while the timing changes */
    {0x3200, 0x3E}, {0x3201, 0x0F},

    /* PLL: 24 MHz XCLK -> 24.5 Mpixel/s (49 MHz DVP byte clock) */
    {0x3028, 0x30}, {0x3029, 0x32}, {0x302A, 0x00},

    /* Readout mode; bit0 = vflip, bit1 = hmirror (both off). 0x3023 = 0x6C
     * turns on 2x skip in both axes, 0x24 is the unskipped 1:1 readout.
     *
     * 0x3022 must be 0x24 here, not the 0x28 the 720p mode used. The two
     * registers are a pair: every sunxi table that reads out 1:1 (720p, VGA,
     * XGA) uses 0x28, its subsampled QVGA table drops to 0x24, and the
     * esp32-camera skip table this geometry comes from also pairs 0x24 with
     * 0x3023 = 0x6C. Leaving 0x28 set while skipping is an invalid
     * combination and corrupts the lower part of the frame. */
    {0x3022, 0x24}, {0x3023, 0x6C},

    /* Readout window: x 4..1283, y 4..723. Unchanged from 720p - skipping
     * subsamples the full array rather than cropping it, so the field of view
     * is identical to the 1280x720 mode. */
    {0x3002, 0x00}, {0x3003, 0x04}, {0x3004, 0x00}, {0x3005, 0x04}, {0x3006, 0x05},
    {0x3007, 0x03}, {0x3008, 0x02}, {0x3009, 0xD3},

    /* Line/frame totals, counted after skipping: HTS = 1020, VTS = 600, so
     * 24.5e6 / (1020 * 600) = ~40 fps. */
    {0x300A, 0x03}, {0x300B, 0xFC}, {0x300C, 0x02}, {0x300D, 0x58},

    /* Output size: 640x360 */
    {0x300E, 0x02}, {0x300F, 0x80}, {0x3010, 0x01}, {0x3011, 0x68},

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
    /* HTS - active width = 1020 - 640, in skipped sensor pixels. Only used to
     * bias the DVP-to-AXI FIFO threshold in qcc74x_cam_init(). */
    .h_blank = 380,
    .resolution_x = 640,
    .resolution_y = 360,
    /* DVP byte clock, see the clocking note above. */
    .pixel_clock = 49000000,
    /* Chip version: 0x3000 = 0x14, 0x3001 = 0x10. The scanner reads the low
     * half of id_addr first and matches it against the low byte of id_value. */
    .id_addr = 0x30013000,
    .id_value = 0x1014,
    .init_list_len = sizeof(nt99141_init_list) / sizeof(nt99141_init_list[0]),
    .init_list = nt99141_init_list,
};

#endif /* __NT99141_H__ */
