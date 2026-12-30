// SPDX-License-Identifier: GPL-2.0
/*
 * Southchip SC2150 USB Type-C Port Controller (TCPC) Driver
 * Reconstructed from UNIWA Q100 stock tcpc_sc2150.ko
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/device.h>
#include <linux/slab.h>
#include <linux/i2c.h>
#include <linux/of_gpio.h>
#include <linux/gpio.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/pm_wakeup.h>
#include <linux/workqueue.h>
#include <linux/sched/clock.h>

#include "inc/tcpci.h"
#include "inc/sc2150.h"

#if IS_ENABLED(CONFIG_RT_REGMAP)
#include <mt-plat/rt-regmap.h>
#endif

#define SC2150_DRV_VERSION	"0.0.1"

struct sc2150_chip {
	struct i2c_client *client;
	struct device *dev;
#if IS_ENABLED(CONFIG_RT_REGMAP)
	struct rt_regmap_device *m_dev;
#endif
	struct tcpc_desc *tcpc_desc;
	struct tcpc_device *tcpc;

	int irq_gpio;
	int irq;
	u16 chip_vid;
	u16 chip_pid;
	u16 chip_id;
};

static int sc2150_read_device(void *client, u32 reg, int len, void *dst)
{
	struct i2c_client *i2c = client;
	int ret;

	if (len > 1)
		ret = i2c_smbus_read_i2c_block_data(i2c, reg, len, dst);
	else {
		ret = i2c_smbus_read_byte_data(i2c, reg);
		if (ret >= 0) {
			*(u8 *)dst = (u8)ret;
			ret = 0;
		}
	}
	return ret < 0 ? ret : 0;
}

static int sc2150_write_device(void *client, u32 reg, int len, const void *src)
{
	struct i2c_client *i2c = client;
	int ret;

	if (len > 1)
		ret = i2c_smbus_write_i2c_block_data(i2c, reg, len, src);
	else
		ret = i2c_smbus_write_byte_data(i2c, reg, *(const u8 *)src);
	return ret < 0 ? ret : 0;
}

static int sc2150_reg_read(struct sc2150_chip *chip, u8 reg)
{
	u8 val = 0;
	int ret;

	ret = sc2150_read_device(chip->client, reg, 1, &val);
	if (ret < 0)
		return ret;
	return val;
}

static int sc2150_reg_write(struct sc2150_chip *chip, u8 reg, u8 val)
{
	return sc2150_write_device(chip->client, reg, 1, &val);
}

static int sc2150_block_read(struct sc2150_chip *chip, u8 reg, int len, void *dst)
{
	return sc2150_read_device(chip->client, reg, len, dst);
}

static int sc2150_block_write(struct sc2150_chip *chip, u8 reg, int len, const void *src)
{
	return sc2150_write_device(chip->client, reg, len, src);
}

static int sc2150_write_word(struct sc2150_chip *chip, u8 reg, u16 val)
{
	u8 buf[2] = { val & 0xff, (val >> 8) & 0xff };

	return sc2150_block_write(chip, reg, 2, buf);
}

static int sc2150_read_word(struct sc2150_chip *chip, u8 reg, u16 *val)
{
	u8 buf[2] = { 0 };
	int ret;

	ret = sc2150_block_read(chip, reg, 2, buf);
	if (ret < 0)
		return ret;
	*val = buf[0] | ((u16)buf[1] << 8);
	return 0;
}

static int sc2150_alert_status_clear(struct tcpc_device *tcpc, u32 mask)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	u16 mask_t1 = mask & 0xffff;
	u8 mask_t2 = (mask >> 16) & 0xff;

	if (mask_t1)
		sc2150_write_word(chip, TCPC_V10_REG_ALERT, mask_t1);
	if (mask_t2)
		sc2150_reg_write(chip, SC2150_REG_ANA_INT, mask_t2);
	return 0;
}

static int sc2150_fault_status_clear(struct tcpc_device *tcpc, u8 status)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);

	return sc2150_reg_write(chip, TCPC_V10_REG_FAULT_STATUS, status);
}

static int sc2150_get_alert_mask(struct tcpc_device *tcpc, u32 *mask)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	u16 data = 0;
	int ret;

	ret = sc2150_read_word(chip, TCPC_V10_REG_ALERT_MASK, &data);
	if (ret < 0)
		return ret;
	*mask = data;
	ret = sc2150_reg_read(chip, SC2150_REG_ANA_MASK);
	if (ret >= 0)
		*mask |= ((u32)ret << 16);
	return 0;
}

static int sc2150_get_alert_status(struct tcpc_device *tcpc, u32 *alert)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	u16 data = 0;
	int ret;

	ret = sc2150_read_word(chip, TCPC_V10_REG_ALERT, &data);
	if (ret < 0)
		return ret;
	*alert = data;
	ret = sc2150_reg_read(chip, SC2150_REG_ANA_INT);
	if (ret >= 0)
		*alert |= ((u32)ret << 16);
	return 0;
}

static int sc2150_get_power_status(struct tcpc_device *tcpc, u16 *pwr_status)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int reg_data, ana_st;

	reg_data = sc2150_reg_read(chip, TCPC_V10_REG_POWER_STATUS);
	if (reg_data < 0)
		return reg_data;

	*pwr_status = 0;
	if (reg_data & TCPC_V10_REG_POWER_STATUS_VBUS_PRES)
		*pwr_status |= TCPC_REG_POWER_STATUS_VBUS_PRES;

	ana_st = sc2150_reg_read(chip, SC2150_REG_ANA_STATUS);
	if (ana_st >= 0 && (ana_st & SC2150_REG_ANA_STATUS_VBUS80))
		*pwr_status |= TCPC_REG_POWER_STATUS_EXT_VSAFE0V;

	return 0;
}

static int sc2150_get_fault_status(struct tcpc_device *tcpc, u8 *status)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int ret;

	ret = sc2150_reg_read(chip, TCPC_V10_REG_FAULT_STATUS);
	if (ret < 0)
		return ret;
	*status = (u8)ret;
	return 0;
}

static int sc2150_get_cc(struct tcpc_device *tcpc, int *cc1, int *cc2)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int status, role_ctrl, cc_role;
	bool act_as_sink, act_as_drp;

	status = sc2150_reg_read(chip, TCPC_V10_REG_CC_STATUS);
	if (status < 0)
		return status;

	role_ctrl = sc2150_reg_read(chip, TCPC_V10_REG_ROLE_CTRL);
	if (role_ctrl < 0)
		return role_ctrl;

	if (status & TCPC_V10_REG_CC_STATUS_DRP_TOGGLING) {
		*cc1 = TYPEC_CC_DRP_TOGGLING;
		*cc2 = TYPEC_CC_DRP_TOGGLING;
		return 0;
	}

	*cc1 = TCPC_V10_REG_CC_STATUS_CC1(status);
	*cc2 = TCPC_V10_REG_CC_STATUS_CC2(status);

	act_as_drp = TCPC_V10_REG_ROLE_CTRL_DRP & role_ctrl;
	if (act_as_drp) {
		act_as_sink = TCPC_V10_REG_CC_STATUS_DRP_RESULT(status);
	} else {
		if (tcpc->typec_polarity)
			cc_role = TCPC_V10_REG_CC_STATUS_CC2(role_ctrl);
		else
			cc_role = TCPC_V10_REG_CC_STATUS_CC1(role_ctrl);
		act_as_sink = (cc_role == TYPEC_CC_RP) ? false : true;
	}

	if (*cc1 != TYPEC_CC_VOLT_OPEN)
		*cc1 |= (act_as_sink << 2);
	if (*cc2 != TYPEC_CC_VOLT_OPEN)
		*cc2 |= (act_as_sink << 2);

	return 0;
}

static int sc2150_set_cc(struct tcpc_device *tcpc, int pull)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int ret, rp_lvl = TYPEC_CC_PULL_GET_RP_LVL(pull);
	u8 data;

	pull = TYPEC_CC_PULL_GET_RES(pull);
	if (pull == TYPEC_CC_DRP) {
		data = TCPC_V10_REG_ROLE_CTRL_RES_SET(1, rp_lvl, TYPEC_CC_RD, TYPEC_CC_RD);
		ret = sc2150_reg_write(chip, TCPC_V10_REG_ROLE_CTRL, data);
		if (ret == 0) {
			int mask = sc2150_reg_read(chip, SC2150_REG_ANA_MASK);
			if (mask >= 0)
				sc2150_reg_write(chip, SC2150_REG_ANA_MASK,
						 mask & ~SC2150_REG_ANA_MASK_WAKEUP);
			ret = sc2150_reg_write(chip, TCPC_V10_REG_COMMAND,
					       TCPM_CMD_LOOK_CONNECTION);
		}
	} else {
		data = TCPC_V10_REG_ROLE_CTRL_RES_SET(0, rp_lvl, pull, pull);
		ret = sc2150_reg_write(chip, TCPC_V10_REG_ROLE_CTRL, data);
	}
	return ret;
}

static int sc2150_set_polarity(struct tcpc_device *tcpc, int polarity)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int data;

	data = sc2150_reg_read(chip, TCPC_V10_REG_TCPC_CTRL);
	if (data < 0)
		return data;

	data &= ~TCPC_V10_REG_TCPC_CTRL_PLUG_ORIENT;
	data |= polarity ? TCPC_V10_REG_TCPC_CTRL_PLUG_ORIENT : 0;
	return sc2150_reg_write(chip, TCPC_V10_REG_TCPC_CTRL, data);
}

static int sc2150_set_low_rp_duty(struct tcpc_device *tcpc, bool low_rp)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	u16 duty = low_rp ? 0x0046 : 0x014A;

	return sc2150_write_word(chip, SC2150_REG_DRP_DUTY_CTRL, duty);
}

static int sc2150_set_vconn(struct tcpc_device *tcpc, int enable)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int data;

	data = sc2150_reg_read(chip, TCPC_V10_REG_POWER_CTRL);
	if (data < 0)
		return data;

	data &= ~TCPC_V10_REG_POWER_CTRL_VCONN;
	data |= enable ? TCPC_V10_REG_POWER_CTRL_VCONN : 0;
	return sc2150_reg_write(chip, TCPC_V10_REG_POWER_CTRL, data);
}

#if CONFIG_TCPC_LOW_POWER_MODE
static int sc2150_is_low_power_mode(struct tcpc_device *tcpc)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int ret;

	ret = sc2150_reg_read(chip, SC2150_REG_ANA_CTRL1);
	if (ret < 0)
		return ret;
	return (ret & SC2150_REG_ANA_CTRL1_LPM_EN) ? 1 : 0;
}

static int sc2150_set_low_power_mode(struct tcpc_device *tcpc, bool en, int pull)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int val;

	val = sc2150_reg_read(chip, SC2150_REG_ANA_MASK);
	if (val >= 0) {
		if (en)
			val |= SC2150_REG_ANA_MASK_WAKEUP;
		else
			val &= ~SC2150_REG_ANA_MASK_WAKEUP;
		sc2150_reg_write(chip, SC2150_REG_ANA_MASK, val);
	}

	val = sc2150_reg_read(chip, SC2150_REG_ANA_CTRL1);
	if (val < 0)
		return val;

	if (en)
		val |= SC2150_REG_ANA_CTRL1_LPM_EN;
	else
		val &= ~SC2150_REG_ANA_CTRL1_LPM_EN;

	return sc2150_reg_write(chip, SC2150_REG_ANA_CTRL1, val);
}
#endif /* CONFIG_TCPC_LOW_POWER_MODE */

static int sc2150_tcpc_init(struct tcpc_device *tcpc, bool sw_reset)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	static const u8 unlock_key[] = { 'L', 'I', 'T', 'T', 'L', 'E' };
	int i;

	if (sw_reset) {
		sc2150_reg_write(chip, SC2150_REG_RST_CTRL, SC2150_REG_RST_SW_RESET);
		usleep_range(1000, 2000);
	}

	sc2150_reg_write(chip, TCPC_V10_REG_ROLE_CTRL, 0x0A);
	sc2150_reg_write(chip, TCPC_V10_REG_COMMAND, TCPM_CMD_ENABLE_VBUS_DETECT);
	sc2150_reg_write(chip, SC2150_REG_DRP_CTRL, 0x04);
	sc2150_write_word(chip, SC2150_REG_DRP_DUTY_CTRL, 0x014A);

	sc2150_alert_status_clear(tcpc, 0xffffffff);

	sc2150_reg_write(chip, TCPC_V10_REG_POWER_STATUS_MASK,
			 TCPC_V10_REG_POWER_STATUS_VBUS_PRES);
	sc2150_write_word(chip, TCPC_V10_REG_ALERT_MASK, 0x067F);
	sc2150_reg_write(chip, TCPC_V10_REG_FAULT_STATUS_MASK, 0x82);
	sc2150_reg_write(chip, SC2150_REG_ANA_MASK, SC2150_REG_ANA_MASK_WAKEUP);
	sc2150_reg_write(chip, SC2150_REG_ANA_CTRL2, 0x20);

	/* Stock SC2150 private trim register 0xE7 = 0x4E */
	for (i = 0; i < ARRAY_SIZE(unlock_key); i++)
		sc2150_reg_write(chip, 0xFF, unlock_key[i]);
	sc2150_reg_write(chip, 0xE7, 0x4E);
	sc2150_reg_write(chip, 0xFF, 0x00);

	usleep_range(1000, 2000);

	return 0;
}

static int sc2150_tcpc_deinit(struct tcpc_device *tcpc)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);

	sc2150_reg_write(chip, SC2150_REG_RST_CTRL, SC2150_REG_RST_SW_RESET);
	return 0;
}

#if IS_ENABLED(CONFIG_USB_POWER_DELIVERY)
static int sc2150_set_msg_header(struct tcpc_device *tcpc, u8 power_role, u8 data_role)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	u8 msg_hdr = TCPC_V10_REG_MSG_HDR_INFO_SET(data_role, power_role);

	return sc2150_reg_write(chip, TCPC_V10_REG_MSG_HDR_INFO, msg_hdr);
}

static int sc2150_set_rx_enable(struct tcpc_device *tcpc, u8 enable)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);

	return sc2150_reg_write(chip, TCPC_V10_REG_RX_DETECT, enable);
}

static int sc2150_get_message(struct tcpc_device *tcpc, u32 *payload,
			      u16 *msg_head, enum tcpm_transmit_type *frame_type)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	u8 buf[4] = { 0 };
	int cnt, ret;

	ret = sc2150_block_read(chip, TCPC_V10_REG_RX_BYTE_CNT, 4, buf);
	if (ret < 0)
		return ret;

	cnt = buf[0];
	*frame_type = buf[1];
	*msg_head = buf[2] | ((u16)buf[3] << 8);

	if (cnt > 3) {
		cnt -= 3;
		if (cnt > 28)
			cnt = 28;
		ret = sc2150_block_read(chip, TCPC_V10_REG_RX_DATA, cnt, payload);
	}
	return ret;
}

static int sc2150_set_bist_test_mode(struct tcpc_device *tcpc, bool en)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int data;

	data = sc2150_reg_read(chip, TCPC_V10_REG_TCPC_CTRL);
	if (data < 0)
		return data;

	data &= ~TCPC_V10_REG_TCPC_CTRL_BIST_TEST_MODE;
	data |= en ? TCPC_V10_REG_TCPC_CTRL_BIST_TEST_MODE : 0;
	return sc2150_reg_write(chip, TCPC_V10_REG_TCPC_CTRL, data);
}

static int sc2150_transmit(struct tcpc_device *tcpc,
			   enum tcpm_transmit_type type, u16 header,
			   const u32 *data)
{
	struct sc2150_chip *chip = tcpc_get_dev_data(tcpc);
	int data_cnt, packet_cnt, ret;
	u8 temp[32];

	if (type < TCPC_TX_HARD_RESET) {
		data_cnt = sizeof(u32) * PD_HEADER_CNT(header);
		packet_cnt = data_cnt + sizeof(u16);
		temp[0] = packet_cnt;
		memcpy(temp + 1, &header, 2);
		if (data_cnt > 0)
			memcpy(temp + 3, data, data_cnt);
		ret = sc2150_block_write(chip, TCPC_V10_REG_TX_BYTE_CNT,
					 packet_cnt + 1, temp);
		if (ret < 0)
			return ret;
	}

	return sc2150_reg_write(chip, TCPC_V10_REG_TRANSMIT,
				TCPC_V10_REG_TRANSMIT_SET(tcpc->pd_retry_count, type));
}
#endif

static struct tcpc_ops sc2150_tcpc_ops = {
	.init = sc2150_tcpc_init,
	.alert_status_clear = sc2150_alert_status_clear,
	.fault_status_clear = sc2150_fault_status_clear,
	.get_alert_mask = sc2150_get_alert_mask,
	.get_alert_status = sc2150_get_alert_status,
	.get_power_status = sc2150_get_power_status,
	.get_fault_status = sc2150_get_fault_status,
	.get_cc = sc2150_get_cc,
	.set_cc = sc2150_set_cc,
	.set_polarity = sc2150_set_polarity,
	.set_low_rp_duty = sc2150_set_low_rp_duty,
	.set_vconn = sc2150_set_vconn,
	.deinit = sc2150_tcpc_deinit,
#if CONFIG_TCPC_LOW_POWER_MODE
	.is_low_power_mode = sc2150_is_low_power_mode,
	.set_low_power_mode = sc2150_set_low_power_mode,
#endif
#if IS_ENABLED(CONFIG_USB_POWER_DELIVERY)
	.set_msg_header = sc2150_set_msg_header,
	.set_rx_enable = sc2150_set_rx_enable,
	.get_message = sc2150_get_message,
	.transmit = sc2150_transmit,
	.set_bist_test_mode = sc2150_set_bist_test_mode,
#endif
};

static irqreturn_t sc2150_intr_handler(int irq, void *data)
{
	struct sc2150_chip *chip = data;

	pm_wakeup_event(chip->dev, 500);
	tcpci_lock_typec(chip->tcpc);
	tcpci_alert(chip->tcpc);
	tcpci_unlock_typec(chip->tcpc);
	return IRQ_HANDLED;
}

static int sc2150_parse_dt(struct sc2150_chip *chip, struct device *dev)
{
	struct device_node *np = dev->of_node;
	struct tcpc_desc *desc;
	u32 val;

	desc = devm_kzalloc(dev, sizeof(*desc), GFP_KERNEL);
	if (!desc)
		return -ENOMEM;

	if (of_property_read_string(np, "sc-tcpc,name", &desc->name))
		desc->name = "type_c_port0";
	if (!of_property_read_u32(np, "sc-tcpc,role_def", &val))
		desc->role_def = val;
	else
		desc->role_def = TYPEC_ROLE_DRP;
	if (!of_property_read_u32(np, "sc-tcpc,rp_level", &val)) {
		switch (val) {
		case 1:
			desc->rp_lvl = TYPEC_CC_RP_1_5;
			break;
		case 2:
			desc->rp_lvl = TYPEC_CC_RP_3_0;
			break;
		default:
			desc->rp_lvl = TYPEC_CC_RP_DFT;
			break;
		}
	}
	if (!of_property_read_u32(np, "sc-tcpc,vconn_supply", &val))
		desc->vconn_supply = val;
	if (!of_property_read_u32(np, "sc-tcpc,notifier_supply_num", &val))
		desc->notifier_supply_num = val;

	chip->irq_gpio = of_get_named_gpio(np, "sc2150,intr-gpio", 0);
	chip->tcpc_desc = desc;
	return 0;
}

static int sc2150_i2c_probe(struct i2c_client *client,
			    const struct i2c_device_id *id)
{
	struct device *dev = &client->dev;
	struct sc2150_chip *chip;
	int ret;

	dev_info(dev, "%s (%s)\n", __func__, SC2150_DRV_VERSION);

	if (!i2c_check_functionality(client->adapter, I2C_FUNC_SMBUS_I2C_BLOCK))
		return -ENODEV;

	chip = devm_kzalloc(dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->client = client;
	chip->dev = dev;
	i2c_set_clientdata(client, chip);

	ret = sc2150_read_word(chip, TCPC_V10_REG_VID, &chip->chip_vid);
	if (ret < 0)
		return -EPROBE_DEFER;
	sc2150_read_word(chip, TCPC_V10_REG_PID, &chip->chip_pid);
	sc2150_read_word(chip, TCPC_V10_REG_DID, &chip->chip_id);

	dev_info(dev, "sc2150 VID=0x%04x PID=0x%04x DID=0x%04x\n",
		 chip->chip_vid, chip->chip_pid, chip->chip_id);

	ret = sc2150_parse_dt(chip, dev);
	if (ret < 0)
		return ret;

	device_init_wakeup(dev, true);

	chip->tcpc = tcpc_device_register(dev, chip->tcpc_desc,
					  &sc2150_tcpc_ops, chip);
	if (IS_ERR_OR_NULL(chip->tcpc))
		return -EINVAL;

	chip->tcpc->tcpc_flags = TCPC_FLAGS_LPM_WAKEUP_WATCHDOG |
				 TCPC_FLAGS_VCONN_SAFE5V_ONLY |
				 TCPC_FLAGS_PD_REV30;

	/* Clear any pending boot-time alerts before enabling level-low IRQ */
	sc2150_alert_status_clear(chip->tcpc, 0xffffffff);

	if (gpio_is_valid(chip->irq_gpio)) {
		ret = devm_gpio_request_one(dev, chip->irq_gpio,
					    GPIOF_IN, "sc2150_irq");
		if (ret < 0)
			goto err_unreg;
		chip->irq = gpio_to_irq(chip->irq_gpio);
	} else {
		chip->irq = client->irq;
	}

	ret = devm_request_threaded_irq(dev, chip->irq, NULL,
					sc2150_intr_handler,
					IRQF_TRIGGER_LOW | IRQF_ONESHOT,
					chip->tcpc_desc->name, chip);
	if (ret < 0)
		goto err_unreg;

	enable_irq_wake(chip->irq);
	tcpc_schedule_init_work(chip->tcpc);

	dev_info(dev, "sc2150 probe OK\n");
	return 0;

err_unreg:
	tcpc_device_unregister(dev, chip->tcpc);
	return ret;
}

static int sc2150_i2c_remove(struct i2c_client *client)
{
	struct sc2150_chip *chip = i2c_get_clientdata(client);

	if (chip && chip->tcpc)
		tcpc_device_unregister(chip->dev, chip->tcpc);
	return 0;
}

static void sc2150_shutdown(struct i2c_client *client)
{
	struct sc2150_chip *chip = i2c_get_clientdata(client);

	if (chip && chip->tcpc)
		sc2150_tcpc_deinit(chip->tcpc);
}

static const struct i2c_device_id sc2150_id_table[] = {
	{ "sc2150", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, sc2150_id_table);

static const struct of_device_id sc_match_table[] = {
	{ .compatible = "southchip,sc2150" },
	{ }
};
MODULE_DEVICE_TABLE(of, sc_match_table);

static struct i2c_driver sc2150_driver = {
	.driver = {
		.name = "sc2150",
		.owner = THIS_MODULE,
		.of_match_table = sc_match_table,
	},
	.probe = sc2150_i2c_probe,
	.remove = sc2150_i2c_remove,
	.shutdown = sc2150_shutdown,
	.id_table = sc2150_id_table,
};

module_i2c_driver(sc2150_driver);

MODULE_AUTHOR("Boqiang Liu <air-liu@southchip.com>");
MODULE_DESCRIPTION("SC2150 TCPC Driver");
MODULE_VERSION(SC2150_DRV_VERSION);
MODULE_LICENSE("GPL");
