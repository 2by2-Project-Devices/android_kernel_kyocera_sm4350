/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2021 KYOCERA Corporation
 * (C) 2022 KYOCERA Corporation
 */
/*
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
 */

#ifndef __KTP_CTRL_H__
#define __KTP_CTRL_H__

#include <linux/types.h>
#include <linux/input.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/kctouch.h>

#include "ktp_drv_parade.h"

#define KTP_PRAM_ID_TOUCHMODE_ENABLED	0x02
#define KTP_PRAM_ID_GSM_TOUCHMODE_ENABLED	0x30
#define DRM_PANEL_SETUP_RETRY_COUNT		600

enum pt_touchmode_enabled_mode {
       KTP_TME_NULL             = 0,
       KTP_TME_FINGER_ONLY      = 1,
       KTP_TME_FINGER_AND_GLOVE = 3,
};

enum kctp_blank_state {
	REQ_UNBLANK,
	REQ_POWERDOWN,
};

struct kctp_info {
	int rst_gpio;
	struct pt_core_data *pt_cd;
	struct drm_panel *active_panel;
	struct notifier_block drm_notifier;
	struct work_struct resume_work;
	struct pinctrl *ts_pinctrl;
	struct pinctrl_state *gpio_state_active;
	struct pinctrl_state *gpio_state_suspend;
	int startup_state;
	struct mutex ic_access_lock;
	bool glove_valid;
	bool easywake_valid;
	u32 fw_type;
//	int esd_status;
	bool ts_event_control;
	atomic_t glove_mode;
	atomic_t glove_touch_mode;
	atomic_t pocket_mode;
	int power_state;
	u8 easywake_req;
	struct mutex data_lock;
	bool gsmmode_valid;
	atomic_t gsm_touch_mode;
	int blank_state;
	int fwupgrade_state;
	struct device *client_dev;
	struct work_struct setup_drm_work;
};

struct kctp_info *kctp_get_data(void);
void kctp_ctrl_esd_check_status_set(int err);

void kctp_ctl_ts_event_control_set(bool enable);
bool kctp_ctl_ts_event_control_get(void);
u8 kctp_get_glovemode_setting(void);
void kctp_set_glove_touchmode_setting(int mode);
u8 kctp_get_glove_touchmode_setting(void);

void kctp_set_pocketmode_setting(int mode);
u8 kctp_get_pocketmode_setting(void);
void kctp_set_easywake_request(int mode);
u8 kctp_get_easywake_request(void);
void kctp_set_gsmmode_setting(int onoff);
int kctp_get_gsmmode_setting(void);

int kctp_get_blank_state(void);

bool kctp_get_glovemode_valid(void);
u32 kctp_get_fw_type(void);
void kctp_lock_ic_access(void);
void kctp_unlock_ic_access(void);
void kctp_set_fwupgrade_state(int state);
int kctp_get_fwupgrade_state(void);
void kctp_startup_complete(void);
void kctp_startup_init(void);
void kctp_wait_for_startup_complete(void);

int kctp_ctrl_reset(int onoff);
int kctp_drm_setup(struct device *dev);
void kctp_drm_setup_complete(void);
int kctp_pre_init(struct device *dev);
int kctp_init(struct pt_core_data *cd);

int kctp_core_early_suspend(struct device *dev, enum ktp_touch_easywake_req mode);
int kctp_core_suspend(struct device *dev);
int kctp_core_early_resume(struct device *dev);
int kctp_core_resume(struct device *dev);

int kctp_hw_xres(struct pt_core_platform_data *pdata, struct device *dev);
int kctp_hw_init(struct pt_core_platform_data *pdata, int on, struct device *dev);
int kctp_hw_setup_power(struct pt_core_platform_data *pdata, int on, struct device *dev);

extern int ktp_set_glove_mode(int mode);
extern int ktp_set_pocket_mode(int mode);
extern int ktp_set_gsm_touchmode_enabled(int mode);

extern u32 pt_kc_get_fw_ver_image(void);
extern u32 pt_kc_get_fw_revctrl_image(void);
extern u32 pt_kc_get_fw_config_ver_image(void);
extern struct pt_loader_platform_data *pt_kc_get_loader__platform_data(void);


#endif /* __KTP_CTRL_H__ */
