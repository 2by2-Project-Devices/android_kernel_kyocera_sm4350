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
#if !defined(__NOPMI_CHG_JEITA_H__)
#define __NOPMI_CHG_JEITA_H__

#include "nopmi_chg_common.h"

#define JEITA_COLD		0
#define JEITA_COOL		1
#define JEITA_WEAKCOOL	2
#define JEITA_GOOD		3
#define JEITA_WARM		4
#define JEITA_HOT		5

struct jeita_range_data {
	int temp_low_threshold;
	int fcc;
	int cv;
};

struct nopmi_chg_jeita_st {
	int jeita_range_len;
	struct jeita_range_data *jeita_range_data;
	int jeita_sm;
	struct delayed_work	jeita_work;
	struct power_supply *bms_psy;
	struct power_supply *batt_psy;

	struct maxim_votable		*fcc_votable;
	struct maxim_votable		*fv_votable;
	struct maxim_votable		*fullsoc_low_votable;
	struct maxim_votable		*batt_fet_votable;
};

int nopmi_parse_dt_jeita(struct device *dev, struct nopmi_chg_jeita_st *nopmi_chg_jeita, struct device_node *np);
void start_nopmi_chg_jeita_workfunc(struct nopmi_chg_jeita_st *nopmi_chg_jeita);
void stop_nopmi_chg_jeita_workfunc(struct nopmi_chg_jeita_st *nopmi_chg_jeita);
int nopmi_chg_jeita_init(struct nopmi_chg_jeita_st *nopmi_chg_jeita);
int nopmi_chg_jeita_deinit(struct nopmi_chg_jeita_st *nopmi_chg_jeita);

#endif
