// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019 MediaTek Inc.
 * BOE NV3051F 720x672 VDO DSI Panel Driver for UNIWA Q100 (MT6789)
 */

#include <drm/drm_modes.h>
#include <linux/delay.h>
#include <drm/drm_device.h>
#include <drm/drm_mipi_dsi.h>
#include <drm/drm_panel.h>
#include <linux/backlight.h>
#include <linux/of.h>
#include <linux/string.h>

extern int mtk_leds_set_brightness_direct(const char *name, int level);

static bool q100_is_kpoc_boot(void)
{
	static int cached = -1;
	struct device_node *chosen;
	const __le32 *atag;
	const char *bootargs = NULL;
	int len = 0;

	if (cached >= 0)
		return cached == 1;

	cached = 0;
	chosen = of_find_node_by_path("/chosen");
	if (chosen) {
		atag = of_get_property(chosen, "atag,boot", &len);
		if (atag && len >= (int)(3 * sizeof(u32))) {
			u32 mode = le32_to_cpu(atag[2]);
			if (mode == 8 || mode == 9)
				cached = 1;
		}
		if (!cached && !of_property_read_string(chosen, "bootargs", &bootargs) &&
		    bootargs && strstr(bootargs, "androidboot.mode=charger"))
			cached = 1;
		of_node_put(chosen);
	}
	return cached == 1;
}
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/module.h>
#include <linux/of_graph.h>
#include <linux/of_platform.h>
#include <linux/platform_device.h>
#include <video/mipi_display.h>
#include <video/of_videomode.h>
#include <video/videomode.h>

#define CONFIG_MTK_PANEL_EXT
#if defined(CONFIG_MTK_PANEL_EXT)
#include "../mediatek/mediatek_v2/mtk_drm_graphics_base.h"
#include "../mediatek/mediatek_v2/mtk_log.h"
#include "../mediatek/mediatek_v2/mtk_panel_ext.h"
#endif

struct lcm {
	struct device *dev;
	struct drm_panel panel;
	struct backlight_device *backlight;
	struct gpio_desc *power_gpio[3];
	struct gpio_desc *reset_gpio;
	struct gpio_desc *bias_pos;
	struct gpio_desc *bias_neg;
	bool prepared;
	bool enabled;
	unsigned int gate_ic;
	int error;
};

static struct i2c_client *_lcm_i2c_client;

static int _lcm_i2c_probe(struct i2c_client *client,
			  const struct i2c_device_id *id)
{
	_lcm_i2c_client = client;
	return 0;
}

static int _lcm_i2c_remove(struct i2c_client *client)
{
	_lcm_i2c_client = NULL;
	return 0;
}

static const struct i2c_device_id _lcm_i2c_id[] = {
	{ "I2C_LCD_BIAS", 0 },
	{ }
};

static const struct of_device_id _lcm_i2c_of_match[] = {
	{ .compatible = "mediatek,I2C_LCD_BIAS" },
	{ }
};

static struct i2c_driver _lcm_i2c_driver = {
	.id_table = _lcm_i2c_id,
	.probe = _lcm_i2c_probe,
	.remove = _lcm_i2c_remove,
	.driver = {
		.owner = THIS_MODULE,
		.name = "I2C_LCD_BIAS",
		.of_match_table = _lcm_i2c_of_match,
	},
};

static inline struct lcm *panel_to_lcm(struct drm_panel *panel)
{
	return container_of(panel, struct lcm, panel);
}

static void lcm_dcs_write(struct lcm *ctx, const void *data, size_t len)
{
	struct mipi_dsi_device *dsi = to_mipi_dsi_device(ctx->dev);
	ssize_t ret;
	const u8 *addr = data;

	if (ctx->error < 0)
		return;

	if ((int)*addr < 0xB0)
		ret = mipi_dsi_dcs_write_buffer(dsi, data, len);
	else
		ret = mipi_dsi_generic_write(dsi, data, len);
	if (ret < 0) {
		dev_err(ctx->dev, "error %zd writing seq: %ph\n", ret, data);
		ctx->error = ret;
	}
}

#define lcm_dcs_write_seq_static(ctx, seq...) \
	({ \
		static const u8 d[] = { seq }; \
		lcm_dcs_write(ctx, d, ARRAY_SIZE(d)); \
	})

static void lcm_panel_init(struct lcm *ctx)
{
	ctx->reset_gpio = devm_gpiod_get(ctx->dev, "reset", GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->reset_gpio)) {
		udelay(15000);
		gpiod_set_value(ctx->reset_gpio, 1);
		udelay(2000);
		gpiod_set_value(ctx->reset_gpio, 0);
		udelay(10000);
		gpiod_set_value(ctx->reset_gpio, 1);
		udelay(10000);
		devm_gpiod_put(ctx->dev, ctx->reset_gpio);
	}

	lcm_dcs_write_seq_static(ctx, 0xFF, 0x30);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x52);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x01);
	lcm_dcs_write_seq_static(ctx, 0xE3, 0x00);
	lcm_dcs_write_seq_static(ctx, 0x28, 0x5F);
	lcm_dcs_write_seq_static(ctx, 0x29, 0x02);
	lcm_dcs_write_seq_static(ctx, 0x2A, 0x9F);
	lcm_dcs_write_seq_static(ctx, 0x30, 0x58);
	lcm_dcs_write_seq_static(ctx, 0x37, 0x9C);
	lcm_dcs_write_seq_static(ctx, 0x38, 0xA7);
	lcm_dcs_write_seq_static(ctx, 0x39, 0x39);
	lcm_dcs_write_seq_static(ctx, 0x44, 0x00);
	lcm_dcs_write_seq_static(ctx, 0x49, 0x7C);
	lcm_dcs_write_seq_static(ctx, 0x59, 0xFE);
	lcm_dcs_write_seq_static(ctx, 0x5C, 0x00);
	lcm_dcs_write_seq_static(ctx, 0xA0, 0x52);
	lcm_dcs_write_seq_static(ctx, 0xA1, 0x50);
	lcm_dcs_write_seq_static(ctx, 0xA4, 0x9C);
	lcm_dcs_write_seq_static(ctx, 0xA7, 0x02);
	lcm_dcs_write_seq_static(ctx, 0xA8, 0x01);
	lcm_dcs_write_seq_static(ctx, 0xA9, 0x01);
	lcm_dcs_write_seq_static(ctx, 0xAA, 0xFC);
	lcm_dcs_write_seq_static(ctx, 0xAB, 0x28);
	lcm_dcs_write_seq_static(ctx, 0xAC, 0x06);
	lcm_dcs_write_seq_static(ctx, 0xAD, 0x06);
	lcm_dcs_write_seq_static(ctx, 0xAE, 0x06);
	lcm_dcs_write_seq_static(ctx, 0xAF, 0x03);
	lcm_dcs_write_seq_static(ctx, 0xB0, 0x08);
	lcm_dcs_write_seq_static(ctx, 0xB1, 0x26);
	lcm_dcs_write_seq_static(ctx, 0xB2, 0x28);
	lcm_dcs_write_seq_static(ctx, 0xB3, 0x28);
	lcm_dcs_write_seq_static(ctx, 0xB4, 0x03);
	lcm_dcs_write_seq_static(ctx, 0xB5, 0x08);
	lcm_dcs_write_seq_static(ctx, 0xB6, 0x26);
	lcm_dcs_write_seq_static(ctx, 0xB7, 0x08);
	lcm_dcs_write_seq_static(ctx, 0xB8, 0x26);
	lcm_dcs_write_seq_static(ctx, 0xC0, 0x00);
	lcm_dcs_write_seq_static(ctx, 0xC1, 0x00);
	lcm_dcs_write_seq_static(ctx, 0xC2, 0x00);
	lcm_dcs_write_seq_static(ctx, 0xC3, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x30);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x52);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x02);
	lcm_dcs_write_seq_static(ctx, 0xB0, 0x02);
	lcm_dcs_write_seq_static(ctx, 0xB1, 0x10);
	lcm_dcs_write_seq_static(ctx, 0xB2, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0xB3, 0x35);
	lcm_dcs_write_seq_static(ctx, 0xB4, 0x37);
	lcm_dcs_write_seq_static(ctx, 0xB5, 0x3C);
	lcm_dcs_write_seq_static(ctx, 0xB6, 0x1A);
	lcm_dcs_write_seq_static(ctx, 0xB7, 0x38);
	lcm_dcs_write_seq_static(ctx, 0xB8, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0xB9, 0x05);
	lcm_dcs_write_seq_static(ctx, 0xBA, 0x11);
	lcm_dcs_write_seq_static(ctx, 0xBB, 0x11);
	lcm_dcs_write_seq_static(ctx, 0xBC, 0x13);
	lcm_dcs_write_seq_static(ctx, 0xBD, 0x14);
	lcm_dcs_write_seq_static(ctx, 0xBE, 0x16);
	lcm_dcs_write_seq_static(ctx, 0xBF, 0x0C);
	lcm_dcs_write_seq_static(ctx, 0xC0, 0x17);
	lcm_dcs_write_seq_static(ctx, 0xC1, 0x06);
	lcm_dcs_write_seq_static(ctx, 0xD0, 0x02);
	lcm_dcs_write_seq_static(ctx, 0xD1, 0x10);
	lcm_dcs_write_seq_static(ctx, 0xD2, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0xD3, 0x35);
	lcm_dcs_write_seq_static(ctx, 0xD4, 0x37);
	lcm_dcs_write_seq_static(ctx, 0xD5, 0x3C);
	lcm_dcs_write_seq_static(ctx, 0xD6, 0x1A);
	lcm_dcs_write_seq_static(ctx, 0xD7, 0x39);
	lcm_dcs_write_seq_static(ctx, 0xD8, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0xD9, 0x05);
	lcm_dcs_write_seq_static(ctx, 0xDA, 0x11);
	lcm_dcs_write_seq_static(ctx, 0xDB, 0x11);
	lcm_dcs_write_seq_static(ctx, 0xDC, 0x13);
	lcm_dcs_write_seq_static(ctx, 0xDD, 0x14);
	lcm_dcs_write_seq_static(ctx, 0xDE, 0x16);
	lcm_dcs_write_seq_static(ctx, 0xDF, 0x0C);
	lcm_dcs_write_seq_static(ctx, 0xE0, 0x17);
	lcm_dcs_write_seq_static(ctx, 0xE1, 0x06);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x30);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x52);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x03);
	lcm_dcs_write_seq_static(ctx, 0x00, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x01, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x02, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x03, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x04, 0x81);
	lcm_dcs_write_seq_static(ctx, 0x06, 0x26);
	lcm_dcs_write_seq_static(ctx, 0x07, 0x02);
	lcm_dcs_write_seq_static(ctx, 0x08, 0x8A);
	lcm_dcs_write_seq_static(ctx, 0x09, 0x89);
	lcm_dcs_write_seq_static(ctx, 0x0A, 0x88);
	lcm_dcs_write_seq_static(ctx, 0x0B, 0x87);
	lcm_dcs_write_seq_static(ctx, 0x20, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x21, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x22, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x23, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x24, 0x81);
	lcm_dcs_write_seq_static(ctx, 0x26, 0x26);
	lcm_dcs_write_seq_static(ctx, 0x27, 0x02);
	lcm_dcs_write_seq_static(ctx, 0x28, 0x22);
	lcm_dcs_write_seq_static(ctx, 0x2A, 0xAA);
	lcm_dcs_write_seq_static(ctx, 0x2B, 0xAA);
	lcm_dcs_write_seq_static(ctx, 0xE0, 0x7A);
	lcm_dcs_write_seq_static(ctx, 0x30, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x31, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x32, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x33, 0x2A);
	lcm_dcs_write_seq_static(ctx, 0x34, 0x81);
	lcm_dcs_write_seq_static(ctx, 0x35, 0x26);
	lcm_dcs_write_seq_static(ctx, 0x37, 0x13);
	lcm_dcs_write_seq_static(ctx, 0x40, 0x87);
	lcm_dcs_write_seq_static(ctx, 0x41, 0x86);
	lcm_dcs_write_seq_static(ctx, 0x42, 0x85);
	lcm_dcs_write_seq_static(ctx, 0x43, 0x84);
	lcm_dcs_write_seq_static(ctx, 0x44, 0x22);
	lcm_dcs_write_seq_static(ctx, 0x45, 0xA1);
	lcm_dcs_write_seq_static(ctx, 0x46, 0xA2);
	lcm_dcs_write_seq_static(ctx, 0x47, 0x22);
	lcm_dcs_write_seq_static(ctx, 0x48, 0xA3);
	lcm_dcs_write_seq_static(ctx, 0x49, 0xA4);
	lcm_dcs_write_seq_static(ctx, 0x50, 0x83);
	lcm_dcs_write_seq_static(ctx, 0x51, 0x82);
	lcm_dcs_write_seq_static(ctx, 0x52, 0x81);
	lcm_dcs_write_seq_static(ctx, 0x53, 0x00);
	lcm_dcs_write_seq_static(ctx, 0x54, 0x22);
	lcm_dcs_write_seq_static(ctx, 0x55, 0xA5);
	lcm_dcs_write_seq_static(ctx, 0x56, 0xA6);
	lcm_dcs_write_seq_static(ctx, 0x57, 0x22);
	lcm_dcs_write_seq_static(ctx, 0x58, 0xA7);
	lcm_dcs_write_seq_static(ctx, 0x59, 0xA8);
	lcm_dcs_write_seq_static(ctx, 0x80, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0x81, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0x82, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0x83, 0x02);
	lcm_dcs_write_seq_static(ctx, 0x84, 0x05);
	lcm_dcs_write_seq_static(ctx, 0x85, 0x04);
	lcm_dcs_write_seq_static(ctx, 0x86, 0x07);
	lcm_dcs_write_seq_static(ctx, 0x87, 0x06);
	lcm_dcs_write_seq_static(ctx, 0x88, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0x89, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0x8A, 0x01);
	lcm_dcs_write_seq_static(ctx, 0x8B, 0x00);
	lcm_dcs_write_seq_static(ctx, 0x96, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0x97, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0x98, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0x99, 0x02);
	lcm_dcs_write_seq_static(ctx, 0x9A, 0x05);
	lcm_dcs_write_seq_static(ctx, 0x9B, 0x04);
	lcm_dcs_write_seq_static(ctx, 0x9C, 0x07);
	lcm_dcs_write_seq_static(ctx, 0x9D, 0x06);
	lcm_dcs_write_seq_static(ctx, 0x9E, 0x0F);
	lcm_dcs_write_seq_static(ctx, 0x9F, 0x0E);
	lcm_dcs_write_seq_static(ctx, 0xA0, 0x01);
	lcm_dcs_write_seq_static(ctx, 0xA1, 0x00);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x30);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x52);
	lcm_dcs_write_seq_static(ctx, 0xFF, 0x00);
	lcm_dcs_write_seq_static(ctx, 0x36, 0x01);
	lcm_dcs_write_seq_static(ctx, 0x35, 0x00);
	lcm_dcs_write_seq_static(ctx, 0x11);
	msleep(120);
	lcm_dcs_write_seq_static(ctx, 0x29);
	msleep(20);
}

static int lcm_disable(struct drm_panel *panel)
{
	struct lcm *ctx = panel_to_lcm(panel);

	if (!ctx->enabled)
		return 0;

	if (ctx->backlight) {
		ctx->backlight->props.power = FB_BLANK_POWERDOWN;
		backlight_update_status(ctx->backlight);
	} else if (q100_is_kpoc_boot()) {
		mtk_leds_set_brightness_direct("lcd-backlight", 0);
	}

	ctx->enabled = false;
	return 0;
}

static int lcm_unprepare(struct drm_panel *panel)
{
	struct lcm *ctx = panel_to_lcm(panel);

	if (!ctx->prepared)
		return 0;

	lcm_dcs_write_seq_static(ctx, 0x28);
	msleep(20);
	lcm_dcs_write_seq_static(ctx, 0x10);
	msleep(120);

	ctx->reset_gpio = devm_gpiod_get(ctx->dev, "reset", GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->reset_gpio)) {
		gpiod_set_value(ctx->reset_gpio, 0);
		msleep(50);
		devm_gpiod_put(ctx->dev, ctx->reset_gpio);
	}

	if (ctx->gate_ic == 0) {
		ctx->bias_neg = devm_gpiod_get_index(ctx->dev, "bias", 1, GPIOD_OUT_HIGH);
		if (!IS_ERR(ctx->bias_neg)) {
			gpiod_set_value(ctx->bias_neg, 0);
			devm_gpiod_put(ctx->dev, ctx->bias_neg);
		}
		udelay(2000);

		ctx->bias_pos = devm_gpiod_get_index(ctx->dev, "bias", 0, GPIOD_OUT_HIGH);
		if (!IS_ERR(ctx->bias_pos)) {
			gpiod_set_value(ctx->bias_pos, 0);
			devm_gpiod_put(ctx->dev, ctx->bias_pos);
		}
	}

	ctx->power_gpio[0] = devm_gpiod_get_index(ctx->dev, "power", 0, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[0])) {
		gpiod_set_value(ctx->power_gpio[0], 0);
		devm_gpiod_put(ctx->dev, ctx->power_gpio[0]);
	}
	ctx->power_gpio[1] = devm_gpiod_get_index(ctx->dev, "power", 1, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[1])) {
		gpiod_set_value(ctx->power_gpio[1], 0);
		devm_gpiod_put(ctx->dev, ctx->power_gpio[1]);
	}
	udelay(4000);

	ctx->error = 0;
	ctx->prepared = false;
	return 0;
}

static int lcm_prepare(struct drm_panel *panel)
{
	struct lcm *ctx = panel_to_lcm(panel);
	int ret;

	if (ctx->prepared)
		return 0;

	ctx->power_gpio[0] = devm_gpiod_get_index(ctx->dev, "power", 0, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[0])) {
		gpiod_set_value(ctx->power_gpio[0], 1);
		devm_gpiod_put(ctx->dev, ctx->power_gpio[0]);
	}
	ctx->power_gpio[1] = devm_gpiod_get_index(ctx->dev, "power", 1, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[1])) {
		gpiod_set_value(ctx->power_gpio[1], 1);
		devm_gpiod_put(ctx->dev, ctx->power_gpio[1]);
	}
	udelay(4000);

	if (ctx->gate_ic == 0) {
		ctx->bias_pos = devm_gpiod_get_index(ctx->dev, "bias", 0, GPIOD_OUT_HIGH);
		if (!IS_ERR(ctx->bias_pos)) {
			gpiod_set_value(ctx->bias_pos, 1);
			devm_gpiod_put(ctx->dev, ctx->bias_pos);
		}
		udelay(4000);

		ctx->bias_neg = devm_gpiod_get_index(ctx->dev, "bias", 1, GPIOD_OUT_HIGH);
		if (!IS_ERR(ctx->bias_neg)) {
			gpiod_set_value(ctx->bias_neg, 1);
			devm_gpiod_put(ctx->dev, ctx->bias_neg);
		}
	}

	if (_lcm_i2c_client) {
		u8 cmd0[2] = { 0x00, 0x14 };
		u8 cmd1[2] = { 0x01, 0x14 };

		i2c_master_send(_lcm_i2c_client, cmd0, sizeof(cmd0));
		i2c_master_send(_lcm_i2c_client, cmd1, sizeof(cmd1));
	}

	lcm_panel_init(ctx);

	ret = ctx->error;
	if (ret < 0)
		lcm_unprepare(panel);

	ctx->prepared = true;
#ifdef CONFIG_MTK_PANEL_EXT
	mtk_panel_tch_rst(panel);
#endif
	return ret;
}

static int lcm_enable(struct drm_panel *panel)
{
	struct lcm *ctx = panel_to_lcm(panel);

	if (ctx->enabled)
		return 0;

	if (ctx->backlight) {
		ctx->backlight->props.power = FB_BLANK_UNBLANK;
		backlight_update_status(ctx->backlight);
	} else if (q100_is_kpoc_boot()) {
		mtk_leds_set_brightness_direct("lcd-backlight", 128);
	}

	ctx->enabled = true;
	return 0;
}

#define HAC (720)
#define HFP (46)
#define HSA (4)
#define HBP (44)
#define VAC (672)
#define VFP (16)
#define VSA (4)
#define VBP (16)

static const struct drm_display_mode default_mode = {
	.clock = 34663,
	.hdisplay = HAC,
	.hsync_start = HAC + HFP,
	.hsync_end = HAC + HFP + HSA,
	.htotal = HAC + HFP + HSA + HBP,
	.vdisplay = VAC,
	.vsync_start = VAC + VFP,
	.vsync_end = VAC + VFP + VSA,
	.vtotal = VAC + VFP + VSA + VBP,
};

#if defined(CONFIG_MTK_PANEL_EXT)
static int panel_ext_reset(struct drm_panel *panel, int on)
{
	struct lcm *ctx = panel_to_lcm(panel);

	ctx->reset_gpio = devm_gpiod_get(ctx->dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->reset_gpio)) {
		dev_err(ctx->dev, "%s: cannot get reset_gpio %ld\n",
			__func__, PTR_ERR(ctx->reset_gpio));
		return PTR_ERR(ctx->reset_gpio);
	}
	gpiod_set_value(ctx->reset_gpio, on);
	devm_gpiod_put(ctx->dev, ctx->reset_gpio);
	return 0;
}

static int panel_ata_check(struct drm_panel *panel)
{
	return 1;
}

static struct mtk_panel_params ext_params = {
	.pll_clk = 110,
	.cust_esd_check = 1,
	.esd_check_enable = 1,
	.lcm_esd_check_table[0] = {
		.cmd = 0x0A,
		.count = 1,
		.para_list[0] = 0x9C,
	},
};

static struct mtk_panel_funcs ext_funcs = {
	.reset = panel_ext_reset,
	.ata_check = panel_ata_check,
};
#endif

static int lcm_get_modes(struct drm_panel *panel,
			 struct drm_connector *connector)
{
	struct drm_display_mode *mode;

	mode = drm_mode_duplicate(connector->dev, &default_mode);
	if (!mode) {
		dev_err(connector->dev->dev, "failed to add mode %ux%u@%u\n",
			default_mode.hdisplay, default_mode.vdisplay,
			drm_mode_vrefresh(&default_mode));
		return -ENOMEM;
	}

	drm_mode_set_name(mode);
	mode->type = DRM_MODE_TYPE_DRIVER | DRM_MODE_TYPE_PREFERRED;
	drm_mode_probed_add(connector, mode);

	connector->display_info.width_mm = 64;
	connector->display_info.height_mm = 60;
	return 1;
}

static const struct drm_panel_funcs lcm_drm_funcs = {
	.disable = lcm_disable,
	.unprepare = lcm_unprepare,
	.prepare = lcm_prepare,
	.enable = lcm_enable,
	.get_modes = lcm_get_modes,
};

static int lcm_probe(struct mipi_dsi_device *dsi)
{
	struct device *dev = &dsi->dev;
	struct device_node *dsi_node, *remote_node = NULL, *endpoint = NULL;
	struct device_node *backlight;
	struct lcm *ctx;
	unsigned int value = 0;
	int ret;

	i2c_add_driver(&_lcm_i2c_driver);

	dsi_node = of_get_parent(dev->of_node);
	if (dsi_node) {
		endpoint = of_graph_get_next_endpoint(dsi_node, NULL);
		if (endpoint) {
			remote_node = of_graph_get_remote_port_parent(endpoint);
			if (!remote_node) {
				pr_info("No panel connected, skip probe lcm\n");
				return -ENODEV;
			}
		}
	}
	if (remote_node != dev->of_node) {
		pr_info("%s+ skip probe due to not current lcm\n", __func__);
		return -ENODEV;
	}

	ctx = devm_kzalloc(dev, sizeof(*ctx), GFP_KERNEL);
	if (!ctx)
		return -ENOMEM;

	mipi_dsi_set_drvdata(dsi, ctx);
	ctx->dev = dev;
	dsi->lanes = 4;
	dsi->format = MIPI_DSI_FMT_RGB888;
	dsi->mode_flags = MIPI_DSI_MODE_VIDEO | MIPI_DSI_MODE_VIDEO_SYNC_PULSE |
			  MIPI_DSI_MODE_LPM | MIPI_DSI_MODE_EOT_PACKET |
			  MIPI_DSI_CLOCK_NON_CONTINUOUS;

	if (!of_property_read_u32(dev->of_node, "gate-ic", &value))
		ctx->gate_ic = value;

	backlight = of_parse_phandle(dev->of_node, "backlight", 0);
	if (backlight) {
		ctx->backlight = of_find_backlight_by_node(backlight);
		of_node_put(backlight);
		if (!ctx->backlight)
			return -EPROBE_DEFER;
	}

	ctx->reset_gpio = devm_gpiod_get(dev, "reset", GPIOD_OUT_HIGH);
	if (IS_ERR(ctx->reset_gpio)) {
		dev_err(dev, "%s: cannot get reset-gpios %ld\n",
			__func__, PTR_ERR(ctx->reset_gpio));
		return PTR_ERR(ctx->reset_gpio);
	}
	devm_gpiod_put(dev, ctx->reset_gpio);

	ctx->power_gpio[0] = devm_gpiod_get_index(dev, "power", 0, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[0]))
		devm_gpiod_put(dev, ctx->power_gpio[0]);
	ctx->power_gpio[1] = devm_gpiod_get_index(dev, "power", 1, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[1]))
		devm_gpiod_put(dev, ctx->power_gpio[1]);
	ctx->power_gpio[2] = devm_gpiod_get_index(dev, "power", 2, GPIOD_OUT_HIGH);
	if (!IS_ERR(ctx->power_gpio[2]))
		devm_gpiod_put(dev, ctx->power_gpio[2]);

	if (ctx->gate_ic == 0) {
		ctx->bias_pos = devm_gpiod_get_index(dev, "bias", 0, GPIOD_OUT_HIGH);
		if (!IS_ERR(ctx->bias_pos))
			devm_gpiod_put(dev, ctx->bias_pos);
		ctx->bias_neg = devm_gpiod_get_index(dev, "bias", 1, GPIOD_OUT_HIGH);
		if (!IS_ERR(ctx->bias_neg))
			devm_gpiod_put(dev, ctx->bias_neg);
	}

	ctx->prepared = true;
	ctx->enabled = true;

	drm_panel_init(&ctx->panel, dev, &lcm_drm_funcs, DRM_MODE_CONNECTOR_DSI);
	drm_panel_add(&ctx->panel);

	ret = mipi_dsi_attach(dsi);
	if (ret < 0)
		drm_panel_remove(&ctx->panel);

#if defined(CONFIG_MTK_PANEL_EXT)
	mtk_panel_tch_handle_reg(&ctx->panel);
	ret = mtk_panel_ext_create(dev, &ext_params, &ext_funcs, &ctx->panel);
	if (ret < 0)
		return ret;
#endif
	pr_info("%s-\n", __func__);
	return ret;
}

static int lcm_remove(struct mipi_dsi_device *dsi)
{
	struct lcm *ctx = mipi_dsi_get_drvdata(dsi);
#if defined(CONFIG_MTK_PANEL_EXT)
	struct mtk_panel_ctx *ext_ctx = find_panel_ctx(&ctx->panel);
#endif

	mipi_dsi_detach(dsi);
	drm_panel_remove(&ctx->panel);
#if defined(CONFIG_MTK_PANEL_EXT)
	mtk_panel_detach(ext_ctx);
	mtk_panel_remove(ext_ctx);
#endif
	i2c_del_driver(&_lcm_i2c_driver);
	return 0;
}

static const struct of_device_id lcm_of_match[] = {
	{ .compatible = "nv3051f,hd672,dsi,vdo,boe" },
	{ }
};
MODULE_DEVICE_TABLE(of, lcm_of_match);

static struct mipi_dsi_driver lcm_driver = {
	.probe = lcm_probe,
	.remove = lcm_remove,
	.driver = {
		.name = "panel-nv3051f-hd672-dsi-vdo-boe",
		.owner = THIS_MODULE,
		.of_match_table = lcm_of_match,
	},
};

module_mipi_dsi_driver(lcm_driver);

MODULE_AUTHOR("Yi-Lun Wang <Yi-Lun.Wang@mediatek.com>");
MODULE_DESCRIPTION("nv3051f VDO LCD Panel Driver");
MODULE_LICENSE("GPL v2");
