// SPDX-License-Identifier: GPL-2.0
/*
 * SGM3140 GPIO Flashlight Driver for MediaTek MT6789 (UNIWA Q100)
 * Matches DT node compatible = "mediatek,sgm3140" with pinctrl states:
 *   en_high, en_low, strobe_high, strobe_low
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": %s: " fmt, __func__

#include <linux/delay.h>
#include <linux/device.h>
#include <linux/hrtimer.h>
#include <linux/init.h>
#include <linux/ktime.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/pinctrl/consumer.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#include "flashlight-core.h"
#include "flashlight-dt.h"

#define SGM3140_NAME		"sgm3140"
#define SGM3140_DTNAME		"mediatek,sgm3140"
#define SGM3140_LEVEL_NUM	2
#define SGM3140_LEVEL_TORCH	1

static DEFINE_MUTEX(sgm3140_mutex);
static struct work_struct sgm3140_work;
static struct hrtimer sgm3140_timer;
static unsigned int sgm3140_timeout_ms;

static struct pinctrl *sgm3140_pinctrl;
static struct pinctrl_state *sgm3140_en_high;
static struct pinctrl_state *sgm3140_en_low;
static struct pinctrl_state *sgm3140_strobe_high;
static struct pinctrl_state *sgm3140_strobe_low;

static int sgm3140_use_count;
static int sgm3140_level = -1;

struct sgm3140_platform_data {
	int channel_num;
	struct flashlight_device_id *dev_id;
};

static int sgm3140_pinctrl_init(struct platform_device *pdev)
{
	sgm3140_pinctrl = devm_pinctrl_get(&pdev->dev);
	if (IS_ERR(sgm3140_pinctrl)) {
		pr_err("Failed to get flashlight pinctrl\n");
		return PTR_ERR(sgm3140_pinctrl);
	}

	sgm3140_en_high = pinctrl_lookup_state(sgm3140_pinctrl, "en_high");
	sgm3140_en_low = pinctrl_lookup_state(sgm3140_pinctrl, "en_low");
	sgm3140_strobe_high = pinctrl_lookup_state(sgm3140_pinctrl, "strobe_high");
	sgm3140_strobe_low = pinctrl_lookup_state(sgm3140_pinctrl, "strobe_low");

	if (IS_ERR(sgm3140_en_high) || IS_ERR(sgm3140_en_low) ||
	    IS_ERR(sgm3140_strobe_high) || IS_ERR(sgm3140_strobe_low)) {
		pr_err("Failed to lookup sgm3140 pinctrl states\n");
		return -EINVAL;
	}
	return 0;
}

static void sgm3140_set_hw(bool en, bool strobe)
{
	if (IS_ERR_OR_NULL(sgm3140_pinctrl))
		return;

	pinctrl_select_state(sgm3140_pinctrl,
			     strobe ? sgm3140_strobe_high : sgm3140_strobe_low);
	pinctrl_select_state(sgm3140_pinctrl,
			     en ? sgm3140_en_high : sgm3140_en_low);
}

static int sgm3140_enable(void)
{
	bool flash_mode = (sgm3140_level >= SGM3140_LEVEL_TORCH);

	sgm3140_set_hw(true, flash_mode);
	return 0;
}

static int sgm3140_disable(void)
{
	sgm3140_set_hw(false, false);
	return 0;
}

static int sgm3140_set_level(int level)
{
	if (level < 0)
		level = 0;
	else if (level >= SGM3140_LEVEL_NUM)
		level = SGM3140_LEVEL_NUM - 1;
	sgm3140_level = level;
	return 0;
}

static void sgm3140_work_disable(struct work_struct *data)
{
	mutex_lock(&sgm3140_mutex);
	sgm3140_disable();
	mutex_unlock(&sgm3140_mutex);
}

static enum hrtimer_restart sgm3140_timer_func(struct hrtimer *timer)
{
	schedule_work(&sgm3140_work);
	return HRTIMER_NORESTART;
}

static int sgm3140_ioctl(unsigned int cmd, unsigned long arg)
{
	struct flashlight_dev_arg *fl_arg = (struct flashlight_dev_arg *)arg;
	ktime_t ktime;

	if (!fl_arg)
		return -EINVAL;

	switch (cmd) {
	case FLASH_IOC_SET_TIME_OUT_TIME_MS:
		sgm3140_timeout_ms = fl_arg->arg;
		break;
	case FLASH_IOC_SET_DUTY:
		sgm3140_set_level(fl_arg->arg);
		break;
	case FLASH_IOC_SET_ONOFF:
		if (fl_arg->arg == 1) {
			if (sgm3140_timeout_ms) {
				ktime = ktime_set(sgm3140_timeout_ms / 1000,
						  (sgm3140_timeout_ms % 1000) * 1000000);
				hrtimer_start(&sgm3140_timer, ktime, HRTIMER_MODE_REL);
			}
			sgm3140_enable();
		} else {
			sgm3140_disable();
			hrtimer_cancel(&sgm3140_timer);
		}
		break;
	case FLASH_IOC_GET_DUTY_NUMBER:
		fl_arg->arg = SGM3140_LEVEL_NUM;
		break;
	case FLASH_IOC_GET_MAX_TORCH_DUTY:
		fl_arg->arg = SGM3140_LEVEL_TORCH - 1;
		break;
	case FLASH_IOC_GET_DUTY_CURRENT:
		fl_arg->arg = (fl_arg->arg == 0) ? 150 : 750;
		break;
	default:
		return -ENOTTY;
	}
	return 0;
}

static int sgm3140_open(void)
{
	return 0;
}

static int sgm3140_release(void)
{
	return 0;
}

static int sgm3140_set_driver(int set)
{
	mutex_lock(&sgm3140_mutex);
	if (set) {
		if (!sgm3140_use_count)
			sgm3140_disable();
		sgm3140_use_count++;
	} else {
		if (sgm3140_use_count > 0)
			sgm3140_use_count--;
		if (!sgm3140_use_count)
			sgm3140_disable();
	}
	mutex_unlock(&sgm3140_mutex);
	return 0;
}

static ssize_t sgm3140_strobe_store(struct flashlight_arg arg)
{
	sgm3140_set_driver(1);
	sgm3140_set_level(arg.level);
	sgm3140_timeout_ms = 0;
	sgm3140_enable();
	msleep(arg.dur);
	sgm3140_disable();
	sgm3140_set_driver(0);
	return 0;
}

static struct flashlight_operations sgm3140_ops = {
	sgm3140_open,
	sgm3140_release,
	sgm3140_ioctl,
	sgm3140_strobe_store,
	sgm3140_set_driver,
};

static int sgm3140_parse_dt(struct device *dev, struct sgm3140_platform_data *pdata)
{
	struct device_node *np = dev->of_node;
	struct device_node *cnp;
	u32 decouple = 0;
	int i = 0;

	if (!np)
		return -ENODEV;

	of_property_read_u32(np, "decouple", &decouple);
	pdata->channel_num = of_get_child_count(np);
	if (!pdata->channel_num) {
		pdata->channel_num = 1;
		pdata->dev_id = devm_kzalloc(dev, sizeof(*pdata->dev_id), GFP_KERNEL);
		if (!pdata->dev_id)
			return -ENOMEM;
		pdata->dev_id[0].type = 0;
		pdata->dev_id[0].ct = 0;
		pdata->dev_id[0].part = 0;
		pdata->dev_id[0].channel = 0;
		pdata->dev_id[0].decouple = decouple;
		strscpy(pdata->dev_id[0].name, SGM3140_NAME, FLASHLIGHT_NAME_SIZE);
		return 0;
	}

	pdata->dev_id = devm_kcalloc(dev, pdata->channel_num,
				     sizeof(*pdata->dev_id), GFP_KERNEL);
	if (!pdata->dev_id)
		return -ENOMEM;

	for_each_child_of_node(np, cnp) {
		if (of_property_read_u32(cnp, "type", &pdata->dev_id[i].type))
			pdata->dev_id[i].type = 0;
		if (of_property_read_u32(cnp, "ct", &pdata->dev_id[i].ct))
			pdata->dev_id[i].ct = 0;
		if (of_property_read_u32(cnp, "part", &pdata->dev_id[i].part))
			pdata->dev_id[i].part = 0;
		strscpy(pdata->dev_id[i].name, SGM3140_NAME, FLASHLIGHT_NAME_SIZE);
		pdata->dev_id[i].channel = i;
		pdata->dev_id[i].decouple = decouple;
		i++;
	}
	return 0;
}

static int sgm3140_probe(struct platform_device *pdev)
{
	struct sgm3140_platform_data *pdata;
	int ret, i;

	ret = sgm3140_pinctrl_init(pdev);
	if (ret)
		return ret;

	pdata = devm_kzalloc(&pdev->dev, sizeof(*pdata), GFP_KERNEL);
	if (!pdata)
		return -ENOMEM;

	ret = sgm3140_parse_dt(&pdev->dev, pdata);
	if (ret)
		return ret;

	platform_set_drvdata(pdev, pdata);

	INIT_WORK(&sgm3140_work, sgm3140_work_disable);
	hrtimer_init(&sgm3140_timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	sgm3140_timer.function = sgm3140_timer_func;
	sgm3140_timeout_ms = 100;

	sgm3140_disable();

	for (i = 0; i < pdata->channel_num; i++) {
		if (flashlight_dev_register_by_device_id(&pdata->dev_id[i], &sgm3140_ops)) {
			pr_err("Failed to register sgm3140 flashlight ch %d\n", i);
			return -EFAULT;
		}
	}

	pr_info("sgm3140 flashlight probe done (%d ch)\n", pdata->channel_num);
	return 0;
}

static int sgm3140_remove(struct platform_device *pdev)
{
	struct sgm3140_platform_data *pdata = platform_get_drvdata(pdev);
	int i;

	if (pdata) {
		for (i = 0; i < pdata->channel_num; i++)
			flashlight_dev_unregister_by_device_id(&pdata->dev_id[i]);
	}
	flush_work(&sgm3140_work);
	hrtimer_cancel(&sgm3140_timer);
	sgm3140_disable();
	return 0;
}

static const struct of_device_id sgm3140_of_match[] = {
	{ .compatible = SGM3140_DTNAME },
	{ }
};
MODULE_DEVICE_TABLE(of, sgm3140_of_match);

static struct platform_driver sgm3140_platform_driver = {
	.probe = sgm3140_probe,
	.remove = sgm3140_remove,
	.driver = {
		.name = SGM3140_NAME,
		.owner = THIS_MODULE,
		.of_match_table = sgm3140_of_match,
	},
};
module_platform_driver(sgm3140_platform_driver);

MODULE_LICENSE("GPL v2");
MODULE_DESCRIPTION("SGM3140 GPIO Flashlight Driver for UNIWA Q100");
