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
#if !defined(__NOPMI_CHG_H__)
#define __NOPMI_CHG_H__

#include "nopmi_chg_jeita.h"

#define OEM_CHGLOG_WARM_LIMIT_BIT		BIT(0)
#define OEM_CHGLOG_WARM_STOP_BIT		BIT(1)
#define OEM_CHGLOG_COOL_LIMIT_BIT		BIT(2)
#define OEM_CHGLOG_COOL_STOP_BIT		BIT(3)
#define OEM_CHGLOG_SLOW_CHARGER_BIT		BIT(4)
#define OEM_CHGLOG_STOP_CHARGER_BIT		BIT(5)
#define OEM_CHGLOG_CHARGER_ERR_BIT		BIT(6)
#define OEM_CHGLOG_CABLE_ERR_BIT		BIT(7)
#define OEM_CHGLOG_CHARGER_BAD_BIT		BIT(8)
#define OEM_CHGLOG_CABLE_BAD_BIT		BIT(9)
#define OEM_CHGLOG_WIRELESS_CHG_BIT		BIT(10)
#define OEM_CHGLOG_POOR_CHARGER_BIT		BIT(11)
#define OEM_CHGLOG_TEMP_MASK			GENMASK(3, 0)
#define OEM_CHGLOG_MONITOR_MASK			GENMASK(9, 6)

struct range_data {
	int low_threshold;
	int value;
};

struct step_chg_param {
	int temp_low_threshold;
	struct range_data *config;
	int config_len;
	int fall_hys;
};

struct nopmi_dt_props {
	int	usb_icl_ua;
	int	chg_inhibit_thr_mv;
	bool	no_battery;
	bool	hvdcp_disable;
	bool	hvdcp_autonomous;
	bool	adc_based_aicl;
	int	sec_charger_config;
	int	auto_recharge_soc;
	int	auto_recharge_vbat_mv;
	int	wd_bark_time;
	int	wd_snarl_time_cfg;
	int	batt_profile_fcc_ua;
	int	batt_profile_fv_uv;
};

struct charge_info {
	int min_capacity;
	s64 connection_time;
};

#define CHARGE_HISTORY_DAYS 14 /* 2 weeks */

struct nopmi_chg {
	struct platform_device *pdev;
	struct device *dev;
	struct charger_device *master_dev;
	struct charger_device *slave_dev;
	struct charger_device *bbc_dev;
	
	struct tcpc_device *tcpc_dev;
	struct notifier_block nb;
	//int typec_mode;
	enum max_power_supply_typec_mode typec_mode;
	int  cc_orientation;

	struct power_supply *main_psy;
	struct power_supply *master_psy;
	struct power_supply *slave_psy;
	struct power_supply *batt_psy;
	struct power_supply *usb_psy;
	struct power_supply *bms_psy;
	struct power_supply *bbc_psy;
	struct iio_channel	*real_type_iio;

	struct maxim_votable		*fcc_votable;
	struct maxim_votable		*fv_votable;
	struct maxim_votable		*usb_icl_votable;
	struct maxim_votable		*chg_disable_votable;
	struct maxim_votable		*batt_fet_votable;
	struct maxim_votable		*fullsoc_low_votable;

	struct mutex data_lock;
	struct mutex chglog_lock;

	struct nopmi_dt_props	dt;
	struct delayed_work nopmi_chg_work;
	struct delayed_work 	cvstep_monitor_work;
	struct work_struct status_change_work;
	struct delayed_work online_time_work;
	struct delayed_work lw_low_status_work;
	struct delayed_work slow_charger_work;
	int pd_active;
	int real_type;
	int pd_min_vol;
	int pd_max_vol;
	int pd_cur_max;
	int pd_usb_suspend;
	int pd_in_hard_reset;
	int usb_online;
	int batt_health;
	int input_suspend;
	int ship_mode;
	/*jeita config*/
	struct nopmi_chg_jeita_st jeita_ctl;

	/* thermal */
	int *thermal_mitigation;
	int thermal_levels;
	int system_temp_level;
	int probe_complete;

	/* oem */
	int step_chg_len;
	struct step_chg_param *step_chg_param;
	struct thermal_zone_device	*tz_dev;
	int *oem_cycle_count_thresh;
	int *oem_cycle_count_fv_comp_mv;
	int oem_cycle_count_levels;
	int *oem_cont_chg_thresh;
	int *oem_cont_chg_fv_comp_mv;
	int oem_cont_chg_levels;
	int *oem_batt_temp_thresh;
	int *oem_cont_chg_factor;
	int *oem_cont_chg_factor_batt_care;
	int oem_cont_chg_factor_levels;

	int no_chg_ctl_limit;
	int cycle_count;
	int cycle_increase;
	int online_time;
	int lw_low_status;
	int lowbatt_boot;
	int oem_auto_on_enable;
	int oem_auto_on_detect;
	int oem_chgpad_detect;
#ifdef CONFIG_OEM_HKADC
	int usb_temp_level;
#endif
	struct charge_info charge_history[CHARGE_HISTORY_DAYS];
	u16 chglog;
};

#endif
