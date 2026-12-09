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

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/delay.h>
#include <linux/platform_device.h>
#include <linux/init.h>
//#include <linux/input.h>
//#include <linux/irq.h>
//#include <linux/interrupt.h>
#include <linux/jiffies.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/gpio.h>
//#include <linux/input/matrix_keypad.h>
//#include <linux/slab.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>
#include "../dsi/dsi_parser.h"
#include "kdisp_drv.h"
#include "kdisp_debug.h"
//#include "kdisp_if.h"

#include <linux/init.h>

static struct kcdisp_info kcdisp_data;
static int kdisp_tx_cmd_set(struct dsi_panel_cmd_set *cmd , const char* data , u32 length);

uint32_t kdisp_debug = KDISP_DEBUG_NONE;
EXPORT_SYMBOL(kdisp_debug);

uint32_t kdisp_get_debug(int flag)
{
	return (kdisp_debug & flag);
}
EXPORT_SYMBOL(kdisp_get_debug);

struct kcdisp_info *kdisp_drv_get_data(void)
{
	return &kcdisp_data;
}

void kdisp_wait(enum kdisp_wait_id id)
{
	struct kcdisp_info *kctrl_data;
	int wait_ms = 0;

	KCDISP_LOG_SEQ("[KCDISP] %s: id=%d\n", __func__, id);

	kctrl_data = kdisp_drv_get_data();
	switch (id) {
		case KDISP_WAIT_CONTCLK_POST_WAIT:
			wait_ms = kctrl_data->contclk_post_wait;
			break;
		default:
			pr_err("%s: invalid id=%d\n", __func__, id);
			break;
	}

	if (wait_ms) {
		usleep_range((wait_ms*1000), (wait_ms*1000)+10);
	}
}

void kdisp_set_panel_state(int onoff)
{
	struct kcdisp_info *kcdisp_data;

	kcdisp_data = kdisp_drv_get_data();
	kcdisp_data->panel_state = onoff;
	
	pr_err("[disp]%s panel_state = %d\n",__func__,kcdisp_data->panel_state);
}

int kdisp_get_panel_state(void)
{
	struct kcdisp_info *kcdisp_data;

	kcdisp_data = kdisp_drv_get_data();
	
	pr_err("[disp]%s panel_state = %d\n",__func__,kcdisp_data->panel_state);
	
	return kcdisp_data->panel_state;
}


#define CLASS_NAME "kcdisp"
#define DRIVER_NAME "kcdisp"
static ssize_t kcdisp_test_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", kcdisp->test_mode);
}

static ssize_t kcdisp_test_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct kcdisp_info *kcdisp = dev_get_drvdata(dev);
	int rc = 0;

	rc = kstrtoint(buf, 10, &kcdisp->test_mode);
	if (rc) {
		pr_err("kstrtoint failed. rc=%d\n", rc);
		return rc;
	}

	pr_err("[KCLCM]test_mode=%d\n", buf);

	return count;
}

static ssize_t kcdisp_disp_connect_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	pr_err("[KCLCM]detect_status=%d\n", kcdisp->panel_detect_status);

	return snprintf(buf, PAGE_SIZE, "%d\n",
			kcdisp->panel_detect_status);
}

static ssize_t kcdisp_disp_connect_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
/*
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	int rc = 0;

	rc = kstrtoint(buf, 10, &kcdisp->panel_detect_status);
	if (rc) {
		pr_err("kstrtoint failed. rc=%d\n", rc);
		return rc;
	}

	pr_err("[KCLCM]panel_detect_status=%d\n", buf);
*/
	return count;
}

int kdisp_get_reflesh_flag(void){
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	pr_err("[kcdisp]%s refresh_disable = %d\n",__func__,kcdisp->refresh_disable);
	return kcdisp->refresh_disable;
}



static ssize_t kcdisp_refresh_disable_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	return snprintf(buf, PAGE_SIZE, "%d\n", kcdisp->refresh_disable);
}

#define ESD_PENDING_TIMUOUT 200		/* 2000ms */
static ssize_t kcdisp_refresh_disable_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	int rc = 0;
	int retry = ESD_PENDING_TIMUOUT;

	rc = kstrtoint(buf, 10, &kcdisp->refresh_disable);
	if (rc) {
		pr_err("kstrtoint failed. rc=%d\n", rc);
		return rc;
	}

	/* Waiting for refresh process done. */
	if(kcdisp->refresh_recovery){
		while (retry--) {
			pr_err("%s: state check\n", __func__);
			if (!kcdisp->refresh_recovery){
				break;
			}
			msleep(10);

			pr_err("%s: state check, waiting... %d\n", __func__, ESD_PENDING_TIMUOUT - retry);
		}
	}

	pr_notice("[KCLCM]refresh_disable=%d\n", kcdisp->refresh_disable);

	return count;
}

ssize_t kcdisp_touch_easywake_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	return snprintf(buf, PAGE_SIZE, "%d\n", kcdisp->easywake_req);
}

ssize_t kcdisp_touch_easywake_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t count)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	int rc = 0;

	rc = kstrtoint(buf, 10, &kcdisp->easywake_req);
	if (rc) {
		pr_err("kstrtoint failed. rc=%d\n", rc);
		return rc;
	}

	pr_notice("[KCLCM]easywake mode=%d\n", kcdisp->easywake_req);

	return count;
}

void kdisp_set_refresh_recovery_state(int state)
{
	struct kcdisp_info *kcdisp_data = kdisp_drv_get_data();

	kcdisp_data->refresh_recovery = state;
	
	pr_err("[disp]%s refresh_recovery = %d\n",__func__,kcdisp_data->refresh_recovery);
}
EXPORT_SYMBOL(kdisp_set_refresh_recovery_state);

ssize_t kcdisp_dsi_write_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	return snprintf(buf, PAGE_SIZE, "%d\n", kcdisp->easywake_req);
}

char ascii2hex(const char data)
{
	if(data >= 0x30 && data <= 0x39)
		return data - 0x30;
	else if(data >= 0x41 && data <= 0x46)
		return data - 0x37;
	else if(data >= 0x61 && data <= 0x66)
		return data - 0x57;
	else
		return 0;
}

ssize_t kcdisp_dsi_write_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t count)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	
	char tx_buf[100];
	
	u32 len = 0;
	
	while(len < 100)
	{
		pr_err("[Disp]%s buf[%d] = 0x%x\n",__func__,2*len,buf[2 * len]);
		pr_err("[Disp]%s buf[%d] = 0x%x\n",__func__,2*len+1,buf[2 * len + 1]);
	
		if(buf[2 * len] == 0 || buf[2 * len+1] == 0)
		{
			tx_buf[len] = 0;
			break;
		}
		else
			tx_buf[len] = (ascii2hex(buf[ 2 * len ]) << 4) + ascii2hex(buf[ 2 * len + 1]);
		
		len++;
	}

	kdisp_tx_cmd_set(&kcdisp->dsi_panel->cur_mode->priv_info->cmd_sets[KC_DISP_CMD] , (const char*)tx_buf , len);
	
	kdisp_dsi_panel_tx_cmd_set(kcdisp->dsi_panel,KC_DISP_CMD);

	pr_err("[Disp]%s end",__func__);
	
	return count;
}


ssize_t kcdisp_dsi_read_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	
	int i, j = 0;
	int len = 0, *lenp;
	int group = 0, count = 0;
	struct drm_panel_esd_config *config;
	
	char str1[1000] = "read_value ";
	
	kc_dsi_display_status_reg_read(kcdisp->display);

	if (!kcdisp->dsi_panel)
		return false;

	config = &(kcdisp->dsi_panel->esd_config);

	lenp = config->status_valid_params ?: config->status_cmds_rlen;
	count = config->status_cmd.count;

	for (i = 0; i < count; i++)
		len += lenp[i];

	for (i = 0; i < len; i++)
		j += len;

	for (j = 0; j < config->groups; ++j) {
		for (i = 0; i < len; ++i) {
			sprintf(str1 , "%s0x%x " , str1 ,config->return_buf[i]);
		}

		if (i == len)
			break;
		group += len;
	}

	return 	snprintf(buf, PAGE_SIZE, "%s\n", str1);
}


ssize_t kcdisp_dsi_read_store(struct device *dev,
	struct device_attribute *attr, const char *buf, size_t count)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	
	char tx_buf[100];
	u32 len = 0;
	u32 point = 0;
	
	//reflesh stop
	kcdisp->refresh_disable = 1;
	
	kcdisp->dsi_panel->esd_config.status_cmd.count = 1;
	kcdisp->dsi_panel->esd_config.status_cmds_rlen[0] = (ascii2hex(buf[0]) << 4 )+ ascii2hex(buf[1]);//test
	
	if(kcdisp->dsi_panel->esd_config.status_cmds_rlen[0] > 10)
		kcdisp->dsi_panel->esd_config.status_cmds_rlen[0] = 1;
	
	while(len < 100)
	{
		point = 2 * (len  + 1);
	
		if(buf[point] == 0 || buf[point+1] == 0) 
		{
			tx_buf[len] = 0;
			break;
		}
		else
			tx_buf[len] = (ascii2hex(buf[point]) << 4) + ascii2hex(buf[ point + 1]);
		
		len++;
	}

	kdisp_tx_cmd_set(&kcdisp->dsi_panel->cur_mode->priv_info->cmd_sets[DSI_CMD_SET_PANEL_STATUS] , (const char*)tx_buf , len);
	kdisp_tx_cmd_set(&kcdisp->dsi_panel->esd_config.status_cmd, (const char*)tx_buf , len);
		
	pr_err("[Disp]%s end",__func__);
	
	return count;
}

void kdisp_set_recovery_req(int req){
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	pr_err("[kcdisp]%s recovery_req = %d\n",__func__, req);
	kcdisp->recovery_req = req;
}

int kdisp_get_recovery_req(void){
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	pr_err("[kcdisp]%s recovery_req = %d\n",__func__,kcdisp->recovery_req);
	return kcdisp->recovery_req;
}

static ssize_t kcdisp_recovery_req_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	return snprintf(buf, PAGE_SIZE, "%d\n", kcdisp->recovery_req);
}

static ssize_t kcdisp_recovery_req_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();
	int rc = 0;

	rc = kstrtoint(buf, 10, &kcdisp->recovery_req);
	if (rc) {
		pr_err("kstrtoint failed. rc=%d\n", rc);
		return rc;
	}

	kcdisp->recovery_req = 1;

	pr_notice("[KCLCM]recovery_req=%d\n", kcdisp->recovery_req);

	return count;
}

static ssize_t kcdisp_debug_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", kdisp_debug);
}

static ssize_t kcdisp_debug_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int rc = 0;

	rc = kstrtoint(buf, 10, &kdisp_debug);
	if (rc) {
		pr_err("kstrtoint failed. rc=%d\n", rc);
		return rc;
	}

	pr_notice("[KCLCM]kdisp_debug=%d\n", kdisp_debug);

	KCDISP_LOG_SEQ("[TEST][KCLCM]kdisp_debug=%d", kdisp_debug);

	return count;
}

static DEVICE_ATTR(test_mode, S_IRUGO | S_IWUSR,
	kcdisp_test_mode_show, kcdisp_test_mode_store);
static DEVICE_ATTR(sre_mode, S_IRUGO | S_IWUSR,
	kdisp_sre_mode_show, kdisp_sre_mode_store);
static DEVICE_ATTR(disp_connect, S_IRUGO | S_IWUSR,
	kcdisp_disp_connect_show, kcdisp_disp_connect_store);
static DEVICE_ATTR(refresh_disable, S_IRUGO | S_IWUSR,
	kcdisp_refresh_disable_show, kcdisp_refresh_disable_store);
static DEVICE_ATTR(easywake_mode, S_IRUGO | S_IWUSR,
	kcdisp_touch_easywake_show, kcdisp_touch_easywake_store);
static DEVICE_ATTR(dsi_write, S_IRUGO | S_IWUSR,
	kcdisp_dsi_write_show, kcdisp_dsi_write_store);
static DEVICE_ATTR(dsi_read, S_IRUGO | S_IWUSR,
	kcdisp_dsi_read_show, kcdisp_dsi_read_store);
static DEVICE_ATTR(recovery_req, S_IRUGO | S_IWUSR,
	kcdisp_recovery_req_show, kcdisp_recovery_req_store);
static DEVICE_ATTR(debug, S_IRUGO | S_IWUSR,
	kcdisp_debug_mode_show, kcdisp_debug_store);

static struct attribute *kcdisp_attrs[] = {
	&dev_attr_test_mode.attr,
	&dev_attr_sre_mode.attr,
	&dev_attr_disp_connect.attr,
	&dev_attr_refresh_disable.attr,
	&dev_attr_easywake_mode.attr,
	&dev_attr_dsi_write.attr,
	&dev_attr_dsi_read.attr,
	&dev_attr_recovery_req.attr,
	&dev_attr_debug.attr,
	NULL,
};

static struct attribute_group kcdisp_attr_group = {
	.attrs = kcdisp_attrs,
};



const struct file_operations kcdisp_fops = {
	.owner = THIS_MODULE,
};

static int kc_lcm_init_sysfs(struct kcdisp_info *kcdisp)
{
	int ret = 0;

	ret = alloc_chrdev_region(&kcdisp->dev_num, 0, 1, DRIVER_NAME);
	if (ret  < 0) {
		pr_err("alloc_chrdev_region failed ret = %d\n", ret);
		goto done;
	}

	kcdisp->class = class_create(THIS_MODULE, CLASS_NAME);
	if (IS_ERR(kcdisp->class)) {
		pr_err("%s class_create error!\n",__func__);
		goto done;
	}

	kcdisp->device = device_create(kcdisp->class, NULL,
		kcdisp->dev_num, NULL, DRIVER_NAME);
	if (IS_ERR(kcdisp->device)) {
		ret = PTR_ERR(kcdisp->device);
		pr_err("device_create failed %d\n", ret);
		goto done;
	}

	dev_set_drvdata(kcdisp->device, kcdisp);

	cdev_init(&kcdisp->cdev, &kcdisp_fops);
	ret = cdev_add(&kcdisp->cdev,
			MKDEV(MAJOR(kcdisp->dev_num), 0), 1);
	if (ret < 0) {
		pr_err("cdev_add failed %d\n", ret);
		goto done;
	}

	ret = sysfs_create_group(&kcdisp->device->kobj,
			&kcdisp_attr_group);
	if (ret)
		pr_err("unable to register rotator sysfs nodes\n");

done:
	return ret;
}

static int kdisp_panel_flag = PANEL_FOUND;

void kc_panel_set(const char* name){
	pr_err("[kdisp]%s name = %s\n",__func__,name);
	if((strstr(name,"kc_sim_display") != NULL) || (strcmp(name,"") == 0)){
		kdisp_panel_flag = PANEL_NOT_FOUND;
		pr_err("[kdisp]%s panel not found\n",__func__);
	}
	else{
		pr_err("[kdisp]%s panel found\n",__func__);
	}
}

int kdisp_get_panel_flag(void){
	pr_err("[disp]%s flag = %d\n",__func__,kdisp_panel_flag);
	return kdisp_panel_flag;
}

int kdisp_get_easywake_req(void)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	pr_err("[disp]%s easywake request = %d\n",__func__, kcdisp->easywake_req);

	return (int)kcdisp->easywake_req;
}

int kdisp_get_easywake_state(void)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	pr_err("[disp]%s easywake state = %d\n",__func__, kcdisp->easywake_state);

	return (int)kcdisp->easywake_state;
}

void kdisp_set_easywake_state(enum kdisp_easywake_state state)
{
	struct kcdisp_info *kcdisp = kdisp_drv_get_data();

	kcdisp->easywake_state = (u32)state;
	pr_err("[disp]%s easywake state = %d\n",__func__, kcdisp->easywake_state);

	return;
}

static int kdisp_tx_cmd_set(struct dsi_panel_cmd_set *cmd , const char* data , u32 length)
{
	int rc = 0;

	u32 packet_count = 0;

	print_hex_dump_debug("", DUMP_PREFIX_NONE,
		       8, 1, data, length, false);

	rc = dsi_panel_get_cmd_pkt_count(data, length, &packet_count);
	if (rc) {
		DSI_ERR("commands failed, rc=%d\n", rc);
		goto error;
	}
	rc = dsi_panel_alloc_cmd_packets(cmd, packet_count);
	if (rc) {
		DSI_ERR("failed to allocate cmd packets, rc=%d\n", rc);
		goto error;
	}

	rc = dsi_panel_create_cmd_packets(data, length, packet_count,
					  cmd->cmds);
	if (rc) {
		DSI_ERR("failed to create cmd packets, rc=%d\n", rc);
		goto error_free_mem;
	}

	cmd->state = DSI_CMD_SET_STATE_LP;

	return rc;
error_free_mem:
	kfree(cmd->cmds);
	cmd->cmds = NULL;
error:
	return rc;

}

bool kdisp_lpwg_force_pwr_onoff_enable(void)
{
	struct kcdisp_info *kcdisp_data;

	kcdisp_data = kdisp_drv_get_data();

	pr_err("[KCDISP] %s: lpwg_force_pwr_offon_en=%d\n", __func__, kcdisp_data->lpwg_force_pwr_offon_en);

	if (!kcdisp_data->lpwg_force_pwr_offon_en) {
		return false;
	}else{
		return true;
	}
}

bool kdisp_lpwg_lcd_reset_enable(void)
{
	struct kcdisp_info *kcdisp_data;

	kcdisp_data = kdisp_drv_get_data();

	if (!kcdisp_data->lpwg_lcd_reset_en) {
		return false;
	}else{
		return true;
	}
}

int kdisp_drv_init(void)
{
	struct kcdisp_info *kctrl_data;
	struct dsi_panel *panel;
	struct dsi_parser_utils *utils;
	int rc;

	kctrl_data = kdisp_drv_get_data();

	panel = kctrl_data->dsi_panel;
	utils = &panel->utils;

	kctrl_data->contclk_post_wait = 0;
	rc = utils->read_u32(utils->data,
						"kc,wait-contclk-post-wait", &kctrl_data->contclk_post_wait);
	if (rc) {
		pr_notice("%s: not use contclk_post_wait\n", __func__);
		kctrl_data->contclk_post_wait = 0;
	}

	kctrl_data->lpwg_force_pwr_offon_en = utils->read_bool(utils->data,
						"kc,lpwg-force-pwr-offon-en");

	kctrl_data->lpwg_lcd_reset_en = utils->read_bool(utils->data,
						"kc,lpwg-lcd-reset-en");

	pr_notice("%s: contclk_post_wait=%u lpwg_force_pwr_offon_en=%u lpwg_lcd_reset_en=%u\n", __func__,
			kctrl_data->contclk_post_wait, kctrl_data->lpwg_force_pwr_offon_en, kctrl_data->lpwg_lcd_reset_en);

	return 0;
}

//static int kc_lcm_platform_probe(struct platform_device *pdev)
int kc_lcm_platform_probe(struct dsi_panel *panel)
{
	struct kcdisp_info *kcdisp;

	pr_err("[KCDISP]%s: +\n", __func__);

	kcdisp = &kcdisp_data;

	kc_panel_set(panel->name);

	kcdisp->test_mode           = 0;
	kcdisp->sre_mode            = 0;
	kcdisp->refresh_disable     = KDISP_REFRESH_ENABLE;
	kcdisp->panel_detect_status = kdisp_panel_flag;
//	kcdisp->panel_detection_1st = 0;
	kcdisp->easywake_req       = 0;
	kcdisp->recovery_req       = 0;
	kcdisp->easywake_state     = 0;
	kcdisp->refresh_recovery     = 0;
	kcdisp->pmic_en              = 0;

	kcdisp_data.dsi_panel = panel;

	kdisp_drv_init();

	kc_lcm_init_sysfs(kcdisp);
	
	kdisp_sre_init();
	
	kdisp_pwr_pinctrl_init();

	pr_err("[KCDISP]%s: -\n", __func__);

	return 0;
}


int kc_lcm_platform_probe2(struct dsi_display *display)
{
	struct kcdisp_info *kcdisp;

	pr_err("[KCDISP]%s: +\n", __func__);

	kcdisp = &kcdisp_data;

	kcdisp_data.display = display;

	kdisp_pwr_forceoff_for_nopanel();

	pr_err("[KCDISP]%s: -\n", __func__);

	return 0;
}



