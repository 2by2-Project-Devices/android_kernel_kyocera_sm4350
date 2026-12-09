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

#ifndef __KTP_DRV_PARADE_H__
#define __KTP_DRV_PARADE_H__

#include <linux/types.h>
#include <linux/input.h>
#include <linux/device.h>
#include <linux/cdev.h>

#define KTP_RET_OK                  "[OK]"
#define KTP_RET_NG                  "[NG]"
#define KTP_MAX_PRBUF_SIZE       PAGE_SIZE		// 1024*4

#define KTP_MAX_AREA_SIZE        (20)
#define KTP_MAX_PRESSURE_SIZE    (250)

#define KTP_GLOVE_OFF		0
#define KTP_GLOVE_ON		1
#define KTP_GLOVE_AUTO		2

#define KTP_POCKET_OFF		0
#define KTP_POCKET_ON		1

#define KTP_GSMMODE_OFF		0
#define KTP_GSMMODE_ON		1

#define BLANK   1
#define UNBLANK 0

enum ktp_power_state {
	KTP_POWER_STATE_INIT = -1,
	KTP_POWER_STATE_PWROFF_ON = 0,
	KTP_POWER_STATE_PWRON_OFF = 1,
	KTP_POWER_STATE_EXIT_LPWG = 2,
	KTP_POWER_STATE_ENTER_LPWG = 3,
};

enum ktp_touch_easywake_req {
	KTP_TOUCH_EASYWAKE_REQ_OFF,
	KTP_TOUCH_EASYWAKE_REQ_ON,
	KTP_TOUCH_EASYWAKE_REQ_MAX
};

#define KTP_DRV_SYSFS_LOGLEVEL			1

#define KTP_DEV_LOG(fmt, arg...)		if(ts_log_level & 0x01) pr_info(fmt, ## arg)

struct kc_ts_data {
	struct input_dev			*input;
	struct device				*dev;
	struct class				*device_class;
	dev_t						device_major;
	struct cdev					device_cdev;
	struct ktp_factory_operations		*factops;
	void						*vdata;
	struct mutex				lock;
	struct workqueue_struct		*wq;
	struct delayed_work			esdwork;
};

struct ktp_factory_operations {
	ssize_t (*ktp_fw_version_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_fw_version_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_fw_mode_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_fw_mode_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_fw_upgrade_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_fw_upgrade_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_test_mode_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_test_mode_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_test_short_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_test_short_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_test_calibrate_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_test_calibrate_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_test_open_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_test_open_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_test_noise_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_test_noise_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_test_reset_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_test_reset_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
	ssize_t (*ktp_check_idac_data_show_func)(struct device *dev, struct device_attribute *attr, char *buf);
	ssize_t (*ktp_check_idac_data_store_func)(struct device *dev, struct device_attribute *attr, const char *buf, size_t size);
};

//unsigned int ts_log_level;
void ktp_drv_set_factory_ops(struct ktp_factory_operations *ops);

extern void kctp_ctl_ts_event_control_set(bool enable);
extern bool kctp_ctl_ts_event_control_get(void);
extern void kctp_set_glovemode_setting(int mode);
extern u8 kctp_get_glovemode_setting(void);
extern void kctp_set_pocketmode_setting(int mode);
extern u8 kctp_get_pocketmode_setting(void);
extern void kctp_set_easywake_request(int mode);
extern u8 kctp_get_easywake_request(void);

extern void kctp_set_gsmmode_setting(int onoff);
extern int kctp_get_gsmmode_setting(void);

#endif /* __KTP_DRV_PARADE_H__ */
