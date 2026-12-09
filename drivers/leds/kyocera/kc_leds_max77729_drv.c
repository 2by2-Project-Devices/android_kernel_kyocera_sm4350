// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2018-2019, 2021, The Linux Foundation. All rights reserved.
 */
/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2022 KYOCERA Corporation
 */

#include <linux/bitops.h>
#include <linux/device.h>
#include <linux/err.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/leds.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/nvmem-consumer.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/platform_device.h>
#include <linux/pwm.h>
#include <linux/regmap.h>
#include <linux/types.h>

#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>

#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/cdev.h>
#include <linux/i2c.h>
#include <linux/of_device.h>

#define LEDLIGHT_BLINK_NUM		4
typedef struct _t_ledlight_ioctl {
	uint32_t data[LEDLIGHT_BLINK_NUM];
}T_LEDLIGHT_IOCTL;

#define LEDLIGHT			'L'
#define LEDLIGHT_SET_BLINK		_IOW(LEDLIGHT, 0, T_LEDLIGHT_IOCTL)

#define LEDLIGHT_DIS		'D'
#define LEDLIGHT_SET_LED_DIS	_IOW(LEDLIGHT_DIS, 0, T_LEDLIGHT_IOCTL)

//#define TRICOLOR_DEBUG		1
#ifdef TRICOLOR_DEBUG
#define TRICOLOR_DEBUG_LOG( msg, ... ) \
pr_err("[TRICOLOR][%s][D](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#else
#define TRICOLOR_DEBUG_LOG( msg, ... ) \
pr_debug("[TRICOLOR][%s][D](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#endif

#define LEDBLNK_ON(time)	((time < 100) ? 0 :			\
				(time < 500) ? time/100-1 :		\
				(time < 3250) ? (time-500)/250+4 : 15)

#define LEDBLNK_OFF(time)	((time < 1) ? 0x00 :			\
				(time < 500) ? 0x01 :			\
				(time < 5000) ? time/500 :		\
				(time < 8000) ? (time-5000)/1000+10 :	 \
				(time < 12000) ? (time-8000)/2000+13 : 15)

#define TRICOLOR_FORCE_CTRL_MASK		0xFF000000
#define TRICOLOR_RGB_MASK                (0x00FFFFFFu)

#define LEDS_REG_CLEAR		(0x00)
#define LEDS_REG_LEDEN		(0x30)
#define LEDS_REG_BRT_LED1	(0x32)
#define LEDS_REG_BRT_LED2	(0x33)
#define LEDS_REG_BRT_LED3	(0x34)
#define LEDS_REG_BLINK		(0x38)

#define I2C_RETRIES_NUM			5
#define I2C_WRITE_MSG_NUM		1
#define I2C_READ_MSG_NUM		2
#define WRITE_BUF_LEN			2

/* Specified instead of devicetree */
#define I2C_MSG_ADDR            0x66

struct leden_rgb_info {
	char leden;
	char red_current;
	char green_current;
	char blue_current;
};

enum color_table {
	RED=0,
	GREEN,
	BLUE,
	CYAN,
	MAGENTA,
	YELLOW,
	WHITE,
	NONE=-1,
};

struct kc_rgb_info {
	char* 	name;
	int		point;
	struct led_classdev *dev_class;
};

struct kc_led_info {
	struct led_classdev cdev;
	struct miscdevice	mdev;

	uint32_t 		mode;
	uint32_t    		on_time;
	uint32_t    		off_time;
	uint32_t    		off_color;
	int				led_disable;

	struct mutex			request_lock;
	struct platform_device	*dev_node;
	struct i2c_client				*i2c_client;
	struct device					*i2c_dev;
};

static struct kc_led_info *kc_leds_data = NULL;

struct leden_rgb_info info_ledon[7];
struct leden_rgb_info info_ledblink[7];

#ifdef TRICOLOR_DEBUG
static int kled_i2c_read(struct i2c_client *i2c_client, uint8_t uc_reg, uint8_t *read_buf)
{
	int ret = 0;
	int retry = 0;
	struct i2c_msg i2cMsg;
	u8 ucwritebuf[WRITE_BUF_LEN];

	if (i2c_client == NULL) {
		pr_err("[KCLIGHT] %s: fail i2c_client\n");
		return -ENODEV;
	}
	ucwritebuf[0] = uc_reg;
	i2cMsg.addr  = I2C_MSG_ADDR;
	i2cMsg.flags = 0;
	i2cMsg.len   =  1;
	i2cMsg.buf   =  &ucwritebuf[0];

	do {
		ret = i2c_transfer(i2c_client->adapter, &i2cMsg, I2C_WRITE_MSG_NUM);
		TRICOLOR_DEBUG_LOG("%s: i2c_transfer() call end ret=%d\n", __func__, ret);
	} while ((ret != I2C_WRITE_MSG_NUM) && (++retry < I2C_RETRIES_NUM));

	i2c_transfer_buffer_flags(i2c_client, read_buf, 1, I2C_M_RD);

	TRICOLOR_DEBUG_LOG("%s: i2c read reg=0x%02x,value=0x%02x\n", __func__, uc_reg, *read_buf);
	return ret;
}
#endif


static int kled_i2c_write(struct i2c_client *i2c_client, uint8_t uc_reg, uint8_t uc_val)
{
	int ret = 0;
	int retry = 0;
	struct i2c_msg i2cMsg;
	u8 ucwritebuf[WRITE_BUF_LEN];

	if (i2c_client == NULL) {
		pr_err("[KCLIGHT] %s: fail i2c_client\n");
		return -ENODEV;
	}

	ucwritebuf[0] = uc_reg;
	ucwritebuf[1] = uc_val;
	i2cMsg.addr  =  I2C_MSG_ADDR;
	i2cMsg.flags = 0;
	i2cMsg.len   =  sizeof(ucwritebuf);
	i2cMsg.buf   =  &ucwritebuf[0];

	TRICOLOR_DEBUG_LOG("%s: i2c write reg=0x%02x,value=0x%02x\n", __func__, uc_reg, uc_val);

	do {
		ret = i2c_transfer(i2c_client->adapter, &i2cMsg, I2C_WRITE_MSG_NUM);
		TRICOLOR_DEBUG_LOG("%s: i2c_transfer() call end ret=%d\n", __func__, ret);
	} while ((ret != I2C_WRITE_MSG_NUM) && (++retry < I2C_RETRIES_NUM));

	return ret;
}

static enum color_table kc_leds_check_color(int brightness)
{
	int red,green,blue;
	red 	= (brightness & 0x00FF0000) >> 16;
	green 	= (brightness & 0x0000FF00) >> 8;
	blue 	= (brightness & 0x00000FF);

	TRICOLOR_DEBUG_LOG("%s: red=%d, green=%d, blue=%d",__func__, red, green, blue);

	if (red) {
		if (green) {
			if (blue){
				return WHITE;
			}
			return YELLOW;
		} else if (blue) {
			return MAGENTA;
		} else {
			return RED;
		}
	} else if (green) {
		if(blue) {
			return CYAN;
		}
		return GREEN;
	} else if (blue) {
		return BLUE;
	} else {
		return NONE;
	}
}

static ssize_t led_on_time_show(struct device *dev,
	struct device_attribute *dev_attr, char * buf)
{
	TRICOLOR_DEBUG_LOG("%s: on_time=%d",__func__, kc_leds_data->on_time);
	return sprintf(buf, "on_time=%d\n", kc_leds_data->on_time);
}

static ssize_t led_on_time_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	u32 info;
	int ret;
	ret = kstrtou32(buf, 10, &info);
	if (ret) return ret;

	kc_leds_data->on_time = info;
	TRICOLOR_DEBUG_LOG("%s: on_time=%d",__func__, kc_leds_data->on_time);
	return count;
}

static ssize_t led_off_time_show(struct device *dev,
	struct device_attribute *dev_attr, char * buf)
{
	TRICOLOR_DEBUG_LOG("%s: off_time=%d",__func__, kc_leds_data->off_time);
	return sprintf(buf, "off_time=%d\n", kc_leds_data->off_time);
}

static ssize_t led_off_time_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	u32 off_time;
	int ret;
	ret = kstrtou32(buf, 10, &off_time);
	if (ret) return ret;

	kc_leds_data->off_time = off_time;
	TRICOLOR_DEBUG_LOG("%s: off_time=%d",__func__, kc_leds_data->off_time);
	return count;
}

static DEVICE_ATTR(on_time, 0664, led_on_time_show, led_on_time_store);
static DEVICE_ATTR(off_time, 0664, led_off_time_show, led_off_time_store);

static struct attribute *leds_debug_attrs[] = {
	&dev_attr_on_time.attr,
	&dev_attr_off_time.attr,
	NULL
};

static const struct attribute_group led_reg_attr_group = {
	.attrs = leds_debug_attrs,
};
/*************************************************************************************/

static void kc_leds_set_off(struct kc_led_info *led_info)
{
	TRICOLOR_DEBUG_LOG("%s.",__func__);

	kled_i2c_write(led_info->i2c_client, LEDS_REG_LEDEN, LEDS_REG_CLEAR);
	kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED1, LEDS_REG_CLEAR);
	kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED2, LEDS_REG_CLEAR);
	kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED3, LEDS_REG_CLEAR);
}

static void kc_leds_set_on(struct kc_led_info *led_info, int brightness)
{
	int color;
#ifdef TRICOLOR_DEBUG
	uint8_t read_buff = LEDS_REG_CLEAR;
#endif

	/* check color */
	color = (int)kc_leds_check_color(brightness);

	TRICOLOR_DEBUG_LOG("%s  color=%d ",__func__, color);
	if (color < 0) {
		pr_err("%s(): color error. color=%d", __func__, color);
		kc_leds_set_off(led_info);
		return;
	}

	if(info_ledon != NULL) {
		TRICOLOR_DEBUG_LOG("%s(): info_ledon 0x30. leden=0x%02x",__func__, info_ledon[color].leden);
		TRICOLOR_DEBUG_LOG("%s(): info_ledon 0x32. red_current=0x%02x",__func__, info_ledon[color].red_current);
		TRICOLOR_DEBUG_LOG("%s(): info_ledon 0x33. green_current=0x%02x",__func__, info_ledon[color].green_current);
		TRICOLOR_DEBUG_LOG("%s(): info_ledon 0x34. blue_current=0x%02x",__func__, info_ledon[color].blue_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED1, info_ledon[color].red_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED2, info_ledon[color].green_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED3, info_ledon[color].blue_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_LEDEN, info_ledon[color].leden);

#ifdef TRICOLOR_DEBUG
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BRT_LED1, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BRT_LED2, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BRT_LED3, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_LEDEN, &read_buff);
#endif
	} else {
		TRICOLOR_DEBUG_LOG("%s(): info_ledon is NULL.",__func__);
	}
}

static void kc_leds_set_blink(struct kc_led_info *led_info, int brightness)
{
	int color;
	int value;
#ifdef TRICOLOR_DEBUG
	uint8_t read_buff = LEDS_REG_CLEAR;
#endif

	/* check color */
	color = (int)kc_leds_check_color(brightness);

	TRICOLOR_DEBUG_LOG("%s  color=%d ",__func__, color);
	if (color < 0) {
		pr_err("%s(): color error. color=%d", __func__, color);
		kc_leds_set_off(led_info);
		return;
	}

	if(info_ledblink != NULL) {
		TRICOLOR_DEBUG_LOG("%s(): info_ledblink. on_time=%d, off_time=%d",__func__, kc_leds_data->on_time, kc_leds_data->off_time);
		TRICOLOR_DEBUG_LOG("%s(): info_ledblink 0x30. leden=0x%02x",__func__, info_ledblink[color].leden);
		TRICOLOR_DEBUG_LOG("%s(): info_ledblink 0x32. red_current=0x%02x",__func__, info_ledblink[color].red_current);
		TRICOLOR_DEBUG_LOG("%s(): info_ledblink 0x33. green_current=0x%02x",__func__, info_ledblink[color].green_current);
		TRICOLOR_DEBUG_LOG("%s(): info_ledblink 0x34. blue_current=0x%02x",__func__, info_ledblink[color].blue_current);

		/* on_time, off_time */
		value = (LEDBLNK_ON(kc_leds_data->on_time) << 4) | LEDBLNK_OFF(kc_leds_data->off_time);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BLINK, value);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED1, info_ledblink[color].red_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED2, info_ledblink[color].green_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_BRT_LED3, info_ledblink[color].blue_current);
		kled_i2c_write(led_info->i2c_client, LEDS_REG_LEDEN, info_ledblink[color].leden);

#ifdef TRICOLOR_DEBUG
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BLINK, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BRT_LED1, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BRT_LED2, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_BRT_LED3, &read_buff);
		kled_i2c_read(led_info->i2c_client, LEDS_REG_LEDEN, &read_buff);
#endif
	} else {
		TRICOLOR_DEBUG_LOG("%s(): info_ledblink is NULL.",__func__);
	}
}


static void kc_read_leden_devicetree_info(struct device *pdev, struct leden_rgb_info *led_dt, char *cmd_key)
{
	int i = 0;
	const char *dt_data_p;
	int dt_data_len = 0;

	TRICOLOR_DEBUG_LOG("%s.",__func__);

	dt_data_p = of_get_property(pdev->of_node, cmd_key, &dt_data_len);

	for (i=0; i<(dt_data_len); i++) {
		led_dt[i].leden = *(dt_data_p);
		TRICOLOR_DEBUG_LOG("%s: [%s] [%d] leden=0x%x", __func__, cmd_key, i, led_dt[i].leden);
		dt_data_p +=1;
	}
}

static void kc_read_ledval_devicetree_info(struct device *pdev, struct leden_rgb_info *led_dt, char *cmd_key)
{
	int i;
	int j = 0;
	int k = 0;
	const char *dt_data_p;
	int dt_data_len = 0;

	TRICOLOR_DEBUG_LOG("%s.",__func__);
	dt_data_p = of_get_property(pdev->of_node, cmd_key, &dt_data_len);

	for (i=0; i<(dt_data_len); i++) {
		if (k==0) {
			led_dt[j].red_current = *(dt_data_p);
			TRICOLOR_DEBUG_LOG("%s: [%s] [%d] red_ledval=0x%x", __func__, cmd_key, i, led_dt[j].red_current);
		} else if (k ==1) {
			led_dt[j].green_current = *(dt_data_p);
			TRICOLOR_DEBUG_LOG("%s: [%s] [%d] green_ledval=0x%x", __func__, cmd_key, i, led_dt[j].green_current);
		} else if (k ==2) {
			led_dt[j].blue_current = *(dt_data_p);
			TRICOLOR_DEBUG_LOG("%s: [%s] [%d] green_ledval=0x%x", __func__, cmd_key, i, led_dt[j].blue_current);
		}
		k++;
		if (k==3) {
			j++;
			k=0;
		}
		dt_data_p +=1;
	}
}

static int _kc_leds_rgb_set(struct kc_led_info *led_info, int brightness)
{
	if(brightness < 0)
	{
		TRICOLOR_DEBUG_LOG("%s RGB INFO ERROR #1\n",__func__);
		return -1;
	}

	pr_notice("[KCLIGHT] %s: brightness=[0x%x], on_time[%d], off_time[%d]"
		, __func__, brightness, kc_leds_data->on_time, kc_leds_data->off_time);

	if (brightness == 0) {
		kc_leds_set_off(led_info);
	} else {
		if (kc_leds_data->off_time == 0) {
			TRICOLOR_DEBUG_LOG("%s  light on.",__func__);
			kc_leds_set_off(led_info);
			kc_leds_set_on(led_info, brightness);
		} else if ((kc_leds_data->on_time > 0) && (kc_leds_data->off_time > 0)) {
			TRICOLOR_DEBUG_LOG("%s  light blink.",__func__);
			kc_leds_set_off(led_info);
			kc_leds_set_blink(led_info, brightness);
		} else {
			pr_err("%s. time value error is occured. brightness=[0x%x], on_time[%d], off_time[%d]"
				, __func__, brightness, kc_leds_data->on_time, kc_leds_data->off_time);
			kc_leds_set_off(led_info);
		}
	}

	return 0;
}

static void kc_leds_rgb_set(struct led_classdev *led_cdev,
			   enum led_brightness level)
{
	struct kc_led_info *led_info =
		container_of(led_cdev, struct kc_led_info, cdev);
	int brightness = level;
	int force_flag;

	TRICOLOR_DEBUG_LOG("%s.",__func__);

	mutex_lock(&kc_leds_data->request_lock);

	force_flag = (brightness & TRICOLOR_FORCE_CTRL_MASK);
	brightness = (brightness & TRICOLOR_RGB_MASK);

	if (kc_leds_data->led_disable) {
		if (force_flag) {
			pr_notice("[KCLIGHT]%s force_flag is true.\n", __func__);
			_kc_leds_rgb_set(led_info, brightness);
		} else {
			pr_notice("[KCLIGHT]%s led_disable.\n", __func__);
		}
	} else {
		_kc_leds_rgb_set(led_info, brightness);
	}

	mutex_unlock(&kc_leds_data->request_lock);
}

static long kclights_leds_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	void __user *argp = (void __user *)arg;
	int32_t ret = -1;
	T_LEDLIGHT_IOCTL		st_ioctl;

	TRICOLOR_DEBUG_LOG("%s(): [IN]",__func__);

	switch (cmd) {
	case LEDLIGHT_SET_BLINK:
		TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_BLINK",__func__);

		ret = copy_from_user(&st_ioctl,
				argp,
				sizeof(T_LEDLIGHT_IOCTL));
		if (ret) {
			TRICOLOR_DEBUG_LOG("%s(): Error leds_ioctl(cmd = LEDLIGHT_SET_BLINK)", __func__);
			return -EFAULT;
		}

		if ((st_ioctl.data[1]!=0 && st_ioctl.data[2]==0) ||
			(st_ioctl.data[1]==0 && st_ioctl.data[2]!=0)) {
			TRICOLOR_DEBUG_LOG("%s(): Error on/off time parameters invalid", __func__);
			return -EFAULT;
		}

		mutex_lock(&kc_leds_data->request_lock);
		TRICOLOR_DEBUG_LOG("%s(): mutex_lock", __func__);

		kc_leds_data->mode      = st_ioctl.data[0];
		kc_leds_data->on_time   = st_ioctl.data[1];
		kc_leds_data->off_time  = st_ioctl.data[2];
		kc_leds_data->off_color = st_ioctl.data[3];

		TRICOLOR_DEBUG_LOG("prep mode=[%d] on_time=[%d] off_time=[%d] off_color=[0x%08x]",
			kc_leds_data->mode, kc_leds_data->on_time, kc_leds_data->off_time, kc_leds_data->off_color);

		TRICOLOR_DEBUG_LOG("%s(): mutex_unlock", __func__);
		mutex_unlock(&kc_leds_data->request_lock);
		break;

	case LEDLIGHT_SET_LED_DIS:
		TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_LED_DIS",__func__);
		ret = copy_from_user(&st_ioctl,
                      argp,
                      sizeof(T_LEDLIGHT_IOCTL));
		mutex_lock(&kc_leds_data->request_lock);
		TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_LED_DIS mutex_lock", __func__);
		if (st_ioctl.data[0]) {
			TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_LED_DIS. set led_disable=1", __func__);
			kc_leds_data->led_disable = 1;
			_kc_leds_rgb_set(kc_leds_data, 0);
		} else {
			TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_LED_DIS. set led_disable=0", __func__);
			kc_leds_data->led_disable = 0;
		}
		mutex_unlock(&kc_leds_data->request_lock);
		TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_LED_DIS mutex_unlock", __func__);
		break;

	default:
		TRICOLOR_DEBUG_LOG("%s(): default", __func__);
		return -ENOTTY;
	}

	TRICOLOR_DEBUG_LOG("%s(): [OUT]",__func__);
	return 0;
}

static struct file_operations kclights_leds_fops = {
    .owner        = THIS_MODULE,
    .open           = simple_open,
    .unlocked_ioctl = kclights_leds_ioctl,
    .compat_ioctl   = kclights_leds_ioctl,
};

static int kc_leds_max77729_probe(struct i2c_client *client,
	const struct i2c_device_id *i2c_id)
{
	struct i2c_adapter *adapter = to_i2c_adapter(client->dev.parent);
	struct device *dev = &client->dev;
	int rc;

	TRICOLOR_DEBUG_LOG("%s\n",__func__);

	if (!i2c_check_functionality(adapter, I2C_FUNC_SMBUS_BYTE)) {
		pr_err("[KCLIGHT] %s: fail i2c_check_functionality\n", __func__);
		return -EIO;
	}

	kc_leds_data = kzalloc(sizeof(struct kc_led_info), GFP_KERNEL);
	if(!kc_leds_data) {
		pr_err("[KCLIGHT] %s: fail kc_leds_data kzalloc. \n", __func__);
		return -ENOMEM;
	}

	mutex_init(&kc_leds_data->request_lock);

	kc_leds_data->i2c_client = client;
	kc_leds_data->i2c_dev = dev;

	i2c_set_clientdata(client, kc_leds_data);

/* init */
	kc_leds_data->on_time = 0;
	kc_leds_data->off_time = 0;
	kc_leds_data->off_color = 0;

/* sysfs */
	kc_leds_data->cdev.name = "ledinfo";

	kc_leds_data->cdev.brightness_set = kc_leds_rgb_set;
	kc_leds_data->cdev.max_brightness = 0xFFFFFFFF;

	rc = led_classdev_register(&client->dev, &kc_leds_data->cdev);

	if(rc) {
		pr_err("[KCLIGHT] %s: fail led_classdev_register\n", __func__);
		goto probe_error_led_classdev;
	}

	rc += sysfs_create_group(&kc_leds_data->cdev.dev->kobj, &led_reg_attr_group);
	if(rc) {
		pr_err("[KCLIGHT] %s: fail sysfs_create_group\n", __func__);
		goto probe_error_sysfs;
	}

/* ioctrl */
	kc_leds_data->mdev.minor = MISC_DYNAMIC_MINOR;
	kc_leds_data->mdev.name = "leds-ledlight";
	kc_leds_data->mdev.fops = &kclights_leds_fops;

	rc =  misc_register(&kc_leds_data->mdev);
	if(rc) {
		pr_err("[KCLIGHT] %s: fail misc_register\n", __func__);
		goto probe_error_ioctrl;
	}
/* read settings from devicetree*/
	kc_read_leden_devicetree_info(dev,  info_ledon, "leden_on_table");
	kc_read_leden_devicetree_info(dev,  info_ledblink, "leden_blink_table");
	kc_read_ledval_devicetree_info(dev, info_ledon, "ledval_on_table");
	kc_read_ledval_devicetree_info(dev, info_ledblink, "ledval_blink_table");

	return 0;
probe_error_ioctrl:
	sysfs_remove_group(&kc_leds_data->cdev.dev->kobj, &led_reg_attr_group);
probe_error_sysfs:
	led_classdev_unregister(&kc_leds_data->cdev);
probe_error_led_classdev:
	return rc;
}

static int kc_leds_max77729_remove(struct i2c_client *client)
{
	led_classdev_unregister(&kc_leds_data->cdev);
	sysfs_remove_group(&kc_leds_data->cdev.dev->kobj, &led_reg_attr_group);
	return 0;
}

static void kc_leds_max77729_shutdown(struct i2c_client *client)
{
	mutex_lock(&kc_leds_data->request_lock);
	kc_leds_set_off(kc_leds_data);
	mutex_unlock(&kc_leds_data->request_lock);
}

static const struct i2c_device_id kc_led_id[] = {
	{ "kc_leds_max77729", 0 },
	{ }
};
MODULE_DEVICE_TABLE(i2c, kc_led_id);

static const struct of_device_id kc_led_of_match[] = {
	{ .compatible = "kc,kc_leds_max77729", },
	{}
};
MODULE_DEVICE_TABLE(of, kc_led_of_match);

static struct i2c_driver kc_leds_max77729_driver = {
	.driver = {
		   	.name = "kc_leds_max77729",
		   	.owner = THIS_MODULE,
			.of_match_table = kc_led_of_match,
		   },
	.probe = kc_leds_max77729_probe,
	.remove = kc_leds_max77729_remove,
	.shutdown = kc_leds_max77729_shutdown,
	.id_table = kc_led_id,
};

static int __init kc_leds_max77729_init(void)
{
	int ret =0;

	TRICOLOR_DEBUG_LOG("%s",__func__);

	if (i2c_add_driver(&kc_leds_max77729_driver)) {
		pr_err("[KCLIGHT] %s: Failed to register driver\n", __func__);
		return -ENODEV;
	}

	return ret;
}

static void __exit kc_leds_max77729_exit(void)
{
	i2c_del_driver(&kc_leds_max77729_driver);
}

late_initcall(kc_leds_max77729_init);
module_exit(kc_leds_max77729_exit);

MODULE_AUTHOR("Kyocera Inc.");
MODULE_DESCRIPTION("LED driver for MAXIM77729 chip");
MODULE_LICENSE("GPL");
MODULE_ALIAS("kc-leds-max77729");



