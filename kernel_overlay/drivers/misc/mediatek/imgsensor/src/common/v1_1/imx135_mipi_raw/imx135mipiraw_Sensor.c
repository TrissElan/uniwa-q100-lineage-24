// SPDX-License-Identifier: GPL-2.0
/*
 * Sony IMX135 MIPI RAW 13MP Camera Sensor Driver (UNIWA Q100 Rear Second-Source)
 */

#include <linux/delay.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/spinlock.h>
#include <linux/types.h>

#include "imx135mipiraw_Sensor.h"

#define PFX "imx135_mipi_raw"

struct regval_entry {
	u16 reg;
	u16 val;
};

static DEFINE_SPINLOCK(imgsensor_drv_lock);

static struct imgsensor_info_struct imgsensor_info = {
	.sensor_id = IMX135_SENSOR_ID,
	.checksum_value = 0x4ff3b7e6,
	.pre = {
		.pclk = 432000000,
		.linelength = 4572,
		.framelength = 3146,
		.startx = 4,
		.starty = 4,
		.grabwindow_width = 4176,
		.grabwindow_height = 3088,
		.mipi_data_lp2hs_settle_dc = 30,
		.max_framerate = 300,
		.mipi_pixel_rate = 432000000,
	},
	.cap = {
		.pclk = 432000000,
		.linelength = 4572,
		.framelength = 3146,
		.startx = 4,
		.starty = 4,
		.grabwindow_width = 4176,
		.grabwindow_height = 3088,
		.mipi_data_lp2hs_settle_dc = 30,
		.max_framerate = 300,
		.mipi_pixel_rate = 432000000,
	},
	.normal_video = {
		.pclk = 432000000,
		.linelength = 4572,
		.framelength = 3146,
		.startx = 4,
		.starty = 4,
		.grabwindow_width = 4176,
		.grabwindow_height = 3088,
		.mipi_data_lp2hs_settle_dc = 30,
		.max_framerate = 300,
		.mipi_pixel_rate = 432000000,
	},
	.hs_video = {
		.pclk = 432000000,
		.linelength = 4572,
		.framelength = 3146,
		.startx = 4,
		.starty = 4,
		.grabwindow_width = 4176,
		.grabwindow_height = 3088,
		.mipi_data_lp2hs_settle_dc = 30,
		.max_framerate = 300,
		.mipi_pixel_rate = 432000000,
	},
	.slim_video = {
		.pclk = 432000000,
		.linelength = 4572,
		.framelength = 3146,
		.startx = 4,
		.starty = 4,
		.grabwindow_width = 4176,
		.grabwindow_height = 3088,
		.mipi_data_lp2hs_settle_dc = 30,
		.max_framerate = 300,
		.mipi_pixel_rate = 432000000,
	},
	.margin = 10,
	.min_shutter = 1,
	.max_frame_length = 0xffff,
	.ae_shut_delay_frame = 0,
	.ae_sensor_gain_delay_frame = 0,
	.ae_ispGain_delay_frame = 2,
	.ihdr_support = 0,
	.ihdr_le_firstline = 0,
	.sensor_mode_num = 5,
	.cap_delay_frame = 2,
	.pre_delay_frame = 2,
	.video_delay_frame = 2,
	.hs_video_delay_frame = 2,
	.slim_video_delay_frame = 2,
	.isp_driving_current = ISP_DRIVING_4MA,
	.sensor_interface_type = SENSOR_INTERFACE_TYPE_MIPI,
	.mipi_sensor_type = MIPI_OPHY_NCSI2,
	.mipi_settle_delay_mode = MIPI_SETTLEDELAY_MANUAL,
	.sensor_output_dataformat = SENSOR_OUTPUT_FORMAT_RAW_R,
	.mclk = 24,
	.mipi_lane_num = SENSOR_MIPI_4_LANE,
	.i2c_addr_table = { 0x20, 0x34, 0xff },
	.i2c_speed = 400,
};

static struct imgsensor_struct imgsensor = {
	.mirror = IMAGE_NORMAL,
	.sensor_mode = IMGSENSOR_MODE_INIT,
	.shutter = 0x3d0,
	.gain = 0x100,
	.dummy_pixel = 0,
	.dummy_line = 0,
	.current_fps = 300,
	.autoflicker_en = KAL_FALSE,
	.test_pattern = KAL_FALSE,
	.current_scenario_id = MSDK_SCENARIO_ID_CAMERA_PREVIEW,
	.i2c_write_id = 0x20,
};

static struct SENSOR_WINSIZE_INFO_STRUCT imgsensor_winsize_info[5] = {
	{ 4208, 3120, 0, 0, 4208, 3120, 4208, 3120, 0, 0, 4176, 3088, 0, 0, 4176, 3088 },
	{ 4208, 3120, 0, 0, 4208, 3120, 4208, 3120, 0, 0, 4176, 3088, 0, 0, 4176, 3088 },
	{ 4208, 3120, 0, 0, 4208, 3120, 4208, 3120, 0, 0, 4176, 3088, 0, 0, 4176, 3088 },
	{ 4208, 3120, 0, 0, 4208, 3120, 4208, 3120, 0, 0, 4176, 3088, 0, 0, 4176, 3088 },
	{ 4208, 3120, 0, 0, 4208, 3120, 4208, 3120, 0, 0, 4176, 3088, 0, 0, 4176, 3088 },
};

static const struct regval_entry imx135_init_regs[] = {
	{ 0x0103, 0x01 },
	{ 0x0101, 0x00 },
	{ 0x0105, 0x01 },
	{ 0x0110, 0x00 },
	{ 0x0220, 0x01 },
	{ 0x3302, 0x11 },
	{ 0x3833, 0x20 },
	{ 0x3893, 0x00 },
	{ 0x3906, 0x08 },
	{ 0x3907, 0x01 },
	{ 0x391b, 0x01 },
	{ 0x3c09, 0x01 },
	{ 0x600a, 0x00 },
	{ 0x3008, 0xb0 },
	{ 0x320a, 0x01 },
	{ 0x320d, 0x10 },
	{ 0x3216, 0x2e },
	{ 0x322c, 0x02 },
	{ 0x3409, 0x0c },
	{ 0x340c, 0x2d },
	{ 0x3411, 0x39 },
	{ 0x3414, 0x1e },
	{ 0x3427, 0x04 },
	{ 0x3480, 0x1e },
	{ 0x3484, 0x1e },
	{ 0x3488, 0x1e },
	{ 0x348c, 0x1e },
	{ 0x3490, 0x1e },
	{ 0x3494, 0x1e },
	{ 0x3511, 0x8f },
	{ 0x364f, 0x2d },
	{ 0x380a, 0x00 },
	{ 0x380b, 0x00 },
	{ 0x4103, 0x00 },
	{ 0x4243, 0x9a },
	{ 0x4330, 0x01 },
	{ 0x4331, 0x90 },
	{ 0x4332, 0x02 },
	{ 0x4333, 0x58 },
	{ 0x4334, 0x03 },
	{ 0x4335, 0x20 },
	{ 0x4336, 0x03 },
	{ 0x4337, 0x84 },
	{ 0x433c, 0x01 },
	{ 0x4340, 0x02 },
	{ 0x4341, 0x58 },
	{ 0x4342, 0x03 },
	{ 0x4343, 0x52 },
	{ 0x4364, 0x0b },
	{ 0x4368, 0x00 },
	{ 0x4369, 0x0f },
	{ 0x436a, 0x03 },
	{ 0x436b, 0xa8 },
	{ 0x436c, 0x00 },
	{ 0x436d, 0x00 },
	{ 0x436e, 0x00 },
	{ 0x436f, 0x06 },
	{ 0x4281, 0x21 },
	{ 0x4282, 0x18 },
	{ 0x4283, 0x04 },
	{ 0x4284, 0x08 },
	{ 0x4287, 0x7f },
	{ 0x4288, 0x08 },
	{ 0x428b, 0x7f },
	{ 0x428c, 0x08 },
	{ 0x428f, 0x7f },
	{ 0x4297, 0x00 },
	{ 0x4298, 0x7e },
	{ 0x4299, 0x7e },
	{ 0x429a, 0x7e },
	{ 0x42a4, 0xfb },
	{ 0x42a5, 0x7e },
	{ 0x42a6, 0xdf },
	{ 0x42a7, 0xb7 },
	{ 0x42af, 0x03 },
	{ 0x4207, 0x03 },
	{ 0x4216, 0x08 },
	{ 0x4217, 0x08 },
	{ 0x4218, 0x00 },
	{ 0x421b, 0x20 },
	{ 0x421f, 0x04 },
	{ 0x4222, 0x02 },
	{ 0x4223, 0x22 },
	{ 0x422e, 0x54 },
	{ 0x422f, 0xfb },
	{ 0x4230, 0xff },
	{ 0x4231, 0xfe },
	{ 0x4232, 0xff },
	{ 0x4235, 0x58 },
	{ 0x4236, 0xf7 },
	{ 0x4237, 0xfd },
	{ 0x4239, 0x4e },
	{ 0x423a, 0xfc },
	{ 0x423b, 0xfd },
	{ 0x452a, 0x02 },
	{ 0x0712, 0x01 },
	{ 0x0713, 0x00 },
	{ 0x0714, 0x01 },
	{ 0x0715, 0x00 },
	{ 0x0716, 0x01 },
	{ 0x0717, 0x00 },
	{ 0x0718, 0x01 },
	{ 0x0719, 0x00 },
	{ 0x4500, 0x1f },
	{ 0x33b3, 0x00 },
	{ 0x3314, 0x00 },
};

static const struct regval_entry __maybe_unused imx135_preview_regs[] = {
	{ 0x0100, 0x00 },
	{ 0x011e, 0x18 },
	{ 0x011f, 0x00 },
	{ 0x0301, 0x05 },
	{ 0x0303, 0x01 },
	{ 0x0305, 0x0b },
	{ 0x0309, 0x05 },
	{ 0x030b, 0x01 },
	{ 0x030c, 0x01 },
	{ 0x030d, 0x09 },
	{ 0x030e, 0x01 },
	{ 0x3a06, 0x11 },
	{ 0x0108, 0x03 },
	{ 0x0112, 0x0a },
	{ 0x0113, 0x0a },
	{ 0x0381, 0x01 },
	{ 0x0383, 0x01 },
	{ 0x0385, 0x01 },
	{ 0x0387, 0x01 },
	{ 0x0390, 0x00 },
	{ 0x0391, 0x11 },
	{ 0x0392, 0x00 },
	{ 0x0401, 0x00 },
	{ 0x0404, 0x00 },
	{ 0x0405, 0x10 },
	{ 0x4082, 0x01 },
	{ 0x4083, 0x01 },
	{ 0x7006, 0x04 },
	{ 0x0700, 0x00 },
	{ 0x3a63, 0x00 },
	{ 0x4100, 0xf8 },
	{ 0x4203, 0xff },
	{ 0x4344, 0x00 },
	{ 0x441c, 0x01 },
	{ 0x0340, 0x0c },
	{ 0x0341, 0x4a },
	{ 0x0342, 0x11 },
	{ 0x0343, 0xdc },
	{ 0x0344, 0x00 },
	{ 0x0345, 0x00 },
	{ 0x0346, 0x00 },
	{ 0x0347, 0x00 },
	{ 0x0348, 0x10 },
	{ 0x0349, 0x6f },
	{ 0x034a, 0x0c },
	{ 0x034b, 0x2f },
	{ 0x034c, 0x10 },
	{ 0x034d, 0x70 },
	{ 0x034e, 0x0c },
	{ 0x034f, 0x30 },
	{ 0x0350, 0x00 },
	{ 0x0351, 0x00 },
	{ 0x0352, 0x00 },
	{ 0x0353, 0x00 },
	{ 0x0354, 0x10 },
	{ 0x0355, 0x70 },
	{ 0x0356, 0x0c },
	{ 0x0357, 0x30 },
	{ 0x301d, 0x30 },
	{ 0x3310, 0x10 },
	{ 0x3311, 0x70 },
	{ 0x3312, 0x0c },
	{ 0x3313, 0x30 },
	{ 0x331c, 0x01 },
	{ 0x331d, 0x68 },
	{ 0x4084, 0x00 },
	{ 0x4085, 0x00 },
	{ 0x4086, 0x00 },
	{ 0x4087, 0x00 },
	{ 0x4400, 0x00 },
	{ 0x0830, 0x6f },
	{ 0x0831, 0x27 },
	{ 0x0832, 0x4f },
	{ 0x0833, 0x2f },
	{ 0x0834, 0x2f },
	{ 0x0835, 0x2f },
	{ 0x0836, 0x9f },
	{ 0x0837, 0x37 },
	{ 0x0839, 0x1f },
	{ 0x083a, 0x17 },
	{ 0x083b, 0x02 },
	{ 0x0202, 0x0c },
	{ 0x0203, 0xcc },
	{ 0x0205, 0x00 },
	{ 0x020e, 0x01 },
	{ 0x020f, 0x00 },
	{ 0x0210, 0x01 },
	{ 0x0211, 0x00 },
	{ 0x0212, 0x01 },
	{ 0x0213, 0x00 },
	{ 0x0214, 0x01 },
};

static const struct regval_entry imx135_capture_regs[] = {
	{ 0x0100, 0x00 },
	{ 0x011e, 0x18 },
	{ 0x011f, 0x00 },
	{ 0x0301, 0x05 },
	{ 0x0303, 0x01 },
	{ 0x0305, 0x0c },
	{ 0x0309, 0x05 },
	{ 0x030b, 0x01 },
	{ 0x030c, 0x01 },
	{ 0x030d, 0xb3 },
	{ 0x030e, 0x01 },
	{ 0x3a06, 0x11 },
	{ 0x0108, 0x03 },
	{ 0x0112, 0x0a },
	{ 0x0113, 0x0a },
	{ 0x0381, 0x01 },
	{ 0x0383, 0x01 },
	{ 0x0385, 0x01 },
	{ 0x0387, 0x01 },
	{ 0x0390, 0x00 },
	{ 0x0391, 0x11 },
	{ 0x0392, 0x00 },
	{ 0x0401, 0x00 },
	{ 0x0404, 0x00 },
	{ 0x0405, 0x10 },
	{ 0x4082, 0x01 },
	{ 0x4083, 0x01 },
	{ 0x7006, 0x04 },
	{ 0x0700, 0x00 },
	{ 0x3a63, 0x00 },
	{ 0x4100, 0xf8 },
	{ 0x4203, 0xff },
	{ 0x4344, 0x00 },
	{ 0x441c, 0x01 },
	{ 0x0340, 0x0c },
	{ 0x0341, 0x4a },
	{ 0x0342, 0x11 },
	{ 0x0343, 0xdc },
	{ 0x0344, 0x00 },
	{ 0x0345, 0x00 },
	{ 0x0346, 0x00 },
	{ 0x0347, 0x00 },
	{ 0x0348, 0x10 },
	{ 0x0349, 0x6f },
	{ 0x034a, 0x0c },
	{ 0x034b, 0x2f },
	{ 0x034c, 0x10 },
	{ 0x034d, 0x70 },
	{ 0x034e, 0x0c },
	{ 0x034f, 0x30 },
	{ 0x0350, 0x00 },
	{ 0x0351, 0x00 },
	{ 0x0352, 0x00 },
	{ 0x0353, 0x00 },
	{ 0x0354, 0x10 },
	{ 0x0355, 0x70 },
	{ 0x0356, 0x0c },
	{ 0x0357, 0x30 },
	{ 0x301d, 0x30 },
	{ 0x3310, 0x10 },
	{ 0x3311, 0x70 },
	{ 0x3312, 0x0c },
	{ 0x3313, 0x30 },
	{ 0x331c, 0x01 },
	{ 0x331d, 0x68 },
	{ 0x4084, 0x00 },
	{ 0x4085, 0x00 },
	{ 0x4086, 0x00 },
	{ 0x4087, 0x00 },
	{ 0x4400, 0x00 },
	{ 0x0830, 0x7f },
	{ 0x0831, 0x37 },
	{ 0x0832, 0x67 },
	{ 0x0833, 0x3f },
	{ 0x0834, 0x3f },
	{ 0x0835, 0x47 },
	{ 0x0836, 0xdf },
	{ 0x0837, 0x47 },
	{ 0x0839, 0x1f },
	{ 0x083a, 0x17 },
	{ 0x083b, 0x02 },
	{ 0x0202, 0x0c },
	{ 0x0203, 0x46 },
	{ 0x0205, 0x00 },
	{ 0x020e, 0x01 },
	{ 0x020f, 0x00 },
	{ 0x0210, 0x01 },
	{ 0x0211, 0x00 },
	{ 0x0212, 0x01 },
	{ 0x0213, 0x00 },
	{ 0x0214, 0x01 },
	{ 0x0215, 0x00 },
	{ 0x3a43, 0x01 },
	{ 0x0100, 0x01 },
};

static const struct regval_entry __maybe_unused imx135_video_regs[] = {
	{ 0x0100, 0x00 },
	{ 0x011e, 0x18 },
	{ 0x011f, 0x00 },
	{ 0x0301, 0x05 },
	{ 0x0303, 0x01 },
	{ 0x0305, 0x0c },
	{ 0x0309, 0x05 },
	{ 0x030b, 0x01 },
	{ 0x030c, 0x02 },
	{ 0x030d, 0x1c },
	{ 0x030e, 0x01 },
	{ 0x3a06, 0x11 },
	{ 0x0108, 0x03 },
	{ 0x0112, 0x0a },
	{ 0x0113, 0x0a },
	{ 0x0381, 0x01 },
	{ 0x0383, 0x01 },
	{ 0x0385, 0x01 },
	{ 0x0387, 0x01 },
	{ 0x0390, 0x01 },
	{ 0x0391, 0x22 },
	{ 0x0392, 0x00 },
	{ 0x0401, 0x00 },
	{ 0x0404, 0x00 },
	{ 0x0405, 0x10 },
	{ 0x4082, 0x01 },
	{ 0x4083, 0x01 },
	{ 0x7006, 0x04 },
	{ 0x0700, 0x00 },
	{ 0x3a63, 0x00 },
	{ 0x4100, 0xf8 },
	{ 0x4203, 0xff },
	{ 0x4344, 0x00 },
	{ 0x441c, 0x01 },
	{ 0x0340, 0x0c },
	{ 0x0341, 0x4a },
	{ 0x0342, 0x11 },
	{ 0x0343, 0xdc },
	{ 0x0344, 0x03 },
	{ 0x0345, 0x38 },
	{ 0x0346, 0x03 },
	{ 0x0347, 0x48 },
	{ 0x0348, 0x0d },
	{ 0x0349, 0x37 },
	{ 0x034a, 0x08 },
	{ 0x034b, 0xe7 },
	{ 0x034c, 0x05 },
	{ 0x034d, 0x00 },
	{ 0x034e, 0x02 },
	{ 0x034f, 0xd0 },
	{ 0x0350, 0x00 },
	{ 0x0351, 0x00 },
	{ 0x0352, 0x00 },
	{ 0x0353, 0x00 },
	{ 0x0354, 0x05 },
	{ 0x0355, 0x00 },
	{ 0x0356, 0x02 },
	{ 0x0357, 0xd0 },
	{ 0x301d, 0x30 },
	{ 0x3310, 0x05 },
	{ 0x3311, 0x00 },
	{ 0x3312, 0x02 },
	{ 0x3313, 0xd0 },
	{ 0x331c, 0x03 },
	{ 0x331d, 0xe8 },
	{ 0x4084, 0x00 },
	{ 0x4085, 0x00 },
	{ 0x4086, 0x00 },
	{ 0x4087, 0x00 },
	{ 0x4400, 0x00 },
	{ 0x0830, 0x6f },
	{ 0x0831, 0x27 },
	{ 0x0832, 0x47 },
	{ 0x0833, 0x27 },
	{ 0x0834, 0x27 },
	{ 0x0835, 0x27 },
	{ 0x0836, 0x8f },
	{ 0x0837, 0x37 },
	{ 0x0839, 0x1f },
	{ 0x083a, 0x17 },
	{ 0x083b, 0x02 },
	{ 0x0202, 0x03 },
	{ 0x0203, 0x0e },
	{ 0x0205, 0x00 },
	{ 0x020e, 0x01 },
	{ 0x020f, 0x00 },
	{ 0x0210, 0x01 },
	{ 0x0211, 0x00 },
	{ 0x0212, 0x01 },
	{ 0x0213, 0x00 },
	{ 0x0214, 0x01 },
	{ 0x0215, 0x00 },
	{ 0x3a43, 0x01 },
};

static const struct regval_entry __maybe_unused imx135_hs_video_regs[] = {
	{ 0x0100, 0x00 },
	{ 0x011e, 0x18 },
	{ 0x011f, 0x00 },
	{ 0x0301, 0x05 },
	{ 0x0303, 0x01 },
	{ 0x0305, 0x0c },
	{ 0x0309, 0x05 },
	{ 0x030b, 0x01 },
	{ 0x030c, 0x00 },
	{ 0x030d, 0xe6 },
	{ 0x030e, 0x01 },
	{ 0x3a06, 0x11 },
	{ 0x0108, 0x03 },
	{ 0x0112, 0x0a },
	{ 0x0113, 0x0a },
	{ 0x0381, 0x01 },
	{ 0x0383, 0x01 },
	{ 0x0385, 0x01 },
	{ 0x0387, 0x01 },
	{ 0x0390, 0x01 },
	{ 0x0391, 0x22 },
	{ 0x0392, 0x00 },
	{ 0x0401, 0x02 },
	{ 0x0404, 0x00 },
	{ 0x0405, 0x1a },
	{ 0x4082, 0x00 },
	{ 0x4083, 0x00 },
	{ 0x7006, 0x04 },
	{ 0x0700, 0x00 },
	{ 0x3a63, 0x00 },
	{ 0x4100, 0xf8 },
	{ 0x4203, 0xff },
	{ 0x4344, 0x00 },
	{ 0x441c, 0x01 },
	{ 0x0340, 0x0c },
	{ 0x0341, 0x4a },
	{ 0x0342, 0x11 },
	{ 0x0343, 0xdc },
	{ 0x0344, 0x00 },
	{ 0x0345, 0x18 },
	{ 0x0346, 0x01 },
	{ 0x0347, 0x88 },
	{ 0x0348, 0x10 },
	{ 0x0349, 0x57 },
	{ 0x034a, 0x0a },
	{ 0x034b, 0xab },
	{ 0x034c, 0x05 },
	{ 0x034d, 0x00 },
	{ 0x034e, 0x02 },
	{ 0x034f, 0xd0 },
	{ 0x0350, 0x00 },
	{ 0x0351, 0x00 },
	{ 0x0352, 0x00 },
	{ 0x0353, 0x00 },
	{ 0x0354, 0x08 },
	{ 0x0355, 0x20 },
	{ 0x0356, 0x04 },
	{ 0x0357, 0x92 },
	{ 0x301d, 0x30 },
	{ 0x3310, 0x05 },
	{ 0x3311, 0x00 },
	{ 0x3312, 0x02 },
	{ 0x3313, 0xd0 },
	{ 0x331c, 0x03 },
	{ 0x331d, 0xe8 },
	{ 0x4084, 0x05 },
	{ 0x4085, 0x00 },
	{ 0x4086, 0x02 },
	{ 0x4087, 0xd0 },
	{ 0x4400, 0x00 },
	{ 0x0830, 0x67 },
	{ 0x0831, 0x27 },
	{ 0x0832, 0x47 },
	{ 0x0833, 0x27 },
	{ 0x0834, 0x27 },
	{ 0x0835, 0x1f },
	{ 0x0836, 0x87 },
	{ 0x0837, 0x2f },
	{ 0x0839, 0x1f },
	{ 0x083a, 0x17 },
	{ 0x083b, 0x02 },
	{ 0x0202, 0x05 },
	{ 0x0203, 0x1c },
	{ 0x0205, 0x00 },
	{ 0x020e, 0x01 },
	{ 0x020f, 0x00 },
	{ 0x0210, 0x01 },
	{ 0x0211, 0x00 },
	{ 0x0212, 0x01 },
	{ 0x0213, 0x00 },
	{ 0x0214, 0x01 },
	{ 0x0215, 0x00 },
	{ 0x3a43, 0x01 },
	{ 0x0100, 0x01 },
};

static kal_uint16 read_cmos_sensor(kal_uint32 addr)
{
	kal_uint16 get_byte = 0;
	char pu_send_cmd[2] = { (char)(addr >> 8), (char)(addr & 0xff) };

	iReadRegI2C(pu_send_cmd, 2, (u8 *)&get_byte, 1, imgsensor.i2c_write_id);
	return get_byte;
}

static void write_cmos_sensor_8(kal_uint32 addr, kal_uint32 para)
{
	char pu_send_cmd[3] = { (char)(addr >> 8), (char)(addr & 0xff), (char)(para & 0xff) };

	iWriteRegI2C(pu_send_cmd, 3, imgsensor.i2c_write_id);
}

static void apply_reg_table(const struct regval_entry *tbl, size_t count)
{
	size_t i;

	for (i = 0; i < count; i++) {
		if (tbl[i].reg == 0xFFFF)
			mdelay(tbl[i].val);
		else
			write_cmos_sensor_8(tbl[i].reg, tbl[i].val);
	}
}

static kal_uint32 return_sensor_id(void)
{
	return ((read_cmos_sensor(0x0016) << 8) | read_cmos_sensor(0x0017));
}

static void set_dummy(void)
{
	write_cmos_sensor_8(0x0104, 0x01);
	write_cmos_sensor_8(0x0340, (imgsensor.frame_length >> 8) & 0xff);
	write_cmos_sensor_8(0x0341, imgsensor.frame_length & 0xff);
	write_cmos_sensor_8(0x0342, (imgsensor.line_length >> 8) & 0xff);
	write_cmos_sensor_8(0x0343, imgsensor.line_length & 0xff);
	write_cmos_sensor_8(0x0104, 0x00);
}

static void set_max_framerate(UINT16 framerate, kal_bool min_framelength_en)
{
	kal_uint32 frame_length = imgsensor.pclk / framerate * 10 / imgsensor.line_length;

	spin_lock(&imgsensor_drv_lock);
	imgsensor.frame_length = (frame_length > imgsensor.min_frame_length) ?
				 frame_length : imgsensor.min_frame_length;
	imgsensor.dummy_line = imgsensor.frame_length - imgsensor.min_frame_length;
	if (imgsensor.frame_length > imgsensor_info.max_frame_length) {
		imgsensor.frame_length = imgsensor_info.max_frame_length;
		imgsensor.dummy_line = imgsensor.frame_length - imgsensor.min_frame_length;
	}
	if (min_framelength_en)
		imgsensor.min_frame_length = imgsensor.frame_length;
	spin_unlock(&imgsensor_drv_lock);
	set_dummy();
}

static void set_shutter(kal_uint32 shutter)
{
	unsigned long flags;
	kal_uint16 realtime_fps;

	spin_lock_irqsave(&imgsensor_drv_lock, flags);
	imgsensor.shutter = shutter;
	spin_unlock_irqrestore(&imgsensor_drv_lock, flags);

	spin_lock(&imgsensor_drv_lock);
	if (shutter > imgsensor.min_frame_length - imgsensor_info.margin)
		imgsensor.frame_length = shutter + imgsensor_info.margin;
	else
		imgsensor.frame_length = imgsensor.min_frame_length;
	if (imgsensor.frame_length > imgsensor_info.max_frame_length)
		imgsensor.frame_length = imgsensor_info.max_frame_length;
	spin_unlock(&imgsensor_drv_lock);

	shutter = clamp_val(shutter, imgsensor_info.min_shutter,
			    imgsensor_info.max_frame_length - imgsensor_info.margin);

	if (imgsensor.autoflicker_en) {
		realtime_fps = imgsensor.pclk / imgsensor.line_length * 10 / imgsensor.frame_length;
		if (realtime_fps >= 297 && realtime_fps <= 305)
			set_max_framerate(296, 0);
		else if (realtime_fps >= 147 && realtime_fps <= 150)
			set_max_framerate(146, 0);
	}

	write_cmos_sensor_8(0x0104, 0x01);
	write_cmos_sensor_8(0x0340, (imgsensor.frame_length >> 8) & 0xff);
	write_cmos_sensor_8(0x0341, imgsensor.frame_length & 0xff);
	write_cmos_sensor_8(0x0202, (shutter >> 8) & 0xff);
	write_cmos_sensor_8(0x0203, shutter & 0xff);
	write_cmos_sensor_8(0x0104, 0x00);
}

static kal_uint16 set_gain(kal_uint16 gain)
{
	kal_uint16 reg_gain;

	gain = clamp_val(gain, BASEGAIN, 8 * BASEGAIN);
	reg_gain = 256 - (256 * BASEGAIN) / gain;

	spin_lock(&imgsensor_drv_lock);
	imgsensor.gain = reg_gain;
	spin_unlock(&imgsensor_drv_lock);

	write_cmos_sensor_8(0x0104, 0x01);
	write_cmos_sensor_8(0x0205, reg_gain & 0xff);
	write_cmos_sensor_8(0x0104, 0x00);
	return gain;
}

static kal_uint32 get_imgsensor_id(UINT32 *sensor_id)
{
	kal_uint8 i = 0, retry;

	while (imgsensor_info.i2c_addr_table[i] != 0xff) {
		spin_lock(&imgsensor_drv_lock);
		imgsensor.i2c_write_id = imgsensor_info.i2c_addr_table[i];
		spin_unlock(&imgsensor_drv_lock);
		retry = 2;
		do {
			*sensor_id = return_sensor_id();
			if (*sensor_id == imgsensor_info.sensor_id) {
				pr_info(PFX ": detected 0x%x at i2c 0x%x\n",
					*sensor_id, imgsensor.i2c_write_id);
				return ERROR_NONE;
			}
			retry--;
		} while (retry > 0);
		i++;
	}
	*sensor_id = 0xFFFFFFFF;
	return ERROR_SENSOR_CONNECT_FAIL;
}

static kal_uint32 open(void)
{
	UINT32 sensor_id = 0;

	if (get_imgsensor_id(&sensor_id) != ERROR_NONE)
		return ERROR_SENSOR_CONNECT_FAIL;

	apply_reg_table(imx135_init_regs, ARRAY_SIZE(imx135_init_regs));
	spin_lock(&imgsensor_drv_lock);
	imgsensor.autoflicker_en = KAL_FALSE;
	imgsensor.sensor_mode = IMGSENSOR_MODE_INIT;
	imgsensor.pclk = imgsensor_info.pre.pclk;
	imgsensor.frame_length = imgsensor_info.pre.framelength;
	imgsensor.line_length = imgsensor_info.pre.linelength;
	imgsensor.min_frame_length = imgsensor_info.pre.framelength;
	imgsensor.current_fps = imgsensor_info.pre.max_framerate;
	spin_unlock(&imgsensor_drv_lock);
	return ERROR_NONE;
}

static kal_uint32 close(void)
{
	write_cmos_sensor_8(0x0100, 0x00);
	return ERROR_NONE;
}

static kal_uint32 set_mode(enum IMGSENSOR_MODE mode, const struct imgsensor_mode_struct *m,
			   const struct regval_entry *tbl, size_t cnt)
{
	spin_lock(&imgsensor_drv_lock);
	imgsensor.sensor_mode = mode;
	imgsensor.pclk = m->pclk;
	imgsensor.line_length = m->linelength;
	imgsensor.frame_length = m->framelength;
	imgsensor.min_frame_length = m->framelength;
	imgsensor.autoflicker_en = KAL_FALSE;
	spin_unlock(&imgsensor_drv_lock);
	apply_reg_table(tbl, cnt);
	return ERROR_NONE;
}

static kal_uint32 get_resolution(MSDK_SENSOR_RESOLUTION_INFO_STRUCT *res)
{
	res->SensorFullWidth = imgsensor_info.cap.grabwindow_width;
	res->SensorFullHeight = imgsensor_info.cap.grabwindow_height;
	res->SensorPreviewWidth = imgsensor_info.pre.grabwindow_width;
	res->SensorPreviewHeight = imgsensor_info.pre.grabwindow_height;
	res->SensorVideoWidth = imgsensor_info.normal_video.grabwindow_width;
	res->SensorVideoHeight = imgsensor_info.normal_video.grabwindow_height;
	res->SensorHighSpeedVideoWidth = imgsensor_info.hs_video.grabwindow_width;
	res->SensorHighSpeedVideoHeight = imgsensor_info.hs_video.grabwindow_height;
	res->SensorSlimVideoWidth = imgsensor_info.slim_video.grabwindow_width;
	res->SensorSlimVideoHeight = imgsensor_info.slim_video.grabwindow_height;
	return ERROR_NONE;
}

static kal_uint32 get_info(enum MSDK_SCENARIO_ID_ENUM scenario_id,
			   MSDK_SENSOR_INFO_STRUCT *info,
			   MSDK_SENSOR_CONFIG_STRUCT *cfg)
{
	info->SensorClockPolarity = SENSOR_CLOCK_POLARITY_LOW;
	info->SensorClockFallingPolarity = SENSOR_CLOCK_POLARITY_LOW;
	info->SensorHsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	info->SensorVsyncPolarity = SENSOR_CLOCK_POLARITY_LOW;
	info->SensorInterruptDelayLines = 4;
	info->SensorResetActiveHigh = FALSE;
	info->SensorResetDelayCount = 5;
	info->SensroInterfaceType = imgsensor_info.sensor_interface_type;
	info->MIPIsensorType = imgsensor_info.mipi_sensor_type;
	info->SettleDelayMode = imgsensor_info.mipi_settle_delay_mode;
	info->SensorOutputDataFormat = imgsensor_info.sensor_output_dataformat;
	info->CaptureDelayFrame = imgsensor_info.cap_delay_frame;
	info->PreviewDelayFrame = imgsensor_info.pre_delay_frame;
	info->VideoDelayFrame = imgsensor_info.video_delay_frame;
	info->HighSpeedVideoDelayFrame = imgsensor_info.hs_video_delay_frame;
	info->SlimVideoDelayFrame = imgsensor_info.slim_video_delay_frame;
	info->SensorMasterClockSwitch = 0;
	info->SensorDrivingCurrent = imgsensor_info.isp_driving_current;
	info->AEShutDelayFrame = imgsensor_info.ae_shut_delay_frame;
	info->AESensorGainDelayFrame = imgsensor_info.ae_sensor_gain_delay_frame;
	info->AEISPGainDelayFrame = imgsensor_info.ae_ispGain_delay_frame;
	info->IHDR_Support = imgsensor_info.ihdr_support;
	info->IHDR_LE_FirstLine = imgsensor_info.ihdr_le_firstline;
	info->SensorModeNum = imgsensor_info.sensor_mode_num;
	info->SensorMIPILaneNumber = imgsensor_info.mipi_lane_num;
	info->SensorClockFreq = imgsensor_info.mclk;
	info->SensorClockDividCount = 3;
	info->SensorClockRisingCount = 0;
	info->SensorClockFallingCount = 2;
	info->SensorPixelClockCount = 3;
	info->SensorDataLatchCount = 2;
	info->MIPIDataLowPwr2HighSpeedTermDelayCount = 0;
	info->MIPICLKLowPwr2HighSpeedTermDelayCount = 0;
	info->SensorWidthSampling = 0;
	info->SensorHightSampling = 0;
	info->SensorPacketECCOrder = 1;
	info->FrameTimeDelayFrame = 2;
	info->SensorGrabStartX = imgsensor_info.pre.startx;
	info->SensorGrabStartY = imgsensor_info.pre.starty;
	info->MIPIDataLowPwr2HighSpeedSettleDelayCount = imgsensor_info.pre.mipi_data_lp2hs_settle_dc;
	return ERROR_NONE;
}

static kal_uint32 control(enum MSDK_SCENARIO_ID_ENUM scenario_id,
			  MSDK_SENSOR_EXPOSURE_WINDOW_STRUCT *win,
			  MSDK_SENSOR_CONFIG_STRUCT *cfg)
{
	spin_lock(&imgsensor_drv_lock);
	imgsensor.current_scenario_id = scenario_id;
	spin_unlock(&imgsensor_drv_lock);

	switch (scenario_id) {
	case MSDK_SCENARIO_ID_CAMERA_CAPTURE_JPEG:
		return set_mode(IMGSENSOR_MODE_CAPTURE, &imgsensor_info.cap,
				imx135_capture_regs, ARRAY_SIZE(imx135_capture_regs));
	case MSDK_SCENARIO_ID_VIDEO_PREVIEW:
		return set_mode(IMGSENSOR_MODE_VIDEO, &imgsensor_info.normal_video,
				imx135_capture_regs, ARRAY_SIZE(imx135_capture_regs));
	case MSDK_SCENARIO_ID_HIGH_SPEED_VIDEO:
	case MSDK_SCENARIO_ID_SLIM_VIDEO:
		return set_mode(IMGSENSOR_MODE_HIGH_SPEED_VIDEO, &imgsensor_info.hs_video,
				imx135_capture_regs, ARRAY_SIZE(imx135_capture_regs));
	case MSDK_SCENARIO_ID_CAMERA_PREVIEW:
	default:
		return set_mode(IMGSENSOR_MODE_PREVIEW, &imgsensor_info.pre,
				imx135_capture_regs, ARRAY_SIZE(imx135_capture_regs));
	}
}

static const struct imgsensor_mode_struct *mode_by_scenario(enum MSDK_SCENARIO_ID_ENUM s)
{
	return &imgsensor_info.pre;
}

static kal_uint32 feature_control(MSDK_SENSOR_FEATURE_ENUM feature_id,
				  UINT8 *feature_para,
				  UINT32 *feature_para_len)
{
	UINT16 *f16 = (UINT16 *)feature_para;
	UINT32 *f32 = (UINT32 *)feature_para;
	unsigned long long *f64 = (unsigned long long *)feature_para;
	struct SENSOR_WINSIZE_INFO_STRUCT *wininfo;
	const struct imgsensor_mode_struct *m;

	switch (feature_id) {
	case SENSOR_FEATURE_GET_PERIOD:
		*f16++ = imgsensor.line_length;
		*f16 = imgsensor.frame_length;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ:
		*f32 = imgsensor.pclk;
		*feature_para_len = 4;
		break;
	case SENSOR_FEATURE_GET_MIPI_PIXEL_RATE:
		m = mode_by_scenario((enum MSDK_SCENARIO_ID_ENUM)*f64);
		*(MUINT32 *)(uintptr_t)(*(f64 + 1)) = m->mipi_pixel_rate;
		break;
	case SENSOR_FEATURE_GET_PIXEL_RATE:
		m = mode_by_scenario((enum MSDK_SCENARIO_ID_ENUM)*f64);
		*(MUINT32 *)(uintptr_t)(*(f64 + 1)) =
			(m->pclk / (m->linelength - 80)) * m->grabwindow_width;
		break;
	case SENSOR_FEATURE_SET_ESHUTTER:
		set_shutter(*f64);
		break;
	case SENSOR_FEATURE_SET_GAIN:
		set_gain((UINT16)*f64);
		break;
	case SENSOR_FEATURE_SET_VIDEO_MODE:
		if (*f64)
			set_max_framerate((UINT16)(*f64 * 10), KAL_TRUE);
		break;
	case SENSOR_FEATURE_CHECK_SENSOR_ID:
		get_imgsensor_id(f32);
		break;
	case SENSOR_FEATURE_SET_AUTO_FLICKER_MODE:
		spin_lock(&imgsensor_drv_lock);
		imgsensor.autoflicker_en = (*(BOOL *)feature_para) ? KAL_TRUE : KAL_FALSE;
		spin_unlock(&imgsensor_drv_lock);
		break;
	case SENSOR_FEATURE_SET_MAX_FRAME_RATE_BY_SCENARIO:
		m = mode_by_scenario((enum MSDK_SCENARIO_ID_ENUM)*f64);
		if (*(f64 + 1) > 0) {
			kal_uint32 fl = m->pclk / (*(f64 + 1)) * 10 / m->linelength;
			spin_lock(&imgsensor_drv_lock);
			imgsensor.dummy_line = (fl > m->framelength) ? (fl - m->framelength) : 0;
			imgsensor.frame_length = m->framelength + imgsensor.dummy_line;
			imgsensor.min_frame_length = imgsensor.frame_length;
			spin_unlock(&imgsensor_drv_lock);
			if (imgsensor.frame_length > imgsensor.shutter)
				set_dummy();
		}
		break;
	case SENSOR_FEATURE_GET_DEFAULT_FRAME_RATE_BY_SCENARIO:
		m = mode_by_scenario((enum MSDK_SCENARIO_ID_ENUM)*f64);
		*(MUINT32 *)(uintptr_t)(*(f64 + 1)) = m->max_framerate;
		break;
	case SENSOR_FEATURE_GET_CROP_INFO:
		wininfo = (struct SENSOR_WINSIZE_INFO_STRUCT *)(uintptr_t)(*(f64 + 1));
		memcpy(wininfo, &imgsensor_winsize_info[0], sizeof(*wininfo));
		break;
	case SENSOR_FEATURE_SET_STREAMING_SUSPEND:
		write_cmos_sensor_8(0x0100, 0x00);
		break;
	case SENSOR_FEATURE_SET_STREAMING_RESUME:
		if (*f64 != 0)
			set_shutter(*f64);
		write_cmos_sensor_8(0x0100, 0x01);
		break;
	case SENSOR_FEATURE_GET_GAIN_RANGE_BY_SCENARIO:
		*(f64 + 1) = BASEGAIN;
		*(f64 + 2) = 8 * BASEGAIN;
		break;
	case SENSOR_FEATURE_GET_BASE_GAIN_ISO_AND_STEP:
		*(f64 + 0) = 100;
		*(f64 + 1) = BASEGAIN;
		*(f64 + 2) = 1;
		break;
	case SENSOR_FEATURE_GET_MIN_SHUTTER_BY_SCENARIO:
		*(f64 + 1) = imgsensor_info.min_shutter;
		break;
	case SENSOR_FEATURE_GET_PERIOD_BY_SCENARIO:
		m = mode_by_scenario((enum MSDK_SCENARIO_ID_ENUM)*f64);
		*(f64 + 1) = (m->framelength << 16) + m->linelength;
		break;
	case SENSOR_FEATURE_GET_PIXEL_CLOCK_FREQ_BY_SCENARIO:
		m = mode_by_scenario((enum MSDK_SCENARIO_ID_ENUM)*f64);
		*(f64 + 1) = m->pclk;
		break;
	default:
		break;
	}
	return ERROR_NONE;
}

static struct SENSOR_FUNCTION_STRUCT sensor_func = {
	open,
	get_info,
	get_resolution,
	feature_control,
	control,
	close,
};

UINT32 IMX135_MIPI_RAW_SensorInit(struct SENSOR_FUNCTION_STRUCT **pfFunc)
{
	if (pfFunc != NULL)
		*pfFunc = &sensor_func;
	return ERROR_NONE;
}
