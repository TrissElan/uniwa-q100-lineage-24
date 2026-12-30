/* SPDX-License-Identifier: GPL-2.0 */
/*
 * Southchip SC2150 USB Type-C Port Controller Header
 * Reconstructed from UNIWA Q100 stock tcpc_sc2150.ko
 */

#ifndef __LINUX_SC2150_H
#define __LINUX_SC2150_H

#include "std_tcpci_v10.h"
#include "pd_dbg_info.h"

#define SC2150_VID			0x311C
#define SC2150_PID			0x2150

/* SC2150 Vendor-Specific Registers */
#define SC2150_REG_ANA_CTRL1		0x90
#define SC2150_REG_ANA_STATUS		0x97
#define SC2150_REG_ANA_INT		0x98
#define SC2150_REG_ANA_MASK		0x99
#define SC2150_REG_ANA_CTRL2		0x9B
#define SC2150_REG_ANA_CTRL3		0x9E
#define SC2150_REG_RST_CTRL		0xA0
#define SC2150_REG_DRP_CTRL		0xA2
#define SC2150_REG_DRP_DUTY_CTRL	0xA3

#define SC2150_REG_ANA_CTRL1_LPM_EN	BIT(3)
#define SC2150_REG_ANA_STATUS_VBUS80	BIT(1)
#define SC2150_REG_ANA_INT_WAKEUP	BIT(1)
#define SC2150_REG_ANA_MASK_WAKEUP	BIT(1)
#define SC2150_REG_RST_SW_RESET		BIT(0)

#endif /* __LINUX_SC2150_H */
