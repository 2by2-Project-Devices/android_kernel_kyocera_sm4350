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
#define pr_fmt(fmt) "nopmi_chg_jeita %s: " fmt, __func__

#include "nopmi_chg_jeita.h" 

#define JEITA_WORK_DELAY_MS 5000

#define JEITA_VOTER		"JEITA_VOTER"

static int nopmi_chg_jeita_get_bat_temperature(struct nopmi_chg_jeita_st *nopmi_chg_jeita, int *temp)
{
	union power_supply_propval prop = {0, };
	int rc;

	rc = power_supply_get_property(nopmi_chg_jeita->bms_psy,
				POWER_SUPPLY_PROP_TEMP, &prop);
	if (rc < 0) {
		pr_err("couldn't read temperature property, rc=%d\n", rc);
		return rc;
	}
	*temp = prop.intval;
	return rc;
}

static void nopmi_chg_jeita_workfunc(struct work_struct *work)
{
	struct nopmi_chg_jeita_st *chg_jeita = container_of(work,
		struct nopmi_chg_jeita_st, jeita_work.work);
	int rc = 0;
	int pre_sm;
	int temp;
	int i;
	int fcc, cv;
	const struct jeita_range_data *jeita_range_data;

	if (!chg_jeita->jeita_range_data) {
		maxim_vote(chg_jeita->fcc_votable, JEITA_VOTER, false, 0);
		maxim_vote(chg_jeita->fv_votable, JEITA_VOTER, false, 0);
		maxim_vote(chg_jeita->batt_fet_votable, JEITA_VOTER, false, 0);
		return;
	}

	rc = nopmi_chg_jeita_get_bat_temperature(chg_jeita, &temp);
	if (rc < 0)
		return;

	pre_sm = chg_jeita->jeita_sm;
	for (i = chg_jeita->jeita_range_len - 1; i >= 0; --i) {
		jeita_range_data = &chg_jeita->jeita_range_data[i];
		if (temp >= jeita_range_data->temp_low_threshold)
			break;
	}
	if (i < 0)
		i = 0;
	chg_jeita->jeita_sm = i;
	fcc = jeita_range_data->fcc;
	cv = jeita_range_data->cv;

	maxim_vote(chg_jeita->fcc_votable, JEITA_VOTER, fcc != 0, fcc / 1000);
	maxim_vote(chg_jeita->fv_votable, JEITA_VOTER, cv != 0, cv / 1000);
	maxim_vote(chg_jeita->fullsoc_low_votable, JEITA_VOTER, chg_jeita->jeita_sm != JEITA_GOOD, 0);
	maxim_vote(chg_jeita->batt_fet_votable, JEITA_VOTER, fcc == 0, 0);

	if (pre_sm != chg_jeita->jeita_sm)
		power_supply_changed(chg_jeita->batt_psy);

	pr_info("[SW_JEITA]preState:%d newState:%d temp:%d cv:%d fcc:%d\n",
		pre_sm, chg_jeita->jeita_sm, temp, cv, fcc);
}

void start_nopmi_chg_jeita_workfunc(struct nopmi_chg_jeita_st *nopmi_chg_jeita)
{
	schedule_delayed_work(&nopmi_chg_jeita->jeita_work,
		msecs_to_jiffies(JEITA_WORK_DELAY_MS));
}

void stop_nopmi_chg_jeita_workfunc(struct nopmi_chg_jeita_st *nopmi_chg_jeita)
{
	cancel_delayed_work_sync(&nopmi_chg_jeita->jeita_work);
}

int nopmi_parse_dt_jeita(struct device *dev, struct nopmi_chg_jeita_st *nopmi_chg_jeita, struct device_node *np)
{
	int rc = 0;
	int len;

	if (!of_find_property(np, "oem,jeita-ranges", &len))
		return rc;

	if (len % sizeof(*nopmi_chg_jeita->jeita_range_data) != 0) {
		pr_err("Unexpected \"oem,jeita-ranges\" length: %d\n", len);
		return -EINVAL;
	}
	nopmi_chg_jeita->jeita_range_data = devm_kzalloc(dev, len, GFP_KERNEL);
	if (!nopmi_chg_jeita->jeita_range_data) {
		rc = -ENOMEM;
		goto error;
	}

	rc = of_property_read_variable_u32_array(np, "oem,jeita-ranges", (u32 *) nopmi_chg_jeita->jeita_range_data, 0, len / sizeof(u32));
	if (rc < 0) {
		pr_err("Couldn't get \"oem,jeita-ranges\"\n");
		goto error;
	}
	nopmi_chg_jeita->jeita_range_len = len / sizeof(*nopmi_chg_jeita->jeita_range_data);
	return rc;

error:
	if (nopmi_chg_jeita->jeita_range_data) {
		devm_kfree(dev, nopmi_chg_jeita->jeita_range_data);
		nopmi_chg_jeita->jeita_range_data = NULL;
	}
	nopmi_chg_jeita->jeita_range_len = 0;
	return rc;
}

static int nopmi_chg_jeita_state_init(struct nopmi_chg_jeita_st *nopmi_chg_jeita)
{
	int rc = 0;
	int temp;
	int i;

	if (!nopmi_chg_jeita->jeita_range_data)
		return rc;

	rc = nopmi_chg_jeita_get_bat_temperature(nopmi_chg_jeita, &temp);
	if (rc < 0)
		return rc;

	for (i = nopmi_chg_jeita->jeita_range_len - 1; i >= 0; --i) {
		const struct jeita_range_data *jeita_range_data = &nopmi_chg_jeita->jeita_range_data[i];
		if (temp >= jeita_range_data->temp_low_threshold)
			break;
	}
	nopmi_chg_jeita->jeita_sm = i;
	pr_info("[SW_JEITA] temp:%d sm:%d\n", temp, nopmi_chg_jeita->jeita_sm);

	return rc;
}

int nopmi_chg_jeita_init(struct nopmi_chg_jeita_st *nopmi_chg_jeita)
{
	pr_info("Enter\n");

	nopmi_chg_jeita->bms_psy = power_supply_get_by_name("bms"); //get fg psy
	if (!nopmi_chg_jeita->bms_psy) {
		pr_err("get bms psy fail\n");
		return -EPROBE_DEFER;
	}

	nopmi_chg_jeita->batt_psy = power_supply_get_by_name("battery"); //get battery psy
	if (!nopmi_chg_jeita->batt_psy) {
		pr_err("get battery psy fail\n");
		return -EPROBE_DEFER;
	}

	nopmi_chg_jeita->fcc_votable = maxim_find_votable("FCC"); //fast charging current
	nopmi_chg_jeita->fv_votable = maxim_find_votable("FV"); //Float voltage
	nopmi_chg_jeita->fullsoc_low_votable = maxim_find_votable("FULLSOC_LOW"); //FullSoCThr/ICHGTerm low
	nopmi_chg_jeita->batt_fet_votable = maxim_find_votable("BATT_FET_DISABLE"); //BATT-FET

	nopmi_chg_jeita_state_init(nopmi_chg_jeita);

	INIT_DELAYED_WORK(&nopmi_chg_jeita->jeita_work, nopmi_chg_jeita_workfunc);

	return 0;
}

int nopmi_chg_jeita_deinit(struct nopmi_chg_jeita_st *nopmi_chg_jeita)
{
	pr_info("Enter\n");

	cancel_delayed_work_sync(&nopmi_chg_jeita->jeita_work);
	return 0;
}
