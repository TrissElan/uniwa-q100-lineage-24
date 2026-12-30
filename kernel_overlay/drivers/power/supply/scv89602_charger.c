// SPDX-License-Identifier: GPL-2.0
/*
 * Southchip SCV89602D Switch-Mode Battery Charger Driver
 *
 * Clean-room OSS implementation for MediaTek MT6789 (UNIWA Q100)
 * Register map, bitfields, ADC scaling, and BC1.2 state machine verified
 * against device tree and hardware register layout.
 */

#include <linux/bits.h>
#include <linux/delay.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/gpio.h>
#include <linux/i2c.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_gpio.h>
#include <linux/phy/phy.h>
#include <linux/pm_wakeup.h>
#include <linux/power_supply.h>
#include <linux/regulator/driver.h>
#include <linux/regulator/machine.h>
#include <linux/regulator/of_regulator.h>
#include <linux/slab.h>
#include <linux/workqueue.h>

#include "charger_class.h"
#include "mtk_charger.h"
#include "scv89602_charger.h"

#define SCV89602D_DRV_VER	"1.0-oss"

enum scv89602d_usbsw_state {
	USBSW_CHG = 0,
	USBSW_USB = 1,
};

struct scv89602d_field {
	u8 reg;
	u8 lsb;
	u8 msb;
};

enum scv89602d_fields {
	F_VAC_OVP = 0,		/* 0x04 [1:0] */
	F_WD_RST,		/* 0x07 [3:3] */
	F_WD_TIMER,		/* 0x07 [1:0] */
	F_REG_RST,		/* 0x08 [7:7] */
	F_VBUS_GD_STAT,		/* 0x09 [1:1] */
	F_PN,			/* 0x0b [6:3] */
	F_ADC_EN,		/* 0x0f [7:7] */
	F_ADC_RATE,		/* 0x0f [6:6] */
	F_VSYS_MIN,		/* 0x30 [2:0] */
	F_VBAT_REG,		/* 0x31 [6:0] */
	F_ICHG,			/* 0x32 [5:0] */
	F_VINDPM_TRACK,		/* 0x33 [6:5] */
	F_VINDPM,		/* 0x33 [3:0] */
	F_EN_HIZ,		/* 0x34 [7:7] */
	F_IINDPM_UPD_DIS,	/* 0x34 [6:6] */
	F_IINLIM,		/* 0x34 [4:0] */
	F_IPRECHG,		/* 0x36 [4:0] */
	F_EN_TERM,		/* 0x37 [7:7] */
	F_ITERM,		/* 0x37 [3:0] */
	F_VRECHG,		/* 0x38 [1:0] */
	F_VBOOST,		/* 0x39 [7:3] */
	F_IBOOST,		/* 0x39 [2:0] */
	F_EN_CHG,		/* 0x3c [0:0] */
	F_EN_OTG,		/* 0x3c [1:1] */
	F_EN_TIMER,		/* 0x3f [6:6] */
	F_CHG_TIMER,		/* 0x3f [5:4] */
	F_PFM_DIS,		/* 0x3f [0:0] */
	F_VBAT_LOW_OTG,		/* 0x40 [5:5] */
	F_CHG_STAT,		/* 0x42 [7:5] */
	F_VINDPM_INT_MASK,	/* 0x49 [1:1] */
	F_IINDPM_INT_MASK,	/* 0x49 [0:0] */
	F_ITRICKLE,		/* 0x4e [2:2] */
	F_FORCE_DPDM,		/* 0x90 [7:7] */
	F_AUTO_DPDM_EN,		/* 0x90 [6:6] */
	F_HVDCP_EN,		/* 0x90 [5:5] */
	F_DPDM_VBUS_TYPE,	/* 0x94 [7:5] */
	F_DPDM_DONE,		/* 0x94 [2:2] */
	F_MAX_FIELDS
};

static const struct scv89602d_field scv89602d_fields[F_MAX_FIELDS] = {
	[F_VAC_OVP]		= { 0x04, 0, 1 },
	[F_WD_RST]		= { 0x07, 3, 3 },
	[F_WD_TIMER]		= { 0x07, 0, 1 },
	[F_REG_RST]		= { 0x08, 7, 7 },
	[F_VBUS_GD_STAT]	= { 0x09, 1, 1 },
	[F_PN]			= { 0x0b, 3, 6 },
	[F_ADC_EN]		= { 0x0f, 7, 7 },
	[F_ADC_RATE]		= { 0x0f, 6, 6 },
	[F_VSYS_MIN]		= { 0x30, 0, 2 },
	[F_VBAT_REG]		= { 0x31, 0, 6 },
	[F_ICHG]		= { 0x32, 0, 5 },
	[F_VINDPM_TRACK]	= { 0x33, 5, 6 },
	[F_VINDPM]		= { 0x33, 0, 3 },
	[F_EN_HIZ]		= { 0x34, 7, 7 },
	[F_IINDPM_UPD_DIS]	= { 0x34, 6, 6 },
	[F_IINLIM]		= { 0x34, 0, 4 },
	[F_IPRECHG]		= { 0x36, 0, 4 },
	[F_EN_TERM]		= { 0x37, 7, 7 },
	[F_ITERM]		= { 0x37, 0, 3 },
	[F_VRECHG]		= { 0x38, 0, 1 },
	[F_VBOOST]		= { 0x39, 3, 7 },
	[F_IBOOST]		= { 0x39, 0, 2 },
	[F_EN_CHG]		= { 0x3c, 0, 0 },
	[F_EN_OTG]		= { 0x3c, 1, 1 },
	[F_EN_TIMER]		= { 0x3f, 6, 6 },
	[F_CHG_TIMER]		= { 0x3f, 4, 5 },
	[F_PFM_DIS]		= { 0x3f, 0, 0 },
	[F_VBAT_LOW_OTG]	= { 0x40, 5, 5 },
	[F_CHG_STAT]		= { 0x42, 5, 7 },
	[F_VINDPM_INT_MASK]	= { 0x49, 1, 1 },
	[F_IINDPM_INT_MASK]	= { 0x49, 0, 0 },
	[F_ITRICKLE]		= { 0x4e, 2, 2 },
	[F_FORCE_DPDM]		= { 0x90, 7, 7 },
	[F_AUTO_DPDM_EN]	= { 0x90, 6, 6 },
	[F_HVDCP_EN]		= { 0x90, 5, 5 },
	[F_DPDM_VBUS_TYPE]	= { 0x94, 5, 7 },
	[F_DPDM_DONE]		= { 0x94, 2, 2 },
};

static const u32 scv89602d_vindpm_tbl[16] = {
	4000, 4100, 4200, 4300, 4400, 4500, 4600, 4700,
	4800, 7600, 8200, 8400, 8600, 10000, 10500, 10700,
};

static const u32 scv89602d_iboost_tbl[8] = {
	500, 900, 1300, 1500, 2100, 2500, 2900, 3000,
};

struct scv89602d_cfg {
	const char *chg_name;
	u32 pfm_dis;
	u32 vsys_min;
	u32 vbat_low_otg;
	u32 ipre_chg;
	u32 itrickle;
	u32 iterm;
	u32 vbat_volt;
	u32 vrechg_volt;
	u32 en_term;
	u32 hvdcp_en;
	u32 wdt_timer;
	u32 en_safety_timer;
	u32 charge_timer;
	u32 vac_ovp;
	u32 iboost;
	u32 vboost;
	u32 vindpm_track;
	u32 vindpm_int_mask;
	u32 iindpm_int_mask;
	u32 auto_dpdm_en;
	u32 iindpm_upd_dis;
};

struct scv89602d_dev {
	struct device *dev;
	struct i2c_client *client;
	struct scv89602d_cfg cfg;

	int irq_gpio;
	int irq;

	struct mutex i2c_lock;
	struct mutex bc_detect_lock;

	struct wakeup_source *chg_ws;
	struct delayed_work force_detect_dwork;
	struct delayed_work bc12_timeout_dwork;

	struct charger_device *chg_dev;
	struct power_supply *psy;
	struct power_supply_desc psy_desc;
	struct regulator_dev *otg_rdev;

	bool vbus_good;
	bool bc12_done;
	bool bc12_running;
	bool otg_en;
	int force_detect_cnt;
	int psy_type;
	int psy_usb_type;
	int chg_type_raw;
	u8 chg_stat;
};

static int scv89602d_read_reg(struct scv89602d_dev *sc, u8 reg, u8 *val)
{
	int ret;

	mutex_lock(&sc->i2c_lock);
	ret = i2c_smbus_read_i2c_block_data(sc->client, reg, 1, val);
	mutex_unlock(&sc->i2c_lock);
	if (ret < 0) {
		dev_err(sc->dev, "read reg 0x%02x failed: %d\n", reg, ret);
		return ret;
	}
	return 0;
}

static int __maybe_unused scv89602d_write_reg(struct scv89602d_dev *sc, u8 reg, u8 val)
{
	int ret;

	mutex_lock(&sc->i2c_lock);
	ret = i2c_smbus_write_i2c_block_data(sc->client, reg, 1, &val);
	mutex_unlock(&sc->i2c_lock);
	if (ret < 0) {
		dev_err(sc->dev, "write reg 0x%02x=0x%02x failed: %d\n",
			reg, val, ret);
		return ret;
	}
	return 0;
}

static int scv89602d_field_read(struct scv89602d_dev *sc,
				enum scv89602d_fields fid, u8 *val)
{
	const struct scv89602d_field *f = &scv89602d_fields[fid];
	u8 reg_val = 0, mask;
	int ret;

	ret = scv89602d_read_reg(sc, f->reg, &reg_val);
	if (ret < 0)
		return ret;

	mask = GENMASK(f->msb, f->lsb);
	*val = (reg_val & mask) >> f->lsb;
	return 0;
}

static int scv89602d_field_write(struct scv89602d_dev *sc,
				 enum scv89602d_fields fid, u8 val)
{
	const struct scv89602d_field *f = &scv89602d_fields[fid];
	u8 reg_val = 0, mask;
	int ret;

	mutex_lock(&sc->i2c_lock);
	ret = i2c_smbus_read_i2c_block_data(sc->client, f->reg, 1, &reg_val);
	if (ret < 0) {
		mutex_unlock(&sc->i2c_lock);
		dev_err(sc->dev, "field read reg 0x%02x failed: %d\n", f->reg, ret);
		return ret;
	}

	mask = GENMASK(f->msb, f->lsb);
	reg_val &= ~mask;
	reg_val |= (val << f->lsb) & mask;

	ret = i2c_smbus_write_i2c_block_data(sc->client, f->reg, 1, &reg_val);
	mutex_unlock(&sc->i2c_lock);
	if (ret < 0) {
		dev_err(sc->dev, "field write reg 0x%02x failed: %d\n", f->reg, ret);
		return ret;
	}
	return 0;
}

static void scv89602d_set_usbsw_state(struct scv89602d_dev *sc,
				      enum scv89602d_usbsw_state state)
{
	struct phy *phy;
	int mode = (state == USBSW_CHG) ? 1 : 2;
	int ret;

	phy = phy_get(sc->dev, "usb2-phy");
	if (IS_ERR_OR_NULL(phy)) {
		dev_dbg(sc->dev, "usb2-phy not available\n");
		return;
	}

	ret = phy_set_mode_ext(phy, PHY_MODE_USB_DEVICE, mode);
	if (ret)
		dev_err(sc->dev, "phy_set_mode_ext(%d) failed: %d\n", mode, ret);

	phy_put(sc->dev, phy);
}

static int scv89602d_read_adc(struct scv89602d_dev *sc,
			      enum scv89602d_adc_ch ch, int *val)
{
	u8 reg, raw = 0;
	int ret;

	ret = scv89602d_field_write(sc, F_ADC_EN, 1);
	if (ret < 0)
		return ret;

	msleep(20);

	switch (ch) {
	case SCV89602D_ADC_IBUS:
		reg = SCV89602D_REG_ADC_IBUS;
		break;
	case SCV89602D_ADC_VBUS:
		reg = SCV89602D_REG_ADC_VBUS;
		break;
	case SCV89602D_ADC_VBAT:
		reg = SCV89602D_REG_ADC_VBAT;
		break;
	case SCV89602D_ADC_IBAT:
		reg = SCV89602D_REG_ADC_IBAT;
		break;
	case SCV89602D_ADC_VSYS:
		reg = SCV89602D_REG_ADC_VSYS;
		break;
	case SCV89602D_ADC_TDIE:
		reg = SCV89602D_REG_ADC_TDIE;
		break;
	default:
		scv89602d_field_write(sc, F_ADC_EN, 0);
		return -EINVAL;
	}

	ret = scv89602d_read_reg(sc, reg, &raw);
	scv89602d_field_write(sc, F_ADC_EN, 0);
	if (ret < 0)
		return ret;

	switch (ch) {
	case SCV89602D_ADC_IBUS:
		*val = raw * 11;	/* mA */
		break;
	case SCV89602D_ADC_VBUS:
		*val = raw * 60;	/* mV */
		break;
	case SCV89602D_ADC_VBAT:
	case SCV89602D_ADC_VSYS:
		*val = raw * 24;	/* mV */
		break;
	case SCV89602D_ADC_IBAT:
		*val = raw * 12;	/* mA */
		break;
	case SCV89602D_ADC_TDIE:
		*val = (int)raw * 3 - 40;
		break;
	}
	return 0;
}

static void scv89602d_force_dpdm(struct scv89602d_dev *sc)
{
	u8 hvdcp = 0;
	unsigned int timeout_ms = 900;

	mutex_lock(&sc->bc_detect_lock);
	if (sc->bc12_running) {
		mutex_unlock(&sc->bc_detect_lock);
		return;
	}
	sc->bc12_running = true;
	mutex_unlock(&sc->bc_detect_lock);

	if (scv89602d_field_read(sc, F_HVDCP_EN, &hvdcp) == 0 && hvdcp)
		timeout_ms = 3400;

	scv89602d_field_write(sc, F_VINDPM, 8);
	schedule_delayed_work(&sc->bc12_timeout_dwork,
			      msecs_to_jiffies(timeout_ms));
	scv89602d_field_write(sc, F_FORCE_DPDM, 1);
	sc->bc12_done = false;
}

static void scv89602d_get_charger_type(struct scv89602d_dev *sc)
{
	u8 stat = 0;
	u8 vbus_type;

	if (!sc->bc12_done) {
		sc->psy_type = POWER_SUPPLY_TYPE_UNKNOWN;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		return;
	}

	if (scv89602d_read_reg(sc, SCV89602D_REG_DPDM_STAT, &stat) < 0)
		return;

	vbus_type = (stat >> 5) & 0x07;
	sc->chg_type_raw = vbus_type;

	switch (vbus_type) {
	case SCV89602D_VBUS_USB_SDP:
		sc->psy_type = POWER_SUPPLY_TYPE_USB;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_SDP;
		break;
	case SCV89602D_VBUS_USB_CDP:
		sc->psy_type = POWER_SUPPLY_TYPE_USB_CDP;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_CDP;
		break;
	case SCV89602D_VBUS_USB_DCP:
	case SCV89602D_VBUS_HVDCP:
		sc->psy_type = POWER_SUPPLY_TYPE_USB_DCP;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_DCP;
		break;
	case SCV89602D_VBUS_NONSTD:
		sc->psy_type = POWER_SUPPLY_TYPE_USB_DCP;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_DCP;
		break;
	case SCV89602D_VBUS_UNKNOWN:
		sc->psy_type = POWER_SUPPLY_TYPE_UNKNOWN;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		if (sc->force_detect_cnt < 10) {
			sc->force_detect_cnt++;
			schedule_delayed_work(&sc->force_detect_dwork,
					      msecs_to_jiffies(500));
		}
		break;
	case SCV89602D_VBUS_NONE:
	default:
		sc->psy_type = POWER_SUPPLY_TYPE_UNKNOWN;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		break;
	}

	scv89602d_set_usbsw_state(sc, USBSW_USB);
	dev_info(sc->dev, "BC1.2 vbus_type=%u -> psy_type=%d usb_type=%d\n",
		 vbus_type, sc->psy_type, sc->psy_usb_type);
}

static void scv89602d_force_detect_work(struct work_struct *work)
{
	struct scv89602d_dev *sc = container_of(work, struct scv89602d_dev,
						force_detect_dwork.work);

	scv89602d_set_usbsw_state(sc, USBSW_CHG);
	scv89602d_force_dpdm(sc);
}

static void scv89602d_bc12_timeout_work(struct work_struct *work)
{
	struct scv89602d_dev *sc = container_of(work, struct scv89602d_dev,
						bc12_timeout_dwork.work);

	mutex_lock(&sc->bc_detect_lock);
	sc->bc12_running = false;
	mutex_unlock(&sc->bc_detect_lock);

	sc->bc12_done = true;
	scv89602d_get_charger_type(sc);
	if (sc->psy)
		power_supply_changed(sc->psy);
}

static irqreturn_t scv89602d_irq_handler(int irq, void *data)
{
	struct scv89602d_dev *sc = data;
	u8 f_sys = 0, f0 = 0, f1 = 0, f2 = 0, f_dpdm = 0;
	u8 vbus_gd = 0, otg_en = 0, dpdm_stat = 0, chg_stat = 0;
	bool prev_vbus, prev_otg, changed;
	int prev_psy_type, prev_usb_type;
	u8 prev_chg_stat;

	/* Clear latched flag registers */
	scv89602d_read_reg(sc, SCV89602D_REG_0A, &f_sys);
	scv89602d_read_reg(sc, SCV89602D_REG_CHG_FLAG0, &f0);
	scv89602d_read_reg(sc, SCV89602D_REG_CHG_FLAG1, &f1);
	scv89602d_read_reg(sc, SCV89602D_REG_CHG_FLAG2, &f2);
	scv89602d_read_reg(sc, SCV89602D_REG_DPDM_FLAG, &f_dpdm);

	scv89602d_field_read(sc, F_VBUS_GD_STAT, &vbus_gd);
	scv89602d_field_read(sc, F_EN_OTG, &otg_en);
	scv89602d_field_read(sc, F_CHG_STAT, &chg_stat);
	scv89602d_read_reg(sc, SCV89602D_REG_DPDM_STAT, &dpdm_stat);

	prev_vbus = sc->vbus_good;
	prev_otg = sc->otg_en;
	prev_psy_type = sc->psy_type;
	prev_usb_type = sc->psy_usb_type;
	prev_chg_stat = sc->chg_stat;

	sc->vbus_good = !!vbus_gd && !otg_en;
	sc->otg_en = !!otg_en;
	sc->chg_stat = chg_stat;

	if (sc->vbus_good && !prev_vbus) {
		/* Charger inserted */
		dev_info(sc->dev, "VBUS inserted (flags=%02x %02x %02x %02x %02x)\n",
			 f_sys, f0, f1, f2, f_dpdm);
		sc->force_detect_cnt = 0;
		sc->bc12_done = false;
		scv89602d_field_write(sc, F_VINDPM, 6); /* 4600 mV */
		scv89602d_set_usbsw_state(sc, USBSW_CHG);
		schedule_delayed_work(&sc->force_detect_dwork,
				      msecs_to_jiffies(20));
	} else if (!sc->vbus_good && prev_vbus) {
		/* Charger removed */
		dev_info(sc->dev, "VBUS removed\n");
		cancel_delayed_work_sync(&sc->force_detect_dwork);
		cancel_delayed_work_sync(&sc->bc12_timeout_dwork);
		mutex_lock(&sc->bc_detect_lock);
		sc->bc12_running = false;
		mutex_unlock(&sc->bc_detect_lock);
		sc->bc12_done = false;
		sc->psy_type = POWER_SUPPLY_TYPE_UNKNOWN;
		sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		scv89602d_field_write(sc, F_IINLIM, 4); /* 500 mA */
		scv89602d_field_write(sc, F_ICHG, 8);   /* 480 mA */
		scv89602d_set_usbsw_state(sc, USBSW_USB);
	}

	if (sc->vbus_good && !sc->bc12_done && (dpdm_stat & BIT(2))) {
		cancel_delayed_work(&sc->bc12_timeout_dwork);
		mutex_lock(&sc->bc_detect_lock);
		sc->bc12_running = false;
		mutex_unlock(&sc->bc_detect_lock);
		sc->bc12_done = true;
		scv89602d_get_charger_type(sc);
	}

	changed = (sc->vbus_good != prev_vbus) ||
		  (sc->otg_en != prev_otg) ||
		  (sc->psy_type != prev_psy_type) ||
		  (sc->psy_usb_type != prev_usb_type) ||
		  (sc->chg_stat != prev_chg_stat);

	if (sc->psy && changed)
		power_supply_changed(sc->psy);

	return IRQ_HANDLED;
}

/* ==================== MTK charger_class ops ==================== */

static int scv89602d_plug_in(struct charger_device *chg_dev)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	return scv89602d_field_write(sc, F_EN_CHG, 1);
}

static int scv89602d_plug_out(struct charger_device *chg_dev)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	scv89602d_field_write(sc, F_EN_HIZ, 0);
	return scv89602d_field_write(sc, F_EN_CHG, 0);
}

static int scv89602d_enable(struct charger_device *chg_dev, bool en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	return scv89602d_field_write(sc, F_EN_CHG, en ? 1 : 0);
}

static int scv89602d_is_enabled(struct charger_device *chg_dev, bool *en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_EN_CHG, &val);
	if (ret < 0)
		return ret;
	*en = !!val;
	return 0;
}

static int scv89602d_get_charging_current(struct charger_device *chg_dev, u32 *uA)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_ICHG, &val);
	if (ret < 0)
		return ret;
	*uA = val * SCV89602D_ICHG_STEP_MA * 1000;
	return 0;
}

static int scv89602d_set_charging_current(struct charger_device *chg_dev, u32 uA)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u32 mA = clamp_val(uA / 1000, SCV89602D_ICHG_MIN_MA, SCV89602D_ICHG_MAX_MA);
	u8 reg_val = mA / SCV89602D_ICHG_STEP_MA;

	return scv89602d_field_write(sc, F_ICHG, reg_val);
}

static int scv89602d_get_min_ichg(struct charger_device *chg_dev, u32 *uA)
{
	*uA = 60000;
	return 0;
}

static int scv89602d_set_constant_voltage(struct charger_device *chg_dev, u32 uV)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u32 mV = clamp_val(uV / 1000, SCV89602D_CV_MIN_MV, SCV89602D_CV_MAX_MV);
	u8 reg_val = (mV - SCV89602D_CV_MIN_MV) / SCV89602D_CV_STEP_MV;

	return scv89602d_field_write(sc, F_VBAT_REG, reg_val);
}

static int scv89602d_get_constant_voltage(struct charger_device *chg_dev, u32 *uV)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_VBAT_REG, &val);
	if (ret < 0)
		return ret;
	*uV = (SCV89602D_CV_MIN_MV + val * SCV89602D_CV_STEP_MV) * 1000;
	return 0;
}

static int scv89602d_get_input_current(struct charger_device *chg_dev, u32 *uA)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_IINLIM, &val);
	if (ret < 0)
		return ret;
	*uA = (SCV89602D_IINLIM_MIN_MA + val * SCV89602D_IINLIM_STEP_MA) * 1000;
	return 0;
}

static int scv89602d_set_input_current(struct charger_device *chg_dev, u32 uA)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u32 mA = clamp_val(uA / 1000, SCV89602D_IINLIM_MIN_MA, SCV89602D_IINLIM_MAX_MA);
	u8 reg_val = (mA - SCV89602D_IINLIM_MIN_MA) / SCV89602D_IINLIM_STEP_MA;

	return scv89602d_field_write(sc, F_IINLIM, reg_val);
}

static int scv89602d_set_ieoc(struct charger_device *chg_dev, u32 uA)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u32 mA = clamp_val(uA / 1000, SCV89602D_ITERM_MIN_MA, SCV89602D_ITERM_MAX_MA);
	u8 reg_val = (mA - SCV89602D_ITERM_MIN_MA) / SCV89602D_ITERM_STEP_MA;

	return scv89602d_field_write(sc, F_ITERM, reg_val);
}

static int scv89602d_kick_wdt(struct charger_device *chg_dev)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	return scv89602d_field_write(sc, F_WD_RST, 1);
}

static int scv89602d_do_event(struct charger_device *chg_dev, u32 event, u32 args)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	switch (event) {
	case EVENT_FULL:
	case EVENT_RECHARGE:
	case EVENT_DISCHARGE:
		if (sc->psy)
			power_supply_changed(sc->psy);
		break;
	default:
		break;
	}
	return 0;
}

static int scv89602d_set_ivl(struct charger_device *chg_dev, u32 uV)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u32 mV = uV / 1000;
	u8 best = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(scv89602d_vindpm_tbl); i++) {
		if (mV >= scv89602d_vindpm_tbl[i])
			best = i;
		else
			break;
	}
	return scv89602d_field_write(sc, F_VINDPM, best);
}

static int scv89602d_is_powerpath_enabled(struct charger_device *chg_dev, bool *en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_EN_CHG, &val);
	if (ret < 0)
		return ret;
	*en = !!val;
	return 0;
}

static int scv89602d_enable_powerpath(struct charger_device *chg_dev, bool en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	return scv89602d_field_write(sc, F_EN_CHG, en ? 1 : 0);
}

static int scv89602d_enable_hz(struct charger_device *chg_dev, bool en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	return scv89602d_field_write(sc, F_EN_HIZ, en ? 1 : 0);
}

static int scv89602d_is_safety_timer_enabled(struct charger_device *chg_dev, bool *en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_EN_TIMER, &val);
	if (ret < 0)
		return ret;
	*en = !!val;
	return 0;
}

static int scv89602d_set_safety_timer(struct charger_device *chg_dev, bool en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);

	return scv89602d_field_write(sc, F_EN_TIMER, en ? 1 : 0);
}

static int scv89602d_set_otg(struct charger_device *chg_dev, bool en)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	int ret;

	ret = scv89602d_field_write(sc, F_EN_OTG, en ? 1 : 0);
	if (!ret)
		sc->otg_en = en;
	return ret;
}

static int scv89602d_set_boost_ilmt(struct charger_device *chg_dev, u32 uA)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u32 mA = uA / 1000;
	u8 best = 0;
	int i;

	for (i = 0; i < ARRAY_SIZE(scv89602d_iboost_tbl); i++) {
		if (mA >= scv89602d_iboost_tbl[i])
			best = i;
		else
			break;
	}
	return scv89602d_field_write(sc, F_IBOOST, best);
}

static int scv89602d_is_charging_done(struct charger_device *chg_dev, bool *done)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	u8 stat = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_CHG_STAT, &stat);
	if (ret < 0)
		return ret;
	*done = (stat == SCV89602D_CHG_STAT_DONE);
	return 0;
}

static int scv89602d_get_vbus(struct charger_device *chg_dev, u32 *vbus)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	int mV = 0, ret;

	ret = scv89602d_read_adc(sc, SCV89602D_ADC_VBUS, &mV);
	if (ret < 0)
		return ret;
	*vbus = mV * 1000;
	return 0;
}

static int scv89602d_get_ibus(struct charger_device *chg_dev, u32 *ibus)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	int mA = 0, ret;

	ret = scv89602d_read_adc(sc, SCV89602D_ADC_IBUS, &mA);
	if (ret < 0)
		return ret;
	*ibus = mA * 1000;
	return 0;
}

static int scv89602d_get_ibat(struct charger_device *chg_dev, u32 *ibat)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	int mA = 0, ret;

	ret = scv89602d_read_adc(sc, SCV89602D_ADC_IBAT, &mA);
	if (ret < 0)
		return ret;
	*ibat = mA * 1000;
	return 0;
}

static int scv89602d_get_adc(struct charger_device *chg_dev,
			     enum adc_channel chan, int *min, int *max)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	enum scv89602d_adc_ch ch;
	int val = 0, ret;

	switch (chan) {
	case ADC_CHANNEL_VBUS:
		ch = SCV89602D_ADC_VBUS;
		break;
	case ADC_CHANNEL_IBUS:
		ch = SCV89602D_ADC_IBUS;
		break;
	case ADC_CHANNEL_VBAT:
		ch = SCV89602D_ADC_VBAT;
		break;
	case ADC_CHANNEL_IBAT:
		ch = SCV89602D_ADC_IBAT;
		break;
	case ADC_CHANNEL_VSYS:
		ch = SCV89602D_ADC_VSYS;
		break;
	case ADC_CHANNEL_TEMP_JC:
		ch = SCV89602D_ADC_TDIE;
		break;
	default:
		return -EINVAL;
	}

	ret = scv89602d_read_adc(sc, ch, &val);
	if (ret < 0)
		return ret;

	if (chan != ADC_CHANNEL_TEMP_JC)
		val *= 1000;
	if (min)
		*min = val;
	if (max)
		*max = val;
	return 0;
}

static int scv89602d_dump_registers(struct charger_device *chg_dev)
{
	struct scv89602d_dev *sc = charger_get_data(chg_dev);
	static const u8 regs[] = {
		0x04, 0x07, 0x09, 0x0b, 0x0f,
		0x30, 0x31, 0x32, 0x33, 0x34, 0x36, 0x37,
		0x39, 0x3c, 0x3f, 0x42, 0x90, 0x94,
	};
	u8 val;
	int i;

	for (i = 0; i < ARRAY_SIZE(regs); i++) {
		if (scv89602d_read_reg(sc, regs[i], &val) == 0)
			dev_dbg(sc->dev, "reg[0x%02x]=0x%02x\n", regs[i], val);
	}
	return 0;
}

static const struct charger_properties scv89602d_chg_props = {
	.alias_name = "scv89602d_chg",
};

static const struct charger_ops scv89602d_chg_ops = {
	.plug_in = scv89602d_plug_in,
	.plug_out = scv89602d_plug_out,
	.enable = scv89602d_enable,
	.is_enabled = scv89602d_is_enabled,
	.get_charging_current = scv89602d_get_charging_current,
	.set_charging_current = scv89602d_set_charging_current,
	.get_min_charging_current = scv89602d_get_min_ichg,
	.set_constant_voltage = scv89602d_set_constant_voltage,
	.get_constant_voltage = scv89602d_get_constant_voltage,
	.get_input_current = scv89602d_get_input_current,
	.set_input_current = scv89602d_set_input_current,
	.set_eoc_current = scv89602d_set_ieoc,
	.kick_wdt = scv89602d_kick_wdt,
	.event = scv89602d_do_event,
	.set_mivr = scv89602d_set_ivl,
	.is_powerpath_enabled = scv89602d_is_powerpath_enabled,
	.enable_powerpath = scv89602d_enable_powerpath,
	.is_safety_timer_enabled = scv89602d_is_safety_timer_enabled,
	.enable_safety_timer = scv89602d_set_safety_timer,
	.enable_otg = scv89602d_set_otg,
	.set_boost_current_limit = scv89602d_set_boost_ilmt,
	.is_charging_done = scv89602d_is_charging_done,
	.dump_registers = scv89602d_dump_registers,
	.get_adc = scv89602d_get_adc,
	.get_vbus_adc = scv89602d_get_vbus,
	.get_ibus_adc = scv89602d_get_ibus,
	.get_ibat_adc = scv89602d_get_ibat,
	.enable_hz = scv89602d_enable_hz,
};

/* ==================== OTG VBUS Regulator ==================== */

static int scv89602d_vbus_enable(struct regulator_dev *rdev)
{
	struct scv89602d_dev *sc = rdev_get_drvdata(rdev);

	sc->otg_en = true;
	return scv89602d_field_write(sc, F_EN_OTG, 1);
}

static int scv89602d_vbus_disable(struct regulator_dev *rdev)
{
	struct scv89602d_dev *sc = rdev_get_drvdata(rdev);

	sc->otg_en = false;
	return scv89602d_field_write(sc, F_EN_OTG, 0);
}

static int scv89602d_vbus_is_enabled(struct regulator_dev *rdev)
{
	struct scv89602d_dev *sc = rdev_get_drvdata(rdev);
	u8 val = 0;
	int ret;

	ret = scv89602d_field_read(sc, F_EN_OTG, &val);
	if (ret < 0)
		return ret;
	return !!val;
}

static int scv89602d_vbus_set_current_limit(struct regulator_dev *rdev,
					    int min_uA, int max_uA)
{
	struct scv89602d_dev *sc = rdev_get_drvdata(rdev);

	return scv89602d_set_boost_ilmt(sc->chg_dev, (u32)max_uA);
}

static const struct regulator_ops scv89602d_vbus_ops = {
	.enable = scv89602d_vbus_enable,
	.disable = scv89602d_vbus_disable,
	.is_enabled = scv89602d_vbus_is_enabled,
	.set_current_limit = scv89602d_vbus_set_current_limit,
};

static const struct regulator_desc scv89602d_vbus_desc = {
	.name = "usb-otg-vbus",
	.of_match = "usb-otg-vbus",
	.ops = &scv89602d_vbus_ops,
	.type = REGULATOR_VOLTAGE,
	.fixed_uV = 5000000,
	.n_voltages = 1,
	.owner = THIS_MODULE,
};

/* ==================== Power Supply Interface ==================== */

static enum power_supply_usb_type scv89602d_usb_types[] = {
	POWER_SUPPLY_USB_TYPE_UNKNOWN,
	POWER_SUPPLY_USB_TYPE_SDP,
	POWER_SUPPLY_USB_TYPE_CDP,
	POWER_SUPPLY_USB_TYPE_DCP,
};

static enum power_supply_property scv89602d_psy_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_ONLINE,
	POWER_SUPPLY_PROP_TYPE,
	POWER_SUPPLY_PROP_USB_TYPE,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
	POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT,
	POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_MAX,
};

static int scv89602d_psy_get_prop(struct power_supply *psy,
				  enum power_supply_property psp,
				  union power_supply_propval *val)
{
	struct scv89602d_dev *sc = power_supply_get_drvdata(psy);
	u8 reg = 0;
	u32 tmp = 0;
	int ret = 0;

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		val->intval = sc->vbus_good ? 1 : 0;
		break;
	case POWER_SUPPLY_PROP_TYPE:
		val->intval = sc->psy_type;
		break;
	case POWER_SUPPLY_PROP_USB_TYPE:
		val->intval = sc->psy_usb_type;
		break;
	case POWER_SUPPLY_PROP_STATUS:
		if (!sc->vbus_good) {
			val->intval = POWER_SUPPLY_STATUS_DISCHARGING;
			break;
		}
		ret = scv89602d_field_read(sc, F_CHG_STAT, &reg);
		if (ret < 0)
			return ret;
		switch (reg) {
		case SCV89602D_CHG_STAT_TRICKLE:
		case SCV89602D_CHG_STAT_PRE:
		case SCV89602D_CHG_STAT_FAST:
		case SCV89602D_CHG_STAT_TAPER:
			val->intval = POWER_SUPPLY_STATUS_CHARGING;
			break;
		case SCV89602D_CHG_STAT_DONE:
			val->intval = POWER_SUPPLY_STATUS_FULL;
			break;
		default:
			val->intval = POWER_SUPPLY_STATUS_NOT_CHARGING;
			break;
		}
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		ret = scv89602d_get_charging_current(sc->chg_dev, &tmp);
		val->intval = tmp;
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		ret = scv89602d_get_constant_voltage(sc->chg_dev, &tmp);
		val->intval = tmp;
		break;
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		ret = scv89602d_get_input_current(sc->chg_dev, &tmp);
		val->intval = tmp;
		break;
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
		ret = scv89602d_field_read(sc, F_VINDPM, &reg);
		if (!ret)
			val->intval = scv89602d_vindpm_tbl[reg & 0x0f] * 1000;
		break;
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		ret = scv89602d_field_read(sc, F_ITERM, &reg);
		if (!ret)
			val->intval = (SCV89602D_ITERM_MIN_MA +
				       reg * SCV89602D_ITERM_STEP_MA) * 1000;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		val->intval = 12000000;
		break;
	case POWER_SUPPLY_PROP_CURRENT_MAX:
		val->intval = 1500000;
		break;
	default:
		return -EINVAL;
	}
	return ret;
}

static int scv89602d_psy_set_prop(struct power_supply *psy,
				  enum power_supply_property psp,
				  const union power_supply_propval *val)
{
	struct scv89602d_dev *sc = power_supply_get_drvdata(psy);

	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
		/*
		 * mtk_chg_type_det writes ONLINE on Type-C/PD transitions;
		 * do not re-trigger BC1.2 DPDM detection while USB/PD is active.
		 */
		if (!val->intval) {
			sc->bc12_done = false;
			sc->psy_type = POWER_SUPPLY_TYPE_UNKNOWN;
			sc->psy_usb_type = POWER_SUPPLY_USB_TYPE_UNKNOWN;
		} else if (!sc->bc12_done && !sc->bc12_running) {
			scv89602d_set_usbsw_state(sc, USBSW_CHG);
			scv89602d_force_dpdm(sc);
		}
		return 0;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		return scv89602d_set_charging_current(sc->chg_dev, val->intval);
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
		return scv89602d_set_constant_voltage(sc->chg_dev, val->intval);
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		return scv89602d_set_input_current(sc->chg_dev, val->intval);
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
		return scv89602d_set_ivl(sc->chg_dev, val->intval);
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		return scv89602d_set_ieoc(sc->chg_dev, val->intval);
	default:
		return -EINVAL;
	}
}

static int scv89602d_psy_prop_is_writeable(struct power_supply *psy,
					   enum power_supply_property psp)
{
	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
	case POWER_SUPPLY_PROP_INPUT_VOLTAGE_LIMIT:
	case POWER_SUPPLY_PROP_CHARGE_TERM_CURRENT:
		return 1;
	default:
		return 0;
	}
}

/* ==================== DT Parsing & Hardware Init ==================== */

static void scv89602d_parse_dt(struct scv89602d_dev *sc)
{
	struct device_node *np = sc->dev->of_node;
	struct scv89602d_cfg *c = &sc->cfg;

	/* Defaults from Q100 stock configuration */
	c->chg_name = "primary_chg";
	c->pfm_dis = 0;
	c->vsys_min = 5;
	c->vbat_low_otg = 1;
	c->ipre_chg = 2;
	c->itrickle = 0;
	c->iterm = 1;
	c->vbat_volt = 0x5c; /* 4450 mV */
	c->vrechg_volt = 0;
	c->en_term = 1;
	c->hvdcp_en = 0;
	c->wdt_timer = 0;
	c->en_safety_timer = 1;
	c->charge_timer = 3;
	c->vac_ovp = 3;
	c->iboost = 3;
	c->vboost = 5100;
	c->vindpm_track = 0;
	c->vindpm_int_mask = 1;
	c->iindpm_int_mask = 1;
	c->auto_dpdm_en = 1;
	c->iindpm_upd_dis = 1;

	sc->irq_gpio = of_get_named_gpio(np, "scv89602d,intr-gpio", 0);
	of_property_read_string(np, "scv89602d,charger_name", &c->chg_name);
	of_property_read_u32(np, "scv89602d,pfm-dis", &c->pfm_dis);
	of_property_read_u32(np, "scv89602d,vsys-min", &c->vsys_min);
	of_property_read_u32(np, "scv89602d,vbat-low-otg", &c->vbat_low_otg);
	of_property_read_u32(np, "scv89602d,ipre-chg", &c->ipre_chg);
	of_property_read_u32(np, "scv89602d,itrickle", &c->itrickle);
	of_property_read_u32(np, "scv89602d,itermination", &c->iterm);
	of_property_read_u32(np, "scv89602d,vbat-volt", &c->vbat_volt);
	of_property_read_u32(np, "scv89602d,vrechg-volt", &c->vrechg_volt);
	of_property_read_u32(np, "scv89602d,en-termination", &c->en_term);
	of_property_read_u32(np, "scv89602d,hvdcp-en", &c->hvdcp_en);
	of_property_read_u32(np, "scv89602d,wdt-timer", &c->wdt_timer);
	of_property_read_u32(np, "scv89602d,en-safety-timer", &c->en_safety_timer);
	of_property_read_u32(np, "scv89602d,charge-timer", &c->charge_timer);
	of_property_read_u32(np, "scv89602d,vac-ovp", &c->vac_ovp);
	of_property_read_u32(np, "scv89602d,iboost", &c->iboost);
	of_property_read_u32(np, "scv89602d,vboost", &c->vboost);
	of_property_read_u32(np, "scv89602d,vindpm-track", &c->vindpm_track);
	of_property_read_u32(np, "scv89602d,vindpm-int-mask", &c->vindpm_int_mask);
	of_property_read_u32(np, "scv89602d,iindpm-int-mask", &c->iindpm_int_mask);
	of_property_read_u32(np, "scv89602d,auto-dpdm-en", &c->auto_dpdm_en);
	of_property_read_u32(np, "scv89602d,iindpm-update-dis", &c->iindpm_upd_dis);
}

static int scv89602d_hw_init(struct scv89602d_dev *sc)
{
	struct scv89602d_cfg *c = &sc->cfg;
	u8 vboost_reg;

	/* Reset registers to default then apply DT configuration */
	scv89602d_field_write(sc, F_REG_RST, 1);
	msleep(10);

	vboost_reg = (clamp_val(c->vboost, SCV89602D_VBOOST_MIN_MV,
				SCV89602D_VBOOST_MAX_MV) -
		      SCV89602D_VBOOST_MIN_MV) / SCV89602D_VBOOST_STEP_MV;

	scv89602d_field_write(sc, F_PFM_DIS, c->pfm_dis);
	scv89602d_field_write(sc, F_VSYS_MIN, c->vsys_min);
	scv89602d_field_write(sc, F_VBAT_LOW_OTG, c->vbat_low_otg);
	scv89602d_field_write(sc, F_IPRECHG, c->ipre_chg);
	scv89602d_field_write(sc, F_ITRICKLE, c->itrickle);
	scv89602d_field_write(sc, F_ITERM, c->iterm);
	scv89602d_field_write(sc, F_VBAT_REG, c->vbat_volt);
	scv89602d_field_write(sc, F_VRECHG, c->vrechg_volt);
	scv89602d_field_write(sc, F_EN_TERM, c->en_term);
	scv89602d_field_write(sc, F_HVDCP_EN, c->hvdcp_en);
	scv89602d_field_write(sc, F_WD_TIMER, c->wdt_timer);
	scv89602d_field_write(sc, F_EN_TIMER, c->en_safety_timer);
	scv89602d_field_write(sc, F_CHG_TIMER, c->charge_timer);
	scv89602d_field_write(sc, F_VAC_OVP, c->vac_ovp);
	scv89602d_field_write(sc, F_IBOOST, c->iboost);
	scv89602d_field_write(sc, F_VBOOST, vboost_reg);
	scv89602d_field_write(sc, F_VINDPM_TRACK, c->vindpm_track);
	scv89602d_field_write(sc, F_VINDPM_INT_MASK, c->vindpm_int_mask);
	scv89602d_field_write(sc, F_IINDPM_INT_MASK, c->iindpm_int_mask);
	scv89602d_field_write(sc, F_AUTO_DPDM_EN, c->auto_dpdm_en);
	scv89602d_field_write(sc, F_IINDPM_UPD_DIS, c->iindpm_upd_dis);

	/* Safe initial input/charge limits before MTK charger algorithm takes over */
	scv89602d_field_write(sc, F_IINLIM, 4); /* 500 mA */
	scv89602d_field_write(sc, F_ICHG, 8);   /* 480 mA */
	scv89602d_field_write(sc, F_ADC_RATE, 1); /* one-shot ADC */

	return 0;
}

static int scv89602d_charger_probe(struct i2c_client *client,
				   const struct i2c_device_id *id)
{
	struct scv89602d_dev *sc;
	struct power_supply_config psy_cfg = {};
	struct regulator_config rcfg = {};
	static char *supplied_to[] = { "battery", "mtk-master-charger" };
	u8 pn = 0;
	int ret;

	dev_info(&client->dev, "scv89602d_charger probe (%s)\n", SCV89602D_DRV_VER);

	sc = devm_kzalloc(&client->dev, sizeof(*sc), GFP_KERNEL);
	if (!sc)
		return -ENOMEM;

	sc->dev = &client->dev;
	sc->client = client;
	i2c_set_clientdata(client, sc);
	mutex_init(&sc->i2c_lock);
	mutex_init(&sc->bc_detect_lock);

	ret = scv89602d_field_read(sc, F_PN, &pn);
	if (ret < 0 || pn != SCV89602D_PN_VALUE) {
		dev_err(sc->dev, "invalid part number 0x%02x (ret=%d)\n", pn, ret);
		return -ENODEV;
	}
	dev_info(sc->dev, "detected SCV89602D (PN=0x%02x)\n", pn);

	INIT_DELAYED_WORK(&sc->force_detect_dwork, scv89602d_force_detect_work);
	INIT_DELAYED_WORK(&sc->bc12_timeout_dwork, scv89602d_bc12_timeout_work);

	scv89602d_parse_dt(sc);
	sc->chg_ws = wakeup_source_register(sc->dev, "scv89602d_chg_ws");

	scv89602d_hw_init(sc);

	sc->chg_dev = charger_device_register(sc->cfg.chg_name, sc->dev, sc,
					      &scv89602d_chg_ops,
					      &scv89602d_chg_props);
	if (IS_ERR_OR_NULL(sc->chg_dev)) {
		ret = IS_ERR(sc->chg_dev) ? PTR_ERR(sc->chg_dev) : -EINVAL;
		dev_err(sc->dev, "charger_device_register failed: %d\n", ret);
		return ret;
	}

	sc->psy_desc.name = "scv89602d-charger";
	sc->psy_desc.type = POWER_SUPPLY_TYPE_USB;
	sc->psy_desc.properties = scv89602d_psy_props;
	sc->psy_desc.num_properties = ARRAY_SIZE(scv89602d_psy_props);
	sc->psy_desc.usb_types = scv89602d_usb_types;
	sc->psy_desc.num_usb_types = ARRAY_SIZE(scv89602d_usb_types);
	sc->psy_desc.get_property = scv89602d_psy_get_prop;
	sc->psy_desc.set_property = scv89602d_psy_set_prop;
	sc->psy_desc.property_is_writeable = scv89602d_psy_prop_is_writeable;

	psy_cfg.drv_data = sc;
	psy_cfg.of_node = sc->dev->of_node;
	psy_cfg.supplied_to = supplied_to;
	psy_cfg.num_supplicants = ARRAY_SIZE(supplied_to);

	sc->psy = devm_power_supply_register(sc->dev, &sc->psy_desc, &psy_cfg);
	if (IS_ERR(sc->psy)) {
		ret = PTR_ERR(sc->psy);
		dev_err(sc->dev, "power_supply_register failed: %d\n", ret);
		charger_device_unregister(sc->chg_dev);
		return ret;
	}

	rcfg.dev = sc->dev;
	rcfg.driver_data = sc;
	sc->otg_rdev = devm_regulator_register(sc->dev, &scv89602d_vbus_desc, &rcfg);
	if (IS_ERR(sc->otg_rdev))
		dev_warn(sc->dev, "OTG VBUS regulator register failed: %ld\n",
			 PTR_ERR(sc->otg_rdev));

	if (gpio_is_valid(sc->irq_gpio)) {
		ret = devm_gpio_request_one(sc->dev, sc->irq_gpio,
					    GPIOF_IN, "scv89602d_irq");
		if (ret == 0) {
			sc->irq = gpio_to_irq(sc->irq_gpio);
			ret = devm_request_threaded_irq(sc->dev, sc->irq,
							NULL,
							scv89602d_irq_handler,
							IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
							"scv89602d_irq", sc);
			if (ret == 0)
				enable_irq_wake(sc->irq);
			else
				dev_err(sc->dev, "request_irq failed: %d\n", ret);
		}
	}

	/* Initial status sync (in case USB is already attached at boot) */
	scv89602d_irq_handler(sc->irq, sc);

	dev_info(sc->dev, "scv89602d_charger probe succeeded\n");
	return 0;
}

static int scv89602d_charger_remove(struct i2c_client *client)
{
	struct scv89602d_dev *sc = i2c_get_clientdata(client);

	cancel_delayed_work_sync(&sc->force_detect_dwork);
	cancel_delayed_work_sync(&sc->bc12_timeout_dwork);
	if (sc->chg_dev)
		charger_device_unregister(sc->chg_dev);
	if (sc->chg_ws)
		wakeup_source_unregister(sc->chg_ws);
	return 0;
}

static void scv89602d_charger_shutdown(struct i2c_client *client)
{
	struct scv89602d_dev *sc = i2c_get_clientdata(client);

	scv89602d_field_write(sc, F_ADC_EN, 0);
	scv89602d_field_write(sc, F_EN_OTG, 0);
}

static const struct of_device_id scv89602d_of_match[] = {
	{ .compatible = "sc,scv89602d" },
	{ }
};
MODULE_DEVICE_TABLE(of, scv89602d_of_match);

static const struct i2c_device_id scv89602d_i2c_id[] = {
	{ "scv89602d", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, scv89602d_i2c_id);

static struct i2c_driver scv89602d_charger_driver = {
	.driver = {
		.name = "scv89602d",
		.of_match_table = scv89602d_of_match,
	},
	.probe = scv89602d_charger_probe,
	.remove = scv89602d_charger_remove,
	.shutdown = scv89602d_charger_shutdown,
	.id_table = scv89602d_i2c_id,
};
module_i2c_driver(scv89602d_charger_driver);

MODULE_DESCRIPTION("Southchip SCV89602D Charger Driver");
MODULE_LICENSE("GPL v2");
