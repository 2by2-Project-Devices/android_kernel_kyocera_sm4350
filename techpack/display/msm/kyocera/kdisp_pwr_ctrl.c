/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2021 KYOCERA Corporation
 * (C) 2022 KYOCERA Corporation
 */
/* This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 * 
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 * 
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/gpio.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>
#include "../dsi/dsi_parser.h"
#include "kdisp_drv.h"
#include "kdisp_debug.h"

#include <linux/init.h>

void kdisp_pwr_forceoff_for_nopanel(void)
{
	struct kcdisp_info *kcdisp_data;
	int rc = -EFAULT;

	kcdisp_data = kdisp_drv_get_data();

	if (!kcdisp_data->pmic_en) {
		return;
	}

	pr_err("[KCDISP] %s\n", __func__);

	if(kdisp_get_panel_flag() != PANEL_NOT_FOUND){
		pr_err("[KCDISP] %s: panel found\n", __func__);
		return;
	}

	rc = dsi_pwr_enable_regulator(&kcdisp_data->dsi_panel->power_info, true);
	if (rc) {
		pr_err("[KCDISP] %s: [%s] failed to on vregs, rc=%d\n",
				__func__, kcdisp_data->dsi_panel->name, rc);
	}

	rc = dsi_pwr_enable_regulator(&kcdisp_data->dsi_panel->power_info, false);
	if (rc) {
		pr_err("[KCDISP] %s: [%s] failed to off vregs, rc=%d\n",
				__func__, kcdisp_data->dsi_panel->name, rc);
	}
}

int kdisp_pwr_vsp_onoff(bool onoff)
{
	struct kcdisp_info *kcdisp_data;
	struct pinctrl_state *pin_state;
	int rc = -EFAULT;

	kcdisp_data = kdisp_drv_get_data();

	if (!kcdisp_data->pmic_en) {
		return 0;
	}

	KCDISP_LOG_SEQ("[KCDISP] %s: onoff=%d\n", __func__, onoff);

	if (IS_ERR_OR_NULL(kcdisp_data->pin_res.pinctrl))
		return PTR_ERR(kcdisp_data->pin_res.pinctrl);

	pin_state = onoff ? kcdisp_data->pin_res.gpio_state_vsp_active
				: kcdisp_data->pin_res.gpio_state_vsp_suspend;

	if (!IS_ERR_OR_NULL(pin_state)) {
		rc = pinctrl_select_state(kcdisp_data->pin_res.pinctrl, pin_state);
		if (rc) {
			pr_err("[KCDISP] %s: can not set vsp pins %d\n", __func__, onoff);
		}
	} else {
		pr_err("[KCDISP] %s: not use vsp pinstate %d\n", __func__, onoff);
	}

	if (onoff) {
		usleep_range(1000, 1100);
	} else {
		usleep_range(2000, 2100);
	}

	return rc;
}

int kdisp_pwr_vsn_onoff(bool onoff)
{
	struct kcdisp_info *kcdisp_data;
	struct pinctrl_state *pin_state;
	int rc = -EFAULT;

	kcdisp_data = kdisp_drv_get_data();

	if (!kcdisp_data->pmic_en) {
		return 0;
	}

	KCDISP_LOG_SEQ("[KCDISP] %s: onoff=%d\n", __func__, onoff);

	if (IS_ERR_OR_NULL(kcdisp_data->pin_res.pinctrl))
		return PTR_ERR(kcdisp_data->pin_res.pinctrl);

	if (!onoff) {
		usleep_range(5000, 5100);
	}

	pin_state = onoff ? kcdisp_data->pin_res.gpio_state_vsn_active
				: kcdisp_data->pin_res.gpio_state_vsn_suspend;

	if (!IS_ERR_OR_NULL(pin_state)) {
		rc = pinctrl_select_state(kcdisp_data->pin_res.pinctrl, pin_state);
		if (rc) {
			pr_err("[KCDISP] %s: can not set vsn pins %d\n", __func__, onoff);
		}
	} else {
		pr_err("[KCDISP] %s: not use vsn pinstate %d\n", __func__, onoff);
	}

	if (onoff) {
		usleep_range(10000, 11000);
	} else {
		usleep_range(2000, 2100);
	}

	return rc;
}

int kdisp_pwr_pinctrl_init(void)
{
	struct kcdisp_info *kcdisp_data;
	struct dsi_parser_utils *utils;

	pr_notice("[KCDISP] %s\n", __func__);

	kcdisp_data = kdisp_drv_get_data();
	kcdisp_data->pin_res.pinctrl = devm_pinctrl_get(kcdisp_data->dsi_panel->parent);

	utils = &kcdisp_data->dsi_panel->utils;
	kcdisp_data->pmic_en = utils->read_bool(utils->data,
						"kc,pmic-enabled");
	if (!kcdisp_data->pmic_en) {
		pr_err("[KCDISP]%s: Not support lcd pmic\n", __func__);
		return 0;
	}

	kcdisp_data->pin_res.gpio_state_vsp_active
		= pinctrl_lookup_state(kcdisp_data->pin_res.pinctrl,
				"panel_vsp_active");
	if (IS_ERR_OR_NULL(kcdisp_data->pin_res.gpio_state_vsp_active))
		pr_warn("%s: can not get vsp_active pinstate\n", __func__);

	kcdisp_data->pin_res.gpio_state_vsp_suspend
		= pinctrl_lookup_state(kcdisp_data->pin_res.pinctrl,
				"panel_vsp_suspend");
	if (IS_ERR_OR_NULL(kcdisp_data->pin_res.gpio_state_vsp_suspend))
		pr_warn("%s: can not get vsp_suspend pinstate\n", __func__);

	kcdisp_data->pin_res.gpio_state_vsn_active
		= pinctrl_lookup_state(kcdisp_data->pin_res.pinctrl,
				"panel_vsn_active");
	if (IS_ERR_OR_NULL(kcdisp_data->pin_res.gpio_state_vsn_active))
		pr_warn("%s: can not get vsn_active pinstate\n", __func__);

	kcdisp_data->pin_res.gpio_state_vsn_suspend
		= pinctrl_lookup_state(kcdisp_data->pin_res.pinctrl,
				"panel_vsn_suspend");
	if (IS_ERR_OR_NULL(kcdisp_data->pin_res.gpio_state_vsn_suspend))
		pr_warn("%s: can not get vsn_suspend pinstate\n", __func__);

	return 0;
}

