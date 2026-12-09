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

#ifndef __KDISP_PMIC_DRV_H__
#define __KDISP_PMIC_DRV_H__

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

struct kdisp_pmic_pinctrl_res {
	struct pinctrl *pinctrl;
	struct pinctrl_state *gpio_state_det_active;
	struct pinctrl_state *gpio_state_det_suspend;
};

struct kdisp_pmic_cmds {
	char addr;
	char value;
};

struct kdisp_pmic_info {
	struct i2c_client				*i2c_client;
	struct device					*i2c_dev;

	struct class					*class;
	struct device					*class_dev;
	dev_t							class_dev_num;
	int								fb_state;

	struct cdev						cdev;
	int								test_mode;
	struct kdisp_pmic_pinctrl_res	pin_res;

	struct drm_panel				*active_panel;
	struct notifier_block			drm_notifier;
	struct delayed_work				setup_drm_work;
	int								drm_setup_retry_count;

	struct 	mutex					access_lock;

	int								dynamic_freq_en;
	int								dynamic_freq_mode;
	struct delayed_work				dynamic_freq_monitor_work;
	uint16_t						dynamic_freq_thresh_top;
	uint16_t						dynamic_freq_thresh_bottom;
	int								dynamic_freq_allow;
	uint16_t						dynamic_freq_lo;
	uint16_t						dynamic_freq_hi;

	int								hwen_gpio;
	int								pmic_vsp_gpio;
	struct kdisp_pmic_cmds			*on_seq_cmds;
	int								on_seq_cmds_len;
	struct kdisp_pmic_cmds			*post_on_seq_cmds;
	int								post_on_seq_cmds_len;
	struct kdisp_pmic_cmds			*off_seq_cmds;
	int								off_seq_cmds_len;
	struct kdisp_pmic_cmds			*post_off_seq_cmds;
	int								post_off_seq_cmds_len;
};

#endif /* __KDISP_PMIC_DRV_H__ */
