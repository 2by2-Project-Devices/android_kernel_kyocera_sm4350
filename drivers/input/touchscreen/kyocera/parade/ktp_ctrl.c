/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2021 KYOCERA Corporation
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

#include <linux/types.h>
#include <linux/input.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/delay.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_device.h>
#include "pt_regs.h"
#include <linux/kctouch.h>
#include <drm/drm_panel.h>
#include "ktp_ctrl.h"

#define KCTOUCH_STARTUP_TIMEOUT		2000
int kctouch_startup_state = 1;
static int kctouch_ready_flag = 0;

static struct kctp_info *kctp_data = NULL;

struct kctp_info *kctp_get_data(void)
{
	return kctp_data;
}

void kctp_ctrl_esd_check_status_set(int err)
{
	char *envp[] = {"TP_ESD_UEVENT", NULL };

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	pr_err("%s: TP_ESD_UEVENT\n", __func__);
	kobject_uevent_env(&kctp_data->pt_cd->dev->kobj, KOBJ_CHANGE, envp);
}

void kctp_ctl_ts_event_control_set(bool enable)
{
	pr_err("[KCTP]%s event_control=%d", __func__, enable);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	kctp_data->ts_event_control = enable;
}
EXPORT_SYMBOL(kctp_ctl_ts_event_control_set);

bool kctp_ctl_ts_event_control_get(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return kctp_data->ts_event_control;
}
EXPORT_SYMBOL(kctp_ctl_ts_event_control_get);

static bool kctp_get_easywake_valid(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return false;
	}

	if(kctp_data->easywake_valid){
		return true;
	}
	return false;
}

bool kctp_get_glovemode_valid(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return false;
	}

	if(kctp_data->glove_valid){
		return true;
	}
	return false;
}

bool kctp_get_gsmmode_valid(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return false;
	}

	if(kctp_data->gsmmode_valid){
		return true;
	}
	return false;
}
void kctp_set_glovemode_setting(int mode)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	if(!kctp_get_glovemode_valid())
		return;

	kctp_lock_ic_access();

	atomic_set(&kctp_data->glove_mode, mode);
	ktp_set_glove_mode(mode);

	kctp_unlock_ic_access();
}
EXPORT_SYMBOL(kctp_set_glovemode_setting);

u8 kctp_get_glovemode_setting(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return (u8)atomic_read(&kctp_data->glove_mode);
}
EXPORT_SYMBOL(kctp_get_glovemode_setting);

void kctp_set_glove_touchmode_setting(int mode)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	atomic_set(&kctp_data->glove_touch_mode, mode);
}

u8 kctp_get_glove_touchmode_setting(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return (u8)atomic_read(&kctp_data->glove_touch_mode);
}

void kctp_set_pocketmode_setting(int mode)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	if(!kctp_get_glovemode_valid())
		return;

	atomic_set(&kctp_data->pocket_mode, mode);
	ktp_set_pocket_mode(mode);
}
EXPORT_SYMBOL(kctp_set_pocketmode_setting);

u8 kctp_get_pocketmode_setting(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return (u8)atomic_read(&kctp_data->pocket_mode);
}
EXPORT_SYMBOL(kctp_get_pocketmode_setting);

void kctp_set_gsmmode_setting(int onoff)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	if(!kctp_get_gsmmode_valid()){
		pr_err("%s: Not Valid.\n", __func__);
		return;
	}

	if(onoff == kctp_get_gsmmode_setting()){
		pr_err("%s: already setting.\n", __func__);
		return;
	}

	atomic_set(&kctp_data->gsm_touch_mode, onoff);
	ktp_set_gsm_touchmode_enabled(onoff);
}
EXPORT_SYMBOL(kctp_set_gsmmode_setting);

int kctp_get_gsmmode_setting(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return -1;
	}

	if(!kctp_get_gsmmode_valid()){
		pr_err("%s: Not Valid.\n", __func__);
		return -1;
	}

	return atomic_read(&kctp_data->gsm_touch_mode);
}
EXPORT_SYMBOL(kctp_get_gsmmode_setting);

void kctp_set_easywake_request(int mode)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	mutex_lock(&kctp_data->data_lock);
	kctp_data->easywake_req = (u8)mode;
	mutex_unlock(&kctp_data->data_lock);
}
EXPORT_SYMBOL(kctp_set_easywake_request);

u8 kctp_get_easywake_request(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	if(!kctp_get_easywake_valid()){
		pr_err("%s: Not support easywake\n", __func__);
		return 0;
	}

	return kctp_data->easywake_req;
}
EXPORT_SYMBOL(kctp_get_easywake_request);

u32 kctp_get_fw_type(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return kctp_data->fw_type;
}
EXPORT_SYMBOL(kctp_get_fw_type);

void kctp_lock_ic_access(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	mutex_lock(&kctp_data->ic_access_lock);
}
EXPORT_SYMBOL(kctp_lock_ic_access);

void kctp_unlock_ic_access(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	mutex_unlock(&kctp_data->ic_access_lock);
}
EXPORT_SYMBOL(kctp_unlock_ic_access);

static void kctp_resume_work_function(struct work_struct *work)
{
	int rc;

	pr_err("[KCTP]%s\n", __func__);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	rc = kctp_core_resume(kctp_data->pt_cd->dev);
	if (rc < 0) {
		pr_info("[KCTP]%s Fail queued resume_work rc=%d\n", __func__, rc);
	}
}

int kctp_get_blank_state(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return kctp_data->blank_state;
}

int kctp_ctrl_pinctrl_init(void)
{
	int retval = 0;
	struct pt_core_data *cd;

	pr_err("[KCTP]%s\n", __func__);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	cd = kctp_data->pt_cd;

	kctp_data->ts_pinctrl = devm_pinctrl_get(cd->dev);
	if (IS_ERR_OR_NULL(kctp_data->ts_pinctrl)) {
		pt_debug(cd->dev, DL_ERROR, "%s: Target does not use pinctrl\n", __func__);
		retval = PTR_ERR(kctp_data->ts_pinctrl);
		kctp_data->ts_pinctrl = NULL;
		return retval;
	}

	kctp_data->gpio_state_active
		= pinctrl_lookup_state(kctp_data->ts_pinctrl, "pmx_ts_active");
	if (IS_ERR_OR_NULL(kctp_data->gpio_state_active)) {
		pt_debug(cd->dev, DL_ERROR, "%s: Can not get ts default pinstate\n", __func__);
		retval = PTR_ERR(kctp_data->gpio_state_active);
		kctp_data->ts_pinctrl = NULL;
		return retval;
	}

	kctp_data->gpio_state_suspend
		= pinctrl_lookup_state(kctp_data->ts_pinctrl, "pmx_ts_sleep");
	if (IS_ERR_OR_NULL(kctp_data->gpio_state_suspend)) {
		pt_debug(cd->dev, DL_ERROR, "%s: Can not get ts sleep pinstate\n", __func__);
		retval = PTR_ERR(kctp_data->gpio_state_suspend);
		kctp_data->ts_pinctrl = NULL;
		return retval;
	}

	return 0;
}

int kctp_ctrl_pinctrl_select(bool onoff)
{
	struct pinctrl_state *pins_state;
	int ret;

	pr_err("[KCTP]%s onoff=%d\n", __func__, onoff);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	pins_state = onoff ? kctp_data->gpio_state_active
					: kctp_data->gpio_state_suspend;
	if (!IS_ERR_OR_NULL(pins_state)) {
		ret = pinctrl_select_state(kctp_data->ts_pinctrl, pins_state);
		if (ret) {
			pr_err("[KCTP]%s can not set %s pins\n", onoff ? "pmx_ts_active" : "pmx_ts_sleep");
			return ret;
		}

	} else {
		pr_err("[KCTP]%s not a valid '%s' pinstate\n", onoff ? "pmx_ts_active" : "pmx_ts_sleep");
	}

	usleep_range(1000, 2000);

	return 0;
}

int kctp_ctrl_reset(int onoff)
{
	int rst_gpio = 0;
	int rc = 0;

	pr_err("[KCTP]%s on=%d", __func__, onoff);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return -1;
	}

	rst_gpio = kctp_data->rst_gpio;
	if (!rst_gpio) { 
		pr_err("[KCTP]%s gpio error\n", __func__);
		return -1;
	}

	rc = gpio_request(rst_gpio, NULL);
	if (rc < 0) {
		pr_err("[KCTP]%s gpio request error\n", __func__);
		return -1;
	}

	if (onoff) {
		gpio_set_value(rst_gpio, 0);
		mdelay(10);
		gpio_set_value(rst_gpio, 1);
		mdelay(5);
	} else {
		gpio_set_value(rst_gpio, 0);
	}

	gpio_free(rst_gpio);

	return rc;
}
EXPORT_SYMBOL(kctp_ctrl_reset);

void kctp_set_fwupgrade_state(int state)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	kctp_data->fwupgrade_state = state;
}
EXPORT_SYMBOL(kctp_set_fwupgrade_state);

int kctp_get_fwupgrade_state(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	return kctp_data->fwupgrade_state;
}

void kctp_startup_complete(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	kctp_data->startup_state = 1;
}

void kctp_startup_init(void)
{
	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	kctp_data->startup_state = 0;
}
EXPORT_SYMBOL(kctp_startup_init);

void kctp_wait_for_startup_complete(void)
{
	int i;

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	if (!kctp_data->startup_state) {
		for (i=0;i<KCTOUCH_STARTUP_TIMEOUT;i++) {
			if (kctp_data->startup_state) {
				pr_notice("[KCTP]%s: startup complete count=%d\n", __func__, i);
				break;
			}
			msleep(10);
		}

		if(i>=KCTOUCH_STARTUP_TIMEOUT) {
			pr_notice("[KCTP]%s: startup complete timeout\n", __func__);
		}
	}
}

static int kctp_drm_notifier_callback(struct notifier_block *self,
		unsigned long event, void *data)
{
	struct pt_core_data *cd;
	struct drm_panel_notifier *evdata = data;
	int *blank;

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	cd = kctp_data->pt_cd;

	if (!evdata)
		goto exit;

	if (!(event == DRM_PANEL_EARLY_EVENT_BLANK ||
		event == DRM_PANEL_EVENT_BLANK)) {
			pr_err("event(%lu) do not need process\n", event);
		goto exit;
	}

	kctp_wait_for_startup_complete();

	blank = evdata->data;
	
	pr_err("FB event:%lu,blank:%d\n", event, *blank);
	switch (*blank) {
		case DRM_PANEL_BLANK_UNBLANK:
			pt_debug(cd->dev, DL_ERROR, "%s: UNBLANK!\n", __func__);
			kctp_data->blank_state = REQ_UNBLANK;

			if (event == DRM_PANEL_EARLY_EVENT_BLANK) {
//				pr_err("resume: event = %lu, DRM_PANEL_EARLY_EVENT_BLANK\n", event);
				kctp_core_early_resume(cd->dev);
			} else if (event == DRM_PANEL_EVENT_BLANK) {
//				pr_err("resume: event = %lu, DRM_PANEL_EVENT_BLANK\n", event);
				schedule_work(&kctp_data->resume_work);
			}

			break;
			
		case DRM_PANEL_BLANK_POWERDOWN:
			pt_debug(cd->dev, DL_ERROR, "%s: POWERDOWN!\n", __func__);

			flush_work(&kctp_data->resume_work);
			flush_work(&cd->enum_work);

			kctp_data->blank_state = REQ_POWERDOWN;

			if (event == DRM_PANEL_EARLY_EVENT_BLANK) {
//				pr_err("suspend: event = %lu, DRM_PANEL_EARLY_EVENT_BLANK\n", event);
				if(kctp_get_easywake_request()) {
					kctp_core_early_suspend(cd->dev, KTP_TOUCH_EASYWAKE_REQ_ON);
				}else{
					kctp_core_early_suspend(cd->dev, KTP_TOUCH_EASYWAKE_REQ_OFF);
				}
			} else if (event == DRM_PANEL_EVENT_BLANK) {
//				pr_err("suspend: event = %lu, DRM_PANEL_EVENT_BLANK\n", event);
				kctp_core_suspend(cd->dev);
				if (!kctouch_ready_flag) {
					kctouch_ready_flag = 1;
				}
			}

			break;

		default:
			pr_err("FB BLANK(%d) do not need process\n", *blank);
			break;
	}

exit:
	return 0;
}

static void kctp_setup_fb_notifier(void)
{
	int rc = 0;

	pr_err("[KCTP]%s\n", __func__);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return;
	}

	if (!kctp_data) {
		pr_err("[KCTP]%s data error\n", __func__);
	}

	if (kctp_data->active_panel) {
		kctp_data->drm_notifier.notifier_call = kctp_drm_notifier_callback;
		rc = drm_panel_notifier_register(kctp_data->active_panel, &kctp_data->drm_notifier);
		if (rc < 0) {
			pr_err("[KCTP]%s Unable to register drm_notifier: %d\n", __func__, rc);
		}
	}
	else{
		pr_err("[KCTP]%s DRM active panel is not vaild: %d\n", __func__, rc);
	}
}

int kctp_drm_setup(struct device *dev)
{
	int i;
	int count;
	struct device_node *node;
	struct drm_panel *panel;

	pr_err("[KCTP]%s +\n", __func__);

	count = of_count_phandle_with_args(dev->of_node, "panel", NULL);
	for (i = 0; i < count; i++) {
		node = of_parse_phandle(dev->of_node, "panel", i);
		panel = of_drm_find_panel(node);
		of_node_put(node);
		if (!IS_ERR(panel)) {
			kctp_data->active_panel = panel;
			pr_err("[KCTP]%s: Got active panel\n", __func__);
		}else{
			pr_err("[KCTP]%s Fail active panel!\n", __func__);
			return -1;
		}
	}

	kctp_setup_fb_notifier();

	pr_err("[KCTP]%s -\n", __func__);
	return 0;
}
EXPORT_SYMBOL(kctp_drm_setup);

static void kctp_setup_drm_function(struct work_struct *work)
{
	int rc;
	int i;
	struct kctp_info *kctp_data = kctp_get_data();

	pr_err("[KCTP]%s\n", __func__);

	for(i=0; i<DRM_PANEL_SETUP_RETRY_COUNT; i++){
		rc = kctp_drm_setup(kctp_data->client_dev);
		if (!rc) {
			pr_err("[KCTP]%s: Found Active panel\n", __func__);
			break;
		}
		pr_err("[KCTP]%s: count=%d\n", __func__, i);
		msleep(100);
	}
	pr_err("[KCTP]%s -\n", __func__);
}
void kctp_drm_setup_complete(void)
{
	struct kctp_info *kctp_data = kctp_get_data();

	pr_err("[KCTP]%s\n", __func__);
	flush_work(&kctp_data->setup_drm_work);
	pr_err("[KCTP]%s -\n", __func__);
}
EXPORT_SYMBOL(kctp_drm_setup_complete);

int kctp_pre_init(struct device *dev)
{
	int rc = 0;
	u32 value;

	pr_err("[KCTP]%s +\n", __func__);

	kctp_data = kzalloc(sizeof(struct kctp_info), GFP_KERNEL);
	if (!kctp_data) {
		pr_err("[KCTP]%s mem error\n", __func__);
		return -1;
	}
	memset(kctp_data, 0, sizeof(struct kctp_info));

	kctp_data->client_dev = dev;

	rc = of_property_read_u32(dev->of_node, "kc,glove_valid", &value);
	if(!rc){
		kctp_data->glove_valid = value;
	}else{
		pr_err("[KCTP]%s glove_valid error\n", __func__);
		kctp_data->glove_valid = 0;
	}

	rc = of_property_read_u32(dev->of_node, "kc,easywake_valid", &value);
	if(!rc){
		kctp_data->easywake_valid = value;
	}else{
		pr_err("[KCTP]%s easywake_valid error\n", __func__);
		kctp_data->easywake_valid = 0;
	}

	rc = of_property_read_u32(dev->of_node, "kc,gsmmode_valid", &value);
	if(!rc){
		kctp_data->gsmmode_valid = value;
	}else{
		pr_err("[KCTP]%s gsmmode_valid error\n", __func__);
		kctp_data->gsmmode_valid = 0;
	}

	rc = of_property_read_u32(dev->of_node, "kc,fw_type", &value);
	if(!rc){
		kctp_data->fw_type = value;
	}else{
		pr_err("[KCTP]%s fw_type error\n", __func__);
		kctp_data->fw_type = 0;
	}
	pr_info("%s: glove_valid:%d easywake_valid:%d FW_type:0x%02x GSMmode_valid:%d\n", __func__,
		kctp_data->glove_valid, kctp_data->easywake_valid, kctp_data->fw_type, kctp_data->gsmmode_valid);

	kctp_startup_complete();
	kctp_set_fwupgrade_state(0);

	return 0;
}
EXPORT_SYMBOL(kctp_pre_init);

int kctp_init(struct pt_core_data *cd)
{
	pr_err("[KCTP]%s\n", __func__);

	if (!kctp_data) {
		pr_err("[KCTP]%s kctp_data NULL", __func__);
		return 0;
	}

	kctp_data->pt_cd = cd;
	INIT_WORK(&kctp_data->resume_work, kctp_resume_work_function);
	INIT_WORK(&kctp_data->setup_drm_work, kctp_setup_drm_function);
	
	schedule_work(&kctp_data->setup_drm_work);

	mutex_init(&kctp_data->ic_access_lock);
	mutex_init(&kctp_data->data_lock);

	kctp_data->rst_gpio = cd->cpdata->rst_gpio;

	atomic_set(&kctp_data->glove_mode, KTP_GLOVE_OFF);
	atomic_set(&kctp_data->glove_touch_mode, KTP_TME_NULL);
	atomic_set(&kctp_data->pocket_mode, KTP_POCKET_OFF);
	atomic_set(&kctp_data->gsm_touch_mode, KTP_GSMMODE_OFF);
	kctp_data->easywake_req = KTP_TOUCH_EASYWAKE_REQ_OFF;
	kctp_data->power_state = KTP_POWER_STATE_INIT;

	return 0;
}
EXPORT_SYMBOL(kctp_init);
