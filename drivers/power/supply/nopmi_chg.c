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
#define pr_fmt(fmt) "nopmi_chg %s: " fmt, __func__

#include "nopmi_chg.h" 
#include <linux/iio/iio.h>
#include <linux/iio/consumer.h>
#include <dt-bindings/iio/qti_power_supply_iio.h>
#include <linux/qti_power_supply.h>
#include <linux/soc/qcom/smem.h>
#include <linux/thermal.h>
#include "pd_policy_manager.h"
#include <linux/ktime.h>

#define PROBE_CNT_MAX	100
#define MAIN_CHG_SUSPEND_VOTER "MAIN_CHG_SUSPEND_VOTER"
#define CHG_INPUT_SUSPEND_VOTER "CHG_INPUT_SUSPEND_VOTER"
#define THERMAL_DAEMON_VOTER            "THERMAL_DAEMON_VOTER"
#define USB_PSY_VOTER "USB_PSY_VOTER"
#define MAX77729_CHG_VOTER		"MAX77729_CHG_VOTER"
#define OEM_CMD_VOTER			"OEM_CMD_VOTER"
#define MAIN_ICL_MIN 100
#define SHIP_MODE_ON 1
#define STEP_CHG_VOTER "STEP_CHG_VOTER"
#define CYCLE_COUNT_VOTER "CYCLE_COUNT_VOTER"
#define CONT_CHG_VOTER "CONT_CHG_VOTER"
#define CYCLE_COUNT_CHECK_CYCLE 600000 /* 10minutes */
#define ONLINE_TIME_CHECK_CYCLE 10000 /* 10sec */
#define ONLINE_TIME_CHECK_CYCLE_FULL 20000 /* 20sec */
#define TIME_CHECK_CAPACITY 95
#define LOW_BAND_VOTER "LOW_BAND_VOTER"
#define LOW_BAND_LIMIT_RELEASE_MS 600000 /* 10 min */
#define LOW_BAND_LIMIT_UA 1000000 /* 1000mA */
#define USBIN_25MA 25000
#define SDP_SUSPEND_VOTER "SDP_SUSPEND_VOTER"
#define MOISTURE_VOTER "MOISTURE_VOTER"
#define OEM_BATT_CHG_EN_VOTER "OEM_BATT_CHG_EN_VOTER"

static const int NOPMI_CHG_WORKFUNC_GAP = 10000;
static const int NOPMI_CHG_CV_STEP_MONITOR_WORKFUNC_GAP = 5000;
static const int NOPMI_CHG_WORKFUNC_FIRST_GAP = 5000;

struct nopmi_chg *g_nopmi_chg = NULL;

extern void max77729_set_cc_open(int enable);

static void start_nopmi_chg_workfunc(void);
static void stop_nopmi_chg_workfunc(void);

static void nopmi_chglog_change(struct nopmi_chg *nopmi_chg, u16 val, u16 mask)
{
	u16 chglog;

	mutex_lock(&nopmi_chg->chglog_lock);
	chglog = (val & mask) | (nopmi_chg->chglog & (~mask));
	if (chglog != nopmi_chg->chglog) {
		nopmi_chg->chglog = chglog;
		power_supply_changed(nopmi_chg->batt_psy);
	}
	mutex_unlock(&nopmi_chg->chglog_lock);
}

#define OEM_THERMAL_TEMP_WARM_THRESHOLD 350
#define OEM_THERMAL_TEMP_COOL_THRESHOLD 200
#define OEM_THERMAL_LIMIT_WARM_THRESHOLD 500000
#define OEM_THERMAL_LIMIT_COOL_THRESHOLD 900000
int nopmi_chg_chglog_temp_update(struct nopmi_chg *nopmi_chg)
{
	int rc;
	u16 chglog = 0;
	int batt_temp;
	union power_supply_propval prop = {0, };

	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_TEMP, &prop);
	if (rc < 0) {
		pr_err("couldn't read battery temp property, rc=%d\n", rc);
		return rc;
	}
	batt_temp = prop.intval;

	/* JEITA */
	switch (nopmi_chg->jeita_ctl.jeita_sm) {
		case JEITA_COLD:
			chglog |= OEM_CHGLOG_COOL_STOP_BIT;
			break;
		case JEITA_COOL:
			chglog |= OEM_CHGLOG_COOL_LIMIT_BIT;
			break;
		case JEITA_GOOD:
		default:
			break;
		case JEITA_WARM:
			chglog |= OEM_CHGLOG_WARM_LIMIT_BIT;
			break;
		case JEITA_HOT:
			chglog |= OEM_CHGLOG_WARM_STOP_BIT;
			break;
	}

	/* Charge Control Limit */
	if (nopmi_chg->system_temp_level == nopmi_chg->thermal_levels - 1) {
		if (batt_temp >= OEM_THERMAL_TEMP_WARM_THRESHOLD)
			chglog |= OEM_CHGLOG_WARM_STOP_BIT;
		if (batt_temp < OEM_THERMAL_TEMP_COOL_THRESHOLD)
			chglog |= OEM_CHGLOG_COOL_STOP_BIT;
	} else {
		int fcc;

		fcc = nopmi_chg->thermal_mitigation[nopmi_chg->system_temp_level];
		if (fcc <= OEM_THERMAL_LIMIT_WARM_THRESHOLD && batt_temp >= OEM_THERMAL_TEMP_WARM_THRESHOLD)
			chglog |= OEM_CHGLOG_WARM_LIMIT_BIT;
		if (fcc <= OEM_THERMAL_LIMIT_COOL_THRESHOLD && batt_temp < OEM_THERMAL_TEMP_COOL_THRESHOLD)
			chglog |= OEM_CHGLOG_COOL_LIMIT_BIT;
	}

	if (chglog & (OEM_CHGLOG_COOL_STOP_BIT | OEM_CHGLOG_WARM_STOP_BIT))
		chglog &= OEM_CHGLOG_COOL_STOP_BIT | OEM_CHGLOG_WARM_STOP_BIT;
	nopmi_chglog_change(nopmi_chg, chglog, OEM_CHGLOG_TEMP_MASK);
	return rc;
}

static int nopmi_set_prop_system_temp_level(struct nopmi_chg *nopmi_chg, int thermal_level)
{
	int  rc = 0;

	if (thermal_level < 0 ||
		nopmi_chg->thermal_levels <= 0 ||
		thermal_level >= nopmi_chg->thermal_levels)
		return -EINVAL;

	if (thermal_level == nopmi_chg->system_temp_level)
		return rc;

	nopmi_chg->system_temp_level = thermal_level;
	rc = maxim_vote(nopmi_chg->batt_fet_votable, THERMAL_DAEMON_VOTER, nopmi_chg->system_temp_level == nopmi_chg->thermal_levels - 1, 0);
	if (rc == 0) {
		if (nopmi_chg->system_temp_level == 0)
			rc = maxim_vote(nopmi_chg->fcc_votable, THERMAL_DAEMON_VOTER, false, 0);
		else
			rc = maxim_vote(nopmi_chg->fcc_votable, THERMAL_DAEMON_VOTER, true, nopmi_chg->thermal_mitigation[nopmi_chg->system_temp_level] / 1000);
	}
	nopmi_chg_chglog_temp_update(nopmi_chg);

	return rc;
}

static int nopmi_get_batt_health(struct nopmi_chg *nopmi_chg, int *health)
{
	int rc;
	union power_supply_propval val = {0};

	rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_HEALTH, &val);
	if (rc < 0) {
		pr_err("Couldn't get property POWER_SUPPLY_PROP_HEALTH rc=%d\n", rc);
		return rc;
	}
	if (val.intval == POWER_SUPPLY_HEALTH_OVERVOLTAGE) {
		*health = POWER_SUPPLY_HEALTH_OVERVOLTAGE;
	} else {
		switch (nopmi_chg->jeita_ctl.jeita_sm) {
			case JEITA_COLD:
				*health = POWER_SUPPLY_HEALTH_COLD;
				break;
			case JEITA_COOL:
				*health = POWER_SUPPLY_HEALTH_COOL;
				break;
			case JEITA_GOOD:
			default:
				*health = POWER_SUPPLY_HEALTH_GOOD;
				break;
			case JEITA_WARM:
				*health = POWER_SUPPLY_HEALTH_WARM;
				break;
			case JEITA_HOT:
				*health = POWER_SUPPLY_HEALTH_OVERHEAT;
				break;
		}
	}
	return rc;
}

static int nopmi_get_batt_capacity(struct nopmi_chg *nopmi_chg, int *capacity)
{
	int rc;
	union power_supply_propval val = {0};

	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_CAPACITY, &val);
	if (rc < 0) {
		pr_err("Couldn't get POWER_SUPPLY_PROP_CAPACITY rc=%d\n", rc);
		return rc;
	}
	*capacity = val.intval;
	return rc;

}

static int nopmi_get_prop_batt_status(struct nopmi_chg *nopmi_chg, int *status)
{
	int rc;
	union power_supply_propval val = {0};
	int capacity;

	rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_STATUS, &val);
	if (rc < 0) {
		pr_err("Couldn't get property POWER_SUPPLY_PROP_STATUS rc=%d\n", rc);
		return rc;
	}
	*status = val.intval;

	rc = nopmi_get_batt_capacity(nopmi_chg, &capacity);
	if (rc < 0)
		return rc;

	if (*status == POWER_SUPPLY_STATUS_FULL && capacity < 100)
		*status = POWER_SUPPLY_STATUS_CHARGING;
	else if (*status == POWER_SUPPLY_STATUS_DISCHARGING && nopmi_chg->usb_online > 0)
		*status = POWER_SUPPLY_STATUS_NOT_CHARGING;

	if ((*status == POWER_SUPPLY_STATUS_CHARGING || *status == POWER_SUPPLY_STATUS_FULL) &&
			nopmi_chg->chglog & OEM_CHGLOG_SLOW_CHARGER_BIT &&
			!(nopmi_chg->chglog & OEM_CHGLOG_WIRELESS_CHG_BIT))
		*status = POWER_SUPPLY_STATUS_NOT_CHARGING;
	return rc;
}

#if IS_BUILTIN(CONFIG_KC_UEVENT)
static int nopmi_low_band_limit_enable(struct nopmi_chg *nopmi_chg)
{
	cancel_delayed_work_sync(&nopmi_chg->lw_low_status_work);
	schedule_delayed_work(&nopmi_chg->lw_low_status_work, msecs_to_jiffies(LOW_BAND_LIMIT_RELEASE_MS));
	pr_info("Start of current limit at LOW_BAND:%d\n", LOW_BAND_LIMIT_UA);
	return maxim_vote(nopmi_chg->fcc_votable, LOW_BAND_VOTER, true, LOW_BAND_LIMIT_UA / 1000);
}
#endif

static int nopmi_get_real_type(struct nopmi_chg *nopmi_chg, int *real_type)
{
	int rc;

	if (!nopmi_chg->real_type_iio) {
		nopmi_chg->real_type_iio = devm_iio_channel_get(nopmi_chg->dev, "real_type");
		if (IS_ERR(nopmi_chg->real_type_iio)) {
			rc = PTR_ERR(nopmi_chg->real_type_iio);
			pr_err("get real_type_iio fail rc=%d\n", rc);
			nopmi_chg->real_type_iio = NULL;
			return rc;
		}
	}
	rc = iio_read_channel_processed(nopmi_chg->real_type_iio, real_type);
	if (rc < 0) {
		pr_err("Couldn't get real type rc=%d\n", rc);
		return rc;
	}
	return rc;
}

static enum power_supply_property nopmi_batt_props[] = {
	POWER_SUPPLY_PROP_STATUS,
	POWER_SUPPLY_PROP_HEALTH,
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_CHARGE_TYPE,
	POWER_SUPPLY_PROP_CAPACITY,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_VOLTAGE_MAX,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
	POWER_SUPPLY_PROP_TEMP,
	POWER_SUPPLY_PROP_TECHNOLOGY,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX,
	POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT,
	POWER_SUPPLY_PROP_CHARGE_COUNTER,
	POWER_SUPPLY_PROP_CYCLE_COUNT,
	POWER_SUPPLY_PROP_CHARGE_FULL,
	POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
#if IS_BUILTIN(CONFIG_KC_UEVENT)
//	POWER_SUPPLY_PROP_BATTERY_CHARGING_ENABLED,
	POWER_SUPPLY_PROP_INPUT_SUSPEND,
	POWER_SUPPLY_PROP_SYSTEM_TEMP_LEVEL,
	POWER_SUPPLY_PROP_RESISTANCE_ID,
	POWER_SUPPLY_PROP_SET_SHIP_MODE,
	POWER_SUPPLY_PROP_OEM_INPUT_SUSPEND,
	POWER_SUPPLY_PROP_OEM_BATT_CHG_ENABLED,
	POWER_SUPPLY_PROP_OEM_BATTFET_SUSPEND,
	POWER_SUPPLY_PROP_LW_LOW_STATUS,
	POWER_SUPPLY_PROP_OEM_LOWBATT_BOOT,
	POWER_SUPPLY_PROP_OEM_AUTO_ON_ENABLE,
	POWER_SUPPLY_PROP_OEM_AUTO_ON_DETECT,
	POWER_SUPPLY_PROP_OEM_CHGPAD_DETECT,
	POWER_SUPPLY_PROP_OEM_CHARGING_LOG,
#ifdef CONFIG_OEM_HKADC
	POWER_SUPPLY_PROP_USB_TEMP_LEVEL,
#endif
#endif
};

static int nopmi_batt_get_prop(struct power_supply *psy,
		enum power_supply_property psp,
		union power_supply_propval *val)
{
	struct nopmi_chg *nopmi_chg = power_supply_get_drvdata(psy);
	int rc = 0;
	pr_err("%s get [%d] \n", __func__, psp);
	val->intval = 0;

	nopmi_chg->bms_psy =power_supply_get_by_name("bms");
	if (!nopmi_chg->bms_psy) {
		pr_err("%s get bms psy fail\n", __func__);
		val->intval =-EINVAL;
		goto out;
	}

	nopmi_chg->main_psy = power_supply_get_by_name("bbc");          //get buck boost charger
	if (!nopmi_chg->main_psy) {
		pr_err("%s get main_psy fail\n", __func__);
		val->intval =-EINVAL;
		goto out;		
	}	
	switch ((int) psp) {
	case POWER_SUPPLY_PROP_HEALTH:
		rc = nopmi_get_batt_health(nopmi_chg, &val->intval);
		break;
	case POWER_SUPPLY_PROP_PRESENT:
		val->intval = 1;
		break;

	case POWER_SUPPLY_PROP_CAPACITY:
	case POWER_SUPPLY_PROP_VOLTAGE_NOW:
	case POWER_SUPPLY_PROP_CURRENT_NOW:
	case POWER_SUPPLY_PROP_TEMP:
	case POWER_SUPPLY_PROP_TECHNOLOGY:
	case POWER_SUPPLY_PROP_CHARGE_COUNTER:
	case POWER_SUPPLY_PROP_CYCLE_COUNT:
	case POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN:
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_RESISTANCE_ID:
#endif
	case POWER_SUPPLY_PROP_CURRENT_AVG:
		rc = power_supply_get_property(nopmi_chg->bms_psy, psp, val);
		break;

	case POWER_SUPPLY_PROP_CHARGE_FULL:
		rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_CHARGE_FULL, val);
		if (rc == 0)
			val->intval *= 1000;
		break;

	case POWER_SUPPLY_PROP_STATUS:
		rc = nopmi_get_prop_batt_status(nopmi_chg, &val->intval);
		break;
	case POWER_SUPPLY_PROP_BATTERY_CHARGING_ENABLED:
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_INPUT_SUSPEND:
#endif
 	case POWER_SUPPLY_PROP_CHARGE_TYPE:
		rc = power_supply_get_property(nopmi_chg->main_psy, psp, val);
		break;
	case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
		rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT, val);
		if (rc == 0)
			val->intval *= 1000;
		break;
	case POWER_SUPPLY_PROP_VOLTAGE_MAX:
		rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_VOLTAGE_MAX, val);
		if (rc == 0)
			val->intval *= 1000;
		break;
 	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
		val->intval = nopmi_chg->system_temp_level;
		break;
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT_MAX:
		val->intval = nopmi_chg->thermal_levels;
		break;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_SYSTEM_TEMP_LEVEL:
		val->intval = nopmi_chg->system_temp_level;
		break;
	case POWER_SUPPLY_PROP_SET_SHIP_MODE:
		val->intval = nopmi_chg->ship_mode;
		break;
	case POWER_SUPPLY_PROP_OEM_INPUT_SUSPEND:
		val->intval = (maxim_get_client_vote(nopmi_chg->chg_disable_votable, OEM_CMD_VOTER) == 1);
		break;
	case POWER_SUPPLY_PROP_OEM_BATT_CHG_ENABLED:
		val->intval = !(maxim_get_client_vote(nopmi_chg->batt_fet_votable, OEM_BATT_CHG_EN_VOTER) == 1);
		break;
	case POWER_SUPPLY_PROP_OEM_BATTFET_SUSPEND:
		val->intval = !!(maxim_get_client_vote(nopmi_chg->batt_fet_votable, OEM_CMD_VOTER) == 1);
		break;
	case POWER_SUPPLY_PROP_LW_LOW_STATUS:
		val->intval = nopmi_chg->lw_low_status;
		break;
	case POWER_SUPPLY_PROP_OEM_LOWBATT_BOOT:
		val->intval = nopmi_chg->lowbatt_boot;
		break;
	case POWER_SUPPLY_PROP_OEM_AUTO_ON_ENABLE:
		val->intval = nopmi_chg->oem_auto_on_enable;
		break;
	case POWER_SUPPLY_PROP_OEM_AUTO_ON_DETECT:
		val->intval = nopmi_chg->oem_auto_on_detect;
		break;
	case POWER_SUPPLY_PROP_OEM_CHGPAD_DETECT:
		val->intval = nopmi_chg->oem_chgpad_detect;
		break;
	case POWER_SUPPLY_PROP_OEM_CHARGING_LOG:
		val->intval = nopmi_chg->chglog;
		if (nopmi_chg->chglog & OEM_CHGLOG_WIRELESS_CHG_BIT)
			val->intval &= (OEM_CHGLOG_WIRELESS_CHG_BIT | OEM_CHGLOG_WARM_STOP_BIT | OEM_CHGLOG_COOL_STOP_BIT);
		break;
#ifdef CONFIG_OEM_HKADC
	case POWER_SUPPLY_PROP_USB_TEMP_LEVEL:
		val->intval = nopmi_chg->usb_temp_level;
		break;
#endif
#endif
	default:
		pr_err("batt power supply prop %d not supported\n", psp);
		return -EINVAL;
	}
	if (rc < 0) {
		pr_debug("Couldn't get prop %d rc = %d\n", psp, rc);
		return -ENODATA;
	}
out:

	return 0;
}

static int nopmi_batt_set_prop(struct power_supply *psy,
		enum power_supply_property psp,
		const union power_supply_propval *val)
{
	struct nopmi_chg *nopmi_chg = power_supply_get_drvdata(psy);
	int rc = 0;	
	pr_err("%s set [%d] \n", __func__, psp);
	

	switch ((int) psp) {
	case POWER_SUPPLY_PROP_BATTERY_CHARGING_ENABLED:
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_INPUT_SUSPEND:
#endif
		rc = power_supply_set_property(nopmi_chg->main_psy, psp, val);
		break;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
 	case POWER_SUPPLY_PROP_SYSTEM_TEMP_LEVEL:
		if (nopmi_chg->no_chg_ctl_limit) {
			break;
		}
		rc = nopmi_set_prop_system_temp_level(nopmi_chg, val->intval);
		break;
#endif
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
		if (nopmi_chg->no_chg_ctl_limit) {
			break;
		}
		rc = nopmi_set_prop_system_temp_level(nopmi_chg, val->intval);
		break;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_SET_SHIP_MODE:
		nopmi_chg->ship_mode = val->intval;
		break;
	case POWER_SUPPLY_PROP_OEM_INPUT_SUSPEND:
		maxim_vote(nopmi_chg->chg_disable_votable, OEM_CMD_VOTER, !!val->intval, 0);
		break;
	case POWER_SUPPLY_PROP_OEM_BATT_CHG_ENABLED:
		maxim_vote(nopmi_chg->batt_fet_votable, OEM_BATT_CHG_EN_VOTER, !val->intval, 0);
		break;
	case POWER_SUPPLY_PROP_OEM_BATTFET_SUSPEND:
		maxim_vote(nopmi_chg->batt_fet_votable, OEM_CMD_VOTER, !!val->intval, 0);
		break;
	case POWER_SUPPLY_PROP_LW_LOW_STATUS:
		if (val->intval && nopmi_chg->lw_low_status != val->intval) {
			rc = nopmi_low_band_limit_enable(nopmi_chg);
		}
		nopmi_chg->lw_low_status = val->intval;
		break;
	case POWER_SUPPLY_PROP_OEM_LOWBATT_BOOT:
		nopmi_chg->lowbatt_boot = val->intval;
		break;
	case POWER_SUPPLY_PROP_OEM_AUTO_ON_ENABLE:
		nopmi_chg->oem_auto_on_enable = val->intval;
		break;
	case POWER_SUPPLY_PROP_OEM_AUTO_ON_DETECT:
		nopmi_chg->oem_auto_on_detect = val->intval;
		break;
	case POWER_SUPPLY_PROP_OEM_CHGPAD_DETECT:
		nopmi_chg->oem_chgpad_detect = val->intval;
		break;
	case POWER_SUPPLY_PROP_OEM_CHARGING_LOG:
		nopmi_chg->chglog = val->intval;
		break;
#ifdef CONFIG_OEM_HKADC
	case POWER_SUPPLY_PROP_USB_TEMP_LEVEL:
		nopmi_chg->usb_temp_level = val->intval;
		max77729_set_cc_open(!!nopmi_chg->usb_temp_level);
		break;
#endif
#endif
	default:
		rc = -EINVAL;
	}
	return rc;
}

static int nopmi_batt_prop_is_writeable(struct power_supply *psy,
		enum power_supply_property psp)
{
	switch (psp) {
//	case POWER_SUPPLY_PROP_BATTERY_CHARGING_ENABLED:
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_INPUT_SUSPEND:
	case POWER_SUPPLY_PROP_SYSTEM_TEMP_LEVEL:
#endif
	case POWER_SUPPLY_PROP_CHARGE_CONTROL_LIMIT:
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_SET_SHIP_MODE:
	case POWER_SUPPLY_PROP_OEM_INPUT_SUSPEND:
	case POWER_SUPPLY_PROP_OEM_BATT_CHG_ENABLED:
	case POWER_SUPPLY_PROP_OEM_BATTFET_SUSPEND:
	case POWER_SUPPLY_PROP_LW_LOW_STATUS:
	case POWER_SUPPLY_PROP_OEM_LOWBATT_BOOT:
	case POWER_SUPPLY_PROP_OEM_AUTO_ON_ENABLE:
	case POWER_SUPPLY_PROP_OEM_CHARGING_LOG:
#ifdef CONFIG_OEM_HKADC
	case POWER_SUPPLY_PROP_USB_TEMP_LEVEL:
#endif
#endif
		return 1;
	default:
		break;
	}
	return 0;
}



/************************
 * USB PSY REGISTRATION *
 ************************/		
static enum power_supply_property nopmi_usb_props[] = {
	POWER_SUPPLY_PROP_PRESENT,
	POWER_SUPPLY_PROP_ONLINE,
#if IS_BUILTIN(CONFIG_KC_UEVENT)
//	POWER_SUPPLY_PROP_OEM_PD_ACTIVE,
//	POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MIN,
//	POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MAX,
//	POWER_SUPPLY_PROP_OEM_PD_CURRENT_MAX,
	POWER_SUPPLY_PROP_OEM_REAL_TYPE,
//	POWER_SUPPLY_PROP_OEM_TYPEC_MODE,
//	POWER_SUPPLY_PROP_OEM_TYPEC_CC_ORIENTATION,
	POWER_SUPPLY_PROP_MOISTURE_DETECTED,
#endif
	POWER_SUPPLY_PROP_QUICK_CHARGE_TYPE,
	POWER_SUPPLY_PROP_VOLTAGE_NOW,
	POWER_SUPPLY_PROP_CURRENT_NOW,
	POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
};

static int nopmi_usb_get_prop(struct power_supply *psy,
		enum power_supply_property psp,
		union power_supply_propval *val)
{
	int rc = 0;
 	struct nopmi_chg *nopmi_chg = power_supply_get_drvdata(psy);
	val->intval = 0;
	pr_err("%s get [%d] \n", __func__, psp);		
	nopmi_chg->bms_psy =power_supply_get_by_name("bms");
	if (!nopmi_chg->bms_psy) {
		pr_err("%s get bms psy fail\n", __func__);
		val->intval =-EINVAL;
		goto out;
	}

	nopmi_chg->main_psy = power_supply_get_by_name("bbc");          //get buck boost charger
	if (!nopmi_chg->main_psy) {
		pr_err("%s get main_psy psy fail\n", __func__);
		val->intval =-EINVAL;
		goto out;		
	}

	switch ((int) psp) {
 		case POWER_SUPPLY_PROP_PRESENT:
 			rc = nopmi_get_real_type(nopmi_chg, &val->intval);
 			if (rc == 0)
 				val->intval = !!val->intval;
			break;
		case POWER_SUPPLY_PROP_ONLINE:
			val->intval = (nopmi_chg->usb_online > 0)? 1 : 0;
			break;
		case POWER_SUPPLY_PROP_QUICK_CHARGE_TYPE:
			val->intval = nopmi_get_quick_charge_type(psy);
			break;
		case POWER_SUPPLY_PROP_VOLTAGE_NOW:
 		case POWER_SUPPLY_PROP_OEM_TYPEC_MODE:
		case POWER_SUPPLY_PROP_OEM_TYPEC_CC_ORIENTATION:
		case POWER_SUPPLY_PROP_OEM_PD_ACTIVE:
			rc = power_supply_get_property(nopmi_chg->main_psy, psp, val);
			break;
		case POWER_SUPPLY_PROP_CURRENT_NOW:
			rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_CURRENT_NOW, val);
			if (rc == 0)
				val->intval *= 1000;
			break;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
		case POWER_SUPPLY_PROP_OEM_REAL_TYPE:
			rc = nopmi_get_real_type(nopmi_chg, &val->intval);
			if (rc == 0) {
				switch (val->intval) {
					case QTI_POWER_SUPPLY_TYPE_USB_FLOAT:
						val->intval = POWER_SUPPLY_TYPE_USB_FLOAT;
						break;
					case QTI_POWER_SUPPLY_TYPE_USB_HVDCP:
						val->intval = POWER_SUPPLY_TYPE_USB_HVDCP;
						break;
					default:
						break;
				}
			}
			break;
		case POWER_SUPPLY_PROP_MOISTURE_DETECTED:
			val->intval = (maxim_get_client_vote(nopmi_chg->chg_disable_votable, MOISTURE_VOTER) == 1);
			break;
#endif
		case POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MIN:
			val->intval = nopmi_chg->pd_min_vol;
			break;
		case POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MAX:
			val->intval = nopmi_chg->pd_max_vol;
			break;
		case POWER_SUPPLY_PROP_OEM_PD_CURRENT_MAX:
			val->intval = nopmi_chg->pd_cur_max;
			break;
		case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
			val->intval = maxim_get_client_vote(nopmi_chg->usb_icl_votable, USB_PSY_VOTER);
			if (val->intval >= 0)
				val->intval *= 1000;
			break;
		default:
			rc = -EINVAL;
			break;
	}
	if (rc < 0) {
		pr_debug("Couldn't get prop %d rc = %d\n", psp, rc);
		return -ENODATA;
	}
out:	
	return 0;
}

static int nopmi_usb_set_prop(struct power_supply *psy,
		enum power_supply_property psp,
		const union power_supply_propval *val)
{
 	struct nopmi_chg *nopmi_chg = power_supply_get_drvdata(psy);
	int rc = 0;
	pr_err("%s set [%d] \n", __func__, psp);	

	switch ((int) psp) {
 		case POWER_SUPPLY_PROP_ONLINE:
			nopmi_chg->usb_online = val->intval;
			if(g_nopmi_chg->usb_online)
				start_nopmi_chg_workfunc();
			else
				stop_nopmi_chg_workfunc();
			break;
		case POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MIN:
			nopmi_chg->pd_min_vol = val->intval;
			break;
		case POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MAX:
			nopmi_chg->pd_max_vol = val->intval;
			break;
		case POWER_SUPPLY_PROP_OEM_PD_CURRENT_MAX:
			nopmi_chg->pd_cur_max = val->intval;
			break;
		case POWER_SUPPLY_PROP_OEM_PD_ACTIVE:
			nopmi_chg->pd_active = val->intval;
			rc = power_supply_set_property(nopmi_chg->main_psy, psp, val);
			break;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
		case POWER_SUPPLY_PROP_OEM_REAL_TYPE:
			if (!nopmi_chg->real_type_iio) {
				nopmi_chg->real_type_iio = devm_iio_channel_get(nopmi_chg->dev, "real_type");
				if (IS_ERR(nopmi_chg->real_type_iio)) {
					rc = PTR_ERR(nopmi_chg->real_type_iio);
					pr_err("get real_type_iio fail rc=%d\n", rc);
					nopmi_chg->real_type_iio = NULL;
					break;
				}
			}
 			rc = iio_write_channel_raw(nopmi_chg->real_type_iio, val->intval);
			break;
		case POWER_SUPPLY_PROP_MOISTURE_DETECTED:
			maxim_vote(nopmi_chg->chg_disable_votable, MOISTURE_VOTER, !!val->intval, 0);
			power_supply_changed(nopmi_chg->usb_psy);
			break;
#endif
		case POWER_SUPPLY_PROP_OEM_TYPEC_MODE:
			nopmi_chg->typec_mode = val->intval;
			break;
		case POWER_SUPPLY_PROP_OEM_TYPEC_CC_ORIENTATION:
			nopmi_chg->cc_orientation = val->intval;
			break;
		case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
			if (nopmi_chg_is_usb_present(nopmi_chg->usb_psy)) {
				pr_info("USB_PSY_VOTER: register %d\n", val->intval);
				if (val->intval < 0) {
					maxim_vote(nopmi_chg->usb_icl_votable, USB_PSY_VOTER, false, 0);
					maxim_vote(nopmi_chg->chg_disable_votable, SDP_SUSPEND_VOTER, false, 0);
				} else {
					maxim_vote(nopmi_chg->usb_icl_votable, USB_PSY_VOTER, true, val->intval / 1000);
					maxim_vote(nopmi_chg->usb_icl_votable, MAX77729_CHG_VOTER, false, 0);

					/* suspend if 25mA or less is requested */
					maxim_vote(nopmi_chg->chg_disable_votable, SDP_SUSPEND_VOTER, val->intval <= USBIN_25MA, 0);
				}
				power_supply_changed(nopmi_chg->usb_psy);
			}
			break;
		default:
			rc = -EINVAL;
			break;
	}
	return rc;
}

static int nopmi_usb_prop_is_writeable(struct power_supply *psy,
		enum power_supply_property psp)
{
 	switch (psp) {
	case POWER_SUPPLY_PROP_ONLINE:
//	case POWER_SUPPLY_PROP_OEM_PD_ACTIVE:
//	case POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MIN:
//	case POWER_SUPPLY_PROP_OEM_PD_VOLTAGE_MAX:
//	case POWER_SUPPLY_PROP_OEM_PD_CURRENT_MAX:
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	case POWER_SUPPLY_PROP_OEM_REAL_TYPE:
	case POWER_SUPPLY_PROP_MOISTURE_DETECTED:
#endif
//	case POWER_SUPPLY_PROP_OEM_TYPEC_MODE:
//	case POWER_SUPPLY_PROP_OEM_TYPEC_CC_ORIENTATION:
	case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
		return 1;
	default:
		break;
	}
	return 0;
}

static const struct power_supply_desc usb_psy_desc = {
	.name = "usb",
	.type = POWER_SUPPLY_TYPE_USB_PD,
	.properties = nopmi_usb_props,
	.num_properties = ARRAY_SIZE(nopmi_usb_props),
	.get_property = nopmi_usb_get_prop,
	.set_property = nopmi_usb_set_prop,
	.property_is_writeable = nopmi_usb_prop_is_writeable,
};

static int nopmi_init_usb_psy(struct nopmi_chg *chg)
{
	struct power_supply_config usb_cfg = {};

	usb_cfg.drv_data = chg;
	usb_cfg.of_node = chg->dev->of_node;
	chg->usb_psy = devm_power_supply_register(chg->dev,
						  &usb_psy_desc,
						  &usb_cfg);
	if (IS_ERR(chg->usb_psy)) {
		pr_err("Couldn't register USB power supply\n");
		return PTR_ERR(chg->usb_psy);
	}

	pr_err("register USB power supply\n");


	return 0;
}

static const struct power_supply_desc batt_psy_desc = {
	.name = "battery",
	.type = POWER_SUPPLY_TYPE_BATTERY,
	.properties = nopmi_batt_props,
	.num_properties = ARRAY_SIZE(nopmi_batt_props),
	.get_property = nopmi_batt_get_prop,
	.set_property = nopmi_batt_set_prop,
	.property_is_writeable = nopmi_batt_prop_is_writeable,
};

static int nopmi_init_batt_psy(struct nopmi_chg *chg)
{
	struct power_supply_config batt_cfg = {};
	int rc = 0;

	if(!chg) {
		pr_err("chg is NULL\n");
		return rc;
	}
	
	batt_cfg.drv_data = chg;
	batt_cfg.of_node = chg->dev->of_node;
	chg->batt_psy = devm_power_supply_register(chg->dev,
					   &batt_psy_desc,
					   &batt_cfg);
	if (IS_ERR(chg->batt_psy)) {
		pr_err("Couldn't register battery power supply\n");
		return PTR_ERR(chg->batt_psy);
	}
	pr_err("register battery power supply\n");

	return rc;
}

static int nopmi_parse_dt_thermal(struct nopmi_chg *chg, struct device_node *np)
{
	int byte_len;
	int rc = 0;

	if (of_find_property(np, "nopmi,thermal-mitigation", &byte_len)) {
		chg->thermal_mitigation = devm_kzalloc(chg->dev, byte_len,
			GFP_KERNEL);

		if (chg->thermal_mitigation == NULL)
			return -ENOMEM;

		chg->thermal_levels = byte_len / sizeof(u32);
		rc = of_property_read_u32_array(np,
				"nopmi,thermal-mitigation",
				chg->thermal_mitigation,
				chg->thermal_levels);
		if (rc < 0) {
			pr_err("Couldn't read threm limits rc = %d\n", rc);
			return rc;
		}
	}

	return rc;
}

static int nopmi_parse_dt_step_chg(struct nopmi_chg *chg, struct device_node *np)
{
	int rc = 0;
	int len, i;

	if (!of_find_property(np, "oem,step-chg-temp-thresh", &len))
		return rc;

	chg->step_chg_len = len / sizeof(u32);
	chg->step_chg_param = devm_kzalloc(chg->dev, chg->step_chg_len * sizeof(*chg->step_chg_param), GFP_KERNEL);
	if (!chg->step_chg_param) {
		rc = -ENOMEM;
		goto error;
	}

	for (i = 0; i < chg->step_chg_len; ++i) {
		struct step_chg_param *param = &chg->step_chg_param[i];
		char prop_name[sizeof("oem,step-chg-ranges-t00")];

		rc = of_property_read_u32_index(np, "oem,step-chg-temp-thresh", i, &param->temp_low_threshold);
		if (rc < 0) {
			pr_err("Couldn't get \"oem,step-chg-temp-thresh\"[%d]\n", i);
			goto error;
		}

		snprintf(prop_name, sizeof(prop_name), "oem,step-chg-ranges-t%d", i);
		if (!of_find_property(np, prop_name, &len)) {
			pr_err("Not found \"%s\"\n", prop_name);
			rc = -ENODATA;
			goto error;
		}

		if (len % sizeof(*param->config) != 0) {
			pr_err("Unexpected \"%s\" length: %d\n", prop_name, len);
			rc = -EINVAL;
			goto error;
		}
		param->config = devm_kzalloc(chg->dev, len, GFP_KERNEL);
		if (!param->config) {
			rc = -ENOMEM;
			goto error;
		}

		rc = of_property_read_variable_u32_array(np, prop_name, (u32 *) param->config, 0, len / sizeof(u32));
		if (rc < 0) {
			pr_err("Couldn't get \"%s\"\n", prop_name);
			goto error;
		}
		param->config_len = len / sizeof(*param->config);

		param->fall_hys = 100000;
	}

	return rc;

error:
	if (chg->step_chg_param) {
		for (i = 0; i < chg->step_chg_len; ++i) {
			if (chg->step_chg_param[i].config)
				devm_kfree(chg->dev, chg->step_chg_param[i].config);
		}
		devm_kfree(chg->dev, chg->step_chg_param);
		chg->step_chg_param = NULL;
	}
	chg->step_chg_len = 0;

	return rc;
}

static int nopmi_parse_dt_deterioration(struct nopmi_chg *chg, struct device_node *np)
{
	int rc = 0;
	int byte_len;

	/* cycle count */
	if (of_find_property(np, "oem,cycle-count-thresh", &byte_len)) {
		chg->oem_cycle_count_thresh = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_cycle_count_thresh) {
			pr_err("Couldn't read cycle_count_thresh rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			chg->oem_cycle_count_levels = byte_len / sizeof(u32);
			rc = of_property_read_u32_array(np,
					"oem,cycle-count-thresh",
					chg->oem_cycle_count_thresh,
					chg->oem_cycle_count_levels);
			if (rc < 0) {
				pr_err("Couldn't cycle_count_thresh limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	if (of_find_property(np, "oem,cycle-count-voltage-comp-mv", &byte_len) &&
			chg->oem_cycle_count_levels > 0) {
		chg->oem_cycle_count_fv_comp_mv = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_cycle_count_fv_comp_mv) {
			pr_err("Couldn't read cycle_count_fv_comp rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			rc = of_property_read_u32_array(np,
					"oem,cycle-count-voltage-comp-mv",
					chg->oem_cycle_count_fv_comp_mv,
					chg->oem_cycle_count_levels);
			if (rc < 0) {
				pr_err("Couldn't cycle_count_fv_comp limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	/* online_time */
	if (of_find_property(np, "oem,cont-chg-thresh", &byte_len)) {
		chg->oem_cont_chg_thresh = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_cont_chg_thresh) {
			pr_err("Couldn't read oem_cont_chg_thresh rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			chg->oem_cont_chg_levels = byte_len / sizeof(u32);
			rc = of_property_read_u32_array(np,
					"oem,cont-chg-thresh",
					chg->oem_cont_chg_thresh,
					chg->oem_cont_chg_levels);
			if (rc < 0) {
				pr_err("Couldn't oem_cont_chg_thresh limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	if (of_find_property(np, "oem,cont-chg-voltage-comp-mv", &byte_len) &&
			chg->oem_cont_chg_levels > 0) {
		chg->oem_cont_chg_fv_comp_mv = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_cont_chg_fv_comp_mv) {
			pr_err("Couldn't read oem_cont_chg_fv_comp_mv rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			rc = of_property_read_u32_array(np,
					"oem,cont-chg-voltage-comp-mv",
					chg->oem_cont_chg_fv_comp_mv,
					chg->oem_cont_chg_levels);
			if (rc < 0) {
				pr_err("Couldn't oem_cont_chg_fv_comp_mv limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	if (of_find_property(np, "oem,batt-temp-thresh", &byte_len)) {
		chg->oem_batt_temp_thresh = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_batt_temp_thresh) {
			pr_err("Couldn't read oem_batt_temp_thresh rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			chg->oem_cont_chg_factor_levels = byte_len / sizeof(u32);
			rc = of_property_read_u32_array(np,
					"oem,batt-temp-thresh",
					chg->oem_batt_temp_thresh,
					chg->oem_cont_chg_factor_levels);
			if (rc < 0) {
				pr_err("Couldn't oem_batt_temp_thresh limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	if (of_find_property(np, "oem,cont-chg-factor", &byte_len) &&
			chg->oem_cont_chg_factor_levels > 0) {
		chg->oem_cont_chg_factor = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_cont_chg_factor) {
			pr_err("Couldn't read oem_cont_chg_factor rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			rc = of_property_read_u32_array(np,
					"oem,cont-chg-factor",
					chg->oem_cont_chg_factor,
					chg->oem_cont_chg_factor_levels);
			if (rc < 0) {
				pr_err("Couldn't oem_cont_chg_factor limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	if (of_find_property(np, "oem,cont-chg-factor-batt-care", &byte_len) &&
			chg->oem_cont_chg_factor_levels > 0) {
		chg->oem_cont_chg_factor_batt_care = devm_kzalloc(chg->dev, byte_len, GFP_KERNEL);

		if (!chg->oem_cont_chg_factor_batt_care) {
			pr_err("Couldn't read oem_cont_chg_factor_batt_care rc = %d\n", rc);
			rc = -ENOMEM;
			goto error;
		} else {
			rc = of_property_read_u32_array(np,
					"oem,cont-chg-factor-batt-care",
					chg->oem_cont_chg_factor_batt_care,
					chg->oem_cont_chg_factor_levels);
			if (rc < 0) {
				pr_err("Couldn't oem_cont_chg_factor_batt_care limits rc = %d\n", rc);
				goto error;
			}
		}
	}

	return rc;

error:
	if (chg->oem_cycle_count_thresh) {
		devm_kfree(chg->dev, chg->oem_cycle_count_thresh);
		chg->oem_cycle_count_thresh = NULL;
	}
	if (chg->oem_cycle_count_fv_comp_mv) {
		devm_kfree(chg->dev, chg->oem_cycle_count_fv_comp_mv);
		chg->oem_cycle_count_fv_comp_mv = NULL;
	}
	chg->oem_cycle_count_levels = 0;
	if (chg->oem_cont_chg_thresh) {
		devm_kfree(chg->dev, chg->oem_cont_chg_thresh);
		chg->oem_cont_chg_thresh = NULL;
	}
	if (chg->oem_cont_chg_fv_comp_mv) {
		devm_kfree(chg->dev, chg->oem_cont_chg_fv_comp_mv);
		chg->oem_cont_chg_fv_comp_mv = NULL;
	}
	chg->oem_cont_chg_levels = 0;
	if (chg->oem_batt_temp_thresh) {
		devm_kfree(chg->dev, chg->oem_batt_temp_thresh);
		chg->oem_batt_temp_thresh = NULL;
	}
	if (chg->oem_cont_chg_factor) {
		devm_kfree(chg->dev, chg->oem_cont_chg_factor);
		chg->oem_cont_chg_factor = NULL;
	}
	chg->oem_cont_chg_factor_levels = 0;
	return rc;
}

static int nopmi_parse_dt(struct nopmi_chg *chg)
{
	struct device_node *np = chg->dev->of_node;
	int rc = 0;

	if (!np) {
		pr_err("device tree node missing\n");
		return -EINVAL;
	}

	rc = of_property_read_u32(np,
				"oem,fv-max-uv", &chg->dt.batt_profile_fv_uv);
	if (rc < 0)
		chg->dt.batt_profile_fv_uv = -EINVAL;
	else
		pr_err("nopmi_parse_dt %d\n",chg->dt.batt_profile_fv_uv);

	rc = nopmi_parse_dt_jeita(chg->dev, &chg->jeita_ctl, np);
	if (rc < 0)
		return rc;

	rc = nopmi_parse_dt_thermal(chg, np);
	if (rc < 0)
		return rc;

	rc = nopmi_parse_dt_step_chg(chg, np);
	if (rc < 0)
		return rc;

	rc = nopmi_parse_dt_deterioration(chg, np);
	if (rc < 0)
		return rc;

	return 0;
}

static void oem_cycle_count_vote(struct nopmi_chg *nopmi_chg)
{
	int i;
	int rc;

	for (i = (nopmi_chg->oem_cycle_count_levels - 1); i >= 0; i--) {
		if (nopmi_chg->cycle_count >= nopmi_chg->oem_cycle_count_thresh[i])
			break;
	}
	if (i >= 0) {
		int cv = nopmi_chg->dt.batt_profile_fv_uv - nopmi_chg->oem_cycle_count_fv_comp_mv[i] * 1000;
		pr_info("fv vote by cycle_count, cv=%d\n", cv);
		rc = maxim_vote(nopmi_chg->fv_votable, CYCLE_COUNT_VOTER, true, cv / 1000);
		if (rc < 0)
			pr_err("Failed to vote fv CYCLE_COUNT_VOTER\n");
		rc = maxim_vote(nopmi_chg->fullsoc_low_votable, CYCLE_COUNT_VOTER, true, 0);
		if (rc < 0)
			pr_err("Failed to vote fullsoc_low CYCLE_COUNT_VOTER\n");
	} else {
		rc = maxim_vote(nopmi_chg->fv_votable, CYCLE_COUNT_VOTER, false, 0);
		pr_info("fv cancel vote by cycle_count\n");
		if (rc < 0)
			pr_err("Failed to cancel vote fv CYCLE_COUNT_VOTER\n");
		rc = maxim_vote(nopmi_chg->fullsoc_low_votable, CYCLE_COUNT_VOTER, false, 0);
		if (rc < 0)
			pr_err("Failed to cancel vote fullsoc_low CYCLE_COUNT_VOTER\n");
	}
}

static void oem_cycle_count_update(struct nopmi_chg *nopmi_chg, int delta)
{
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	int rc;
	union power_supply_propval val = {0,};
#endif

	if (delta <= 0) {
		pr_err("soc is lower than the start\n");
		return;
	}

	mutex_lock(&nopmi_chg->data_lock);
	nopmi_chg->cycle_increase += delta;
	if (nopmi_chg->cycle_increase > 100) {
		nopmi_chg->cycle_count++;
		nopmi_chg->cycle_increase %= 100;
	}
	mutex_unlock(&nopmi_chg->data_lock);

#if IS_BUILTIN(CONFIG_KC_UEVENT)
	val.intval = nopmi_chg->cycle_count;
	rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_OEM_CYCLE_COUNT, &val);
	if (rc < 0)
		pr_err("Couldn't set POWER_SUPPLY_PROP_OEM_CYCLE_COUNT rc=%d\n", rc);
	val.intval = nopmi_chg->cycle_increase;
	rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_OEM_CYCLE_INCREASE, &val);
	if (rc < 0)
		pr_err("Couldn't set POWER_SUPPLY_PROP_OEM_CYCLE_INCREASE rc=%d\n", rc);
#endif
	pr_info("cycle_count update count=%d, increase=%d\n", nopmi_chg->cycle_count, nopmi_chg->cycle_increase);

	oem_cycle_count_vote(nopmi_chg);
}

static void oem_cycle_count_check(struct nopmi_chg *nopmi_chg)
{
	int rc;
	int status, soc;
	ktime_t now;
	static int last_status = POWER_SUPPLY_STATUS_UNKNOWN;
	static int last_soc = 0;
	static ktime_t last_time = 0;

	rc = nopmi_get_prop_batt_status(nopmi_chg, &status);
	if (rc < 0)
		return;

	rc = nopmi_get_batt_capacity(nopmi_chg, &soc);
	if (rc < 0)
		return;

	now = ktime_get_boottime();

	pr_info("status=%d, soc=%d\n", status, soc);

	if (last_status != status) {
		if (status == POWER_SUPPLY_STATUS_CHARGING) {
			last_soc = soc;
			last_time = now;
		} else if (last_soc > 0) {
			oem_cycle_count_update(nopmi_chg, soc - last_soc);
		}
		last_status = status;
	} else if (last_soc > 0 &&
			status == POWER_SUPPLY_STATUS_CHARGING &&
			ktime_ms_delta(now, last_time) >= CYCLE_COUNT_CHECK_CYCLE)
	{
		oem_cycle_count_update(nopmi_chg, soc - last_soc);
		last_soc = soc;
		last_time = now;
	}
}

static void oem_online_time_vote(struct nopmi_chg *nopmi_chg)
{
	int i;
	int rc;

	for (i = (nopmi_chg->oem_cont_chg_levels - 1); i >= 0; i--) {
		if (nopmi_chg->online_time >= nopmi_chg->oem_cont_chg_thresh[i])
			break;
	}

	if (i >= 0) {
		int cv = nopmi_chg->dt.batt_profile_fv_uv - nopmi_chg->oem_cont_chg_fv_comp_mv[i] * 1000;
		pr_info("fv vote by online_time cv=%d\n", cv);
		rc = maxim_vote(nopmi_chg->fv_votable, CONT_CHG_VOTER, true, cv / 1000);
		if (rc < 0)
			pr_err("Failed to vote CONT_CHG_VOTER\n");
		rc = maxim_vote(nopmi_chg->fullsoc_low_votable, CONT_CHG_VOTER, true, 0);
		if (rc < 0)
			pr_err("Failed to vote fullsoc_low CONT_CHG_VOTER\n");
	} else {
		pr_info("fv cancel vote by online_time\n");
		rc = maxim_vote(nopmi_chg->fv_votable, CONT_CHG_VOTER, false, 0);
		if (rc < 0)
			pr_err("Failed to cancel vote fv CONT_CHG_VOTER\n");
		rc = maxim_vote(nopmi_chg->fullsoc_low_votable, CONT_CHG_VOTER, false, 0);
		if (rc < 0)
			pr_err("Failed to cancel vote fullsoc_low CONT_CHG_VOTER\n");
	}
}

static void oem_online_time_work(struct work_struct *work)
{
	struct nopmi_chg *nopmi_chg = container_of(work, struct nopmi_chg, online_time_work.work);
	int rc;
	union power_supply_propval val = {0,};
	int status, temp, batt_care_mode = 0;
	int i;
	int factor_cont_chg = 0;
	int check_cycle;

	rc = nopmi_get_prop_batt_status(nopmi_chg, &status);
	if (rc < 0) {
		pr_err("Couldn't get battery status rc=%d\n", rc);
		return;
	}

	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_TEMP, &val);
	if (rc < 0) {
		pr_err("Couldn't get POWER_SUPPLY_PROP_TEMP rc=%d\n", rc);
		return;
	}
	temp = val.intval;

#if IS_BUILTIN(CONFIG_KC_UEVENT)
	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_BATTERY_CARE_MODE, &val);
	if (rc < 0) {
		pr_err("Couldn't get POWER_SUPPLY_PROP_BATTERY_CARE_MODE rc=%d\n", rc);
		return;
	}
	batt_care_mode = val.intval;
#endif

	for (i = (nopmi_chg->oem_cont_chg_factor_levels - 1); i >= 0; i--) {
		if (temp >= nopmi_chg->oem_batt_temp_thresh[i]) {
			if (batt_care_mode)
				factor_cont_chg = nopmi_chg->oem_cont_chg_factor_batt_care[i];
			else
				factor_cont_chg = nopmi_chg->oem_cont_chg_factor[i];
			break;
		}
	}
	nopmi_chg->online_time += factor_cont_chg;

	pr_info("temp:%d, online_time:%d\n", temp, nopmi_chg->online_time);

#if IS_BUILTIN(CONFIG_KC_UEVENT)
	val.intval = nopmi_chg->online_time;
	rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_OEM_ONLINE_TIME, &val);
	if (rc < 0)
		pr_err("Couldn't set POWER_SUPPLY_PROP_OEM_ONLINE_TIME rc=%d\n", rc);
#endif
	pr_info("online_time update online_time=%d\n", nopmi_chg->online_time);

	oem_online_time_vote(nopmi_chg);

	if (status == POWER_SUPPLY_STATUS_FULL)
		check_cycle = ONLINE_TIME_CHECK_CYCLE_FULL;
	else
		check_cycle = ONLINE_TIME_CHECK_CYCLE;
	schedule_delayed_work(&nopmi_chg->online_time_work, msecs_to_jiffies(check_cycle));
}

static void oem_online_time_check(struct nopmi_chg *nopmi_chg)
{
	int rc;
	int status, soc;
	static int last_status = POWER_SUPPLY_STATUS_UNKNOWN;
	static int last_soc = 0;

	rc = nopmi_get_prop_batt_status(nopmi_chg, &status);
	if (rc < 0)
		return;

	rc = nopmi_get_batt_capacity(nopmi_chg, &soc);
	if (rc < 0)
		return;

	pr_info("status=%d, soc=%d\n", status, soc);

	if (last_status != status || (last_soc >= TIME_CHECK_CAPACITY) != (soc >= TIME_CHECK_CAPACITY)) {
		if ((status == POWER_SUPPLY_STATUS_CHARGING || status == POWER_SUPPLY_STATUS_FULL) &&
			soc >= TIME_CHECK_CAPACITY)
			schedule_delayed_work(&nopmi_chg->online_time_work, 0);
		else
			cancel_delayed_work_sync(&nopmi_chg->online_time_work);
		last_status = status;
		last_soc = soc;
	}
}

#define DAY (24LL * 60LL * 60LL)
#define CAPACITY_THRESHOLD 30
#define TOTAL_CONNECTION_TIME_THRESHOLD (DAY * CHARGE_HISTORY_DAYS / 2)
static int oem_batt_care_notification_check(struct nopmi_chg *nopmi_chg)
{
	static int last_notification = -1;
	static s64 start = 0;
	static size_t index = 0;
	static int last_status = 0;
	static int last_capacity = -1;
	static s64 last_time = 0;
	static s64 last_connection_time = 0;
	int rc;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	union power_supply_propval val = {0};
#endif
	size_t i;
	int notification;
	int status;
	int capacity;
	s64 now;
	size_t new_index;

#if IS_BUILTIN(CONFIG_KC_UEVENT)
	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_BATTERY_CARE_NOTIFICATION, &val);
	if (rc < 0) {
		pr_err("Couldn't get property POWER_SUPPLY_PROP_BATTERY_CARE_NOTIFICATION rc=%d\n", rc);
		return rc;
	}
	notification = val.intval;
#else
	notification = 1;
#endif
	if (notification)
		return 0;

	now = ktime_divns(ktime_get(), NSEC_PER_SEC);

	// get status
	rc = nopmi_get_prop_batt_status(nopmi_chg, &status);
	if (rc < 0)
		return rc;
	status = (status == POWER_SUPPLY_STATUS_CHARGING) || (status == POWER_SUPPLY_STATUS_FULL);

	// get capacity
	rc = nopmi_get_batt_capacity(nopmi_chg, &capacity);
	if (rc < 0)
		return rc;

	if (last_notification || now < start) {
		// first time
		start = now;
		index = 0;
		last_status = 0;
		last_capacity = -1;
		last_time = 0;
		last_connection_time = 0;
		for (i = 0; i < CHARGE_HISTORY_DAYS; ++i) {
			struct charge_info *info = &nopmi_chg->charge_history[i];
			info->min_capacity = i == 0 ? capacity : 0;
			info->connection_time = 0;
		}
	}
	last_notification = notification;

	if (status == last_status && capacity == last_capacity && now - last_time < CHARGE_HISTORY_DAYS * DAY)
		// status not updated
		return 0;
	last_time = now;

	// move to new index
	new_index = (now - start) / DAY;
	while (true) {
		struct charge_info *info = &nopmi_chg->charge_history[index % CHARGE_HISTORY_DAYS];
		if (capacity < info->min_capacity)
			// update min capacity
			info->min_capacity = capacity;
		if (index == new_index) {
			if (status != last_status) {
				if (status)
					// start charging
					last_connection_time = now;
				else if (last_status) {
					// discharging, update charge time
					s64 left = max(last_connection_time, (s64) index * DAY);
					s64 right = now;
					info->connection_time += right - left;
				}
			}
			break;
		} else {
			if (last_status) {
				// update connection time
				s64 left = max(last_connection_time, (s64) index * DAY);
				s64 right = (s64) (index + 1) * DAY;
				info->connection_time += right - left;
			}
		}
		if (++index == new_index) {
			// evaluate charge history
			int min_capacity = 100;
			s64 total_connection_time = 0;
			bool notification = false;
			for (i = 0; i < CHARGE_HISTORY_DAYS; ++i) {
				const struct charge_info *info2 = &nopmi_chg->charge_history[i];
				if (info2->min_capacity < min_capacity)
					min_capacity = info2->min_capacity;
				total_connection_time += info2->connection_time;
			}
			if (min_capacity > CAPACITY_THRESHOLD) {
				pr_info("match capacity check: min capacity=%d>%d\n", min_capacity, CAPACITY_THRESHOLD);
				notification = true;
			}
			if (total_connection_time > TOTAL_CONNECTION_TIME_THRESHOLD) {
				pr_info("match connection time check: total connection time=%d>%d\n", total_connection_time, TOTAL_CONNECTION_TIME_THRESHOLD);
				notification = true;
			}
			if (notification) {
				// notify battery care mode
#if IS_BUILTIN(CONFIG_KC_UEVENT)
				val.intval = 1;
				rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_BATTERY_CARE_NOTIFICATION, &val);
				if (rc < 0) {
					pr_err("Couldn't set property POWER_SUPPLY_PROP_BATTERY_CARE_NOTIFICATION rc=%d\n", rc);
					return rc;
				}
#endif
				last_notification = 1;
				return 0;
			} else {
				pr_debug("Doesn't match battery care mode condition: min capacity=%d, total connection time=%lld\n",
						min_capacity, total_connection_time);
			}
		}

		// init new charge info
		info = &nopmi_chg->charge_history[index % CHARGE_HISTORY_DAYS];
		info->min_capacity = capacity;
		info->connection_time = 0;
	}

	last_status = status;
	last_capacity = capacity;

	return 0;
}

void nopmi_status_change_detect(struct nopmi_chg *nopmi_chg)
{
	int rc;
	int status;
	static int last_status = POWER_SUPPLY_STATUS_UNKNOWN;

	rc = nopmi_get_prop_batt_status(nopmi_chg, &status);
	if (rc < 0) {
		pr_err("Couldn't get battery status rc=%d\n", rc);
		return;
	}

	if (status != last_status) {
		schedule_delayed_work(&nopmi_chg->slow_charger_work, 0);
		last_status = status;
	}
}

#define OEM_SLOWCHG_ICL_THRESHOLD		150
static void nopmi_slow_charger_work(struct work_struct *work)
{
	struct nopmi_chg *nopmi_chg = container_of(work, struct nopmi_chg, slow_charger_work.work);
	int rc;
	int status;

	rc = nopmi_get_prop_batt_status(nopmi_chg, &status);
	if (rc < 0) {
		pr_err("Couldn't get battery status rc=%d\n", rc);
		return;
	}

	if (status == POWER_SUPPLY_STATUS_CHARGING) {
		int real_type;

		rc = nopmi_get_real_type(nopmi_chg, &real_type);
		if (rc < 0) {
			pr_err("Couldn't get real type rc=%d\n", rc);
			return;
		}

		if (real_type == POWER_SUPPLY_TYPE_UNKNOWN || real_type == QTI_POWER_SUPPLY_TYPE_USB_FLOAT || real_type == POWER_SUPPLY_TYPE_USB) {
			union power_supply_propval val = {0, };
			int current_limit;

			rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_CURRENT_MAX, &val);
			if (rc < 0) {
				pr_err("Couldn't get property POWER_SUPPLY_PROP_CURRENT_MAX rc=%d\n", rc);
				return;
			}
			current_limit = val.intval;
			if (current_limit < OEM_SLOWCHG_ICL_THRESHOLD) {
				pr_err("Detect slow charger\n");
				nopmi_chglog_change(nopmi_chg, OEM_CHGLOG_SLOW_CHARGER_BIT, OEM_CHGLOG_SLOW_CHARGER_BIT);
			}
		}
	} else if (status != POWER_SUPPLY_STATUS_NOT_CHARGING) {
		nopmi_chglog_change(nopmi_chg, 0, OEM_CHGLOG_SLOW_CHARGER_BIT);
	}
}

static void nopmi_status_change_work(struct work_struct *work)
{
	struct nopmi_chg *nopmi_chg = container_of(work, struct nopmi_chg, status_change_work);
	int rc;
	union power_supply_propval val = {0};

	/* cycle count */
	if (nopmi_chg->oem_cycle_count_levels > 0)
		oem_cycle_count_check(nopmi_chg);
	/* online time */
	if (nopmi_chg->oem_cont_chg_levels > 0)
		oem_online_time_check(nopmi_chg);
	/* battery care mode */
	oem_batt_care_notification_check(nopmi_chg);
	/* charger slow/err detect */
	nopmi_status_change_detect(nopmi_chg);
	/* detect wireless charge */
	rc = power_supply_get_property(nopmi_chg->main_psy, POWER_SUPPLY_PROP_ONLINE, &val);
	if (rc < 0) {
		pr_err("Couldn't get property POWER_SUPPLY_PROP_ONLINE rc=%d\n", rc);
	} else {
		nopmi_chglog_change(nopmi_chg, val.intval == SEC_BATTERY_CABLE_WIRELESS ? OEM_CHGLOG_WIRELESS_CHG_BIT : 0, OEM_CHGLOG_WIRELESS_CHG_BIT);
	}
	/* chglog temp update */
	nopmi_chg_chglog_temp_update(nopmi_chg);
}

static int nopmi_notifier_cb(struct notifier_block *nb, unsigned long event, void *data)
{
	struct power_supply *psy = data;
	struct nopmi_chg *nopmi_chg = container_of(nb, struct nopmi_chg, nb);

	pr_info("event=%d, psy=%s\n", event, psy->desc->name);

	if (event != PSY_EVENT_PROP_CHANGED)
		return NOTIFY_OK;

	if (work_pending(&nopmi_chg->status_change_work))
		return NOTIFY_OK;

	if (psy == nopmi_chg->batt_psy || psy == nopmi_chg->main_psy || psy == nopmi_chg->usb_psy || psy == nopmi_chg->bms_psy)
		schedule_work(&nopmi_chg->status_change_work);

	return NOTIFY_OK;
}

static void nopmi_chg_workfunc(struct work_struct *work)
{
	struct nopmi_chg *chg = container_of(work,
		struct nopmi_chg, nopmi_chg_work.work);

	if(nopmi_chg_is_usb_present(chg->usb_psy))
	{
		start_nopmi_chg_jeita_workfunc(&chg->jeita_ctl);
		if (chg->step_chg_param)
			schedule_delayed_work(&chg->cvstep_monitor_work, msecs_to_jiffies(NOPMI_CHG_CV_STEP_MONITOR_WORKFUNC_GAP));
		schedule_delayed_work(&chg->nopmi_chg_work, msecs_to_jiffies(NOPMI_CHG_WORKFUNC_GAP));
		nopmi_chg_chglog_temp_update(chg);
	}
}

static void start_nopmi_chg_workfunc(void)
{
	if(g_nopmi_chg)
	{
		schedule_delayed_work(&g_nopmi_chg->nopmi_chg_work, msecs_to_jiffies(NOPMI_CHG_WORKFUNC_GAP));
	}
}

static void stop_nopmi_chg_workfunc(void)
{
	if(g_nopmi_chg)
	{
		if (g_nopmi_chg->ship_mode == SHIP_MODE_ON) {
			union power_supply_propval value ={0, };
			value.intval = SHIP_MODE_EN;
			power_supply_set_property(g_nopmi_chg->main_psy,
				(enum power_supply_property)POWER_SUPPLY_EXT_PROP_SHIPMODE_TEST, &value);
		}
		if (g_nopmi_chg->step_chg_param)
			cancel_delayed_work_sync(&g_nopmi_chg->cvstep_monitor_work);
		cancel_delayed_work_sync(&g_nopmi_chg->nopmi_chg_work);
		maxim_vote(g_nopmi_chg->usb_icl_votable, USB_PSY_VOTER, false, 0);
		stop_nopmi_chg_jeita_workfunc(&g_nopmi_chg->jeita_ctl);
		maxim_vote(g_nopmi_chg->chg_disable_votable, SDP_SUSPEND_VOTER, false, 0);
	}
}

static void  nopmi_cv_step_monitor_work(struct work_struct *work)
{
	struct nopmi_chg *nopmi_chg = container_of(work, struct nopmi_chg, cvstep_monitor_work.work);
	union power_supply_propval pval = {0};
	int temp, volt, fcc;
	int i;
	const struct step_chg_param *param;
	int rc;
	static int chg_index = 0;

	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_TEMP, &pval);
	if (rc < 0) {
		pr_err("Couldn't get POWER_SUPPLY_PROP_TEMP\n");
		goto out;
	}
	temp = pval.intval;

	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_VOLTAGE_OCV, &pval);
	if (rc < 0) {
		pr_err("Couldn't get POWER_SUPPLY_PROP_VOLTAGE_OCV\n");
		goto out;
	}
	volt = pval.intval;

	for (i = nopmi_chg->step_chg_len - 1; i >= 0; --i) {
		param = &nopmi_chg->step_chg_param[i];
		if (temp >= param->temp_low_threshold)
			break;
	}

	if (volt > param->config[chg_index].low_threshold) {
		for (chg_index = param->config_len - 1; chg_index >= 0; --chg_index) {
			if (volt > param->config[chg_index].low_threshold)
				break;
		}
	} else {
		if (chg_index > 0 && volt <= param->config[chg_index].low_threshold - param->fall_hys)
			--chg_index;
	}
	fcc = param->config[chg_index].value;
	maxim_vote(nopmi_chg->fcc_votable, STEP_CHG_VOTER, true, fcc / 1000);
	pr_info("temp: %d, volt: %d, index:%d, fcc:%d\n", temp, volt, chg_index, fcc);

out:
	schedule_delayed_work(&nopmi_chg->cvstep_monitor_work, msecs_to_jiffies(NOPMI_CHG_CV_STEP_MONITOR_WORKFUNC_GAP));
}

#if IS_BUILTIN(CONFIG_KC_UEVENT)
static void nopmi_lw_low_status_work(struct work_struct *work)
{
	struct nopmi_chg *nopmi_chg = container_of(work, struct nopmi_chg, lw_low_status_work.work);

	pr_info("Release of current limit at LOW_BAND\n");
	maxim_vote(nopmi_chg->fcc_votable, LOW_BAND_VOTER, false, 0);
}
#endif

static int nopmi_read_raw(struct iio_dev *indio_dev, struct iio_chan_spec const *chan, int *val, int *val2, long mask)
{
	struct nopmi_chg *nopmi_chg = iio_priv(indio_dev);
	int rc;
	union power_supply_propval pval;

	switch (chan->channel) {
	case PSY_IIO_TEMP:
		rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_TEMP, &pval);
		if (rc == 0) {
			*val = pval.intval;
		}
		break;
	default:
		rc = -EINVAL;
		break;
	}

	return rc;
}

static const struct iio_info nopmi_info = {
	.read_raw = nopmi_read_raw,
};

static const struct iio_chan_spec nopmi_channels[] = {
	[PSY_IIO_TEMP] = {
		.channel = PSY_IIO_TEMP,
		.datasheet_name = "temp",
		.type = IIO_TEMP,
		.info_mask_separate = BIT(IIO_CHAN_INFO_PROCESSED),
	},
};

#define DEFAULT_BATT_TEMP 250
static int nopmi_tz_get_temp(void *data, int *temperature)
{
	struct nopmi_chg *nopmi_chg = data;
	union power_supply_propval pval = {0, };
	int rc = 0;

	if (!nopmi_chg)
		return -EINVAL;

	if (!nopmi_chg->bms_psy)
		return -EINVAL;

	rc = power_supply_get_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_TEMP, &pval);
	if (rc < 0) {
		pr_err("Couldn't get POWER_SUPPLY_PROP_TEMP\n");
		*temperature = DEFAULT_BATT_TEMP;
	} else {
		*temperature = pval.intval;
	}

	return 0;
}

static struct thermal_zone_of_device_ops nopmi_tz_ops = {
	.get_temp = nopmi_tz_get_temp,
};

#define AUTO_ON_ENABLE_OFFSET 19
static int probe_cnt = 0;

static int nopmi_chg_probe(struct platform_device *pdev)
{
	struct iio_dev *indio_dev;
	struct nopmi_chg *nopmi_chg = NULL;
	int rc;
	const u8 *smem;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	union power_supply_propval val;
#endif

	probe_cnt++;

	pr_err(" nopmi_chg_probe [%d]\n",probe_cnt);

	if (!pdev->dev.of_node)
		return -ENODEV;

	indio_dev = devm_iio_device_alloc(&pdev->dev, sizeof(*nopmi_chg));
	if (!indio_dev) {
		pr_err("Failed to allocate memory\n");
		return -ENOMEM;
	}

	nopmi_chg = iio_priv(indio_dev);
	if (!nopmi_chg) {
		pr_err("No platform data found\n");
		rc = -EINVAL;
		goto err_free;
	}
	indio_dev->dev.parent = &pdev->dev;
	indio_dev->dev.of_node = pdev->dev.of_node;
	indio_dev->name = dev_name(&pdev->dev);
	indio_dev->modes = INDIO_DIRECT_MODE;
	indio_dev->info = &nopmi_info;

	indio_dev->channels = nopmi_channels;
	indio_dev->num_channels = ARRAY_SIZE(nopmi_channels);

	rc = devm_iio_device_register(&pdev->dev, indio_dev);
	if (rc < 0) {
		pr_err("Couldn't register iio device rc=%d\n", rc);
		goto err_free;
	}

	nopmi_chg->dev = &pdev->dev;
	nopmi_chg->pdev = pdev;
	platform_set_drvdata(pdev, nopmi_chg);

	g_nopmi_chg = nopmi_chg;

	rc = nopmi_parse_dt(nopmi_chg);
	if (rc < 0) {
		pr_err("Couldn't parse device tree rc=%d\n", rc);
		goto err_free;
	}

	nopmi_chg->bms_psy = power_supply_get_by_name("bms");			//get fg psy
	if (!nopmi_chg->bms_psy) {
		pr_err("%s get bms psy fail\n", __func__);
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}

	nopmi_chg->main_psy = power_supply_get_by_name("bbc");          //get buck boost charger
	if (!nopmi_chg->main_psy) {
		pr_err("%s get main psy fail\n", __func__);
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}

	nopmi_chg->real_type_iio = devm_iio_channel_get(&pdev->dev, "real_type");
	if (IS_ERR(nopmi_chg->real_type_iio)) {
		rc = PTR_ERR(nopmi_chg->real_type_iio);
		if (rc != -EPROBE_DEFER)
			pr_err("get real_type_iio fail rc=%d\n", rc);
		nopmi_chg->real_type_iio = NULL;
	}

 	nopmi_init_batt_psy(nopmi_chg);             // abstract battery psy for application
	nopmi_init_usb_psy(nopmi_chg);              // abstract usb psy for application

	nopmi_chg->nb.notifier_call = nopmi_notifier_cb;
	rc = power_supply_reg_notifier(&nopmi_chg->nb);
	if (rc < 0)
		pr_err("Failed to register psy notifier rc = %d\n", rc);

	INIT_DELAYED_WORK(&nopmi_chg->nopmi_chg_work, nopmi_chg_workfunc);
	if (nopmi_chg->step_chg_param)
		INIT_DELAYED_WORK(&nopmi_chg->cvstep_monitor_work, nopmi_cv_step_monitor_work);
	INIT_WORK(&nopmi_chg->status_change_work, nopmi_status_change_work);
	INIT_DELAYED_WORK(&nopmi_chg->online_time_work, oem_online_time_work);
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	INIT_DELAYED_WORK(&nopmi_chg->lw_low_status_work, nopmi_lw_low_status_work);
#endif
	INIT_DELAYED_WORK(&nopmi_chg->slow_charger_work, nopmi_slow_charger_work);

	nopmi_chg->fcc_votable = maxim_find_votable("FCC");
	if (!nopmi_chg->fcc_votable) {
		pr_err("Not found fcc_votable\n");
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}
	nopmi_chg->fv_votable = maxim_find_votable("FV");
	if (!nopmi_chg->fv_votable) {
		pr_err("Not found fv_votable\n");
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}
	nopmi_chg->usb_icl_votable = maxim_find_votable("USB_ICL");
	if (!nopmi_chg->usb_icl_votable) {
		pr_err("Not found usb_icl_votable\n");
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}
	nopmi_chg->chg_disable_votable = maxim_find_votable("CHG_DISABLE");
	if (!nopmi_chg->chg_disable_votable) {
		pr_err("Not found chg_disable_votable\n");
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}
	nopmi_chg->batt_fet_votable = maxim_find_votable("BATT_FET_DISABLE");
	if (!nopmi_chg->batt_fet_votable) {
		pr_err("Not found batt_fet_votable\n");
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}
	nopmi_chg->fullsoc_low_votable = maxim_find_votable("FULLSOC_LOW");
	if (!nopmi_chg->fullsoc_low_votable) {
		pr_err("Not found fullsoc_low_votable\n");
		if (probe_cnt <= PROBE_CNT_MAX)
			rc = -EPROBE_DEFER;
		else
			rc = 0;
		goto err_free;
	}

	rc = nopmi_chg_jeita_init(&nopmi_chg->jeita_ctl);
	if (rc < 0) {
		if (rc == -EPROBE_DEFER) {
			if (probe_cnt > PROBE_CNT_MAX)
				rc = 0;
		}
		goto err_free;
	}
	schedule_delayed_work(&nopmi_chg->nopmi_chg_work, msecs_to_jiffies(NOPMI_CHG_WORKFUNC_FIRST_GAP));

	mutex_init(&nopmi_chg->data_lock);
	mutex_init(&nopmi_chg->chglog_lock);

	smem = kc_smem_alloc(SMEM_FACTORY_OPTIONS, KCC_SMEM_FACTORY_OPTIONS_SIZE);
	if (smem) {
		nopmi_chg->no_chg_ctl_limit = (*smem & (1 << 3)) > 0 ? 1 : 0;
	} else {
		pr_err("SMEM_FACTORY_OPTIONS get failed\n");
		nopmi_chg->no_chg_ctl_limit = 0;
	}

	smem = kc_smem_alloc(SMEM_CHG_PARAM, KCC_SMEM_CHG_PARAM_SIZE);
	if (smem) {
		smem += 11; /* cycle_count offset */
		nopmi_chg->cycle_count = smem[1] << 8 | smem[0];
		smem += 2;
		nopmi_chg->cycle_increase = *smem++;
		nopmi_chg->online_time = smem[3] << 24 | smem[2] << 16 | smem[1] << 8 | smem[0];

		nopmi_chg->oem_auto_on_enable = smem[AUTO_ON_ENABLE_OFFSET] > 0 ? true : false;
	} else {
		pr_err("Couldn't get SMEM_CHG_PARAM\n");
		nopmi_chg->oem_auto_on_enable = false;
	}
	pr_info("cycle_count=%d, cycle_increase=%d, online_time=%d\n",
			nopmi_chg->cycle_count, nopmi_chg->cycle_increase, nopmi_chg->online_time);

#if IS_BUILTIN(CONFIG_KC_UEVENT)
	val.intval = nopmi_chg->cycle_count;
	rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_OEM_CYCLE_COUNT, &val);
	if (rc < 0)
		pr_err("Couldn't set POWER_SUPPLY_PROP_OEM_CYCLE_COUNT rc=%d\n", rc);
	val.intval = nopmi_chg->cycle_increase;
	rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_OEM_CYCLE_INCREASE, &val);
	if (rc < 0)
		pr_err("Couldn't set POWER_SUPPLY_PROP_OEM_CYCLE_INCREASE rc=%d\n", rc);
	val.intval = nopmi_chg->online_time;
	rc = power_supply_set_property(nopmi_chg->bms_psy, POWER_SUPPLY_PROP_OEM_ONLINE_TIME, &val);
	if (rc < 0)
		pr_err("Couldn't set POWER_SUPPLY_PROP_OEM_ONLINE_TIME rc=%d\n", rc);
#endif

	if (nopmi_chg->oem_cycle_count_levels > 0)
		oem_cycle_count_vote(nopmi_chg);
	if (nopmi_chg->oem_cont_chg_levels > 0)
		oem_online_time_vote(nopmi_chg);

	rc = usbpd_pm_init();
	if (rc < 0)
		goto err_free;

	nopmi_chg->tz_dev = thermal_zone_of_sensor_register(nopmi_chg->dev, 0, nopmi_chg,
							&nopmi_tz_ops);
	if (IS_ERR_OR_NULL(nopmi_chg->tz_dev)) {
		rc = PTR_ERR(nopmi_chg->tz_dev);
		nopmi_chg->tz_dev = NULL;
		pr_err("thermal_zone_of_sensor_register() failed rc:%d\n", rc);
	}

	pr_err(" nopmi_chg_probe probe complete------\n");

	return 0;

err_free:
	return rc;
}

static int nopmi_chg_remove(struct platform_device *pdev)
{
	struct nopmi_chg *nopmi_chg = platform_get_drvdata(pdev);

	nopmi_chg_jeita_deinit(&nopmi_chg->jeita_ctl);

	usbpd_pm_exit();

	if (nopmi_chg->tz_dev)
		thermal_zone_of_sensor_unregister(nopmi_chg->dev, nopmi_chg->tz_dev);

	return 0;
}

static const struct of_device_id nopmi_chg_dt_match[] = {
	{.compatible = "qcom,nopmi-chg"},
	{},
};

static struct platform_driver nopmi_chg_driver = {
	.driver = {
		.owner = THIS_MODULE,
		.name = "qcom,nopmi-chg",
		.of_match_table = nopmi_chg_dt_match,
		.probe_type = PROBE_PREFER_ASYNCHRONOUS,		
	},
	.probe = nopmi_chg_probe,
	.remove = nopmi_chg_remove,
};

static int __init nopmi_chg_init(void)
{
    platform_driver_register(&nopmi_chg_driver);
	pr_info("nopmi_chg init end\n");
    return 0;
}

static void __exit nopmi_chg_exit(void)
{
	pr_info("nopmi_chg exit\n");
	platform_driver_unregister(&nopmi_chg_driver);
}

module_init(nopmi_chg_init);
module_exit(nopmi_chg_exit);

MODULE_AUTHOR("maxim Inc.");
MODULE_DESCRIPTION("battery driver");
MODULE_LICENSE("GPL");
