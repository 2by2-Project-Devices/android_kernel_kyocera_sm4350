/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2022 KYOCERA Corporation
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 and
 * only version 2 as published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 */
#if !defined(__NOPMI_CHG_COMMON_H__)
#define __NOPMI_CHG_COMMON_H__

#include <linux/slab.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <linux/power_supply.h>
#include <linux/qti_power_supply.h>
#include <linux/delay.h>
#include <linux/workqueue.h>
#include <linux/platform_device.h>
#include <linux/of.h>
#include <linux/of_device.h>
#include <linux/of_irq.h>
#include <linux/maxim-voter.h>
#include "maxim/max77729_charger.h"

/*
enum quick_charge_type {
	QUICK_CHARGE_NORMAL = 0,
	QUICK_CHARGE_FAST,
	QUICK_CHARGE_FLASH,
	QUICK_CHARGE_TURPE,
	QUICK_CHARGE_MAX,
};
*/

struct quick_charge {
	enum power_supply_type adap_type;
	enum power_supply_quick_charge_type adap_cap;
};


int nopmi_chg_is_usb_present(struct power_supply *usb_psy);
int nopmi_get_quick_charge_type(struct power_supply *psy);
#endif

