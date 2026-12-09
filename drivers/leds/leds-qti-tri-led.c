// SPDX-License-Identifier: GPL-2.0-only
/*
 * Copyright (c) 2018-2019, 2021, The Linux Foundation. All rights reserved.
 */
/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2021 KYOCERA Corporation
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

//#ifdef KCLIGHT_CUST
#include <uapi/linux/kclight_uapi.h>
//#include "kyocera/kc_leds_drv.h"
#include <linux/slab.h>
#include <linux/fs.h>
#include <linux/uaccess.h>
#include <linux/miscdevice.h>
//#endif

#define TRILED_REG_TYPE			0x04
#define TRILED_REG_SUBTYPE		0x05
#define TRILED_REG_EN_CTL		0x46

/* TRILED_REG_EN_CTL */
#define TRILED_EN_CTL_MASK		GENMASK(7, 5)
#define TRILED_EN_CTL_MAX_BIT		7

#define TRILED_TYPE			0x19
#define TRILED_SUBTYPE_LED3H0L12	0x02
#define TRILED_SUBTYPE_LED2H0L12	0x03
#define TRILED_SUBTYPE_LED1H2L12	0x04

#define TRILED_NUM_MAX			3

#define PWM_PERIOD_DEFAULT_NS		1000000

struct pwm_setting {
	u64	pre_period_ns;
	u64	period_ns;
	u64	duty_ns;
};

struct led_setting {
	u64			on_ms;
	u64			off_ms;
	enum led_brightness	brightness;
	bool			blink;
	bool			breath;
};

struct qpnp_led_dev {
	struct led_classdev	cdev;
	struct pwm_device	*pwm_dev;
	struct pwm_setting	pwm_setting;
	struct led_setting	led_setting;
	struct qpnp_tri_led_chip	*chip;
	struct mutex		lock;
	const char		*label;
	const char		*default_trigger;
	u8			id;
	bool			blinking;
	bool			breathing;
};

struct qpnp_tri_led_chip {
	struct device		*dev;
	struct regmap		*regmap;
	struct qpnp_led_dev	*leds;
	struct nvmem_device	*pbs_nvmem;
	struct mutex		bus_lock;
	int			num_leds;
	u16			reg_base;
	u8			subtype;
	u8			bitmap;
};
#ifdef KCLIGHT_CUST
#define TRICOLOR_DEBUG			0

#if TRICOLOR_DEBUG
#define TRICOLOR_DEBUG_LOG( msg, ... ) \
pr_err("[TRICOLOR][%s][D](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#else
#define TRICOLOR_DEBUG_LOG( msg, ... ) \
pr_debug("[TRICOLOR][%s][D](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#endif

#define LED_NUM 3

enum led_colors {
	RED,
	GREEN,
	BLUE,
	CYAN,
	MAGENTA,
	YELLOW,
	WHITE,
	COLOR_MAX
};

struct kc_rgb_info{
	char* 	name;
	int		point;
	struct led_classdev *dev_class;
};

struct kc_led_info {
	struct led_classdev cdev;
	struct mutex		request_lock;
	//struct work_struct 	work;
	struct miscdevice	mdev;
	uint32_t    		mode;
	uint32_t    		on_time;
	uint32_t    		off_time;
	uint32_t    		off_color;
	int    	         	rgb_current[COLOR_MAX][LED_NUM];
	bool				blue_support;
	int					org_if_enable;
	int					led_disable; /* 0: disable 1:enable */
	bool				lpg_en;
};

static uint32_t kled_onoff_time = 0;
static int kled_brightness_req = 0;

static char color_dt_prop_name[COLOR_MAX][16] = {
	"kc,rled-current",
	"kc,gled-current",
	"kc,bled-current",
	"kc,cled-current",
	"kc,mled-current",
	"kc,yled-current",
	"kc,wled-current"
};

#define LEDLIGHT_BLINK_NUM		4
typedef struct _t_ledlight_ioctl {
	uint32_t data[LEDLIGHT_BLINK_NUM];
}T_LEDLIGHT_IOCTL;

#define LEDLIGHT			'L'
#define LEDLIGHT_SET_BLINK		_IOW(LEDLIGHT, 0, T_LEDLIGHT_IOCTL)

#define LEDLIGHT_DIS		'D'
#define LEDLIGHT_SET_LED_DIS	_IOW(LEDLIGHT_DIS, 0, T_LEDLIGHT_IOCTL)

#define TRICOLOR_RGB_COLOR_RED			0x00FF0000
#define TRICOLOR_RGB_COLOR_GREEN		0x0000FF00
#define TRICOLOR_RGB_COLOR_BLUE			0x000000FF

#define TRICOLOR_RGB_MAX_BRIGHT_VAL      (0xFFFFFFFFu)
#define TRICOLOR_RGB_GET_R(color)        (((color) & 0x00FF0000u) >> 16)
#define TRICOLOR_RGB_GET_G(color)        (((color) & 0x0000FF00u) >> 8 )
#define TRICOLOR_RGB_GET_B(color)        (((color) & 0x000000FFu) >> 0 )
#define TRICOLOR_RGB_MASK                (0x00FFFFFFu)
#define TRICOLOR_RGB_OFF                 (0x00000000u)

#define TRICOLOR_FORCE_CTRL_MASK		0xFF000000


static struct kc_rgb_info kc_rgb_data[LED_NUM];
static struct kc_led_info *kc_leds_data;

static int led_force_off_enable = 0;

static int qpnp_tri_led_set_brightness(struct led_classdev *led_cdev,
		enum led_brightness brightness);
static int qpnp_tri_led_set_blink(struct led_classdev *led_cdev,
		unsigned long *on_ms, unsigned long *off_ms);

void kc_leds_qti_led_info_get(int num , struct led_classdev *data)
{
	int i;

	TRICOLOR_DEBUG_LOG("[KCLIGHT]%s num=%d",__func__, num);

	for(i = 0 ; i < LED_NUM ; i++)
	{
		TRICOLOR_DEBUG_LOG("[KCLIGHT]%s i=%d kcrgb_name=%s dataname=%s", __func__, i, kc_rgb_data[i].name, data->name);

		if(strcmp(kc_rgb_data[i].name , data->name) == 0)
		{
			TRICOLOR_DEBUG_LOG("[KCLIGHT]%s comp ok", __func__);
			kc_rgb_data[i].dev_class = data;
			kc_rgb_data[i].point = num;
		}
	}
}

static void kc_leds_get_rgb_current(int brightness, int *red, int *green, int *blue)
{
	int *rgb_current = NULL;
	int new_brightnes = 0;

	brightness &= 0x00FFFFFF;
	TRICOLOR_DEBUG_LOG("%s brightness=%x",__func__, brightness);

	if ((brightness&0x00FF0000) != 0) {
		new_brightnes |= (0xFF << 16);
	}
	if ((brightness&0x0000FF00) != 0) {
		new_brightnes |= (0xFF << 8);
	}
	if ((brightness&0x000000FF) != 0) {
		new_brightnes |= 0xFF;
	}

	TRICOLOR_DEBUG_LOG("%s new_brightnes=%x",__func__, new_brightnes);

	switch (new_brightnes) {
	case 0x00FF0000: /* RED */
		rgb_current = kc_leds_data->rgb_current[RED];
		break;
	case 0x0000FF00: /* GREEN */
		rgb_current = kc_leds_data->rgb_current[GREEN];
		break;
	case 0x000000FF: /* BLUE */
		rgb_current = kc_leds_data->rgb_current[BLUE];
		break;
	case 0x0000FFFF: /* CYAN */
		rgb_current = kc_leds_data->rgb_current[CYAN];
		break;
	case 0x00FF00FF: /* MAGENTA */
		rgb_current = kc_leds_data->rgb_current[MAGENTA];
		break;
	case 0x00FFFF00: /* YELLOW */
		rgb_current = kc_leds_data->rgb_current[YELLOW];
		break;
	case 0x00FFFFFF: /* WHITE */
		rgb_current = kc_leds_data->rgb_current[WHITE];
		break;
	default:
		pr_err("[KCLIHGHT] %s: error", __func__);
		break;
	}

	if (rgb_current) {
		*red   = rgb_current[0];
		*green = rgb_current[1];
		*blue  = rgb_current[2];
	} else {
		*red   = 0;
		*green = 0;
		*blue  = 0;
	}

	TRICOLOR_DEBUG_LOG("%s red=%d green=%d blue=%d",__func__, *red , *green , *blue );
}

static int _kc_leds_rgb_set(int brightness)
{
	int red,green,blue;

	unsigned long on_timer = kc_leds_data->on_time;
	unsigned long off_timer = kc_leds_data->off_time;

	TRICOLOR_DEBUG_LOG("[KCLIGHT]%s brightness=%d point[0]=%d", __func__, brightness, kc_rgb_data[0].point);
	kled_brightness_req = brightness;

	if(kc_rgb_data[0].point == -1 || kc_rgb_data == NULL || brightness < 0)
	{
		TRICOLOR_DEBUG_LOG("%s RGB INFO ERROR\n",__func__);
		return -1;
	}
	
	red 	= (brightness & 0x00FF0000) >> 16;
	green 	= (brightness & 0x0000FF00) >> 8;
	blue 	= (brightness & 0x000000FF);
	
	TRICOLOR_DEBUG_LOG("%s color = %x red = %x green = %x blue = %x",__func__, brightness , red , green , blue );

	kc_leds_get_rgb_current(brightness, &red, &green, &blue);

	if(kc_leds_data->blue_support == false && green == 0 && blue > 0)
		green = blue;

	if(kc_leds_data->off_time == 0)
	{
		qpnp_tri_led_set_brightness(kc_rgb_data[0].dev_class , red );
		qpnp_tri_led_set_brightness(kc_rgb_data[1].dev_class , green );

		if(kc_leds_data->blue_support == true && kc_rgb_data[2].point != -1)
		{
			qpnp_tri_led_set_brightness(kc_rgb_data[2].dev_class , blue );
		}
	}
	else
	{
		qpnp_tri_led_set_brightness(kc_rgb_data[0].dev_class , 0 );
		qpnp_tri_led_set_brightness(kc_rgb_data[1].dev_class , 0 );

		if(kc_leds_data->blue_support == true && kc_rgb_data[2].point != -1)
		{
			qpnp_tri_led_set_brightness(kc_rgb_data[2].dev_class , 0 );
		}

		if(red)
		{
			qpnp_tri_led_set_blink(kc_rgb_data[0].dev_class,&on_timer,&off_timer);
		}
		if(green)
		{
			qpnp_tri_led_set_blink(kc_rgb_data[1].dev_class,&on_timer,&off_timer);
		}

		if(kc_leds_data->blue_support == true && kc_rgb_data[2].point != -1)
		{
			if(blue)
			{
				qpnp_tri_led_set_blink(kc_rgb_data[2].dev_class,&on_timer,&off_timer);
			}
		}
	}

	return 0;
}

static void kc_leds_rgb_set(struct led_classdev *led_cdev,
			   enum led_brightness level)
{
	int brightness = level;
	int force_flag;

	TRICOLOR_DEBUG_LOG("%s level = %x",__func__, level );

	mutex_unlock(&kc_leds_data->request_lock);

	force_flag = (brightness & TRICOLOR_FORCE_CTRL_MASK);
	brightness = (brightness & TRICOLOR_RGB_MASK);

	pr_notice("[KCLIGHT] %s: level=%x brightness=%x force_flag=%x led_disable=%d\n",
			__func__, level, brightness, force_flag, kc_leds_data->led_disable);

	if ((kc_leds_data->led_disable) && !force_flag) {
		pr_notice("[KCLIGHT]%s led_disable %x\n", __func__, level);
	} else {
		_kc_leds_rgb_set(brightness);
	}

	mutex_unlock(&kc_leds_data->request_lock);
}

static int kc_leds_flash_current_set(int color, int *led_current)
{
	TRICOLOR_DEBUG_LOG("%s: + RGB color=%d current=%d %d %dSET.",
			__func__, color, *led_current, *(led_current+1), *(led_current+2));

	kc_leds_data->rgb_current[color][RED]   = *led_current;
	kc_leds_data->rgb_current[color][GREEN] = *(led_current+1);
	kc_leds_data->rgb_current[color][BLUE]  = *(led_current+2);

	TRICOLOR_DEBUG_LOG("%s: - RGB color=%d current=%d %d %dSET.",
			__func__,
			color,
			kc_leds_data->rgb_current[color][RED],
			kc_leds_data->rgb_current[color][GREEN],
			kc_leds_data->rgb_current[color][BLUE]);

	return 0;
}

static ssize_t led_org_if_enable_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	u32 enable;
	int ret;

	ret = kstrtou32(buf, 10, &enable);
	if (ret)
		return ret;

	if (enable) {
		kc_leds_data->org_if_enable = 1;
	} else {
		kc_leds_data->org_if_enable = 0;
	}

	return count;
}

static ssize_t led_org_if_enable_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", kc_leds_data->org_if_enable);
}

static ssize_t led_rgb_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	u32 color_info;
	int ret;

	ret = kstrtou32(buf, 10, &color_info);
	
	if (ret)
		return ret;
	
	_kc_leds_rgb_set(color_info);

	return count;
}

static ssize_t led_force_off_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	u32 enable;
	int ret;

	ret = kstrtou32(buf, 10, &enable);
	if (ret)
		return ret;

	if (enable) {
		led_force_off_enable = 1;
	} else {
		led_force_off_enable = 0;
	}

	return count;
}

static ssize_t led_force_off_show(struct device *dev,
		struct device_attribute *attr, char *buf)
{
	return snprintf(buf, PAGE_SIZE, "%d\n", led_force_off_enable);
}

static DEVICE_ATTR(rgb, 0664, NULL, led_rgb_store);
static DEVICE_ATTR(force_off, 0664, led_force_off_show, led_force_off_store);
static DEVICE_ATTR(org_if_enable, 0664, led_org_if_enable_show, led_org_if_enable_store);

static struct attribute *led_rgb_attrs[] = {
	&dev_attr_rgb.attr,
	&dev_attr_force_off.attr,
	&dev_attr_org_if_enable.attr,
	NULL
};

static const struct attribute_group led_rgb_attr_group = {
	.attrs = led_rgb_attrs,
};

static long kclights_leds_ioctl(struct file *filp, unsigned int cmd, unsigned long arg)
{
	void __user *argp = (void __user *)arg;
	int32_t ret = -1;
	T_LEDLIGHT_IOCTL		st_ioctl;
	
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
			kc_leds_data->led_disable = 1;
			_kc_leds_rgb_set(0);
		} else {
			kc_leds_data->led_disable = 0;
		}
		mutex_unlock(&kc_leds_data->request_lock);
        TRICOLOR_DEBUG_LOG("%s(): LEDLIGHT_SET_LED_DIS mutex_unlock", __func__);
		break;
    default:
        TRICOLOR_DEBUG_LOG("%s(): default", __func__);
        return -ENOTTY;
    }

    return 0;
}

static struct file_operations kclights_leds_fops = {
    .owner        = THIS_MODULE,
	.open           = simple_open,
    .unlocked_ioctl = kclights_leds_ioctl,
    .compat_ioctl   = kclights_leds_ioctl,
};

static int kc_leds_probe(struct qpnp_tri_led_chip *chip)
{
	int rc;
	int i;
	struct qpnp_led_dev *led;
	struct device *dev;
	u32 cur_array[LED_NUM];
	char *prop_name;

	dev = chip->dev;

	kc_leds_data = kzalloc(sizeof(struct kc_led_info), GFP_KERNEL);
	
	if(!kc_leds_data)
		return -ENOMEM;

	mutex_init(&kc_leds_data->request_lock);

	dev_set_drvdata(dev, kc_leds_data);

	kc_leds_data->cdev.name = "ledinfo";

	kc_leds_data->cdev.brightness_set = kc_leds_rgb_set;
	kc_leds_data->cdev.max_brightness = 0xFFFFFFFF;
	
	kc_leds_data->on_time = 0;
	kc_leds_data->off_time = 0;
	
	kc_leds_data->mdev.minor = MISC_DYNAMIC_MINOR;
	kc_leds_data->mdev.name = "leds-ledlight";
	kc_leds_data->mdev.fops = &kclights_leds_fops;
	rc =  misc_register(&kc_leds_data->mdev);
		
	kc_leds_data->lpg_en = of_property_read_bool(dev->of_node, "lpg_enabled");
	TRICOLOR_DEBUG_LOG("%s lpg_en=%d", __func__, kc_leds_data->lpg_en);

	kc_leds_data->blue_support = of_property_read_bool(dev->of_node, "blue_support");
	TRICOLOR_DEBUG_LOG("%s blue_support=%d", __func__, kc_leds_data->blue_support);

	if(kc_leds_data->blue_support == false)
		TRICOLOR_DEBUG_LOG("%s BLUE NOT SUPPORT",__func__);

	kc_leds_data->org_if_enable = 0;
	kc_leds_data->led_disable = 0;

	rc = led_classdev_register(dev, &kc_leds_data->cdev);
	if(rc > 0) {
		pr_err("[KCLIGHT]%s sysfs register error\n", __func__);
		goto probe_error;
	}

	rc = 0;
	rc += sysfs_create_group(&kc_leds_data->cdev.dev->kobj, &led_rgb_attr_group);

	if(rc > 0)
		goto probe_error;

	for (i = 0; i < COLOR_MAX; i++) {
		prop_name = color_dt_prop_name[i];
		TRICOLOR_DEBUG_LOG("%s LED prop_name=%s",__func__, prop_name);

		rc = of_property_read_u32_array(dev->of_node,
				prop_name, cur_array, LED_NUM);
		TRICOLOR_DEBUG_LOG("%s color=%d current=%d %d %d",
				__func__, i, cur_array[0], cur_array[1], cur_array[2]);
		if (rc) {
			TRICOLOR_DEBUG_LOG("[KCLIGHT] %s: red current read error");
			goto probe_error;
		}
		kc_leds_flash_current_set(i, cur_array);
	}

	memset(kc_rgb_data, 0, sizeof(kc_rgb_data));
	kc_rgb_data[0].name = "red";
	kc_rgb_data[0].point = -1;

	kc_rgb_data[1].name = "green";
	kc_rgb_data[1].point = -1;	

	kc_rgb_data[2].name = "blue";
	kc_rgb_data[2].point = -1;		

	for (i = 0; i < chip->num_leds; i++) {
		led = &chip->leds[i];
		kc_leds_qti_led_info_get(i, &led->cdev);
	}

	TRICOLOR_DEBUG_LOG("%s(): [OUT]",__func__);

	return 0;
	
probe_error:
	led_classdev_unregister(&kc_leds_data->cdev);
	TRICOLOR_DEBUG_LOG("%s PROBE ERROR",__func__);
	return rc;

}

static int kc_test_qpnp_tri_led_set_brightness(struct led_classdev *led_cdev,
		enum led_brightness brightness)
{
	int rc = 0;

	pr_notice("[KCLIGHT]%s name=%s brightness=%x org_if_enable=%d\n",
				__func__, led_cdev->name, brightness, kc_leds_data->org_if_enable);
	if (kc_leds_data->org_if_enable) {
		rc = qpnp_tri_led_set_brightness(led_cdev, brightness);
	}

	return rc;
}

static int kc_test_qpnp_tri_led_set_blink(struct led_classdev *led_cdev,
		unsigned long *on_ms, unsigned long *off_ms)
{
	int rc = 0;

	if (!led_cdev) {
		return 0;
	}
	if (!on_ms) {
		return 0;
	}
	if (!off_ms) {
		return 0;
	}

	return rc;
}

#endif /* KCLIGHT_CUST */

static int qpnp_tri_led_read(struct qpnp_tri_led_chip *chip, u16 addr, u8 *val)
{
	int rc;
	unsigned int tmp;

	mutex_lock(&chip->bus_lock);
	rc = regmap_read(chip->regmap, chip->reg_base + addr, &tmp);
	if (rc < 0)
		dev_err(chip->dev, "Read addr 0x%x failed, rc=%d\n", addr, rc);
	else
		*val = (u8)tmp;
	mutex_unlock(&chip->bus_lock);

	return rc;
}

static int qpnp_tri_led_masked_write(struct qpnp_tri_led_chip *chip,
				u16 addr, u8 mask, u8 val)
{
	int rc;

	mutex_lock(&chip->bus_lock);
	rc = regmap_update_bits(chip->regmap, chip->reg_base + addr, mask, val);
	if (rc < 0)
		dev_err(chip->dev, "Update addr 0x%x to val 0x%x with mask 0x%x failed, rc=%d\n",
					addr, val, mask, rc);
	mutex_unlock(&chip->bus_lock);

	return rc;
}

static int __tri_led_config_pwm(struct qpnp_led_dev *led,
				struct pwm_setting *pwm)
{
	struct pwm_state pstate;
	int rc;

	pwm_get_state(led->pwm_dev, &pstate);
	pstate.enabled = !!(pwm->duty_ns != 0);
	pstate.period = pwm->period_ns;
	pstate.duty_cycle = pwm->duty_ns;
	pstate.output_type = led->led_setting.breath ?
		PWM_OUTPUT_MODULATED : PWM_OUTPUT_FIXED;

#ifdef KCLIGHT_CUST
	if (kc_leds_data->lpg_en) {
		pr_err("[KCLIGHT]%s:lpg_en kled_onoff_time=%d\n", __func__, kled_onoff_time);
		if (kled_onoff_time >= 5000) {
			pr_err("[KCLIGHT]%s: 5s or more\n", __func__);
			pstate.polarity = 3;
			kled_onoff_time = 0;
		} else if (kled_onoff_time >= 2000) {
			pr_err("[KCLIGHT]%s: 2s or more\n", __func__);
			pstate.polarity = 2;
			kled_onoff_time = 0;
		} else if (kled_onoff_time >= 500) {
			pr_err("[KCLIGHT]%s: 500ms or more\n", __func__);
			pstate.polarity = 1;
			kled_onoff_time = 0;
		} else {
			pr_err("[KCLIGHT]%s: Less than 500ms\n", __func__);
			pstate.polarity = 0;
			pr_err("[KCLIGHT]%s: duty_cycle=%x\n", __func__, pstate.duty_cycle);
			kled_onoff_time = 0;
		}
	}
#endif /* KCLIGHT_CUST */

	rc = pwm_apply_state(led->pwm_dev, &pstate);

	if (rc < 0)
		dev_err(led->chip->dev, "Apply PWM state for %s led failed, rc=%d\n",
					led->cdev.name, rc);

	return rc;
}

#define PBS_ENABLE	1
#define PBS_DISABLE	2
#define PBS_ARG		0x42
#define PBS_TRIG_CLR	0xE6
#define PBS_TRIG_SET	0xE5
static int __tri_led_set(struct qpnp_led_dev *led)
{
	int rc = 0;
	u8 val = 0, mask = 0, pbs_val;
	u8 prev_bitmap;

	rc = __tri_led_config_pwm(led, &led->pwm_setting);
	if (rc < 0) {
		dev_err(led->chip->dev, "Configure PWM for %s led failed, rc=%d\n",
					led->cdev.name, rc);
		return rc;
	}

	mask |= 1 << (TRILED_EN_CTL_MAX_BIT - led->id);

	if (led->pwm_setting.duty_ns == 0)
		val = 0;
	else
		val = mask;

	if (led->chip->subtype == TRILED_SUBTYPE_LED2H0L12 &&
		led->chip->pbs_nvmem) {
		/*
		 * Control BOB_CONFIG_EXT_CTRL2_FORCE_EN for HR_LED through
		 * PBS trigger. PBS trigger for enable happens if any one of
		 * LEDs are turned on. PBS trigger for disable happens only
		 * if both LEDs are turned off.
		 */

		prev_bitmap = led->chip->bitmap;
		if (val)
			led->chip->bitmap |= (1 << led->id);
		else
			led->chip->bitmap &= ~(1 << led->id);

		if (!(led->chip->bitmap & prev_bitmap)) {
			pbs_val = led->chip->bitmap ? PBS_ENABLE : PBS_DISABLE;
			rc = nvmem_device_write(led->chip->pbs_nvmem, PBS_ARG,
				1, &pbs_val);
			if (rc < 0) {
				dev_err(led->chip->dev, "Couldn't set PBS_ARG, rc=%d\n",
					rc);
				return rc;
			}

			pbs_val = 1;
			rc = nvmem_device_write(led->chip->pbs_nvmem,
				PBS_TRIG_CLR, 1, &pbs_val);
			if (rc < 0) {
				dev_err(led->chip->dev, "Couldn't set PBS_TRIG_CLR, rc=%d\n",
					rc);
				return rc;
			}

			pbs_val = 1;
			rc = nvmem_device_write(led->chip->pbs_nvmem,
				PBS_TRIG_SET, 1, &pbs_val);
			if (rc < 0) {
				dev_err(led->chip->dev, "Couldn't set PBS_TRIG_SET, rc=%d\n",
					rc);
				return rc;
			}
		}
	}

	rc = qpnp_tri_led_masked_write(led->chip, TRILED_REG_EN_CTL,
							mask, val);
	if (rc < 0)
		dev_err(led->chip->dev, "Update addr 0x%x failed, rc=%d\n",
					TRILED_REG_EN_CTL, rc);

	return rc;
}

static int qpnp_tri_led_set(struct qpnp_led_dev *led)
{
	u64 on_ms, off_ms, period_ns, duty_ns;
	enum led_brightness brightness = led->led_setting.brightness;
	int rc = 0;

	if (led->led_setting.blink) {
		on_ms = led->led_setting.on_ms;
		off_ms = led->led_setting.off_ms;

		duty_ns = on_ms * NSEC_PER_MSEC;
		period_ns = (on_ms + off_ms) * NSEC_PER_MSEC;

		if (period_ns < duty_ns && duty_ns != 0)
			period_ns = duty_ns + 1;
	} else {
		/* Use initial period if no blinking is required */
		period_ns = led->pwm_setting.pre_period_ns;

		if (brightness == LED_OFF)
			duty_ns = 0;

		duty_ns = period_ns * brightness;
		do_div(duty_ns, LED_FULL);

		if (period_ns < duty_ns && duty_ns != 0)
			period_ns = duty_ns + 1;
	}
	dev_dbg(led->chip->dev, "PWM settings for %s led: period = %lluns, duty = %lluns\n",
				led->cdev.name, period_ns, duty_ns);

	led->pwm_setting.duty_ns = duty_ns;
	led->pwm_setting.period_ns = period_ns;

#ifdef KCLIGHT_CUST
	if (kc_leds_data->lpg_en) {
		if (led->led_setting.breath) {
			kled_onoff_time = (u64)(led->led_setting.off_ms);
			pr_err("[KCLIGHT]%s: kled_onoff_time=%x\n", __func__, kled_onoff_time);
		}
	}
#endif /* KCLIGHT_CUST */

	rc = __tri_led_set(led);
	if (rc < 0) {
		dev_err(led->chip->dev, "__tri_led_set %s failed, rc=%d\n",
				led->cdev.name, rc);
		return rc;
	}

	if (led->led_setting.blink) {
		led->cdev.brightness = LED_FULL;
		led->blinking = true;
		led->breathing = false;
	} else if (led->led_setting.breath) {
		led->cdev.brightness = LED_FULL;
		led->blinking = false;
		led->breathing = true;
	} else {
		led->cdev.brightness = led->led_setting.brightness;
		led->blinking = false;
		led->breathing = false;
	}

	return rc;
}

static int qpnp_tri_led_set_brightness(struct led_classdev *led_cdev,
		enum led_brightness brightness)
{
	struct qpnp_led_dev *led =
		container_of(led_cdev, struct qpnp_led_dev, cdev);
	int rc = 0;

	mutex_lock(&led->lock);
	if (brightness > LED_FULL)
		brightness = LED_FULL;

	if (brightness == led->led_setting.brightness &&
			!led->blinking && !led->breathing) {
		mutex_unlock(&led->lock);
		return 0;
	}

	led->led_setting.brightness = brightness;
	if (!!brightness)
		led->led_setting.off_ms = 0;
	else
		led->led_setting.on_ms = 0;
	led->led_setting.blink = false;
	led->led_setting.breath = false;

	rc = qpnp_tri_led_set(led);
	if (rc)
		dev_err(led->chip->dev, "Set led failed for %s, rc=%d\n",
				led->label, rc);

	mutex_unlock(&led->lock);

	return rc;
}

static enum led_brightness qpnp_tri_led_get_brightness(
			struct led_classdev *led_cdev)
{
	return led_cdev->brightness;
}

static int qpnp_tri_led_set_blink(struct led_classdev *led_cdev,
		unsigned long *on_ms, unsigned long *off_ms)
{
	struct qpnp_led_dev *led =
		container_of(led_cdev, struct qpnp_led_dev, cdev);
	int rc = 0;

	mutex_lock(&led->lock);
	if (led->blinking && *on_ms == led->led_setting.on_ms &&
			*off_ms == led->led_setting.off_ms) {
		dev_dbg(led_cdev->dev, "Ignore, on/off setting is not changed: on %lums, off %lums\n",
						*on_ms, *off_ms);
		mutex_unlock(&led->lock);
		return 0;
	}

	if (*on_ms == 0) {
		led->led_setting.blink = false;
		led->led_setting.breath = false;
		led->led_setting.brightness = LED_OFF;
	} else if (*off_ms == 0) {
		led->led_setting.blink = false;
		led->led_setting.breath = false;
		led->led_setting.brightness = led->cdev.brightness;
	} else {
		led->led_setting.on_ms = *on_ms;
		led->led_setting.off_ms = *off_ms;
		led->led_setting.blink = true;
		led->led_setting.breath = false;
	}

#ifdef KCLIGHT_CUST
	if (kc_leds_data->lpg_en) {
		pr_err("[KCLIGHT]%s: lpg_en brightness=%x\n", __func__, kled_brightness_req);
		if ((kled_brightness_req == (TRICOLOR_RGB_COLOR_RED|TRICOLOR_RGB_COLOR_GREEN))
			&& (*on_ms && *off_ms)) {
			pr_err("[KCLIGHT]%s: breath\n", __func__);
			led->led_setting.on_ms = *on_ms;
			led->led_setting.off_ms = *off_ms;
			led->led_setting.blink = false;
			led->led_setting.breath = true;
			led->led_setting.brightness = LED_FULL;
		}
	}
#endif /* KCLIGHT_CUST */

	rc = qpnp_tri_led_set(led);
	if (rc)
		dev_err(led->chip->dev, "Set led failed for %s, rc=%d\n",
				led->label, rc);

	mutex_unlock(&led->lock);
	return rc;
}

static ssize_t breath_show(struct device *dev, struct device_attribute *attr,
							char *buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct qpnp_led_dev *led =
		container_of(led_cdev, struct qpnp_led_dev, cdev);

	return scnprintf(buf, PAGE_SIZE, "%d\n", led->led_setting.breath);
}

static ssize_t breath_store(struct device *dev, struct device_attribute *attr,
						const char *buf, size_t count)
{
	int rc;
	bool breath;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct qpnp_led_dev *led =
		container_of(led_cdev, struct qpnp_led_dev, cdev);

	rc = kstrtobool(buf, &breath);
	if (rc < 0)
		return rc;

	cancel_work_sync(&led_cdev->set_brightness_work);

	mutex_lock(&led->lock);
	if (led->breathing == breath)
		goto unlock;

	led->led_setting.blink = false;
	led->led_setting.breath = breath;
	led->led_setting.brightness = breath ? LED_FULL : LED_OFF;
	rc = qpnp_tri_led_set(led);
	if (rc < 0)
		dev_err(led->chip->dev, "Set led failed for %s, rc=%d\n",
				led->label, rc);

unlock:
	mutex_unlock(&led->lock);
	return (rc < 0) ? rc : count;
}

static DEVICE_ATTR_RW(breath);
static const struct attribute *breath_attrs[] = {
	&dev_attr_breath.attr,
	NULL
};

static int qpnp_tri_led_register(struct qpnp_tri_led_chip *chip)
{
	struct qpnp_led_dev *led;
	int rc, i, j;

	for (i = 0; i < chip->num_leds; i++) {
		led = &chip->leds[i];
		mutex_init(&led->lock);
		led->cdev.name = led->label;
		led->cdev.max_brightness = LED_FULL;
#ifdef KCLIGHT_CUST
		led->cdev.brightness_set_blocking = kc_test_qpnp_tri_led_set_brightness;
		led->cdev.brightness_get = qpnp_tri_led_get_brightness;
		led->cdev.blink_set = kc_test_qpnp_tri_led_set_blink;
#else /* KCLIGHT_CUST */
		led->cdev.brightness_set_blocking = qpnp_tri_led_set_brightness;
		led->cdev.brightness_get = qpnp_tri_led_get_brightness;
		led->cdev.blink_set = qpnp_tri_led_set_blink;
#endif /* KCLIGHT_CUST */
		led->cdev.default_trigger = led->default_trigger;
		led->cdev.brightness = LED_OFF;

		rc = devm_led_classdev_register(chip->dev, &led->cdev);
		if (rc < 0) {
			dev_err(chip->dev, "%s led class device registering failed, rc=%d\n",
							led->label, rc);
			goto err_out;
		}

		if (pwm_get_output_type_supported(led->pwm_dev)
				& PWM_OUTPUT_MODULATED) {
			rc = sysfs_create_files(&led->cdev.dev->kobj,
					breath_attrs);
			if (rc < 0) {
				dev_err(chip->dev, "Create breath file for %s led failed, rc=%d\n",
						led->label, rc);
				goto err_out;
			}
		}
	}

	return 0;

err_out:
	for (j = 0; j <= i; j++) {
		if (j < i)
			sysfs_remove_files(&chip->leds[j].cdev.dev->kobj,
					breath_attrs);
		mutex_destroy(&chip->leds[j].lock);
	}
	return rc;
}

static int qpnp_tri_led_hw_init(struct qpnp_tri_led_chip *chip)
{
	int rc = 0;
	u8 val;

	rc = qpnp_tri_led_read(chip, TRILED_REG_TYPE, &val);
	if (rc < 0) {
		dev_err(chip->dev, "Read REG_TYPE failed, rc=%d\n", rc);
		return rc;
	}

	if (val != TRILED_TYPE) {
		dev_err(chip->dev, "invalid subtype(%d)\n", val);
		return -ENODEV;
	}

	rc = qpnp_tri_led_read(chip, TRILED_REG_SUBTYPE, &val);
	if (rc < 0) {
		dev_err(chip->dev, "Read REG_SUBTYPE failed, rc=%d\n", rc);
		return rc;
	}

	chip->subtype = val;

	return 0;
}

static int qpnp_tri_led_parse_dt(struct qpnp_tri_led_chip *chip)
{
	struct device_node *node = chip->dev->of_node, *child_node;
	struct qpnp_led_dev *led;
	struct pwm_args pargs;
	const __be32 *addr;
	int rc = 0, id, i = 0;

	addr = of_get_address(chip->dev->of_node, 0, NULL, NULL);
	if (!addr) {
		dev_err(chip->dev, "Getting address failed\n");
		return -EINVAL;
	}
	chip->reg_base = be32_to_cpu(addr[0]);

	chip->num_leds = of_get_available_child_count(node);
	if (chip->num_leds == 0) {
		dev_err(chip->dev, "No led child node defined\n");
		return -ENODEV;
	}

	if (chip->num_leds > TRILED_NUM_MAX) {
		dev_err(chip->dev, "can't support %d leds(max %d)\n",
				chip->num_leds, TRILED_NUM_MAX);
		return -EINVAL;
	}

	if (of_find_property(chip->dev->of_node, "nvmem", NULL)) {
		chip->pbs_nvmem = devm_nvmem_device_get(chip->dev, "pbs_sdam");
		if (IS_ERR_OR_NULL(chip->pbs_nvmem)) {
			rc = PTR_ERR(chip->pbs_nvmem);
			if (rc != -EPROBE_DEFER) {
				dev_err(chip->dev, "Couldn't get nvmem device, rc=%d\n",
					rc);
				return -ENODEV;
			}
			chip->pbs_nvmem = NULL;
			return rc;
		}
	}

	chip->leds = devm_kcalloc(chip->dev, chip->num_leds,
			sizeof(struct qpnp_led_dev), GFP_KERNEL);
	if (!chip->leds)
		return -ENOMEM;

	for_each_available_child_of_node(node, child_node) {
		rc = of_property_read_u32(child_node, "led-sources", &id);
		if (rc) {
			dev_err(chip->dev, "Get led-sources failed, rc=%d\n",
							rc);
			return rc;
		}

		if (id >= TRILED_NUM_MAX) {
			dev_err(chip->dev, "only support 0~%d current source\n",
					TRILED_NUM_MAX - 1);
			return -EINVAL;
		}

		led = &chip->leds[i++];
		led->chip = chip;
		led->id = id;
		led->label =
			of_get_property(child_node, "label", NULL) ? :
							child_node->name;

		led->pwm_dev =
			devm_of_pwm_get(chip->dev, child_node, NULL);
		if (IS_ERR(led->pwm_dev)) {
			rc = PTR_ERR(led->pwm_dev);
			if (rc != -EPROBE_DEFER)
				dev_err(chip->dev, "Get pwm device for %s led failed, rc=%d\n",
							led->label, rc);
			return rc;
		}

		pwm_get_args(led->pwm_dev, &pargs);
		if (pargs.period == 0)
			led->pwm_setting.pre_period_ns = PWM_PERIOD_DEFAULT_NS;
		else
			led->pwm_setting.pre_period_ns = pargs.period;

		led->default_trigger = of_get_property(child_node,
				"linux,default-trigger", NULL);
	}

	return rc;
}

static int qpnp_tri_led_probe(struct platform_device *pdev)
{
	struct qpnp_tri_led_chip *chip;
	int rc = 0;

	chip = devm_kzalloc(&pdev->dev, sizeof(*chip), GFP_KERNEL);
	if (!chip)
		return -ENOMEM;

	chip->dev = &pdev->dev;
	chip->regmap = dev_get_regmap(chip->dev->parent, NULL);
	if (!chip->regmap) {
		dev_err(chip->dev, "Getting regmap failed\n");
		return -EINVAL;
	}

	rc = qpnp_tri_led_parse_dt(chip);
	if (rc < 0) {
		dev_err(chip->dev, "Devicetree properties parsing failed, rc=%d\n",
								rc);
		return rc;
	}

	mutex_init(&chip->bus_lock);

	rc = qpnp_tri_led_hw_init(chip);
	if (rc) {
		dev_err(chip->dev, "HW initialization failed, rc=%d\n", rc);
		goto destroy;
	}

	dev_set_drvdata(chip->dev, chip);
	rc = qpnp_tri_led_register(chip);
	if (rc < 0) {
		dev_err(chip->dev, "Registering LED class devices failed, rc=%d\n",
								rc);
		goto destroy;
	}

	dev_dbg(chip->dev, "Tri-led module with subtype 0x%x is detected\n",
					chip->subtype);

	kc_leds_probe(chip);

	return 0;
destroy:
	mutex_destroy(&chip->bus_lock);
	dev_set_drvdata(chip->dev, NULL);

	return rc;
}

static int qpnp_tri_led_remove(struct platform_device *pdev)
{
	int i;
	struct qpnp_tri_led_chip *chip = dev_get_drvdata(&pdev->dev);

	mutex_destroy(&chip->bus_lock);
	for (i = 0; i < chip->num_leds; i++) {
		sysfs_remove_files(&chip->leds[i].cdev.dev->kobj, breath_attrs);
		mutex_destroy(&chip->leds[i].lock);
	}
	dev_set_drvdata(chip->dev, NULL);
	return 0;
}

static const struct of_device_id qpnp_tri_led_of_match[] = {
	{ .compatible = "qcom,tri-led",},
	{ },
};

static struct platform_driver qpnp_tri_led_driver = {
	.driver		= {
		.name		= "leds-qti-tri-led",
		.of_match_table	= qpnp_tri_led_of_match,
	},
	.probe		= qpnp_tri_led_probe,
	.remove		= qpnp_tri_led_remove,
};
module_platform_driver(qpnp_tri_led_driver);

MODULE_DESCRIPTION("QTI TRI_LED driver");
MODULE_LICENSE("GPL v2");
MODULE_SOFTDEP("pre: pwm-qti-lpg");
