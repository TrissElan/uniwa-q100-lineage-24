// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2021 MediaTek Inc.
 * Willsemi WL28661D 4-channel Camera LDO Regulator Driver
 * Reconstructed for UNIWA Q100 (MT6789)
 */

#include <linux/err.h>
#include <linux/gpio/consumer.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/regmap.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>
#include <linux/delay.h>

#define WL28661D_CHIP_REV		0x00
#define WL28661D_CURRENT_LIMIT		0x01
#define WL28661D_DISCHARGE_RESISTORS	0x02
#define WL28661D_LDO1_VOUT		0x03
#define WL28661D_LDO2_VOUT		0x04
#define WL28661D_LDO3_VOUT		0x05
#define WL28661D_LDO4_VOUT		0x06
#define WL28661D_LDO1_LDO2_SEQ		0x0a
#define WL28661D_LDO3_LDO4_SEQ		0x0b
#define WL28661D_LDO_EN			0x0e
#define WL28661D_SEQ_STATUS		0x0f

#define WL28661D_LDO1_VSEL_MASK		0xff
#define WL28661D_LDO2_VSEL_MASK		0xff
#define WL28661D_LDO3_VSEL_MASK		0xff
#define WL28661D_LDO4_VSEL_MASK		0xff

#define WL28661D_LDO1_EN_MASK		BIT(0)
#define WL28661D_LDO2_EN_MASK		BIT(1)
#define WL28661D_LDO3_EN_MASK		BIT(2)
#define WL28661D_LDO4_EN_MASK		BIT(3)

#define WL28661D_MAX_REGULATORS		4

enum wl28661d_regulators {
	WL28661D_REGULATOR_LDO1 = 0,
	WL28661D_REGULATOR_LDO2,
	WL28661D_REGULATOR_LDO3,
	WL28661D_REGULATOR_LDO4,
};

struct wl28661d_regulator {
	struct device *dev;
	struct regmap *regmap;
	const struct regulator_desc *rdesc[WL28661D_MAX_REGULATORS];
	struct regulator_dev *rdev[WL28661D_MAX_REGULATORS];
	int enable_gpio;
	int vin1_enable_gpio;
};

struct wl28661d_reg_init {
	u32 reg;
	u32 val;
};

static const struct wl28661d_reg_init wl28661d_init_regs[] = {
	{ 0x00, 0x00 },
	{ 0x01, 0x00 },
	{ 0x02, 0x00 },
	{ 0x03, 0x64 }, /* DVDD1 default 1.20V */
	{ 0x04, 0x64 }, /* DVDD2 default 1.20V */
	{ 0x05, 0x80 }, /* AVDD1 default 2.80V */
	{ 0x06, 0x80 }, /* AVDD2 default 2.80V */
	{ 0x07, 0x00 },
	{ 0x08, 0x00 },
	{ 0x09, 0x00 },
	{ 0x0a, 0x00 },
	{ 0x0b, 0x00 },
	{ 0x0c, 0x00 },
	{ 0x0d, 0x00 },
	{ 0x0e, 0x00 },
	{ 0x0f, 0x00 },
};

static const u32 wl28661d_ldo_regs[WL28661D_MAX_REGULATORS] = {
	WL28661D_LDO1_VOUT,
	WL28661D_LDO2_VOUT,
	WL28661D_LDO3_VOUT,
	WL28661D_LDO4_VOUT,
};

static const u32 wl28661d_ldo_defaults[WL28661D_MAX_REGULATORS] = {
	0x64,
	0x64,
	0x80,
	0x80,
};

static const struct regmap_range wl28661d_writeable_ranges[] = {
	regmap_reg_range(WL28661D_DISCHARGE_RESISTORS, WL28661D_SEQ_STATUS),
};

static const struct regmap_range wl28661d_readable_ranges[] = {
	regmap_reg_range(WL28661D_CHIP_REV, WL28661D_SEQ_STATUS),
};

static const struct regmap_range wl28661d_volatile_ranges[] = {
	regmap_reg_range(WL28661D_DISCHARGE_RESISTORS, WL28661D_SEQ_STATUS),
};

static const struct regmap_access_table wl28661d_writeable_table = {
	.yes_ranges = wl28661d_writeable_ranges,
	.n_yes_ranges = ARRAY_SIZE(wl28661d_writeable_ranges),
};

static const struct regmap_access_table wl28661d_readable_table = {
	.yes_ranges = wl28661d_readable_ranges,
	.n_yes_ranges = ARRAY_SIZE(wl28661d_readable_ranges),
};

static const struct regmap_access_table wl28661d_volatile_table = {
	.yes_ranges = wl28661d_volatile_ranges,
	.n_yes_ranges = ARRAY_SIZE(wl28661d_volatile_ranges),
};

static const struct regmap_config wl28661d_regmap_config = {
	.reg_bits = 8,
	.val_bits = 8,
	.max_register = WL28661D_SEQ_STATUS + 1,
	.wr_table = &wl28661d_writeable_table,
	.rd_table = &wl28661d_readable_table,
	.volatile_table = &wl28661d_volatile_table,
};

static int wl28661d_get_status(struct regulator_dev *rdev)
{
	struct wl28661d_regulator *chip = rdev_get_drvdata(rdev);
	int id = rdev_get_id(rdev);
	unsigned int val = 0;
	int ret;

	ret = regulator_is_enabled_regmap(rdev);
	if (ret < 0) {
		dev_info(chip->dev, "Failed to read enable register(%d)\n", ret);
		return ret;
	}
	if (!ret)
		return REGULATOR_STATUS_OFF;

	ret = regmap_read(chip->regmap, WL28661D_LDO_EN, &val);
	if (ret < 0) {
		dev_info(chip->dev, "Failed to read status register(%d)\n", ret);
		return ret;
	}

	return (val & BIT(id)) ? REGULATOR_STATUS_ON : REGULATOR_STATUS_OFF;
}

static const struct regulator_ops wl28661d_regl_ops = {
	.enable = regulator_enable_regmap,
	.disable = regulator_disable_regmap,
	.is_enabled = regulator_is_enabled_regmap,
	.list_voltage = regulator_list_voltage_linear,
	.map_voltage = regulator_map_voltage_linear,
	.get_voltage_sel = regulator_get_voltage_sel_regmap,
	.set_voltage_sel = regulator_set_voltage_sel_regmap,
	.get_status = wl28661d_get_status,
};

static int wl28661d_of_parse_cb(struct device_node *np,
				const struct regulator_desc *desc,
				struct regulator_config *config)
{
	int ena_gpio;

	ena_gpio = of_get_named_gpio(np, "enable-gpios", 0);
	if (gpio_is_valid(ena_gpio))
		config->ena_gpiod = gpio_to_desc(ena_gpio);

	return 0;
}

#define WL28661D_LDO_DESC(_id, _name, _supply, _min_uV, _step_uV, _vreg, _emask) \
	[WL28661D_REGULATOR_##_id] = {						\
		.name = _name,							\
		.supply_name = _supply,						\
		.of_match = of_match_ptr(_name),				\
		.regulators_node = of_match_ptr("regulators"),			\
		.of_parse_cb = wl28661d_of_parse_cb,				\
		.id = WL28661D_REGULATOR_##_id,					\
		.type = REGULATOR_VOLTAGE,					\
		.owner = THIS_MODULE,						\
		.ops = &wl28661d_regl_ops,					\
		.n_voltages = 256,						\
		.min_uV = _min_uV,						\
		.uV_step = _step_uV,						\
		.vsel_reg = _vreg,						\
		.vsel_mask = 0xff,						\
		.enable_reg = WL28661D_LDO_EN,					\
		.enable_mask = _emask,						\
	}

static const struct regulator_desc wl28661d_regls_desc[WL28661D_MAX_REGULATORS] = {
	WL28661D_LDO_DESC(LDO1, "dvdd1", "vin12", 600000, 6000,
			  WL28661D_LDO1_VOUT, WL28661D_LDO1_EN_MASK),
	WL28661D_LDO_DESC(LDO2, "dvdd2", "vin12", 600000, 6000,
			  WL28661D_LDO2_VOUT, WL28661D_LDO2_EN_MASK),
	WL28661D_LDO_DESC(LDO3, "avdd1", "vin34", 1200000, 12500,
			  WL28661D_LDO3_VOUT, WL28661D_LDO3_EN_MASK),
	WL28661D_LDO_DESC(LDO4, "avdd2", "vin34", 1200000, 12500,
			  WL28661D_LDO4_VOUT, WL28661D_LDO4_EN_MASK),
};

static int wl28661d_i2c_probe(struct i2c_client *client,
			      const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct wl28661d_regulator *chip;
	struct regulator_config config = { };
	struct device_node *np = dev->of_node;
	unsigned int val = 0;
	u8 read_val = 0;
	int i, ret;

	chip = devm_kzalloc(dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = dev;
	chip->enable_gpio = -EINVAL;
	chip->vin1_enable_gpio = -EINVAL;

	if (!np)
		np = of_find_node_by_name(NULL, "wl28661d");

	if (np) {
		chip->enable_gpio = of_get_named_gpio(np, "enable-gpios", 0);
		if (chip->enable_gpio < 0) {
			dev_err(dev, "failed to request enable GPIO: %d\n", chip->enable_gpio);
			return chip->enable_gpio;
		}

		ret = of_get_named_gpio(np, "vin1-supply", 0);
		if (ret >= 1 && ret < 512) {
			int gerr = devm_gpio_request_one(dev, ret,
							 GPIOF_OUT_INIT_HIGH,
							 "vin1_enable_gpio");
			if (gerr) {
				dev_info(dev, "GPIO(%d) request failed(%d)\n", ret, gerr);
				return gerr;
			}
			chip->vin1_enable_gpio = ret;
		}
	}

	msleep(10);

	ret = i2c_smbus_read_byte_data(client, WL28661D_CHIP_REV);
	if (ret < 0 && client->addr == 0x28) {
		client->addr = 0x20;
		ret = i2c_smbus_read_byte_data(client, WL28661D_CHIP_REV);
		if (ret >= 0)
			dev_info(dev, "wl28661d detected at fallback addr 0x%02x (rev=0x%02x)\n",
				 client->addr, ret);
		else
			client->addr = 0x28;
	}

	i2c_set_clientdata(client, chip);
	chip->regmap = devm_regmap_init_i2c(client, &wl28661d_regmap_config);
	if (IS_ERR(chip->regmap)) {
		ret = PTR_ERR(chip->regmap);
		dev_err(dev, "Failed to allocate register map: %d\n", ret);
		return ret;
	}

	for (i = 0; i < ARRAY_SIZE(wl28661d_init_regs); i++) {
		regmap_write(chip->regmap, wl28661d_init_regs[i].reg,
			     wl28661d_init_regs[i].val);
		regmap_read(chip->regmap, wl28661d_init_regs[i].reg, &val);
	}

	ret = regmap_write(chip->regmap, WL28661D_DISCHARGE_RESISTORS, 0x0f);
	if (ret < 0) {
		dev_err(dev, "Disable all DISCHARGE_RESISTORS output failed (%d)\n", ret);
		return ret;
	}

	ret = regmap_write(chip->regmap, WL28661D_LDO_EN, 0x00);
	if (ret < 0) {
		dev_err(dev, "Disable all LDO output failed (%d)\n", ret);
		return ret;
	}

	config.dev = dev;
	config.driver_data = chip;
	config.regmap = chip->regmap;

	for (i = 0; i < WL28661D_MAX_REGULATORS; i++) {
		chip->rdesc[i] = &wl28661d_regls_desc[i];

		ret = regmap_bulk_read(chip->regmap, wl28661d_ldo_regs[i],
				       &read_val, 1);
		if (ret < 0) {
			dev_err(dev, "Failed to read LDO%d register: %d\n", i + 1, ret);
			return ret;
		}

		ret = regmap_write(chip->regmap, wl28661d_ldo_regs[i],
				   wl28661d_ldo_defaults[i]);
		if (ret < 0) {
			dev_err(dev, "Failed to write initial voltage LDO%d: %d\n", i + 1, ret);
			return ret;
		}

		chip->rdev[i] = devm_regulator_register(dev, chip->rdesc[i], &config);
		if (IS_ERR(chip->rdev[i])) {
			ret = PTR_ERR(chip->rdev[i]);
			dev_err(dev, "Failed to register regulator(%s): %d\n",
				chip->rdesc[i]->name, ret);
			return ret;
		}
	}

	ret = regmap_write(chip->regmap, WL28661D_LDO4_VOUT, 0x80);
	if (ret < 0) {
		dev_err(dev, "Failed to write LDO4 default voltage: %d\n", ret);
		return ret;
	}

	dev_info(dev, "wl28661d regulator probe success\n");
	return 0;
}

static int wl28661d_i2c_remove(struct i2c_client *client)
{
	struct wl28661d_regulator *chip = i2c_get_clientdata(client);

	if (gpio_is_valid(chip->vin1_enable_gpio))
		gpio_direction_output(chip->vin1_enable_gpio, 0);
	return 0;
}

static const struct i2c_device_id wl28661d_i2c_id[] = {
	{ "wl28661d", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, wl28661d_i2c_id);

static const struct of_device_id wl28661d_of_match[] = {
	{ .compatible = "wl28661d" },
	{ }
};
MODULE_DEVICE_TABLE(of, wl28661d_of_match);

static struct i2c_driver wl28661d_regulator_driver = {
	.driver = {
		.name = "wl28661d",
		.of_match_table = of_match_ptr(wl28661d_of_match),
	},
	.probe = wl28661d_i2c_probe,
	.remove = wl28661d_i2c_remove,
	.id_table = wl28661d_i2c_id,
};
module_i2c_driver(wl28661d_regulator_driver);

MODULE_AUTHOR("Lu Tang <Lu.Tang@mediatek.com>");
MODULE_DESCRIPTION("Regulator driver for wl28661d");
MODULE_LICENSE("GPL v2");
