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
#include <linux/i2c.h>
#include <linux/gpio.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_device.h>
#include <linux/of_platform.h>
#include <linux/workqueue.h>
#include <drm/drm_panel.h>
#include "kdisp_pmic_drv.h"

#define DRM_PANEL_SETUP_RETRY_COUNT		100
#define DRM_PANEL_CALLBACK_PRIORITY		1
#define KDISP_PMIC_DRM_SETUP_WORK_RETRY_TIMER		100

#define	DYNAMIC_FREQ_IC_REG_ADDR					0x03
#define	DYNAMIC_FREQ_IC_REG_VAL_1MHZ				0x8D
#define	DYNAMIC_FREQ_IC_REG_VAL_500KHZ				0x0D

#define	DYNAMIC_FREQ_MONITOR_IC_REG_ADDR_LSB		0x12
#define	DYNAMIC_FREQ_MONITOR_IC_REG_ADDR_MSB		0x13
#define DYNAMIC_FREQ_MONITOR_TIMER					5000
#define	DYNAMIC_FREQ_MONITOR_THRESH_TOP_DEFAULT		0x1E6
#define	DYNAMIC_FREQ_MONITOR_THRESH_BOTTOM_DEFAULT	0x19B
#define DYNAMIC_FREQ_MODE_500KHz					0
#define DYNAMIC_FREQ_MODE_1MHz						1

#define FB_ON		1
#define FB_OFF		0

#define I2C_RETRIES_NUM			5
#define I2C_WRITE_MSG_NUM		1
#define I2C_READ_MSG_NUM		2
#define WRITE_BUF_LEN			2

static uint8_t test_reg_dump_addr = 0;
static uint8_t test_reg_dump_size = 0;

static uint32_t kdisp_pmic_debug = 0;

#define KDISP_PMIC_LOG(fmt, ...)							\
	do {													\
		if (kdisp_pmic_debug)					\
			pr_err(fmt, ##__VA_ARGS__);					\
	} while (0)

int kdisp_pmic_set_hwen(struct kdisp_pmic_info *pmic_info, int value)
{
	int ret = 0;

	if (!gpio_is_valid(pmic_info->hwen_gpio)) {
		pr_err("[KCDISP] %s: hwen_gpio not specified\n",__func__ );
		return -ENODEV;
	} 

	ret = gpio_request(pmic_info->hwen_gpio, "kdisp_pmic_hwen");
	if (ret) {
		pr_err("[KCDISP] %s: hwen_gpio gpio failed, rc=%d\n", __func__, ret);
		return ret;
	}

	KDISP_PMIC_LOG("[KCDISP] %s value=%d", __func__, value);
//	pr_err("[KCDISP] %s value=%d", __func__, value);

	if (value) {
		gpio_set_value(pmic_info->hwen_gpio, 0);
		usleep_range(1000, 1100);
		gpio_set_value(pmic_info->hwen_gpio, 1);
		usleep_range(1000, 1100);
	} else {
		gpio_set_value(pmic_info->hwen_gpio, 0);
	}

	gpio_free(pmic_info->hwen_gpio);

	return 0;
}

static int kdisp_pmic_i2c_read(struct i2c_client *i2c_client, uint8_t uc_reg, uint8_t *read_buf)
{
	int ret = 0;
	int retry = 0;
	struct i2c_msg i2cMsg;
	u8 ucwritebuf[WRITE_BUF_LEN];

	if (i2c_client == NULL) {
		pr_err("[KCDISP] %s: fail i2c_client\n");
		return -ENODEV;
	}

	ucwritebuf[0] = uc_reg;
	i2cMsg.addr  = i2c_client->addr;
	i2cMsg.flags = 0;
	i2cMsg.len   =  1;
	i2cMsg.buf   =  &ucwritebuf[0];

	do {
		KDISP_PMIC_LOG("[KCDISP] %s: i2c write reg=0x%02x retry=%d\n", __func__, uc_reg, retry);
		ret = i2c_transfer(i2c_client->adapter, &i2cMsg, I2C_WRITE_MSG_NUM);
	} while ((ret != I2C_WRITE_MSG_NUM) && (++retry < I2C_RETRIES_NUM));

	i2c_transfer_buffer_flags(i2c_client, read_buf, 1, I2C_M_RD);

	KDISP_PMIC_LOG("[KCDISP] %s: i2c read reg=0x%02x,value=0x%02x\n", __func__, uc_reg, *read_buf);
	return ret;
}

static int kdisp_pmic_i2c_write(struct i2c_client *i2c_client, uint8_t uc_reg, uint8_t uc_val)
{
	int ret = 0;
	int retry = 0;
	struct i2c_msg i2cMsg;
	u8 ucwritebuf[WRITE_BUF_LEN];

	if (i2c_client == NULL) {
		pr_err("[KCDISP] %s: fail i2c_client\n");
		return -ENODEV;
	}

	ucwritebuf[0] = uc_reg;
	ucwritebuf[1] = uc_val;
	i2cMsg.addr  = i2c_client->addr;
	i2cMsg.flags = 0;
	i2cMsg.len   =  sizeof(ucwritebuf);
	i2cMsg.buf   =  &ucwritebuf[0];

	do {
		KDISP_PMIC_LOG("[KCDISP] %s: i2c write reg=0x%02x,value=0x%02x retry=%d\n", __func__, uc_reg, uc_val, retry);
		ret = i2c_transfer(i2c_client->adapter, &i2cMsg, I2C_WRITE_MSG_NUM);
	} while ((ret != I2C_WRITE_MSG_NUM) && (++retry < I2C_RETRIES_NUM));

	return ret;
}

static void kdisp_pmic_start_dynamic_freq_monitor(struct kdisp_pmic_info *pmic_info)
{
	KDISP_PMIC_LOG("[KCDISP] %s\n", __func__);

	schedule_delayed_work(&pmic_info->dynamic_freq_monitor_work,
		msecs_to_jiffies(DYNAMIC_FREQ_MONITOR_TIMER));
}

static void kdisp_pmic_stop_dynamic_freq_monitor(struct kdisp_pmic_info *pmic_info)
{
	KDISP_PMIC_LOG("[KCDISP] %s\n", __func__);

	cancel_delayed_work_sync(&pmic_info->dynamic_freq_monitor_work);
}

static void kdisp_pmic_dynamic_freq_monitor_work(struct work_struct *work)
{
	struct kdisp_pmic_info *pmic_info;
	struct delayed_work *dw = to_delayed_work(work);
	uint16_t read_buff = 0;
	uint8_t read_buff_msb = 0;
	uint8_t read_buff_lsb = 0;

	KDISP_PMIC_LOG("[KCDISP] %s\n", __func__);

	pmic_info = container_of(dw, struct kdisp_pmic_info, dynamic_freq_monitor_work);

	if (!pmic_info->dynamic_freq_en) {
		return;
	}

	mutex_lock(&pmic_info->access_lock);

	if (!pmic_info->dynamic_freq_allow) {
		pr_notice("[KCTP]%s: Skip because it's not allowed \n", __func__);
		mutex_unlock(&pmic_info->access_lock);
		return;
	}

	kdisp_pmic_i2c_read(pmic_info->i2c_client, DYNAMIC_FREQ_MONITOR_IC_REG_ADDR_LSB, &read_buff_lsb);
	kdisp_pmic_i2c_read(pmic_info->i2c_client, DYNAMIC_FREQ_MONITOR_IC_REG_ADDR_MSB, &read_buff_msb);
	read_buff = (read_buff_lsb|((read_buff_msb&0x07)<<8));

	KDISP_PMIC_LOG("[KCDISP] %s: read_buff_msb=%x read_buff_lsb=%x read_buff=%x\n",
			__func__, read_buff_msb, read_buff_lsb, read_buff);

	if (read_buff >= pmic_info->dynamic_freq_thresh_top) {
		if (pmic_info->dynamic_freq_mode != DYNAMIC_FREQ_MODE_1MHz) {
			pr_notice("[KCTP]%s: change freq 1MHZ\n", __func__);
			kdisp_pmic_i2c_write(pmic_info->i2c_client, DYNAMIC_FREQ_IC_REG_ADDR, pmic_info->dynamic_freq_hi);
			pmic_info->dynamic_freq_mode = DYNAMIC_FREQ_MODE_1MHz;
		}
	} else if (read_buff <= pmic_info->dynamic_freq_thresh_bottom) {
		if (pmic_info->dynamic_freq_mode != DYNAMIC_FREQ_MODE_500KHz) {
			pr_notice("[KCTP]%s: change freq 500KHZ\n", __func__);
			kdisp_pmic_i2c_write(pmic_info->i2c_client, DYNAMIC_FREQ_IC_REG_ADDR, pmic_info->dynamic_freq_lo);
			pmic_info->dynamic_freq_mode = DYNAMIC_FREQ_MODE_500KHz;
		}
	}

	mutex_unlock(&pmic_info->access_lock);

	kdisp_pmic_start_dynamic_freq_monitor(pmic_info);
}

static void kdisp_pmic_seq_exec(struct kdisp_pmic_info *pmic_info, struct kdisp_pmic_cmds *seq_cmds, int seq_cmds_len)
{
	int i;

	for (i=0; i<seq_cmds_len; i++) {
		KDISP_PMIC_LOG("[KCDISP]%s: addr=%x value=%x\n", __func__, seq_cmds->addr, seq_cmds->value);
		kdisp_pmic_i2c_write(pmic_info->i2c_client, seq_cmds->addr, seq_cmds->value);
		seq_cmds++;
	}
}

static int kdisp_pmic_vsp_onoff_check(struct kdisp_pmic_info *pmic_info)
{
	int value = 0;

	value = gpio_request(pmic_info->pmic_vsp_gpio, NULL);
	if (value) {
		KDISP_PMIC_LOG("[KCDISP]%s: Failed to request pmic_vsp_gpio\n", __func__);
	}else{
		value = gpio_get_value(pmic_info->pmic_vsp_gpio);
		KDISP_PMIC_LOG("[KCDISP]%s: value=%d", __func__, value);
	}
	gpio_free(pmic_info->pmic_vsp_gpio);

	return value;
}

static void kdisp_pmic_early_resume(struct kdisp_pmic_info *pmic_info)
{
	KDISP_PMIC_LOG("[KCDISP]%s: +\n", __func__);

	if(kdisp_pmic_vsp_onoff_check(pmic_info)){
		pr_notice("[KCDISP]%s: skip\n", __func__);
		return;
	}

	mutex_lock(&pmic_info->access_lock);

	kdisp_pmic_set_hwen(pmic_info, 1);
	kdisp_pmic_seq_exec(pmic_info, pmic_info->on_seq_cmds, pmic_info->on_seq_cmds_len);
	pmic_info->dynamic_freq_mode = DYNAMIC_FREQ_MODE_1MHz;

	mutex_unlock(&pmic_info->access_lock);

	KDISP_PMIC_LOG("[KCDISP]%s: -\n", __func__);
}

static void kdisp_pmic_late_resume(struct kdisp_pmic_info *pmic_info)
{
	KDISP_PMIC_LOG("[KCDISP]%s: +\n", __func__);

	mutex_lock(&pmic_info->access_lock);
	kdisp_pmic_seq_exec(pmic_info, pmic_info->post_on_seq_cmds, pmic_info->post_on_seq_cmds_len);
	pmic_info->dynamic_freq_allow = 1;
	mutex_unlock(&pmic_info->access_lock);

	kdisp_pmic_start_dynamic_freq_monitor(pmic_info);

	KDISP_PMIC_LOG("[KCDISP]%s: -\n", __func__);
}

static void kdisp_pmic_early_suspend(struct kdisp_pmic_info *pmic_info)
{
	KDISP_PMIC_LOG("[KCDISP]%s: +\n", __func__);

	mutex_lock(&pmic_info->access_lock);
	pmic_info->dynamic_freq_allow = 0;
	mutex_unlock(&pmic_info->access_lock);

	kdisp_pmic_stop_dynamic_freq_monitor(pmic_info);

	mutex_lock(&pmic_info->access_lock);
	kdisp_pmic_seq_exec(pmic_info, pmic_info->off_seq_cmds, pmic_info->off_seq_cmds_len);
	mutex_unlock(&pmic_info->access_lock);

	KDISP_PMIC_LOG("[KCDISP]%s: -\n", __func__);
}

static void kdisp_pmic_late_suspend(struct kdisp_pmic_info *pmic_info)
{
	KDISP_PMIC_LOG("[KCDISP]%s: +\n", __func__);

	if(kdisp_pmic_vsp_onoff_check(pmic_info)){
		pr_notice("[KCDISP]%s: skip\n", __func__);
		return; 
	}

	mutex_lock(&pmic_info->access_lock);
	kdisp_pmic_seq_exec(pmic_info, pmic_info->post_off_seq_cmds, pmic_info->post_off_seq_cmds_len);
	mutex_unlock(&pmic_info->access_lock);

	KDISP_PMIC_LOG("[KCDISP]%s: -\n", __func__);
}

static int kdisp_pmic_drm_notifier_callback(struct notifier_block *nb,
		unsigned long event, void *data)
{
	struct kdisp_pmic_info *pmic_info;
	struct drm_panel_notifier *evdata = data;
	int *blank;

	pmic_info = container_of(nb, struct kdisp_pmic_info, drm_notifier);

	if (!(event == DRM_PANEL_EARLY_EVENT_BLANK ||
		event == DRM_PANEL_EVENT_BLANK)) {
		pr_err("[KCDISP]%s: event(%lu) do not need process\n", __func__, event);
		goto exit;
	}
	blank = evdata->data;

	pr_notice("[KCDISP]%s: FB event:%lu,blank:%d\n", __func__, event, *blank);
	switch (*blank) {
		case DRM_PANEL_BLANK_UNBLANK:
			if (pmic_info->fb_state != FB_ON) {
				pr_notice("[KCDISP]%s: UNBLANK!\n", __func__);
				if (event == DRM_PANEL_EARLY_EVENT_BLANK) {
					kdisp_pmic_early_resume(pmic_info);
				} else if (event == DRM_PANEL_EVENT_BLANK) {
					kdisp_pmic_late_resume(pmic_info);
					pmic_info->fb_state = FB_ON;
				}
			}
			break;
			
		case DRM_PANEL_BLANK_POWERDOWN:
			if (pmic_info->fb_state == FB_ON) {
				pr_notice("[KCDISP]%s: POWERDOWN!\n", __func__);
				if (event == DRM_PANEL_EARLY_EVENT_BLANK) {
					kdisp_pmic_early_suspend(pmic_info);
				} else if (event == DRM_PANEL_EVENT_BLANK) {
					kdisp_pmic_late_suspend(pmic_info);
					pmic_info->fb_state = FB_OFF;
				}
			}
			break;

		default:
			pr_err("[KCDISP]%s: FB BLANK(%d) do not need process\n", __func__, *blank);
			break;
	}

	KDISP_PMIC_LOG("[KCDISP]%s: end\n", __func__);

exit:
	return 0;
}

int kdisp_pmic_drm_notifier_setup(struct kdisp_pmic_info *pmic_info)
{
	int i;
	int count;
	struct device_node *node;
	struct drm_panel *panel;
	struct device *dev;
	int rc = 0;

	pr_notice("[KCDISP]%s: +\n", __func__);

	if (!pmic_info) {
		pr_err("[KCDISP]%s: pmic_info is NULL\n", __func__);
		return -1;
	}

	dev = pmic_info->i2c_dev;

	pr_notice("[KCDISP] %s: dev=%p\n", __func__, dev);

	count = of_count_phandle_with_args(dev->of_node, "panel", NULL);
	for (i = 0; i < count; i++) {
		node = of_parse_phandle(dev->of_node, "panel", i);
		panel = of_drm_find_panel(node);
		of_node_put(node);
		if (!IS_ERR(panel)) {
			pmic_info->active_panel = panel;
			pr_notice("[KCDISP]%s: Got active panel\n", __func__);
		}
	}

	if (pmic_info->active_panel) {
		pmic_info->drm_notifier.notifier_call = kdisp_pmic_drm_notifier_callback;
		pmic_info->drm_notifier.priority = DRM_PANEL_CALLBACK_PRIORITY;
		rc = drm_panel_notifier_register(pmic_info->active_panel, &pmic_info->drm_notifier);
		if (rc < 0) {
			pr_err("[KCDISP]%s: Unable to register drm_notifier: %d\n", __func__, rc);
		}
	}
	else{
		pr_err("[KCDISP]%s: DRM active panel is not vaild\n", __func__);
		rc = -1;
	}

	pr_notice("[KCDISP]%s: -\n", __func__);
	return rc;
}

static int kdisp_pmic_setup_drm_function(struct kdisp_pmic_info *pmic_info)
{
	int rc = 0;

	pr_err("[KCTP]%s\n", __func__);

	rc = kdisp_pmic_drm_notifier_setup(pmic_info);
	if (!rc) {
		pr_err("[KCTP]%s: Found Active panel\n", __func__);
	}

	return rc;
}

static void kdisp_pmic_setup_drm_work(struct work_struct *work)
{
	struct kdisp_pmic_info *pmic_info;
	struct delayed_work *dw = to_delayed_work(work);
	int ret;
	pr_err("[KCTP]%s\n", __func__);

	pmic_info = container_of(dw, struct kdisp_pmic_info, setup_drm_work);

	pr_notice("[KCTP]%s: drm_setup_retry_count=%d\n", __func__, pmic_info->drm_setup_retry_count);

	ret = kdisp_pmic_setup_drm_function(pmic_info);
	if (ret && (pmic_info->drm_setup_retry_count < DRM_PANEL_SETUP_RETRY_COUNT)) {
		pmic_info->drm_setup_retry_count++;
		schedule_delayed_work(&pmic_info->setup_drm_work,
			msecs_to_jiffies(KDISP_PMIC_DRM_SETUP_WORK_RETRY_TIMER));
	}

	pr_err("[KCTP]%s -\n", __func__);
}

#define CLASS_NAME "kdisp_pmic"
#define DRIVER_NAME "kdisp_pmic"
static ssize_t kdisp_pmic_test_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "%d\n", pmic_info->test_mode);
}

static ssize_t kdisp_pmic_test_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	int rc = 0;

	rc = kstrtoint(buf, 10, &pmic_info->test_mode);
	if (rc) {
		pr_err("[KCDISP] %s: kstrtoint failed. rc=%d\n", __func__, rc);
		return rc;
	}

	pr_err("[KCDISP] %s: test_mode=%d\n", __func__, buf);

	return count;
}

//static ssize_t kdisp_pmic_reg_show(struct device *dev,
//		struct device_attribute *attr, char *buf)
//{
//	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
//	int addr;
//	uint8_t read_buff;
//	int rc = 0;

//	rc = kstrtoint(buf, 10, &addr);
//	kdisp_pmic_i2c_read(pmic_info->i2c_client, (uint8_t)addr, &read_buff);

//	return snprintf(buf, PAGE_SIZE, "%d\n", read_buff);
//}

static ssize_t kdisp_pmic_reg_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	uint8_t addr;
	uint8_t value;

	sscanf(buf, "%d %d", &addr, &value);

	kdisp_pmic_i2c_write(pmic_info->i2c_client, addr, value);

	pr_err("[KCDISP] %s: value=%d\n", __func__, value);

	return count;
}

static ssize_t kdisp_pmic_reg_dump_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	uint8_t addr;
	uint8_t read_buff = 0;
//	uint8_t i;
//	int rc = 0;

//	if (test_reg_dump_size) {
//		pr_err("[KCDISP] %s: addr=0x%x size=%d\n", __func__, test_reg_dump_addr, test_reg_dump_size);

		addr = test_reg_dump_addr;
//		if (i=0; i<test_reg_dump_size; i++) {
//		if (i=0; i<test_reg_dump_size; i++) {
			kdisp_pmic_i2c_read(pmic_info->i2c_client, addr, &read_buff);
//			pr_err("[KCDISP] %s: i=%d addr=0x%x read_buff=%x\n", __func__, i, addr, read_buff);
//			addr++;
//		}
//	}
	pr_err("[KCDISP] %s: read_buff=%x\n", __func__, read_buff);

	return snprintf(buf, PAGE_SIZE, "%x\n", read_buff);
}

static ssize_t kdisp_pmic_reg_dump_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
//	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	uint8_t addr;
	uint8_t size;

	sscanf(buf, "%d %d", &addr, &size);

	test_reg_dump_addr = addr;
	test_reg_dump_size = size;

	pr_err("[KCDISP] %s: addr=%x\n", __func__, addr);

	return count;
}

static ssize_t kdisp_pmic_debug_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", kdisp_pmic_debug);
}

static ssize_t kdisp_pmic_debug_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int rc = 0;

	rc = kstrtoint(buf, 10, &kdisp_pmic_debug);
	if (rc) {
		pr_err("[KCDISP] %s: kstrtoint failed. rc=%d\n", __func__, rc);
		return rc;
	}

	pr_err("[KCDISP] %s: kdisp_pmic_debug=%d\n", __func__, kdisp_pmic_debug);

	return count;
}

static ssize_t kdisp_pmic_state_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);

	pr_notice("[KCDISP] %s: ***** STATE + **************\n", __func__);
	pr_notice("[KCDISP] %s: dynamic_freq_en    =%d\n", __func__, pmic_info->dynamic_freq_en);
	pr_notice("[KCDISP] %s: dynamic_freq_mode  =%d\n", __func__, pmic_info->dynamic_freq_mode);
	pr_notice("[KCDISP] %s: dynamic_freq_allow =%d\n", __func__, pmic_info->dynamic_freq_allow);
	pr_notice("[KCDISP] %s: fb_state           =%d\n", __func__, pmic_info->fb_state);
	pr_notice("[KCDISP] %s: test_mode          =%d\n", __func__, pmic_info->test_mode);
	pr_notice("[KCDISP] %s: ***** STATE - **************\n", __func__);

	return snprintf(buf, PAGE_SIZE, "%d\n", 0);
}

static ssize_t kdisp_pmic_dynamic_freq_en_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	int rc = 0;

	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);

	rc = kstrtoint(buf, 10, &pmic_info->dynamic_freq_en);
	if (rc) {
		pr_err("[KCDISP] %s: kstrtoint failed. rc=%d\n", __func__, rc);
		return rc;
	}

//	if (pmic_info->dynamic_freq_en) {
//		kdisp_pmic_stop_dynamic_freq_monitor(pmic_info);
//		kdisp_pmic_start_dynamic_freq_monitor(pmic_info);
//	} else {
//		kdisp_pmic_stop_dynamic_freq_monitor(pmic_info);
//	}

	pr_err("[KCDISP] %s: kdisp_pmic_debug=%d\n", __func__, pmic_info->dynamic_freq_en);

	return count;
}

static ssize_t kdisp_pmic_dynamic_freq_en_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "top=%x bottom=%x\n",
			pmic_info->dynamic_freq_thresh_top, pmic_info->dynamic_freq_thresh_bottom);
}

static ssize_t kdisp_pmic_dynamic_freq_thresh_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t count)
{
	uint16_t top;
	uint16_t bottom;

	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);

	sscanf(buf, "%d %d", &top, &bottom);

	pmic_info->dynamic_freq_thresh_top = top;
	pmic_info->dynamic_freq_thresh_bottom = bottom;

	pr_err("[KCDISP] %s: top=%x bottom=%x\n",
		__func__, pmic_info->dynamic_freq_thresh_top, pmic_info->dynamic_freq_thresh_bottom);

	return count;
}

static ssize_t kdisp_pmic_dynamic_freq_thresh_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);

	return snprintf(buf, PAGE_SIZE, "top=%d bottom=%d\n",
			pmic_info->dynamic_freq_thresh_top, pmic_info->dynamic_freq_thresh_bottom);
}

static DEVICE_ATTR(test_mode, S_IRUGO | S_IWUSR,
	kdisp_pmic_test_mode_show, kdisp_pmic_test_mode_store);
static DEVICE_ATTR(reg, S_IRUGO | S_IWUSR,
	NULL, kdisp_pmic_reg_store);
//	kdisp_pmic_reg_show, kdisp_pmic_reg_store);
static DEVICE_ATTR(reg_dump, S_IRUGO | S_IWUSR,
	kdisp_pmic_reg_dump_show, kdisp_pmic_reg_dump_store);
static DEVICE_ATTR(debug, S_IRUGO | S_IWUSR,
	kdisp_pmic_debug_show, kdisp_pmic_debug_store);
static DEVICE_ATTR(state, S_IRUGO | S_IWUSR,
	kdisp_pmic_state_show, NULL);
static DEVICE_ATTR(dynamic_freq_en, S_IRUGO | S_IWUSR,
	kdisp_pmic_dynamic_freq_en_show, kdisp_pmic_dynamic_freq_en_store);
static DEVICE_ATTR(dynamic_freq_thresh, S_IRUGO | S_IWUSR,
	kdisp_pmic_dynamic_freq_thresh_show, kdisp_pmic_dynamic_freq_thresh_store);

static struct attribute *kdisp_pmic_attrs[] = {
	&dev_attr_test_mode.attr,
	&dev_attr_reg.attr,
	&dev_attr_reg_dump.attr,
	&dev_attr_debug.attr,
	&dev_attr_state.attr,
	&dev_attr_dynamic_freq_en.attr,
	&dev_attr_dynamic_freq_thresh.attr,
	NULL,
};

static struct attribute_group kdisp_pmic_attr_group = {
	.attrs = kdisp_pmic_attrs,
};

const struct file_operations kdisp_pmic_fops = {
	.owner = THIS_MODULE,
};

static int kdisp_pmic_create_sysfs(struct device *dev)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	int ret = 0;

	ret = alloc_chrdev_region(&pmic_info->class_dev_num, 0, 1, DRIVER_NAME);
	if (ret  < 0) {
		pr_err("[KCDISP] %s: alloc_chrdev_region failed ret = %d\n", __func__, ret);
		goto done;
	}

	pmic_info->class = class_create(THIS_MODULE, CLASS_NAME);
	if (IS_ERR(pmic_info->class)) {
		pr_err("[KCDISP] %s: class_create error!\n",__func__);
		goto done;
	}

	pmic_info->class_dev = device_create(pmic_info->class, NULL,
		pmic_info->class_dev_num, NULL, DRIVER_NAME);
	if (IS_ERR(pmic_info->class_dev)) {
		ret = PTR_ERR(pmic_info->class_dev);
		pr_err("[KCDISP] %s: device_create failed %d\n", __func__, ret);
		goto done;
	}

	dev_set_drvdata(pmic_info->class_dev, pmic_info);

	cdev_init(&pmic_info->cdev, &kdisp_pmic_fops);
	ret = cdev_add(&pmic_info->cdev,
			MKDEV(MAJOR(pmic_info->class_dev_num), 0), 1);
	if (ret < 0) {
		pr_err("[KCDISP] %s: cdev_add failed %d\n", __func__, ret);
		goto done;
	}

	ret = sysfs_create_group(&pmic_info->class_dev->kobj,
			&kdisp_pmic_attr_group);
	if (ret)
		pr_err("[KCDISP] %s: unable to register rotator sysfs nodes\n", __func__);

done:
	return ret;
}

int kdisp_pmic_drvdata_init(struct i2c_client *client)
{
	struct device *dev = &client->dev;
	struct kdisp_pmic_info *pmic_info;
	int ret = 0;

	pmic_info = kzalloc(sizeof(struct kdisp_pmic_info), GFP_KERNEL);
	if (!pmic_info) {
		pr_err("[KCDISP]%s: Failed kzalloc\n", __func__);
		return -ENOMEM;
	}
	pmic_info->i2c_client = client;
	pmic_info->i2c_dev = dev;
	pmic_info->fb_state = FB_ON;

	mutex_init(&pmic_info->access_lock);

	dev_set_drvdata(dev, pmic_info);

	return ret;
}

int kdisp_pmic_get_seq_dt(struct device_node *dev_node, struct kdisp_pmic_cmds **req_cmds, int *req_cmds_len, char *cmd_key)
{
	const char *dt_data_p;
	struct kdisp_pmic_cmds	*cmds;
	struct kdisp_pmic_cmds	*cmds_head;
	int dt_data_len = 0;
	int i;

	pr_notice("[KCDISP] %s: cmd_key[%s]\n", __func__, cmd_key);

	dt_data_p = of_get_property(dev_node, cmd_key, &dt_data_len);
	pr_notice("[KCDISP] %s: dt_data_p[%x] dt_data_len[%d]\n", __func__, (int)dt_data_p, (int)dt_data_len);
	if (!dt_data_p) {
		pr_err("[KCDISP] %s: end - fail key=%s\n", __func__, cmd_key);
		return -ENOMEM;
	}

	cmds_head = kzalloc(dt_data_len, GFP_KERNEL);
	if (!cmds_head) {
		pr_err("[KCDISP] %s: end - fail kzalloc\n", __func__);
		return -ENOMEM;
	}

	cmds = cmds_head;
	for (i=0; i<(dt_data_len/2); i++) {
		pr_err("[KCDISP] %s: param[i]=%x %x\n", __func__, *dt_data_p, *(dt_data_p+1));

		cmds->addr = *dt_data_p;
		cmds->value = *(dt_data_p+1);
		cmds++;
		dt_data_p +=2;
	}

	*req_cmds = cmds_head;
	*req_cmds_len = (dt_data_len/2);

	return 0;
}

int kdisp_pmic_get_dt(struct device *dev)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	struct device_node *dev_node;
	int ret = 0;
	u32 value = 0;

	dev_node = pmic_info->i2c_dev->of_node;

	pmic_info->hwen_gpio = of_get_named_gpio(dev_node, "kc,hwen-gpio", 0);
	if (!gpio_is_valid(pmic_info->hwen_gpio)) {
		pr_err("[KCDISP] %s: No valid RESET GPIO specified %d\n", __func__, pmic_info->hwen_gpio);
		return -ENODEV;
	}

	pmic_info->pmic_vsp_gpio = of_get_named_gpio(dev_node, "kc,pmic-vsp-gpio", 0);
	if (!gpio_is_valid(pmic_info->pmic_vsp_gpio)) {
		pr_err("[KCDISP] %s: No valid VSP GPIO specified %d\n", __func__, pmic_info->pmic_vsp_gpio);
		return -ENODEV;
	}

	ret = kdisp_pmic_get_seq_dt(dev_node, &pmic_info->on_seq_cmds, &pmic_info->on_seq_cmds_len, "kc,pmic-on-seq-cmds");
	if (ret) {
		pr_err("[KCDISP] %s: end - fail get on sequence command\n", __func__);
		return -EINVAL;
	}

	ret = kdisp_pmic_get_seq_dt(dev_node, &pmic_info->post_on_seq_cmds, &pmic_info->post_on_seq_cmds_len, "kc,pmic-post-on-seq-cmds");
	if (ret) {
		pr_err("[KCDISP] %s: end - fail get post-on sequence command\n", __func__);
		return -EINVAL;
	}

	ret = kdisp_pmic_get_seq_dt(dev_node, &pmic_info->off_seq_cmds, &pmic_info->off_seq_cmds_len, "kc,pmic-off-seq-cmds");
	if (ret) {
		pr_err("[KCDISP] %s: end - fail get off sequence command\n", __func__);
		return -EINVAL;
	}

	ret = kdisp_pmic_get_seq_dt(dev_node, &pmic_info->post_off_seq_cmds, &pmic_info->post_off_seq_cmds_len, "kc,pmic-post-off-seq-cmds");
	if (ret) {
		pr_err("[KCDISP] %s: end - fail get post off sequence command\n", __func__);
		return -EINVAL;
	}

	pmic_info->dynamic_freq_en = of_property_read_bool(dev_node, "kc,dynamic-freq-en");
	if (!pmic_info->dynamic_freq_en) {
		pr_err("[KCDISP]%s: not support dynamic freq mode\n", __func__);
		return 0;
	}

	ret = of_property_read_u32(dev_node, "kc,dynamic-freq-threshold-top", &value);
	if (!ret) {
		pmic_info->dynamic_freq_thresh_top = (uint16_t)value;
		pr_err("[KCDISP]%s: dynamic freq threshold top=%x\n", __func__, pmic_info->dynamic_freq_thresh_top);
	} else {
		pr_err("[KCDISP]%s: dynamic freq threshold top set default\n", __func__);
		pmic_info->dynamic_freq_thresh_top = DYNAMIC_FREQ_MONITOR_THRESH_TOP_DEFAULT;
	}

	ret = of_property_read_u32(dev_node, "kc,dynamic-freq-threshold-bottom", &value);
	if (!ret) {
		pmic_info->dynamic_freq_thresh_bottom = (uint16_t)value;
		pr_err("[KCDISP]%s: dynamic freq threshold bottom=%x\n", __func__, pmic_info->dynamic_freq_thresh_bottom);
	} else {
		pr_err("[KCDISP]%s: dynamic freq threshold bottom set default\n", __func__);
		pmic_info->dynamic_freq_thresh_bottom = DYNAMIC_FREQ_MONITOR_THRESH_BOTTOM_DEFAULT;
	}

	ret = of_property_read_u32(dev_node, "kc,dynamic-freq-lo", &value);
	if (!ret) {
		pmic_info->dynamic_freq_lo = (uint16_t)value;
		pr_err("[KCDISP]%s: dynamic freq lo=%x\n", __func__, pmic_info->dynamic_freq_lo);
	} else {
		pr_err("[KCDISP]%s: dynamic freq lo set default\n", __func__);
		pmic_info->dynamic_freq_lo = DYNAMIC_FREQ_IC_REG_VAL_500KHZ;
	}

	ret = of_property_read_u32(dev_node, "kc,dynamic-freq-hi", &value);
	if (!ret) {
		pmic_info->dynamic_freq_hi = (uint16_t)value;
		pr_err("[KCDISP]%s: dynamic freq hi=%x\n", __func__, pmic_info->dynamic_freq_hi);
	} else {
		pr_err("[KCDISP]%s: dynamic freq hi set default\n", __func__);
		pmic_info->dynamic_freq_hi = DYNAMIC_FREQ_IC_REG_VAL_1MHZ;
	}

	return 0;
}

int kdisp_pmic_device_init(struct device *dev)
{
	struct kdisp_pmic_info *pmic_info = dev_get_drvdata(dev);
	int ret = 0;

	pmic_info->drm_setup_retry_count = 0;
	INIT_DELAYED_WORK(&pmic_info->setup_drm_work, kdisp_pmic_setup_drm_work);

	ret = kdisp_pmic_setup_drm_function(pmic_info);
	if (ret) {
		schedule_delayed_work(&pmic_info->setup_drm_work,
			msecs_to_jiffies(KDISP_PMIC_DRM_SETUP_WORK_RETRY_TIMER));
	}

	pmic_info->dynamic_freq_allow = 0;
	pmic_info->dynamic_freq_mode      = DYNAMIC_FREQ_MODE_1MHz;
	INIT_DELAYED_WORK(&pmic_info->dynamic_freq_monitor_work, kdisp_pmic_dynamic_freq_monitor_work);
	if (pmic_info->dynamic_freq_en) {
		pmic_info->dynamic_freq_allow = 1;
		kdisp_pmic_start_dynamic_freq_monitor(pmic_info);
	}

	return 0;
}

static int kdisp_pmic_probe(struct i2c_client *client,
	const struct i2c_device_id *i2c_id)
{
	struct i2c_adapter *adapter = to_i2c_adapter(client->dev.parent);
	struct device *dev = &client->dev;
	int ret = 0;

	pr_notice("[KCDISP] %s: +\n", __func__);

	if (!i2c_check_functionality(adapter, I2C_FUNC_SMBUS_BYTE)) {
		ret = -EIO;
		pr_err("[KCDISP] %s: fail i2c_check_functionality\n", __func__);
		goto exit;
	}

	ret = kdisp_pmic_drvdata_init(client);
	if(ret) {
		pr_err("[KCDISP] %s: data init error\n",__func__);
		return ret;
	}

	ret = kdisp_pmic_get_dt(dev);
	if(ret) {
		pr_err("[KCDISP] %s: get dt error\n",__func__);
		return ret;
	}

	ret = kdisp_pmic_device_init(dev);
	if(ret) {
		pr_debug("[KCDISP]%s: device init error\n",__func__);
		return ret;
	}

	ret = kdisp_pmic_create_sysfs(dev);
	if(ret) {
		pr_err("[KCDISP]%s: create sysfs error %d\n",__func__,ret);
	}

	pr_notice("[KCDISP] %s: -\n", __func__);

exit:
	return ret;
}

static int kdisp_pmic_remove(struct i2c_client *client)
{
	struct kdisp_pmic_info *pmic_info = i2c_get_clientdata(client);

	i2c_set_clientdata(client, NULL);
	kfree(pmic_info);

	return 0;
}

static const struct of_device_id kdisp_pmic_of_match[] = {
	{.compatible = "kc,kdisp_pmic",},
	{}
};
MODULE_DEVICE_TABLE(of, kdisp_pmic_of_match);

static const struct i2c_device_id kdisp_pmic_i2c_id[] = {
	{ "kdisp_pmic_i2c", 0, },
	{ }
};
MODULE_DEVICE_TABLE(i2c, kdisp_pmic_i2c_id);

static struct i2c_driver kdisp_pmic_driver = {
	.driver = {
		.name = "kdisp_pmic_drv",
		.owner = THIS_MODULE,
		.of_match_table = kdisp_pmic_of_match,
	},
	.probe = kdisp_pmic_probe,
	.remove = kdisp_pmic_remove,
	.id_table = kdisp_pmic_i2c_id,
};

static int __init kdisp_pmic_init(void)
{
	pr_notice("[KCDISP] %s: Register driver\n", __func__);

	if (i2c_add_driver(&kdisp_pmic_driver)) {
		pr_err("[KCDISP] %s: Failed to register driver\n", __func__);
		return -ENODEV;
	}

	return 0;
}

static void __exit kdisp_pmic_exit(void)
{
	i2c_del_driver(&kdisp_pmic_driver);
	pr_notice("[KCDISP] %s: Unregister driver done\n", __func__);
}

late_initcall(kdisp_pmic_init);
module_exit(kdisp_pmic_exit);
MODULE_AUTHOR("Kyocera");
MODULE_DESCRIPTION("KC Display subsystem Driver");
MODULE_LICENSE("GPL");
