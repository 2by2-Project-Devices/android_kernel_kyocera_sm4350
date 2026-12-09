/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2021 KYOCERA Corporation
 * (C) 2022 KYOCERA Corporation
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

#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <asm/uaccess.h>
#include <linux/module.h>
#include <linux/input/mt.h>
#include <linux/slab.h>
#include <linux/proc_fs.h>
#include <linux/namei.h>
#include <linux/mutex.h>
#include <linux/cdev.h>
#include <linux/platform_device.h>

#include <linux/kernel.h>
#include <linux/types.h>
#include <linux/init.h>
#include <linux/jiffies.h>
#include <linux/device.h>
#include <linux/cdev.h>
#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/of_platform.h>

#include <linux/kctouch.h>
#include "ktp_drv_parade.h"

#define KTP_DEVICE_NAME           "kc_touch"
#define KTP_DRIVER_NAME           "kc_touch"
#define KTP_CLASS_NAME            "ktp"

static struct sysfs_data_{
	char command;
	u16 start_addr;
	u16 size;
} sdata __maybe_unused;


/* Global Variables */
static struct kc_ts_data *ktp_drv_data;

static struct kc_ts_data __maybe_unused *ktp_drv_get_data(void)
{
	return ktp_drv_data;
}

unsigned int ts_log_level = 1;
//EXPORT_SYMBOL_GPL(ts_log_level);

#define DEV_NAME "pt_i2c_adapter"

static ssize_t ktp_drv_name_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	ssize_t size = 0;

	size = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s\n", 
		DEV_NAME);

	pr_err("[KCTP]%s: Device Name = [%s]\n", __func__, DEV_NAME);

	return size;
}

static ssize_t ktp_drv_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	ssize_t size = 0;

	size = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"ts_log_level:", ts_log_level);

	pr_err("%s: ts_log_level = %d\n", __func__, ts_log_level);


	return size;
}

static ssize_t ktp_drv_ctrl_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	int command;
	int value;

	sscanf(buf, "%d %d", &command, &value);
	pr_err("[KCTP]%s: command(%d) value(%d)\n", __func__, command, value);
	
	switch(command){
		case KTP_DRV_SYSFS_LOGLEVEL:
			pr_err("%s: KC_SYSFS_KDBGLEVEL\n", __func__);
			ts_log_level = (unsigned int)value;
			pr_err("%s: ts_log_level = %x\n", __func__, ts_log_level);
			break;
		default:
			pr_err("%s: Invalid value\n", __func__);
			break;
	}

	return size;
}

static ssize_t ktp_drv_event_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	u8 event_control;

	pr_err("%s: START\n", __func__);

	event_control = kctp_ctl_ts_event_control_get();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"event_control:", event_control);

	pr_err("%s: event_control = %d\n", __func__, event_control);
	pr_err("%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_event_ctrl_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: ts_event_control OFF (STOP)\n", __func__);
		kctp_ctl_ts_event_control_set(true);
	}else{
		pr_err("[KCTP]%s: ts_event_control ON (START)\n", __func__);
		kctp_ctl_ts_event_control_set(false);
	}

	pr_err("%s: END\n", __func__);
	return size;
}



static ssize_t ktp_drv_glove_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	u8 glovemode;

	pr_err("%s: START\n", __func__);

	glovemode = kctp_get_glovemode_setting();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"glovemode:", glovemode);

	pr_err("%s: glovemode = %d\n", __func__, glovemode);


	pr_err("%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_glove_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
//	size_t ret = 0;

	pr_err("%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: glovemode OFF\n", __func__);
		kctp_set_glovemode_setting(KTP_GLOVE_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: glovemode ON\n", __func__);
		kctp_set_glovemode_setting(KTP_GLOVE_ON);
	}else if(buf[0]=='2'){
		pr_err("[KCTP]%s: glovemode AUTO\n", __func__);
		kctp_set_glovemode_setting(KTP_GLOVE_AUTO);
	}else{
		pr_err("[KCTP]%s: glovemode INVALID!!\n", __func__);
	}

	pr_err("%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_touch_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	u8 pocketmode;

	pr_err("%s: START\n", __func__);

	pocketmode = kctp_get_pocketmode_setting();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"pocketmode:", pocketmode);

	pr_err("%s: pocketmode = %d\n", __func__, pocketmode);


	pr_err("%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_touch_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: pocketmode OFF\n", __func__);
		kctp_set_pocketmode_setting(KTP_POCKET_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: pocketmode ON\n", __func__);
		kctp_set_pocketmode_setting(KTP_POCKET_ON);
	}else{
		pr_err("[KCTP]%s: pocketmode INVALID!!\n", __func__);
	}

	pr_err("%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_easywake_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	u8 easywake_req;

	pr_err("%s: START\n", __func__);

	easywake_req = kctp_get_easywake_request();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"easywake_req:", easywake_req);

	pr_err("%s: easywake_req = %d\n", __func__, easywake_req);


	pr_err("%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_easywake_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: easywake_req OFF\n", __func__);
		kctp_set_easywake_request(KTP_TOUCH_EASYWAKE_REQ_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: easywake_req ON\n", __func__);
		kctp_set_easywake_request(KTP_TOUCH_EASYWAKE_REQ_ON);
	}else{
		pr_err("[KCTP]%s: easywake_req INVALID!!\n", __func__);
	}

	pr_err("%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_gsm_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	int mode;

	pr_err("%s: START\n", __func__);

	mode = kctp_get_gsmmode_setting();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"GSM mode:", mode);

	pr_err("%s: GSM mode = %d\n", __func__, mode);


	pr_err("%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_gsm_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: GSM mode OFF\n", __func__);
		kctp_set_gsmmode_setting(KTP_GSMMODE_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: GSM mode ON\n", __func__);
		kctp_set_gsmmode_setting(KTP_GSMMODE_ON);
	}else{
		pr_err("[KCTP]%s: GSM mode INVALID!!\n", __func__);
	}

	pr_err("%s: END\n", __func__);

	return size;
}

static DEVICE_ATTR(ktp_drv_name, 0644, ktp_drv_name_show, NULL);
static DEVICE_ATTR(ktp_drv_ctrl, 0644, ktp_drv_ctrl_show, ktp_drv_ctrl_store);
static DEVICE_ATTR(ktp_drv_event_ctrl, 0644, ktp_drv_event_ctrl_show, ktp_drv_event_ctrl_store);
static DEVICE_ATTR(ktp_drv_glove_mode, 0644, ktp_drv_glove_mode_show, ktp_drv_glove_mode_store);
static DEVICE_ATTR(ktp_drv_touch_mode, 0644, ktp_drv_touch_mode_show, ktp_drv_touch_mode_store);
static DEVICE_ATTR(ktp_drv_easywake_mode, 0644, ktp_drv_easywake_mode_show, ktp_drv_easywake_mode_store);
static DEVICE_ATTR(ktp_drv_gsm_mode, 0644, ktp_drv_gsm_mode_show, ktp_drv_gsm_mode_store);
//static DEVICE_ATTR(ktp_testmode, 0644, ktp_testmode_show, ktp_testmode_store);
//static DEVICE_ATTR(ktp_fw_version, 0644, ktp_fw_version_show, ktp_fw_version_store);
//static DEVICE_ATTR(ktp_fw_mode, 0644, ktp_fw_mode_show, ktp_fw_mode_store);
//static DEVICE_ATTR(ktp_fw_upgrade, 0644, ktp_fw_upgrade_show, ktp_fw_upgrade_store);
//static DEVICE_ATTR(ktp_short_test, 0644 ,ktp_short_test_show, ktp_short_test_store);
//static DEVICE_ATTR(ktp_calibrate_test, 0644, ktp_calibrate_test_show, ktp_calibrate_test_store);
//static DEVICE_ATTR(ktp_open_test, 0644 , ktp_open_test_show, ktp_open_test_store);
//static DEVICE_ATTR(ktp_noise_test, 0644 , ktp_noise_test_show, ktp_noise_test_store);
//static DEVICE_ATTR(ktp_reset_test,  0644, ktp_reset_test_show, ktp_reset_test_store);
//static DEVICE_ATTR(ktp_check_idac_data,  0644, ktp_check_idac_data_show, ktp_check_idac_data_store);

static struct attribute *ktp_attrs[] = {
	&dev_attr_ktp_drv_name.attr,
	&dev_attr_ktp_drv_ctrl.attr,
	&dev_attr_ktp_drv_event_ctrl.attr,
	&dev_attr_ktp_drv_glove_mode.attr,
	&dev_attr_ktp_drv_touch_mode.attr,
	&dev_attr_ktp_drv_easywake_mode.attr,
	&dev_attr_ktp_drv_gsm_mode.attr,
//	&dev_attr_ktp_testmode.attr,
//	&dev_attr_ktp_fw_version.attr,
//	&dev_attr_ktp_fw_mode.attr,
//	&dev_attr_ktp_fw_upgrade.attr,
//	&dev_attr_ktp_short_test.attr,
//	&dev_attr_ktp_calibrate_test.attr,
//	&dev_attr_ktp_open_test.attr,
//	&dev_attr_ktp_noise_test.attr,
//	&dev_attr_ktp_reset_test.attr,
//	&dev_attr_ktp_check_idac_data.attr,
	NULL
};

static const struct attribute_group ktp_attr_group = {
	.attrs = ktp_attrs,
};

static int ktp_open(struct inode *inode, struct file *file)
{
	struct kc_ts_data *ts =
		container_of(inode->i_cdev, struct kc_ts_data, device_cdev);
	KTP_DEV_LOG("%s() is called.\n", __func__);

	file->private_data = ts;
	return 0;
};

static int ktp_release(struct inode *inode, struct file *file)
{
	KTP_DEV_LOG("%s() is called.\n", __func__);
	file->private_data = NULL;
	return 0;
};

static long ktp_ioctl(struct file *file, unsigned int cmd,
						unsigned long arg)
{
	struct kc_ts_data *ts = (struct kc_ts_data *)file->private_data;
	struct device *dev = ts->dev;
	long err = 0;

	KTP_DEV_LOG("%s() is called.\n", __func__);

	if (!ts) {
		dev_err(dev, "%s: kc_ts data is not set.\n", __func__);
		return -EINVAL;
	}

	switch (cmd) {
	default:
		dev_err(dev, "%s: cmd error[%X]\n", __func__, cmd);
		err = -EINVAL;
		break;
	}
	return err;
}

static const struct file_operations ktp_fops = {
	.owner = THIS_MODULE,
	.open = ktp_open,
	.unlocked_ioctl = ktp_ioctl,
	.compat_ioctl	= ktp_ioctl,
	.release = ktp_release,
};

static int ktp_drv_create_sysfs(struct kc_ts_data *ktp)
{
	int ret = 0;

	ret = alloc_chrdev_region(&ktp->device_major, 0, 1, KTP_DRIVER_NAME);
	if (ret  < 0) {
		pr_err("%s: alloc_chrdev_region failed. ret=%d\n", __func__, ret);
		goto exit;
	}

	ktp->device_class = class_create(THIS_MODULE, KTP_CLASS_NAME);
	if (IS_ERR(ktp->device_class)) {
		pr_err("%s: Fail to create class.\n", __func__);
		goto exit;
	}

	ktp->dev = device_create(ktp->device_class, NULL,
		ktp->device_major, NULL, KTP_DRIVER_NAME);
	if (IS_ERR(ktp->dev)) {
		ret = PTR_ERR(ktp->dev);
		pr_err("%s: Fail to create device. ret=%d\n", __func__, ret);
		goto exit;
	}

	dev_set_drvdata(ktp->dev, ktp);

	cdev_init(&ktp->device_cdev, &ktp_fops);
	ret = cdev_add(&ktp->device_cdev,
			MKDEV(MAJOR(ktp->device_major), 0), 1);
	if (ret < 0) {
		pr_err("%s: cdev_add failed %d\n", __func__, ret);
		goto exit;
	}

	ret = sysfs_create_group(&ktp->dev->kobj, &ktp_attr_group);
	if (ret)
		pr_err("%s: Fail to create sysfs.\n", __func__);

exit:
	return ret;
}

int ktp_drv_probe_parade(void)
{
	struct kc_ts_data *ktp;
	int ret = 0;

	pr_err("[KCTP]%s +\n", __func__);

	ktp_drv_data = kzalloc(sizeof(struct kc_ts_data), GFP_KERNEL);
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s mem error\n", __func__);
		return -1;
	}
	memset(ktp_drv_data, 0, sizeof(struct kc_ts_data));

	ktp = ktp_drv_data;

	/* Create sysfs */
	ret = ktp_drv_create_sysfs(ktp);
	if (ret) {
		pr_err("%s: Fail to create sysfs.\n", __func__);
		goto err_sysfs;
	}

	pr_err("[KCTP]%s -\n", __func__);

err_sysfs:

	return 0;
}
EXPORT_SYMBOL(ktp_drv_probe_parade);

