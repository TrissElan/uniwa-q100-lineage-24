/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Awinic AW9523B I2C Matrix Keyboard Driver Header
 * Reconstructed for UNIWA Q100 (MT6789)
 */

#ifndef __AW9523B_H__
#define __AW9523B_H__

#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/hrtimer.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>

#define AW9523B_CHIP_ID		0x23
#define AW9523B_KEY_PORT_MAX	16
#define AW9523B_HRTIMER_FRAME	20
#define AW9523B_MAX_I2C_RETRIES	5

/* AW9523B Register Map */
#define AW9523B_REG_P0_INPUT	0x00
#define AW9523B_REG_P1_INPUT	0x01
#define AW9523B_REG_P0_OUTPUT	0x02
#define AW9523B_REG_P1_OUTPUT	0x03
#define AW9523B_REG_P0_CONFIG	0x04
#define AW9523B_REG_P1_CONFIG	0x05
#define AW9523B_REG_P0_INT	0x06
#define AW9523B_REG_P1_INT	0x07
#define AW9523B_REG_ID		0x10
#define AW9523B_REG_GCR		0x11
#define AW9523B_REG_P0_LED_MODE	0x12
#define AW9523B_REG_P1_LED_MODE	0x13
#define AW9523B_REG_SOFT_RST	0x7f

struct aw9523b_key_state {
	char key_name[12];
	unsigned int key_code;
	unsigned int key_val;
};

struct aw9523b;

struct aw9523b_key {
	struct input_dev *input;
	struct aw9523b *priv;
	struct hrtimer key_timer;
	struct work_struct key_work;
	const struct aw9523b_key_state *keymap;
	int keymap_len;

	unsigned int input_port_mask;
	unsigned int output_port_mask;
	unsigned int input_port_nums;
	unsigned int output_port_nums;
	unsigned int wake_up_enable;

	unsigned int *new_output_state;
	unsigned int *old_output_state;
	unsigned int *def_output_state;
	bool int_masked;
	unsigned int i2c_err_cnt;
};

struct aw9523b {
	struct i2c_client *client;
	struct device *dev;
	int rst_gpio;
	int irq_gpio;
	int irq_num;

	spinlock_t irq_lock;
	struct mutex lock;
	bool irq_enabled;
	bool suspended;

	unsigned int single_key_enable;
	unsigned int matrix_key_enable;
	unsigned int led_enable;
	unsigned int gpio_enable;

	struct aw9523b_key *key_data;
};

#endif /* __AW9523B_H__ */
