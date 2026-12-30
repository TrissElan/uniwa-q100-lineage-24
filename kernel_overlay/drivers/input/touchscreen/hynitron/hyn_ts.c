// SPDX-License-Identifier: GPL-2.0
/*
 * Hynitron CST66xx (CST3530) / CST76xx (CST5336) Touchscreen & Keypad Pad Driver
 * Reconstructed from UNIWA Q100 stock hynitron_touch.ko & hyt5336.ko protocol
 */

#include <linux/module.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/interrupt.h>
#include <linux/delay.h>
#include <linux/gpio.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/mutex.h>
#include <linux/notifier.h>
#include <linux/slab.h>
#if IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
#include "mtk_disp_notify.h"
#endif

#define HYN_MAX_POINTS		10
#define HYN_POINT_SIZE		5
#define HYN_HDR_SIZE		4
#define HYN_FIRST_READ_LEN	9 /* 4B header + 5B first point */

#define HYN_REG_REPORT		0xD0070000U
#define HYN_CMD_ACK		0xD00002ABU
#define HYN_CMD_SLEEP		0xD00001ABU
#define HYN_CMD_RST_INIT	0xD00003ABU

struct hyn_chip_cfg {
	const char *input_name;
	u16 runtime_addr;
	bool send_rst_cmd;
};

static const struct hyn_chip_cfg hyn_cst66xx_cfg = {
	.input_name = "hyn1_ts",
	.runtime_addr = 0x58,
	.send_rst_cmd = false,
};

static const struct hyn_chip_cfg hyn_cst76xx_cfg = {
	.input_name = "hyn2_ts_pad",
	.runtime_addr = 0x5b,
	.send_rst_cmd = true,
};

struct hyn_ts_data {
	struct i2c_client *client;
	struct device *dev;
	struct input_dev *input;
	struct mutex bus_lock;
	const struct hyn_chip_cfg *cfg;

	int rst_gpio;
	int irq_gpio;
	int dvdd_gpio;
	int irq_num;

	u32 max_touch_num;
	u32 x_max;
	u32 y_max;
	bool pos_swap;
	bool posx_reverse;
	bool posy_reverse;
	bool suspended;

#if IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
	struct notifier_block disp_notifier;
#endif
};

static int hyn_i2c_read(struct hyn_ts_data *ts, u8 *buf, u16 len)
{
	int ret;

	mutex_lock(&ts->bus_lock);
	ret = i2c_master_recv(ts->client, buf, len);
	mutex_unlock(&ts->bus_lock);
	return (ret == len) ? 0 : (ret < 0 ? ret : -EIO);
}

static int hyn_wr_reg(struct hyn_ts_data *ts, u32 reg, u8 reg_len,
		      u8 *rbuf, u16 rlen)
{
	u8 wbuf[4];
	int i, ret;

	for (i = 0; i < reg_len; i++)
		wbuf[i] = (reg >> (8 * (reg_len - 1 - i))) & 0xff;

	mutex_lock(&ts->bus_lock);
	if (rlen > 0 && rbuf) {
		struct i2c_msg msgs[2] = {
			{
				.addr = ts->client->addr,
				.flags = 0,
				.len = reg_len,
				.buf = wbuf,
			},
			{
				.addr = ts->client->addr,
				.flags = I2C_M_RD,
				.len = rlen,
				.buf = rbuf,
			},
		};
		ret = i2c_transfer(ts->client->adapter, msgs, 2);
		ret = (ret == 2) ? 0 : (ret < 0 ? ret : -EIO);
	} else {
		ret = i2c_master_send(ts->client, wbuf, reg_len);
		ret = (ret == reg_len) ? 0 : (ret < 0 ? ret : -EIO);
	}
	mutex_unlock(&ts->bus_lock);
	return ret;
}

static void hyn_hw_reset(struct hyn_ts_data *ts)
{
	if (!gpio_is_valid(ts->rst_gpio))
		return;

	gpio_set_value_cansleep(ts->rst_gpio, 0);
	msleep(10);
	gpio_set_value_cansleep(ts->rst_gpio, 1);
	msleep(50);

	if (ts->cfg && ts->cfg->send_rst_cmd)
		hyn_wr_reg(ts, HYN_CMD_RST_INIT, 4, NULL, 0);
}

static void hyn_release_all_touches(struct hyn_ts_data *ts)
{
	u32 i;

	for (i = 0; i < ts->max_touch_num; i++) {
		input_mt_slot(ts->input, i);
		input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
	}
	input_report_key(ts->input, BTN_TOUCH, 0);
	input_report_key(ts->input, BTN_TOOL_FINGER, 0);
	input_sync(ts->input);
}

static irqreturn_t hyn_irq_handler(int irq, void *dev_id)
{
	struct hyn_ts_data *ts = dev_id;
	u8 buf[HYN_HDR_SIZE + HYN_MAX_POINTS * HYN_POINT_SIZE + 8];
	u8 pkt_type, num_fingers, num_keys, total;
	u16 calc_sum, pkt_sum;
	u32 payload_len, i;
	int ret, attempt;
	bool any_down = false;
	u32 active_mask = 0;

	if (ts->suspended)
		return IRQ_HANDLED;

	for (attempt = 0; attempt < 2; attempt++) {
		memset(buf, 0, sizeof(buf));
		ret = hyn_wr_reg(ts, HYN_REG_REPORT, 4, buf, HYN_FIRST_READ_LEN);
		if (ret)
			continue;

		pkt_type = buf[2];
		num_fingers = buf[3] & 0x0f;
		num_keys = (buf[3] >> 4) & 0x0f;
		total = num_fingers + num_keys;
		if (total > HYN_MAX_POINTS)
			continue;

		payload_len = total * HYN_POINT_SIZE;
		if (total > 1) {
			ret = hyn_i2c_read(ts, buf + HYN_FIRST_READ_LEN,
					   payload_len - HYN_POINT_SIZE);
			if (ret)
				continue;
		}

		calc_sum = 0x55;
		for (i = 0; i < payload_len; i++)
			calc_sum += buf[HYN_HDR_SIZE + i];
		pkt_sum = buf[0] | ((u16)buf[1] << 8);

		if (calc_sum == pkt_sum)
			break;
	}

	/* Always acknowledge packet so controller clears INT line */
	hyn_wr_reg(ts, HYN_CMD_ACK, 4, NULL, 0);

	if (attempt == 2 || pkt_type != 0xff)
		return IRQ_HANDLED;

	for (i = 0; i < num_fingers; i++) {
		const u8 *p = buf + HYN_HDR_SIZE + (num_keys + i) * HYN_POINT_SIZE;
		u8 id = p[4] & 0x0f;
		u8 ev = (p[4] >> 4) & 0x0f;
		u32 x = p[0] | ((u32)(p[3] & 0x0f) << 8);
		u32 y = p[1] | ((u32)(p[3] & 0xf0) << 4);
		u8 pressure = p[2];

		if (id >= ts->max_touch_num)
			continue;

		if (ts->pos_swap)
			swap(x, y);
		if (ts->posx_reverse && ts->x_max > x)
			x = ts->x_max - x;
		if (ts->posy_reverse && ts->y_max > y)
			y = ts->y_max - y;

		if (ev != 0) {
			input_mt_slot(ts->input, id);
			input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, true);
			input_report_abs(ts->input, ABS_MT_POSITION_X, x);
			input_report_abs(ts->input, ABS_MT_POSITION_Y, y);
			input_report_abs(ts->input, ABS_MT_TOUCH_MAJOR,
					 pressure ? pressure : 1);
			input_report_abs(ts->input, ABS_MT_WIDTH_MAJOR,
					 pressure ? pressure : 1);
			input_report_abs(ts->input, ABS_MT_PRESSURE,
					 pressure ? pressure : 1);
			active_mask |= BIT(id);
			any_down = true;
		}
	}

	for (i = 0; i < ts->max_touch_num; i++) {
		if (!(active_mask & BIT(i))) {
			input_mt_slot(ts->input, i);
			input_mt_report_slot_state(ts->input, MT_TOOL_FINGER, false);
		}
	}

	input_report_key(ts->input, BTN_TOUCH, any_down ? 1 : 0);
	input_report_key(ts->input, BTN_TOOL_FINGER, any_down ? 1 : 0);
	input_sync(ts->input);
	return IRQ_HANDLED;
}

static void hyn_suspend_dev(struct hyn_ts_data *ts)
{
	if (ts->suspended)
		return;

	ts->suspended = true;
	disable_irq(ts->irq_num);
	hyn_release_all_touches(ts);
	hyn_wr_reg(ts, HYN_CMD_ACK, 4, NULL, 0);
	hyn_wr_reg(ts, HYN_CMD_SLEEP, 4, NULL, 0);
}

static void hyn_resume_dev(struct hyn_ts_data *ts)
{
	if (!ts->suspended)
		return;

	hyn_hw_reset(ts);
	ts->suspended = false;
	enable_irq(ts->irq_num);
}

#if IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
static int hyn_disp_notifier_cb(struct notifier_block *nb,
				unsigned long value, void *v)
{
	struct hyn_ts_data *ts = container_of(nb, struct hyn_ts_data, disp_notifier);
	int *data = (int *)v;

	if (!data)
		return 0;

	if (value == MTK_DISP_EARLY_EVENT_BLANK && *data == MTK_DISP_BLANK_POWERDOWN)
		hyn_suspend_dev(ts);
	else if (value == MTK_DISP_EVENT_BLANK && *data == MTK_DISP_BLANK_UNBLANK)
		hyn_resume_dev(ts);

	return 0;
}
#endif

static int hyn_parse_dt(struct hyn_ts_data *ts)
{
	struct device_node *np = ts->dev->of_node;
	u32 coords[4] = { 0, 0, 720, 672 };
	u32 val = 0;

	ts->rst_gpio = of_get_named_gpio(np, "reset-gpio", 0);
	ts->irq_gpio = of_get_named_gpio(np, "irq-gpio", 0);
	ts->dvdd_gpio = of_get_named_gpio(np, "dvdd-gpio", 0);

	if (of_property_read_u32(np, "max-touch-number", &ts->max_touch_num))
		ts->max_touch_num = 5;
	if (ts->max_touch_num == 0 || ts->max_touch_num > HYN_MAX_POINTS)
		ts->max_touch_num = 5;

	of_property_read_u32_array(np, "display-coords", coords, 4);
	ts->x_max = coords[2];
	ts->y_max = coords[3];

	if (!of_property_read_u32(np, "pos-swap", &val))
		ts->pos_swap = !!val;
	if (!of_property_read_u32(np, "posx-reverse", &val))
		ts->posx_reverse = !!val;
	if (!of_property_read_u32(np, "posy-reverse", &val))
		ts->posy_reverse = !!val;

	return 0;
}

static int hyn_ts_probe(struct i2c_client *client,
			const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct hyn_ts_data *ts;
	int ret;

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EIO;

	ts = devm_kzalloc(dev, sizeof(*ts), GFP_KERNEL);
	if (!ts)
		return -ENOMEM;

	ts->client = client;
	ts->dev = dev;
	ts->cfg = of_device_get_match_data(dev);
	if (!ts->cfg)
		ts->cfg = &hyn_cst66xx_cfg;
	mutex_init(&ts->bus_lock);
	i2c_set_clientdata(client, ts);

	/*
	 * Stock Q100 DT uses 0x15/0x2d for sysfs path stability while the
	 * Hynitron runtime I2C addresses are 0x58 (CST66xx) and 0x5b (CST76xx).
	 */
	if (ts->cfg->runtime_addr) {
		dev_info(dev, "switching %s runtime I2C addr 0x%02x -> 0x%02x\n",
			 ts->cfg->input_name, client->addr, ts->cfg->runtime_addr);
		client->addr = ts->cfg->runtime_addr;
	}

	hyn_parse_dt(ts);

	if (gpio_is_valid(ts->dvdd_gpio)) {
		ret = devm_gpio_request_one(dev, ts->dvdd_gpio,
					    GPIOF_OUT_INIT_HIGH, "hyn_dvdd");
		if (ret)
			return ret;
		msleep(5);
	}

	if (gpio_is_valid(ts->rst_gpio)) {
		ret = devm_gpio_request_one(dev, ts->rst_gpio,
					    GPIOF_OUT_INIT_HIGH, "hyn_rst");
		if (ret)
			return ret;
	}

	if (!gpio_is_valid(ts->irq_gpio)) {
		dev_err(dev, "invalid irq-gpio\n");
		return -EINVAL;
	}
	ret = devm_gpio_request_one(dev, ts->irq_gpio, GPIOF_IN, "hyn_irq");
	if (ret)
		return ret;

	hyn_hw_reset(ts);

	ts->input = devm_input_allocate_device(dev);
	if (!ts->input)
		return -ENOMEM;

	ts->input->name = ts->cfg->input_name;
	ts->input->id.bustype = BUS_I2C;
	ts->input->dev.parent = dev;

	__set_bit(EV_SYN, ts->input->evbit);
	__set_bit(EV_ABS, ts->input->evbit);
	__set_bit(EV_KEY, ts->input->evbit);
	__set_bit(BTN_TOUCH, ts->input->keybit);
	__set_bit(BTN_TOOL_FINGER, ts->input->keybit);
	__set_bit(INPUT_PROP_DIRECT, ts->input->propbit);

	ret = input_mt_init_slots(ts->input, ts->max_touch_num + 1, INPUT_MT_DIRECT);
	if (ret)
		return ret;

	input_set_abs_params(ts->input, ABS_MT_TRACKING_ID, 0, ts->max_touch_num, 0, 0);
	input_set_abs_params(ts->input, ABS_MT_POSITION_X, 0, ts->x_max, 0, 0);
	input_set_abs_params(ts->input, ABS_MT_POSITION_Y, 0, ts->y_max, 0, 0);
	input_set_abs_params(ts->input, ABS_MT_TOUCH_MAJOR, 0, 0xff, 0, 0);
	input_set_abs_params(ts->input, ABS_MT_WIDTH_MAJOR, 0, 0xc8, 0, 0);
	input_set_abs_params(ts->input, ABS_MT_PRESSURE, 0, 0xff, 0, 0);

	ret = input_register_device(ts->input);
	if (ret)
		return ret;

	ts->irq_num = gpio_to_irq(ts->irq_gpio);
	ret = devm_request_threaded_irq(dev, ts->irq_num, NULL, hyn_irq_handler,
					IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					ts->cfg->input_name, ts);
	if (ret) {
		dev_err(dev, "request_threaded_irq(%d) failed: %d\n", ts->irq_num, ret);
		return ret;
	}

#if IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
	ts->disp_notifier.notifier_call = hyn_disp_notifier_cb;
	mtk_disp_notifier_register(ts->cfg->input_name, &ts->disp_notifier);
#endif

	dev_info(dev, "%s probed (%ux%u, slots=%u, rev=%d/%d)\n",
		 ts->cfg->input_name, ts->x_max, ts->y_max,
		 ts->max_touch_num, ts->posx_reverse, ts->posy_reverse);
	return 0;
}

static int hyn_ts_remove(struct i2c_client *client)
{
	struct hyn_ts_data *ts = i2c_get_clientdata(client);

#if IS_ENABLED(CONFIG_DRM_MEDIATEK_V2)
	mtk_disp_notifier_unregister(&ts->disp_notifier);
#endif
	return 0;
}

static const struct i2c_device_id hyn_ts_id[] = {
	{ "hyn_ts", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, hyn_ts_id);

static const struct of_device_id hyn_of_match[] = {
	{ .compatible = "hyn,66xx", .data = &hyn_cst66xx_cfg },
	{ .compatible = "hyn,76xx", .data = &hyn_cst76xx_cfg },
	{ }
};
MODULE_DEVICE_TABLE(of, hyn_of_match);

static struct i2c_driver hyn_ts_driver = {
	.driver = {
		.name = "hyn_ts",
		.owner = THIS_MODULE,
		.of_match_table = hyn_of_match,
	},
	.probe = hyn_ts_probe,
	.remove = hyn_ts_remove,
	.id_table = hyn_ts_id,
};

module_i2c_driver(hyn_ts_driver);

MODULE_AUTHOR("Hynitron Driver Team");
MODULE_DESCRIPTION("Hynitron CST66xx/CST76xx Touchscreen Driver");
MODULE_LICENSE("GPL v2");
