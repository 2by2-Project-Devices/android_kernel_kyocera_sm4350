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
#include "ktp_drv_novatek.h"
//#include "ktp_ctrl.h"
#include "nt36xxx.h"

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


unsigned int nvt_ts_log_level = 0;
unsigned int ts_event_control = 1;
int ktp_test_mode = 0;
int ktp_dataformat = 0;
int ktp_charge_mode = KTP_CHARGEMODE_OFF;

int ktp_debug_pram = 0;

#define KTP_INT_CHECK_WAIT_MS		10
#define KTP_INT_CHECK_NUM			100
extern int ktp_int_check;


#define DEV_NAME "NVT-ts"

u32 nvt_kctp_get_fw_type(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return 0;
	}

	return ktp_drv_data->fw_type;
}

bool nvt_kctp_get_glovemode_valid(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return false;
	}

	if(ktp_drv_data->glove_valid){
		return true;
	}
	return false;
}

void nvt_kctp_set_glovemode_setting(int mode)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return;
	}

	if(!nvt_kctp_get_glovemode_valid())
		return;

	atomic_set(&ktp_drv_data->glove_mode, mode);
	nvt_ktp_set_glove_mode(mode);
}

int nvt_kctp_get_glovemode_setting(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return 0;
	}

	return (int)atomic_read(&ktp_drv_data->glove_mode);
}

bool kctp_get_chargemode_valid(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return false;
	}

	if(ktp_drv_data->charger_armor_valid){
		return true;
	}
	return false;
}

void kctp_set_chargemode_setting(int mode)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return;
	}

	if(!kctp_get_chargemode_valid())
		return;

	atomic_set(&ktp_drv_data->charge_mode, mode);
	ktp_set_charge_mode(mode);
}

int kctp_get_chargemode_setting(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return 0;
	}

	return (int)atomic_read(&ktp_drv_data->charge_mode);
}

void kctp_drv_esd_check_status_set(int err)
{
	char *envp[] = {"TP_ESD_UEVENT", NULL };

	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return;
	}

	pr_err("%s: TP_ESD_UEVENT (err=%d)\n", __func__, err);
	kobject_uevent_env(&ktp_drv_data->dev->kobj, KOBJ_CHANGE, envp);
}

bool kctp_get_easywake_valid(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return false;
	}

	if(ktp_drv_data->easywake_valid){
		return true;
	}
	return false;
}

void nvt_kctp_set_easywake_request(int mode)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return;
	}

	if(!kctp_get_easywake_valid())
		return;

	atomic_set(&ktp_drv_data->easywake_req, mode);
}

int nvt_kctp_get_easywake_request(void)
{
	if (!ktp_drv_data) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return 0;
	}

	return (int)atomic_read(&ktp_drv_data->easywake_req);
}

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

static ssize_t ktp_drv_testmode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;

	pr_err("[KCTP]%s: START\n", __func__);

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"test_mode:", ktp_test_mode);

	pr_err("[KCTP]%s: test_mode = %d\n", __func__, ktp_test_mode);
	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_testmode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='1'){
		pr_err("[KCTP]%s: test_mode ON\n", __func__);
		ktp_test_mode = 1;
		nvt_ts_log_level |= (KCTP_DEV_DEBUG_ON | KCTP_NVT_DEBUG_ENABLE);
	}else{
		pr_err("[KCTP]%s: test_mode OFF\n", __func__);
		ktp_test_mode = 0;
		nvt_ts_log_level &= KCTP_DEV_DEBUG_OFF;
	}

	pr_err("[KCTP]%s: END\n", __func__);
	return size;
}

static ssize_t ktp_drv_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	ssize_t size = 0;

	size = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"nvt_ts_log_level:", nvt_ts_log_level);

	pr_err("[KCTP]%s: nvt_ts_log_level = %d\n", __func__, nvt_ts_log_level);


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
			pr_err("[KCTP]%s: KTP_DRV_SYSFS_LOGLEVEL\n", __func__);
			nvt_ts_log_level = (unsigned int)value;
			pr_err("[KCTP]%s: nvt_ts_log_level = %x\n", __func__, nvt_ts_log_level);
			break;
		case KTP_DRV_SYSFS_RAWDATA_FORMAT:
			pr_err("[KCTP]%s: KTP_DRV_SYSFS_RAWDATA_FORMAT\n", __func__);
			ktp_dataformat = (int)value;
			pr_err("[KCTP]%s: ktp_dataformat = %x\n", __func__, ktp_dataformat);
			break;
		case KTP_DRV_SYSFS_DEBUG_PRAM:
			pr_err("[KCTP]%s: KTP_DRV_SYSFS_DEBUG_PRAM\n", __func__);
			ktp_debug_pram = (int)value;
			pr_err("[KCTP]%s: ktp_debug_pram = %x\n", __func__, ktp_debug_pram);
			break;
		default:
			pr_err("[KCTP]%s: Invalid value\n", __func__);
			break;
	}

	return size;
}

static ssize_t ktp_drv_event_ctrl_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	bool event_control = 0;

	KTP_DRV_LOG("[KCTP]%s: +\n", __func__);
	
	event_control = ts_event_control;

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"event_control:", event_control);

	pr_err("[KCTP]%s: event_control = %d\n", __func__, event_control);
	KTP_DRV_LOG("[KCTP]%s: -\n", __func__);

	return ret;
}

static ssize_t ktp_drv_event_ctrl_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: ts_event_control OFF (STOP)\n", __func__);
		ts_event_control = 0;
	}else{
		pr_err("[KCTP]%s: ts_event_control ON (START)\n", __func__);
		ts_event_control = 1;
	}

	pr_err("[KCTP]%s: END\n", __func__);
	return size;
}

static ssize_t ktp_drv_glove_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	int glovemode = 0;

	pr_err("[KCTP]%s: START\n", __func__);

	glovemode = nvt_kctp_get_glovemode_setting();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"glovemode:", glovemode);

	pr_err("[KCTP]%s: glovemode = %d\n", __func__, glovemode);

	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_glove_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
//	size_t ret = 0;

	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: glovemode OFF\n", __func__);
		nvt_kctp_set_glovemode_setting(KTP_GLOVE_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: glovemode ON\n", __func__);
		nvt_kctp_set_glovemode_setting(KTP_GLOVE_ON);
	}else if(buf[0]=='2'){
		pr_err("[KCTP]%s: glovemode AUTO\n", __func__);
		nvt_kctp_set_glovemode_setting(KTP_GLOVE_AUTO);
	}else{
		pr_err("[KCTP]%s: glovemode INVALID!!\n", __func__);
	}

	pr_err("[KCTP]%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_touch_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	u8 pocketmode = 0;

	pr_err("[KCTP]%s: START\n", __func__);

//	pocketmode = kctp_get_pocketmode_setting();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"pocketmode:", pocketmode);

	pr_err("[KCTP]%s: pocketmode = %d\n", __func__, pocketmode);


	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_touch_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: pocketmode OFF\n", __func__);
//		kctp_set_pocketmode_setting(KTP_POCKET_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: pocketmode ON\n", __func__);
//		kctp_set_pocketmode_setting(KTP_POCKET_ON);
	}else{
		pr_err("[KCTP]%s: pocketmode INVALID!!\n", __func__);
	}

	pr_err("[KCTP]%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_easywake_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	u8 easywake_req = 0;

	pr_err("[KCTP]%s: START\n", __func__);

	easywake_req = nvt_kctp_get_easywake_request();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"easywake_req:", easywake_req);

	pr_err("[KCTP]%s: easywake_req = %d\n", __func__, easywake_req);


	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_easywake_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: easywake_req OFF\n", __func__);
		nvt_kctp_set_easywake_request(KTP_TOUCH_EASYWAKE_REQ_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: easywake_req ON\n", __func__);
		nvt_kctp_set_easywake_request(KTP_TOUCH_EASYWAKE_REQ_ON);
	}else{
		pr_err("[KCTP]%s: easywake_req INVALID!!\n", __func__);
	}

	pr_err("[KCTP]%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_gsm_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	int mode = 0;

	pr_err("[KCTP]%s: START\n", __func__);

//	mode = kctp_get_gsmmode_setting();

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"GSM mode:", mode);

	pr_err("[KCTP]%s: GSM mode = %d\n", __func__, mode);


	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_gsm_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: GSM mode OFF\n", __func__);
//		kctp_set_gsmmode_setting(KTP_GSMMODE_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: GSM mode ON\n", __func__);
//		kctp_set_gsmmode_setting(KTP_GSMMODE_ON);
	}else{
		pr_err("[KCTP]%s: GSM mode INVALID!!\n", __func__);
	}

	pr_err("[KCTP]%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_charger_armor_mode_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	int mode = 0;

	pr_err("[KCTP]%s: START\n", __func__);

	mode = ktp_charge_mode;

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"%s %d\n", 
		"charge mode:", mode);

	pr_err("[KCTP]%s: charge mode = %d\n", __func__, mode);


	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static ssize_t ktp_drv_charger_armor_mode_store(struct device *dev,
		struct device_attribute *attr, const char *buf, size_t size)
{
	pr_err("[KCTP]%s: START\n", __func__);

	if(buf[0]=='0'){
		pr_err("[KCTP]%s: charge mode OFF\n", __func__);
		kctp_set_chargemode_setting(KTP_CHARGEMODE_OFF);
	}else if(buf[0]=='1'){
		pr_err("[KCTP]%s: charge mode ON\n", __func__);
		kctp_set_chargemode_setting(KTP_CHARGEMODE_ON);
	}else{
		pr_err("[KCTP]%s: charge mode INVALID!!\n", __func__);
	}

	pr_err("[KCTP]%s: END\n", __func__);

	return size;
}

static ssize_t ktp_drv_int_check_test_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	size_t ret = 0;
	int result = 0;
	int i;

	pr_err("[KCTP]%s: START\n", __func__);

	if (!ts) {
		pr_err("[KCTP]%s: ts is null\n", __func__);
		return -ERESTARTSYS;
	}

	if (mutex_lock_interruptible(&ts->lock)) {
		return -ERESTARTSYS;
	}

#if NVT_TOUCH_ESD_PROTECT
	nvt_esd_check_enable(false);
#endif /* #if NVT_TOUCH_ESD_PROTECT */

	ktp_int_check = 0;
	nvt_bootloader_reset();

	mutex_unlock(&ts->lock);

	for (i=0; i<KTP_INT_CHECK_NUM; i++) {
		if (ktp_int_check) {
			pr_err("[KCTP]%s: INT detected\n", __func__);
			result = 1;
			break;
		}
		msleep(KTP_INT_CHECK_WAIT_MS);
	}

	ret = snprintf(buf, KTP_MAX_PRBUF_SIZE, 
		"Result:[%s] (ret=%d)\n", 
		result?"OK":"NG", result);

	pr_err("[KCTP]%s: INT Pin check result = %d\n", __func__, result);


	pr_err("[KCTP]%s: END\n", __func__);

	return ret;
}

static DEVICE_ATTR(ktp_drv_name, 0644, ktp_drv_name_show, NULL);
static DEVICE_ATTR(ktp_drv_testmode, 0644, ktp_drv_testmode_show, ktp_drv_testmode_store);
static DEVICE_ATTR(ktp_drv_ctrl, 0644, ktp_drv_ctrl_show, ktp_drv_ctrl_store);
static DEVICE_ATTR(ktp_drv_event_ctrl, 0644, ktp_drv_event_ctrl_show, ktp_drv_event_ctrl_store);
static DEVICE_ATTR(ktp_drv_glove_mode, 0644, ktp_drv_glove_mode_show, ktp_drv_glove_mode_store);
static DEVICE_ATTR(ktp_drv_touch_mode, 0644, ktp_drv_touch_mode_show, ktp_drv_touch_mode_store);
static DEVICE_ATTR(ktp_drv_easywake_mode, 0644, ktp_drv_easywake_mode_show, ktp_drv_easywake_mode_store);
static DEVICE_ATTR(ktp_drv_gsm_mode, 0644, ktp_drv_gsm_mode_show, ktp_drv_gsm_mode_store);
static DEVICE_ATTR(ktp_drv_charger_armor_mode, 0644, ktp_drv_charger_armor_mode_show, ktp_drv_charger_armor_mode_store);
static DEVICE_ATTR(ktp_drv_int_check_test, 0644, ktp_drv_int_check_test_show, NULL);

static struct attribute *ktp_attrs[] = {
	&dev_attr_ktp_drv_name.attr,
	&dev_attr_ktp_drv_testmode.attr,
	&dev_attr_ktp_drv_ctrl.attr,
	&dev_attr_ktp_drv_event_ctrl.attr,
	&dev_attr_ktp_drv_glove_mode.attr,
	&dev_attr_ktp_drv_touch_mode.attr,
	&dev_attr_ktp_drv_easywake_mode.attr,
	&dev_attr_ktp_drv_gsm_mode.attr,
	&dev_attr_ktp_drv_charger_armor_mode.attr,
	&dev_attr_ktp_drv_int_check_test.attr,
	NULL
};

static const struct attribute_group ktp_attr_group = {
	.attrs = ktp_attrs,
};


static int ktp_open(struct inode *inode, struct file *file)
{
	struct kc_ts_data *ts =
		container_of(inode->i_cdev, struct kc_ts_data, device_cdev);
	pr_err("[KCTP]%s() is called.\n", __func__);

	file->private_data = ts;
	return 0;
};

static int ktp_release(struct inode *inode, struct file *file)
{
	pr_err("[KCTP]%s() is called.\n", __func__);
	file->private_data = NULL;
	return 0;
};

static long ktp_ioctl(struct file *file, unsigned int cmd,
						unsigned long arg)
{
	struct kc_ts_data *ts = (struct kc_ts_data *)file->private_data;
//	struct device *dev = ts->dev;
	long err = 0;

	pr_err("[KCTP]%s() is called.\n", __func__);

	if (!ts) {
		pr_err("[KCTP]%s: kc_ts data is not set.\n", __func__);
		return -EINVAL;
	}

	switch (cmd) {
	default:
		pr_err("[KCTP]%s: cmd error[%X]\n", __func__, cmd);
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

static int ktp_drv_init(struct kc_ts_data *ktp, struct device *dev)
{
	u32 value;
	struct device_node *np = dev->of_node;
	int rc = 0;

	pr_err("[KCTP]%s\n", __func__);

	if (!ktp) {
		pr_err("[KCTP]%s ktp_drv_data NULL", __func__);
		return 0;
	}

	ktp->glove_valid = of_property_read_bool(np, "kc,glove_valid");
	ktp->charger_armor_valid = of_property_read_bool(np, "kc,charger_armor_valid");
	ktp->easywake_valid = of_property_read_bool(np, "kc,easywake_valid");

	rc = of_property_read_u32(np, "kc,fw_type", &value);
	if(!rc){
		ktp->fw_type = value;
	}else{
		pr_err("[KCTP]%s fw_type error\n", __func__);
		ktp->fw_type = 0;
	}
	pr_err("[KCTP]%s: glove_valid:%d charger_armor_valid:%d easywake_valid:%d fw_type:%d\n", 
	__func__, ktp->glove_valid, ktp->charger_armor_valid, ktp->easywake_valid, ktp->fw_type);

	atomic_set(&ktp->glove_mode, KTP_GLOVE_OFF);
	atomic_set(&ktp->charge_mode, KTP_CHARGEMODE_OFF);

	return 0;
}

int ktp_drv_probe_novatek(struct device *dev)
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

	ret = ktp_drv_init(ktp, dev);
	if (ret) {
		pr_err("[KCTP]%s: Fail to initial proc.\n", __func__);
	}

	/* Create sysfs */
	ret = ktp_drv_create_sysfs(ktp);
	if (ret) {
		pr_err("[KCTP]%s: Fail to create sysfs.\n", __func__);
		goto err_sysfs;
	}

	pr_err("[KCTP]%s -\n", __func__);

err_sysfs:

	return 0;
}
//EXPORT_SYMBOL(ktp_drv_probe_novatek);

