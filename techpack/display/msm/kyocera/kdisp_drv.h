/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2020 KYOCERA Corporation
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

#ifndef __KDISP_COM_H__
#define __KDISP_COM_H__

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
#include "../dsi/dsi_panel.h"
#include "../dsi/dsi_display.h"

#define KCDISP_CUST

/* Display detect */
#define KCDISP_DETECT_TIMEOUT			500
#define PANEL_NOT_FOUND					0
#define PANEL_FOUND						1
#define PANEL_DETECT_CHECK_RETRY_NUM	5


/* kdisp_touch_ctrl */
enum kdisp_touch_ctrl_cmd {
	KDISP_TOUCH_CTRL_PRE_PANEL_POWERON = 0,
	KDISP_TOUCH_CTRL_POST_PANEL_POWERON,
	KDISP_TOUCH_CTRL_PRE_PANEL_POWEROFF,
	KDISP_TOUCH_CTRL_POST_PANEL_POWEROFF,
	KDISP_TOUCH_CTRL_POST_PANEL_ON,
	KDISP_TOUCH_CTRL_PRE_PANEL_RESET
};

enum kdisp_touch_state {
       KDISP_TOUCH_STATE_PWROFF,
       KDISP_TOUCH_STATE_PWRON,
       KDISP_TOUCH_STATE_EASYWAKE,
};

enum kdisp_easywake_state {
       KDISP_TOUCH_NORMAL = 0,
       KDISP_TOUCH_EASYWAKE = 1,
};

/* kdisp_refresh flag */
enum kdisp_refresh_flag {
	KDISP_REFRESH_ENABLE,
	KDISP_REFRESH_DISABLE,
};

enum kdisp_wait_id {
	KDISP_WAIT_CONTCLK_POST_WAIT,
};

struct kc_pinctrl_res {
	struct pinctrl *pinctrl;
//	struct pinctrl_state *gpio_state_det_active;
//	struct pinctrl_state *gpio_state_det_suspend;
	struct pinctrl_state *gpio_state_vsp_active;
	struct pinctrl_state *gpio_state_vsp_suspend;
	struct pinctrl_state *gpio_state_vsn_active;
	struct pinctrl_state *gpio_state_vsn_suspend;
};

struct kcdisp_info {
	struct class			*class;
	struct device			*device;
	dev_t					dev_num;
	struct					cdev cdev;
//	struct miscdevice		miscdev;
	int						test_mode;
	int						panel_state;
	int						refresh_disable;
	int						refresh_recovery;


	struct kc_pinctrl_res		pin_res;
	bool						panel_det_en;
	int							panel_detect_status;	// 0:no check/ 1:detect/ -1:not detect
//	int							panel_detect_1st;
	int							panel_detect_dsi_read;
	int							panel_detect_update;

	/* touch */
	bool						tp_incell_en;
	bool						easywake_en;
	u32							easywake_req;
	u32							easywake_state;
	u32							touch_state;
	int							(*tp_display_resume) (void *data, int order);
	int							(*tp_display_syspend) (void *data, int order);
	int							(*tp_display_watchdog) (void *data);
	void						(*tp_display_set_easywake_mode) (void *data, int easywake_mode);
	int							tp_reset_gpio;
	int							tp_reset_wait;
	int							recovery_req;

	/* sre mode */
	struct dsi_display			*display;
	struct dsi_panel			*dsi_panel;
	int							sre_mode;
	bool						sre_mode_en;
	u32							sre_mode_max;

	bool						pmic_en;

	u32							contclk_post_wait;
	u32							lpwg_force_pwr_offon_en;
	u32							lpwg_lcd_reset_en;
};

struct kcdisp_info *kdisp_drv_get_data(void);

void kdisp_drv_panel_init(struct dsi_panel *panel);
void kdisp_set_panel_state(int onoff);
int kdisp_get_panel_state(void);

/**** connect_panel ***/
//void kdisp_connect_init(struct dsi_panel *panel,
//	struct kcdisp_info *kctrl_data);
//int kdisp_connect_get_panel_detect(void);
//void kdisp_connect_set_dsi_read_result(int result);
//void kdisp_connect_panel_detect_update(void);

/**** sre ***/
int kdisp_sre_init(void);
void kdisp_sre_update(void);
void kdisp_sre_off(void);
ssize_t kdisp_sre_mode_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t count);
ssize_t kdisp_sre_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf);

/* kdisp_touch_ctrl */
int kdisp_touch_ctrl_init(struct dsi_panel *panel);
//int kdisp_touch_get_easywake_onoff(int blank);
//int kdisp_touch_ctrl_power(enum kdisp_touch_ctrl_cmd cmd);
void kdisp_touch_ctrl_tp_reset(int enable);

int kdisp_get_reflesh_flag(void);
int kdisp_get_panel_flag(void);
int kdisp_get_easywake_req(void);
int kdisp_get_easywake_state(void);
void kdisp_set_easywake_state(enum kdisp_easywake_state state);

void kdisp_set_refresh_recovery_state(int state);
//int kdisp_get_refresh_recovery_state(void);


int kc_lcm_platform_probe(struct dsi_panel *panel);
int kc_lcm_platform_probe2(struct dsi_display *display);

//int get_kdisp_panel_flag(void);
//void kc_panel_set(const char* name);
int kdisp_get_recovery_req(void);
void kdisp_set_recovery_req(int req);

int kdisp_pwr_vsp_onoff(bool onoff);
int kdisp_pwr_vsn_onoff(bool onoff);
int kdisp_pwr_pinctrl_init(void);
void kdisp_pwr_forceoff_for_nopanel(void);

void kdisp_wait(enum kdisp_wait_id id);
bool kdisp_lpwg_force_pwr_onoff_enable(void);
bool kdisp_lpwg_lcd_reset_enable(void);

#endif /* __KDISP_COM_H__ */
