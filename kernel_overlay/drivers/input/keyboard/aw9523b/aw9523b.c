// SPDX-License-Identifier: GPL-2.0
/*
 * Awinic AW9523B I2C Matrix Keyboard Driver
 * Reconstructed from UNIWA Q100 stock key_map and register protocol
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/workqueue.h>
#include <linux/errno.h>
#include <linux/pm.h>
#include <linux/input.h>
#include <linux/i2c.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/of_gpio.h>
#include <linux/slab.h>
#include <linux/hrtimer.h>
#include "aw9523b.h"

#define AW9523B_DRIVER_VERSION	"V1.13.0"

/* Exact 64-entry key_map from UNIWA Q100 stock aw9523b.ko (4 rows x 10 cols active) */
static const struct aw9523b_key_state key_map[] = {
	{ "SHIFT",     KEY_LEFTSHIFT,  0 }, /*  0 */
	{ "F14",       KEY_F14,        0 }, /*  1 */
	{ "BACK",      KEY_BACK,       0 }, /*  2 */
	{ "HOME",      580,            0 }, /*  3: KEY_APPSELECT / Q100 HOME */
	{ "FN",        KEY_HOMEPAGE,   0 }, /*  4 */
	{ "ATL",       KEY_LEFTALT,    0 }, /*  5 */
	{ "F1",        KEY_F1,         0 }, /*  6 */
	{ "F2",        KEY_F2,         0 }, /*  7 */
	{ "W",         KEY_W,          0 }, /*  8 */
	{ "E",         KEY_E,          0 }, /*  9 */

	{ "Q",         KEY_Q,          0 }, /* 10 */
	{ "W",         KEY_W,          0 }, /* 11 */
	{ "E",         KEY_E,          0 }, /* 12 */
	{ "R",         KEY_R,          0 }, /* 13 */
	{ "T",         KEY_T,          0 }, /* 14 */
	{ "Y",         KEY_Y,          0 }, /* 15 */
	{ "U",         KEY_U,          0 }, /* 16 */
	{ "I",         KEY_I,          0 }, /* 17 */
	{ "O",         KEY_O,          0 }, /* 18 */
	{ "P",         KEY_P,          0 }, /* 19 */

	{ "A",         KEY_A,          0 }, /* 20 */
	{ "S",         KEY_S,          0 }, /* 21 */
	{ "D",         KEY_D,          0 }, /* 22 */
	{ "F",         KEY_F,          0 }, /* 23 */
	{ "G",         KEY_G,          0 }, /* 24 */
	{ "H",         KEY_H,          0 }, /* 25 */
	{ "J",         KEY_J,          0 }, /* 26 */
	{ "K",         KEY_K,          0 }, /* 27 */
	{ "L",         KEY_L,          0 }, /* 28 */
	{ "BACKS",     KEY_BACKSPACE,  0 }, /* 29 */

	{ "Z",         KEY_Z,          0 }, /* 30 */
	{ "X",         KEY_X,          0 }, /* 31 */
	{ "C",         KEY_C,          0 }, /* 32 */
	{ "V",         KEY_V,          0 }, /* 33 */
	{ "Space",     KEY_SPACE,      0 }, /* 34 */
	{ "B",         KEY_B,          0 }, /* 35 */
	{ "N",         KEY_N,          0 }, /* 36 */
	{ "M",         KEY_M,          0 }, /* 37 */
	{ "ENTER",     KEY_ENTER,      0 }, /* 38 */
	{ "F10",       KEY_F10,        0 }, /* 39 */

	{ "N",         KEY_N,          0 }, /* 40 */
	{ "M",         KEY_M,          0 }, /* 41 */
	{ "Backspace", KEY_BACKSPACE,  0 }, /* 42 */
	{ "Down",      KEY_DOWN,       0 }, /* 43 */
	{ "Up",        KEY_UP,         0 }, /* 44 */
	{ "ENTER",     KEY_ENTER,      0 }, /* 45 */
	{ "F11",       KEY_F11,        0 }, /* 46 */
	{ "F12",       KEY_F12,        0 }, /* 47 */
	{ "ALT",       222,            0 }, /* 48 */
	{ ".",         KEY_DOT,        0 }, /* 49 */

	{ "Left",      KEY_LEFT,       0 }, /* 50 */
	{ "Right",     KEY_RIGHT,      0 }, /* 51 */
	{ "Space",     KEY_SPACE,      0 }, /* 52 */
	{ "Volup",     KEY_VOLUMEUP,   0 }, /* 53 */
	{ "KEY_STOP",  KEY_STOP,       0 }, /* 54 */
	{ "KEY_AGAIN", KEY_AGAIN,      0 }, /* 55 */
	{ "PROPS",     KEY_PROPS,      0 }, /* 56 */
	{ "UNDO",      KEY_UNDO,       0 }, /* 57 */
	{ "FRONT",     KEY_FRONT,      0 }, /* 58 */
	{ "COPY",      KEY_COPY,       0 }, /* 59 */

	{ "OPEN",      KEY_OPEN,       0 }, /* 60 */
	{ "PASTE",     KEY_PASTE,      0 }, /* 61 */
	{ "FIND",      KEY_FIND,       0 }, /* 62 */
	{ "CUT",       KEY_CUT,        0 }, /* 63 */
};

static void aw9523b_irq_disable_nosync(struct aw9523b *aw)
{
	unsigned long flags;

	spin_lock_irqsave(&aw->irq_lock, flags);
	if (aw->irq_enabled) {
		disable_irq_nosync(aw->irq_num);
		aw->irq_enabled = false;
	}
	spin_unlock_irqrestore(&aw->irq_lock, flags);
}

static void aw9523b_irq_disable_sync(struct aw9523b *aw)
{
	aw9523b_irq_disable_nosync(aw);
	synchronize_irq(aw->irq_num);
}

static void aw9523b_irq_enable(struct aw9523b *aw)
{
	unsigned long flags;

	spin_lock_irqsave(&aw->irq_lock, flags);
	if (!aw->irq_enabled && !aw->suspended) {
		aw->irq_enabled = true;
		enable_irq(aw->irq_num);
	}
	spin_unlock_irqrestore(&aw->irq_lock, flags);
}

static int aw9523b_i2c_write(struct i2c_client *client, u8 reg, u8 val)
{
	u8 buf[2] = { reg, val };
	int ret;

	ret = i2c_master_send(client, buf, sizeof(buf));
	return (ret == sizeof(buf)) ? 0 : (ret < 0 ? ret : -EIO);
}

static int aw9523b_i2c_read(struct i2c_client *client, u8 reg, u8 *val)
{
	struct i2c_msg msgs[2] = {
		{
			.addr = client->addr,
			.flags = 0,
			.len = 1,
			.buf = &reg,
		},
		{
			.addr = client->addr,
			.flags = I2C_M_RD,
			.len = 1,
			.buf = val,
		},
	};
	int ret;

	ret = i2c_transfer(client->adapter, msgs, 2);
	return (ret == 2) ? 0 : (ret < 0 ? ret : -EIO);
}

static int aw9523b_read_2regs(struct i2c_client *client, u8 reg, u16 *out)
{
	u8 lo = 0, hi = 0;
	int ret;

	ret = aw9523b_i2c_read(client, reg, &lo);
	if (ret)
		return ret;
	ret = aw9523b_i2c_read(client, reg + 1, &hi);
	if (ret)
		return ret;
	*out = lo | ((u16)hi << 8);
	return 0;
}

static int aw9523b_write_2regs(struct i2c_client *client, u8 reg, u16 val)
{
	int ret;

	ret = aw9523b_i2c_write(client, reg, val & 0xff);
	if (ret)
		return ret;
	return aw9523b_i2c_write(client, reg + 1, (val >> 8) & 0xff);
}

static int aw9523b_read_port_input(struct aw9523b *aw, u16 *val)
{
	return aw9523b_read_2regs(aw->client, AW9523B_REG_P0_INPUT, val);
}

static void aw9523b_clear_interrupt(struct aw9523b *aw)
{
	u16 dummy = 0;

	aw9523b_read_port_input(aw, &dummy);
}

/* On AW9523B: REG_P0_CONFIG bit=1 -> INPUT, bit=0 -> OUTPUT */
static int aw9523b_set_port_dir(struct aw9523b *aw, u16 mask, bool is_output)
{
	u16 val = 0;
	int ret;

	ret = aw9523b_read_2regs(aw->client, AW9523B_REG_P0_CONFIG, &val);
	if (ret)
		return ret;
	if (is_output)
		val &= ~mask;
	else
		val |= mask;
	return aw9523b_write_2regs(aw->client, AW9523B_REG_P0_CONFIG, val);
}

/* On AW9523B: REG_P0_INT bit=1 -> DISABLED, bit=0 -> ENABLED */
static int aw9523b_enable_int_by_mask(struct aw9523b *aw, u16 mask, bool enable)
{
	u16 val = 0xffff;
	int ret;

	ret = aw9523b_read_2regs(aw->client, AW9523B_REG_P0_INT, &val);
	if (ret)
		return ret;
	if (enable)
		val &= ~mask;
	else
		val |= mask;
	return aw9523b_write_2regs(aw->client, AW9523B_REG_P0_INT, val);
}

static int aw9523b_set_gpio_mode_by_mask(struct aw9523b *aw, u16 mask)
{
	u16 val = 0;
	int ret;

	ret = aw9523b_read_2regs(aw->client, AW9523B_REG_P0_LED_MODE, &val);
	if (ret)
		return ret;
	val |= mask; /* 1 = GPIO mode, 0 = LED mode */
	return aw9523b_write_2regs(aw->client, AW9523B_REG_P0_LED_MODE, val);
}

static int aw9523b_set_port_output_mode(struct aw9523b *aw, bool push_pull)
{
	u8 gcr = 0;
	int ret;

	ret = aw9523b_i2c_read(aw->client, AW9523B_REG_GCR, &gcr);
	if (ret)
		return ret;
	if (push_pull)
		gcr |= BIT(4);
	else
		gcr &= ~BIT(4);
	return aw9523b_i2c_write(aw->client, AW9523B_REG_GCR, gcr);
}

static int aw9523b_set_gpio_low_output(struct aw9523b *aw)
{
	return aw9523b_write_2regs(aw->client, AW9523B_REG_P0_OUTPUT, 0x0000);
}

static int aw9523b_hw_reset(struct aw9523b *aw)
{
	if (!gpio_is_valid(aw->rst_gpio))
		return 0;

	gpio_set_value_cansleep(aw->rst_gpio, 0);
	usleep_range(1000, 2000);
	gpio_set_value_cansleep(aw->rst_gpio, 1);
	usleep_range(2000, 3000);
	return 0;
}

static void aw9523b_release_all_keys_locked(struct aw9523b_key *kd)
{
	int i, j, real_col, real_row;
	bool synced = false;

	for (i = 0, real_col = 0; i < AW9523B_KEY_PORT_MAX; i++) {
		if (!(kd->output_port_mask & BIT(i)))
			continue;
		if (kd->old_output_state[real_col] != kd->def_output_state[real_col]) {
			for (j = 0, real_row = 0; j < AW9523B_KEY_PORT_MAX; j++) {
				if (!(kd->input_port_mask & BIT(j)))
					continue;
				if (!(kd->old_output_state[real_col] & BIT(j))) {
					int map_idx = real_row * kd->output_port_nums + real_col;

					if (map_idx < kd->keymap_len) {
						input_report_key(kd->input,
								 kd->keymap[map_idx].key_code,
								 0);
						synced = true;
					}
				}
				real_row++;
			}
			kd->old_output_state[real_col] = kd->def_output_state[real_col];
		}
		real_col++;
	}
	if (synced)
		input_sync(kd->input);
}

/* Configures AW9523B registers for matrix IRQ standby; caller must hold aw->lock */
static int aw9523b_key_chip_setup_locked(struct aw9523b_key *kd, u16 *latched_input)
{
	struct aw9523b *aw = kd->priv;
	u16 all_mask = kd->input_port_mask | kd->output_port_mask;
	u16 in_val = kd->input_port_mask;
	int ret;

	ret = aw9523b_write_2regs(aw->client, AW9523B_REG_P0_INT, 0xffff);
	if (ret)
		return ret;
	kd->int_masked = true;

	ret = aw9523b_set_gpio_mode_by_mask(aw, all_mask);
	if (ret)
		return ret;
	ret = aw9523b_set_port_output_mode(aw, true);
	if (ret)
		return ret;
	ret = aw9523b_set_port_dir(aw, kd->input_port_mask, false);
	if (ret)
		return ret;
	ret = aw9523b_set_port_dir(aw, kd->output_port_mask, true);
	if (ret)
		return ret;
	ret = aw9523b_set_gpio_low_output(aw);
	if (ret)
		return ret;

	ret = aw9523b_enable_int_by_mask(aw, kd->input_port_mask, true);
	if (ret)
		return ret;
	kd->int_masked = false;

	ret = aw9523b_read_port_input(aw, &in_val);
	if (ret)
		return ret;

	if (latched_input)
		*latched_input = in_val;
	return 0;
}

static void aw9523b_recover_chip_locked(struct aw9523b_key *kd, u16 *latched_input)
{
	struct aw9523b *aw = kd->priv;
	u8 chip_id = 0;
	int ret;

	ret = aw9523b_i2c_read(aw->client, AW9523B_REG_ID, &chip_id);
	if (ret || chip_id != AW9523B_CHIP_ID)
		aw9523b_hw_reset(aw);

	ret = aw9523b_key_chip_setup_locked(kd, latched_input);
	if (ret) {
		aw9523b_hw_reset(aw);
		aw9523b_key_chip_setup_locked(kd, latched_input);
	}
	kd->i2c_err_cnt = 0;
}

static void aw9523b_schedule_next_scan(struct aw9523b_key *kd)
{
	hrtimer_start(&kd->key_timer,
		      ktime_set(0, (1000 / AW9523B_HRTIMER_FRAME) * 1000000),
		      HRTIMER_MODE_REL);
}

static void aw9523b_key_work(struct work_struct *work)
{
	struct aw9523b_key *kd = container_of(work, struct aw9523b_key, key_work);
	struct aw9523b *aw = kd->priv;
	unsigned int *new_state = kd->new_output_state;
	unsigned int *old_state = kd->old_output_state;
	u16 input_val = 0, out_cfg;
	int i, j, real_idx, real_col, real_row, ret;

	mutex_lock(&aw->lock);
	if (aw->suspended || !aw->matrix_key_enable) {
		mutex_unlock(&aw->lock);
		return;
	}

	/* Ensure kernel IRQ is disabled while matrix columns are actively scanned */
	aw9523b_irq_disable_nosync(aw);

	if (!kd->int_masked) {
		aw9523b_enable_int_by_mask(aw, kd->input_port_mask, false);
		aw9523b_clear_interrupt(aw);
		kd->int_masked = true;
	}

	/* Drive one output column low at a time (all other columns Hi-Z/input) */
	ret = 0;
	for (i = 0, real_idx = 0; i < AW9523B_KEY_PORT_MAX; i++) {
		if (kd->output_port_mask & BIT(i)) {
			out_cfg = kd->input_port_mask | (kd->output_port_mask & ~BIT(i));
			ret = aw9523b_write_2regs(aw->client, AW9523B_REG_P0_CONFIG, out_cfg);
			if (ret)
				break;
			ret = aw9523b_set_gpio_low_output(aw);
			if (ret)
				break;
			ret = aw9523b_read_port_input(aw, &input_val);
			if (ret)
				break;
			new_state[real_idx] = input_val & kd->input_port_mask;
			real_idx++;
		}
	}

	if (ret) {
		kd->i2c_err_cnt++;
		if (kd->i2c_err_cnt >= AW9523B_MAX_I2C_RETRIES) {
			dev_warn(aw->dev, "i2c scan error %d, resetting chip\n", ret);
			aw9523b_release_all_keys_locked(kd);
			aw9523b_recover_chip_locked(kd, &input_val);
			if ((input_val & kd->input_port_mask) == kd->input_port_mask) {
				mutex_unlock(&aw->lock);
				aw9523b_irq_enable(aw);
				return;
			}
			aw9523b_enable_int_by_mask(aw, kd->input_port_mask, false);
			kd->int_masked = true;
		}
		mutex_unlock(&aw->lock);
		aw9523b_schedule_next_scan(kd);
		return;
	}
	kd->i2c_err_cnt = 0;

	if (memcmp(new_state, old_state, kd->output_port_nums * sizeof(unsigned int))) {
		for (i = 0, real_col = 0; i < AW9523B_KEY_PORT_MAX; i++) {
			if (!(kd->output_port_mask & BIT(i)))
				continue;
			if (new_state[real_col] != old_state[real_col]) {
				for (j = 0, real_row = 0; j < AW9523B_KEY_PORT_MAX; j++) {
					if (!(kd->input_port_mask & BIT(j)))
						continue;
					if ((new_state[real_col] & BIT(j)) !=
					    (old_state[real_col] & BIT(j))) {
						int map_idx = real_row * kd->output_port_nums + real_col;

						if (map_idx < kd->keymap_len) {
							unsigned int code = kd->keymap[map_idx].key_code;
							int val = (old_state[real_col] & BIT(j)) ? 1 : 0;

							input_report_key(kd->input, code, val);
							input_sync(kd->input);
						}
					}
					real_row++;
				}
			}
			real_col++;
		}
	}

	memcpy(old_state, new_state, kd->output_port_nums * sizeof(unsigned int));

	/* If all keys released, return to low-power IRQ wait state without IRQ depth race */
	if (!memcmp(new_state, kd->def_output_state,
		    kd->output_port_nums * sizeof(unsigned int))) {
		ret = aw9523b_set_port_dir(aw, kd->output_port_mask, true);
		if (!ret)
			ret = aw9523b_set_gpio_low_output(aw);
		if (!ret)
			ret = aw9523b_enable_int_by_mask(aw, kd->input_port_mask, true);
		if (!ret) {
			kd->int_masked = false;
			ret = aw9523b_read_port_input(aw, &input_val);
		}
		if (!ret && (input_val & kd->input_port_mask) == kd->input_port_mask) {
			mutex_unlock(&aw->lock);
			aw9523b_irq_enable(aw);
			return;
		}
		/* Key pressed again during transition or transient I2C error: keep polling */
		aw9523b_enable_int_by_mask(aw, kd->input_port_mask, false);
		kd->int_masked = true;
	}

	mutex_unlock(&aw->lock);
	aw9523b_schedule_next_scan(kd);
}

static enum hrtimer_restart aw9523b_timer_func(struct hrtimer *timer)
{
	struct aw9523b_key *kd = container_of(timer, struct aw9523b_key, key_timer);

	schedule_work(&kd->key_work);
	return HRTIMER_NORESTART;
}

static irqreturn_t aw9523b_irq_func(int irq, void *dev_id)
{
	struct aw9523b_key *kd = dev_id;
	struct aw9523b *aw = kd->priv;

	aw9523b_irq_disable_nosync(aw);
	schedule_work(&kd->key_work);
	return IRQ_HANDLED;
}

static int aw9523b_key_feature_init(struct aw9523b *aw)
{
	struct device_node *np = aw->dev->of_node;
	struct device_node *key_np;
	struct aw9523b_key *kd;
	u16 latched_input = 0;
	int i, ret;

	kd = devm_kzalloc(aw->dev, sizeof(*kd), GFP_KERNEL);
	if (!kd)
		return -ENOMEM;

	kd->priv = aw;
	aw->key_data = kd;
	kd->keymap = key_map;
	kd->keymap_len = ARRAY_SIZE(key_map);

	key_np = of_get_child_by_name(np, "aw9523b,key");
	if (!key_np) {
		dev_err(aw->dev, "missing aw9523b,key child node\n");
		return -EINVAL;
	}

	of_property_read_u32(key_np, "aw9523b,wake_up_enable", &kd->wake_up_enable);
	of_property_read_u32(key_np, "aw9523b,input_port_mask", &kd->input_port_mask);
	of_property_read_u32(key_np, "aw9523b,output_port_mask", &kd->output_port_mask);
	of_node_put(key_np);

	for (i = 0; i < AW9523B_KEY_PORT_MAX; i++) {
		if (kd->input_port_mask & BIT(i))
			kd->input_port_nums++;
		if (kd->output_port_mask & BIT(i))
			kd->output_port_nums++;
	}

	if (!kd->input_port_nums || !kd->output_port_nums) {
		dev_err(aw->dev, "invalid matrix masks in=0x%x out=0x%x\n",
			kd->input_port_mask, kd->output_port_mask);
		return -EINVAL;
	}

	kd->new_output_state = devm_kcalloc(aw->dev, kd->output_port_nums,
					    sizeof(unsigned int), GFP_KERNEL);
	kd->old_output_state = devm_kcalloc(aw->dev, kd->output_port_nums,
					    sizeof(unsigned int), GFP_KERNEL);
	kd->def_output_state = devm_kcalloc(aw->dev, kd->output_port_nums,
					    sizeof(unsigned int), GFP_KERNEL);
	if (!kd->new_output_state || !kd->old_output_state || !kd->def_output_state)
		return -ENOMEM;

	for (i = 0; i < kd->output_port_nums; i++) {
		kd->old_output_state[i] = kd->input_port_mask;
		kd->def_output_state[i] = kd->input_port_mask;
	}

	kd->input = devm_input_allocate_device(aw->dev);
	if (!kd->input)
		return -ENOMEM;

	kd->input->name = "aw9523b-key";
	kd->input->id.bustype = BUS_I2C;
	kd->input->id.vendor = 0x0001;
	kd->input->id.product = 0x0100;
	kd->input->id.version = 0x0100;
	kd->input->dev.parent = aw->dev;
	__set_bit(EV_KEY, kd->input->evbit);
	__set_bit(EV_SYN, kd->input->evbit);
	for (i = 0; i < kd->keymap_len; i++)
		input_set_capability(kd->input, EV_KEY, kd->keymap[i].key_code);

	ret = input_register_device(kd->input);
	if (ret) {
		dev_err(aw->dev, "failed to register input device: %d\n", ret);
		return ret;
	}

	INIT_WORK(&kd->key_work, aw9523b_key_work);
	hrtimer_init(&kd->key_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	kd->key_timer.function = aw9523b_timer_func;

	mutex_lock(&aw->lock);
	ret = aw9523b_key_chip_setup_locked(kd, &latched_input);
	mutex_unlock(&aw->lock);
	if (ret) {
		dev_err(aw->dev, "initial chip setup failed: %d\n", ret);
		return ret;
	}

	aw->irq_num = gpio_to_irq(aw->irq_gpio);
	aw->irq_enabled = true;
	ret = devm_request_irq(aw->dev, aw->irq_num, aw9523b_irq_func,
			       IRQF_TRIGGER_LOW | IRQF_ONESHOT,
			       "aw9523b_key_irq", kd);
	if (ret) {
		aw->irq_enabled = false;
		dev_err(aw->dev, "request_irq(%d) failed: %d\n", aw->irq_num, ret);
		return ret;
	}

	if ((latched_input & kd->input_port_mask) != kd->input_port_mask)
		schedule_work(&kd->key_work);

	return 0;
}

static int aw9523b_key_i2c_probe(struct i2c_client *client,
				 const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct device_node *np = dev->of_node;
	struct aw9523b *aw;
	u8 chip_id = 0;
	int ret;

	dev_info(dev, "%s enter, %s\n", __func__, AW9523B_DRIVER_VERSION);

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_I2C))
		return -EIO;

	aw = devm_kzalloc(dev, sizeof(*aw), GFP_KERNEL);
	if (!aw)
		return -ENOMEM;

	aw->client = client;
	aw->dev = dev;
	spin_lock_init(&aw->irq_lock);
	mutex_init(&aw->lock);
	aw->irq_enabled = false;
	aw->suspended = false;
	i2c_set_clientdata(client, aw);

	aw->rst_gpio = of_get_named_gpio(np, "reset-gpio", 0);
	if (gpio_is_valid(aw->rst_gpio)) {
		ret = devm_gpio_request_one(dev, aw->rst_gpio,
					    GPIOF_OUT_INIT_HIGH, "aw9523b_rst");
		if (ret)
			return ret;
	}

	aw->irq_gpio = of_get_named_gpio(np, "irq-gpio", 0);
	if (!gpio_is_valid(aw->irq_gpio)) {
		dev_err(dev, "invalid irq-gpio\n");
		return -EINVAL;
	}
	ret = devm_gpio_request_one(dev, aw->irq_gpio, GPIOF_IN, "aw9523b_irq");
	if (ret)
		return ret;

	aw9523b_hw_reset(aw);

	ret = aw9523b_i2c_read(client, AW9523B_REG_ID, &chip_id);
	if (ret || chip_id != AW9523B_CHIP_ID) {
		dev_err(dev, "aw9523b chip id mismatch: 0x%02x (ret=%d)\n",
			chip_id, ret);
		return -ENODEV;
	}
	dev_info(dev, "aw9523b_read_chipid val=0x%02x\n", chip_id);

	of_property_read_u32(np, "aw9523b,single_key_enable", &aw->single_key_enable);
	of_property_read_u32(np, "aw9523b,matrix_key_enable", &aw->matrix_key_enable);
	of_property_read_u32(np, "aw9523b,led_enable", &aw->led_enable);
	of_property_read_u32(np, "aw9523b,gpio_enable", &aw->gpio_enable);

	if (aw->matrix_key_enable) {
		ret = aw9523b_key_feature_init(aw);
		if (ret)
			return ret;
	}

	dev_info(dev, "aw9523b_key_i2c_probe success!\n");
	return 0;
}

static int aw9523b_key_i2c_remove(struct i2c_client *client)
{
	struct aw9523b *aw = i2c_get_clientdata(client);
	unsigned long flags;

	if (aw && aw->key_data) {
		spin_lock_irqsave(&aw->irq_lock, flags);
		aw->suspended = true;
		spin_unlock_irqrestore(&aw->irq_lock, flags);

		aw9523b_irq_disable_sync(aw);
		hrtimer_cancel(&aw->key_data->key_timer);
		cancel_work_sync(&aw->key_data->key_work);
	}
	return 0;
}

#ifdef CONFIG_PM_SLEEP
static int aw9523b_suspend(struct device *dev)
{
	struct aw9523b *aw = dev_get_drvdata(dev);
	struct aw9523b_key *kd;
	unsigned long flags;

	if (!aw || !aw->key_data)
		return 0;
	kd = aw->key_data;

	if (kd->wake_up_enable) {
		enable_irq_wake(aw->irq_num);
		return 0;
	}

	spin_lock_irqsave(&aw->irq_lock, flags);
	aw->suspended = true;
	spin_unlock_irqrestore(&aw->irq_lock, flags);

	aw9523b_irq_disable_sync(aw);
	hrtimer_cancel(&kd->key_timer);
	cancel_work_sync(&kd->key_work);

	mutex_lock(&aw->lock);
	aw9523b_release_all_keys_locked(kd);
	aw9523b_write_2regs(aw->client, AW9523B_REG_P0_INT, 0xffff);
	kd->int_masked = true;
	mutex_unlock(&aw->lock);

	return 0;
}

static int aw9523b_resume(struct device *dev)
{
	struct aw9523b *aw = dev_get_drvdata(dev);
	struct aw9523b_key *kd;
	unsigned long flags;
	u16 latched_input = 0;
	bool key_held;

	if (!aw || !aw->key_data)
		return 0;
	kd = aw->key_data;

	if (kd->wake_up_enable) {
		disable_irq_wake(aw->irq_num);
		return 0;
	}

	mutex_lock(&aw->lock);
	aw9523b_recover_chip_locked(kd, &latched_input);
	key_held = ((latched_input & kd->input_port_mask) != kd->input_port_mask);
	if (key_held) {
		aw9523b_enable_int_by_mask(aw, kd->input_port_mask, false);
		kd->int_masked = true;
	}
	mutex_unlock(&aw->lock);

	spin_lock_irqsave(&aw->irq_lock, flags);
	aw->suspended = false;
	spin_unlock_irqrestore(&aw->irq_lock, flags);

	if (key_held)
		schedule_work(&kd->key_work);
	else
		aw9523b_irq_enable(aw);

	return 0;
}

static SIMPLE_DEV_PM_OPS(aw9523b_pm_ops, aw9523b_suspend, aw9523b_resume);
#endif

static const struct i2c_device_id aw9523b_i2c_id[] = {
	{ "aw9523b_key", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, aw9523b_i2c_id);

static const struct of_device_id aw9523b_dt_match[] = {
	{ .compatible = "awinic,aw9523b" },
	{ }
};
MODULE_DEVICE_TABLE(of, aw9523b_dt_match);

static struct i2c_driver aw9523b_key_i2c_driver = {
	.driver = {
		.name = "aw9523b_key",
		.owner = THIS_MODULE,
		.of_match_table = of_match_ptr(aw9523b_dt_match),
#ifdef CONFIG_PM_SLEEP
		.pm = &aw9523b_pm_ops,
#endif
	},
	.probe = aw9523b_key_i2c_probe,
	.remove = aw9523b_key_i2c_remove,
	.id_table = aw9523b_i2c_id,
};

module_i2c_driver(aw9523b_key_i2c_driver);

MODULE_AUTHOR("shiqiang@awinic.com.cn");
MODULE_DESCRIPTION("aw9523b driver");
MODULE_LICENSE("GPL");
