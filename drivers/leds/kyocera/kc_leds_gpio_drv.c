/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2021 KYOCERA Corporation
 */
/*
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
 * You should have received a copy of the GNU General Public License along
 * with this program; if not, write to the Free Software Foundation, Inc.,
 * 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
 */

#include <linux/of.h>
#include <linux/of_gpio.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/delay.h>
#include <linux/string.h>
#include <linux/ctype.h>
#include <linux/leds.h>
#include <linux/workqueue.h>
#include <linux/slab.h>
#include <linux/spinlock.h>

#include <linux/timer.h>
#include <linux/alarmtimer.h>

#include <linux/rpmsg.h>

#define GPIO_LED_NUM	3
#define LED_STATE_ON	1
#define LED_STATE_OFF	0

#define KC_LEDS_USE_ALARM_TIMER

struct kc_led_gpio_aled_info {
	struct platform_device	*pdev;
	struct led_classdev		cdev;
	const char				*name;
	/* blink */
	uint32_t    			led_type;
	uint32_t    			onoff;
	uint32_t    			on_time;
	uint32_t    			off_time;
	uint32_t				state;
	int						gpio_no;
};

struct light_state_t {
	uint32_t	color;
	uint32_t	mode;
	uint32_t	on_time;
	uint32_t	off_time;
	uint32_t	off_color;
};

struct kc_leds_gpio_info {
	struct light_state_t			leds_req;
	struct kc_led_gpio_aled_info	*led_array;				/* aled1/aled2/aled3 */
	struct 	mutex					request_lock;
	int								num_leds;
	int								modem_connect_state;	/* 1:connect 0:disconnect */
	int								modem_req_state;		/* 1: req */
#ifdef KC_LEDS_USE_ALARM_TIMER
	int								blink_onoff_state;
	struct alarm 					blink_timer;
#endif /* KC_LEDS_USE_ALARM_TIMER */
};

struct kc_leds_gpio_info			kc_leds_gpio_data;

/****************************************************************************
 * DEBUG MACROS
 ***************************************************************************/
 
static int debug_enable_led = 1;
#define LEDS_DRV_DEBUG(format, args...) do { \
	if (debug_enable_led) {	\
		pr_err(format, ##args);\
	} \
} while (0)


/*******************************************************************************/
#define KC_LEDS_MODEM_DISCONNECT	0
#define KC_LEDS_MODEM_CONNECT		1

#define KC_LEDS_MODEM_STATE_NOTREQ	0
#define KC_LEDS_MODEM_STATE_REQ		1

#define KC_LEDS_MODEM_BLINK_TIME	100

struct kc_leds_gpio_rpmsg_info {
	struct rpmsg_endpoint *ept;
	struct device *dev;
};
struct kc_leds_gpio_rpmsg_info *kcled_rpmsg_data = NULL;


static int kc_leds_gpio_rpmsg_callback(struct rpmsg_device *rpdev, void *data, int len,
											void *priv, u32 src)
{
	struct kc_leds_gpio_rpmsg_info *rpmsg = dev_get_drvdata(&rpdev->dev);

	pr_err("[KCLED]%s: rpmsg=%p data=%p len=%d priv=%p src=%d\n",
				__func__, rpmsg, data, len, priv, src);

	return 0;
}

static int kc_leds_gpio_rpmsg_send(struct light_state_t *led_req)
{
	struct kc_leds_gpio_rpmsg_info *rpmsg;

	pr_err("[DISP] %s: color=%x mode=%d on_time=%d off_time=%d off_color=%x\n",
		__func__,
		led_req->color,
		led_req->mode,
		led_req->on_time,
		led_req->off_time,
		led_req->off_color);

	if (kcled_rpmsg_data == NULL) {
		pr_err("%s kcled_rpmsg_data NULL!\n", __func__);
		return -1;
	}

	pr_err("%s: ept=%p\n", __func__, kcled_rpmsg_data->ept);

	rpmsg = kcled_rpmsg_data;
	rpmsg_send(rpmsg->ept, (void *)led_req, sizeof(struct light_state_t));

	return 0;
}


static int kc_leds_gpio_rpmsg_probe(struct rpmsg_device *rpdev)
{
	struct kc_leds_gpio_rpmsg_info *rpmsg;

	pr_err("%s\n", __func__);

	if (rpdev == NULL)
		return -EINVAL;

	rpmsg = devm_kzalloc(&rpdev->dev, sizeof(*rpmsg), GFP_KERNEL);
	if (!rpmsg) {
		pr_err("[DISP] %s error\n", __func__);
		return -ENOMEM;
	}

	mutex_lock(&kc_leds_gpio_data.request_lock);

	rpmsg->ept = rpdev->ept;
	rpmsg->dev = &rpdev->dev;
	kcled_rpmsg_data = rpmsg;

	dev_set_drvdata(&rpdev->dev, rpmsg);

	pr_err("%s: ept=%p\n", __func__, rpmsg->ept);

	if (kc_leds_gpio_data.modem_req_state == LED_STATE_ON) {
		kc_leds_gpio_rpmsg_send(&kc_leds_gpio_data.leds_req);
	}

	mutex_unlock(&kc_leds_gpio_data.request_lock);

	return 0;
}

static void kc_leds_gpio_rpmsg_remove(struct rpmsg_device *rpdev)
{
	pr_err("%s\n", __func__);

	kcled_rpmsg_data = NULL;

	if (rpdev == NULL)
		return;

	return;
}

/*******************************************************************************/

static void kc_led_set_gpio(struct kc_led_gpio_aled_info *led, int level)
{
	int gpio_num;
	int rc = 0;

	pr_debug("%s\n", __func__);

	if (led->gpio_no < 0) {
		return;
	}

	gpio_num = led->gpio_no;

	rc = gpio_request(gpio_num, NULL);
	if (rc < 0) {
		pr_err("[KCLIGHT]%s gpio request error\n", __func__);
		return;
	}

	gpio_set_value(gpio_num, (level<=0) ? 0 : 1);

	gpio_free(gpio_num);
}

static void kc_leds_gpio_set(struct led_classdev *led_cdev,
			   enum led_brightness brightness)
{
	struct kc_led_gpio_aled_info *led;

	if (led_cdev == NULL) {
		pr_err("%s: cdev error\n", __func__);
		return;
	}

	led = container_of(led_cdev, struct kc_led_gpio_aled_info, cdev);

	kc_led_set_gpio(led, brightness);
}

#ifdef KC_LEDS_USE_ALARM_TIMER
static enum alarmtimer_restart led_timer_function(struct alarm *alarm, ktime_t now)
{
	struct kc_led_gpio_aled_info	*led_array;
	struct light_state_t			*leds_req;
	int i;
	int time_on_off = 0;
	struct timespec time;
	ktime_t ktime;

	pr_err("%s\n", __func__);

	leds_req = &kc_leds_gpio_data.leds_req;
	led_array = kc_leds_gpio_data.led_array;
	for (i = 0; i < GPIO_LED_NUM; i++) {
		if (led_array->onoff != 0) {
			if (kc_leds_gpio_data.blink_onoff_state == LED_STATE_ON) { 
				kc_led_set_gpio(led_array, 0);
				led_array->state = LED_STATE_OFF;
			} else {
				kc_led_set_gpio(led_array, 255);
				led_array->state = LED_STATE_ON;
			}
		}
		led_array++;
	}

	if (kc_leds_gpio_data.blink_onoff_state == LED_STATE_ON) { 
		kc_leds_gpio_data.blink_onoff_state = LED_STATE_OFF;
		time_on_off = leds_req->off_time;
	} else {
		kc_leds_gpio_data.blink_onoff_state = LED_STATE_ON;
		time_on_off = leds_req->on_time;
	}

	if (time_on_off != 0) {
		pr_err("%s: alarm_timer time_on_off=%d\n", __func__, time_on_off);

		time.tv_sec = 0;
		time.tv_nsec = (time_on_off - time.tv_sec * 1000) * 1000000;
		ktime = ktime_set(time.tv_sec, time.tv_nsec);
		alarm_start_relative(&kc_leds_gpio_data.blink_timer, ktime);
	}

	return ALARMTIMER_RESTART;
}
#endif /* KC_LEDS_USE_ALARM_TIMER */

void kc_leds_gpio_modem_ctrl_onoff(int *modem_req_state, struct light_state_t *leds_req)
{
	struct light_state_t leds_off;

	pr_err("%s modem_req_state=%d\n", __func__, *modem_req_state);

	if (*modem_req_state) {
		memset((void *)&leds_off, 0, sizeof(struct light_state_t));
		kc_leds_gpio_rpmsg_send(&leds_off);
		*modem_req_state = LED_STATE_OFF;
		msleep(10);
	}

	if (leds_req != NULL) {
		kc_leds_gpio_rpmsg_send(leds_req);
		*modem_req_state = LED_STATE_ON;
		msleep(10);
	}
}

#ifdef KC_LEDS_USE_ALARM_TIMER
void kc_leds_gpio_onoff(struct kc_led_gpio_aled_info *led_array, int led_type)
{
	int i;

	for (i = 0; i < GPIO_LED_NUM; i++) {
		if ((i == led_type)&&(led_array->onoff == 0)) {
			kc_led_set_gpio(led_array, 0);
			led_array->state = LED_STATE_OFF;
			break;
		}

		if (led_array->onoff != 0) {
			kc_led_set_gpio(led_array, 255);
			led_array->state = LED_STATE_ON;
		}
		led_array++;
	}
}
#endif /* KC_LEDS_USE_ALARM_TIMER */

void kc_leds_gpio_leds_req_update(struct kc_led_gpio_aled_info *led_array, struct light_state_t *leds_req)
{
	int i;

	pr_err("%s\n", __func__);

	memset((void *)leds_req, 0, sizeof(struct light_state_t));

	for (i = 0; i < GPIO_LED_NUM; i++) {
		if (led_array->onoff != 0) {
			leds_req->color |= 0xFF << (8*i);
		} else {
			leds_req->color &= ~(0xFF << (8*i));
		}

		if ((led_array->onoff != 0)&&(led_array->on_time != 0)&&(led_array->off_time != 0)) {
			if (!leds_req->on_time) {
				leds_req->on_time = led_array->on_time;
				leds_req->off_time = led_array->off_time;
			} else if (leds_req->on_time > led_array->on_time) {
				leds_req->on_time = led_array->on_time;
				leds_req->off_time = led_array->off_time;
			}
		}
		led_array++;
	}

	pr_err("%s: color=%x on_time=%d off_time=%d\n",
			__func__, leds_req->color, leds_req->on_time, leds_req->off_time);
}

static ssize_t gpio_led_ctrl_store(struct device *dev,
	struct device_attribute *attr,
	const char *buf, size_t count)
{
	int onoff;
	int led_type;
	int on_time;
	int off_time;
	struct kc_led_gpio_aled_info *led;
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct kc_led_gpio_aled_info	*led_array;
	struct light_state_t *leds_req;
#ifdef KC_LEDS_USE_ALARM_TIMER
	int time_on_off = 0;
	struct timespec time;
	ktime_t ktime;	
#endif /* KC_LEDS_USE_ALARM_TIMER */

	pr_err("%s buf=%s\n", __func__, buf);

#ifdef KC_LEDS_USE_ALARM_TIMER
	alarm_cancel(&kc_leds_gpio_data.blink_timer);
	kc_leds_gpio_data.blink_onoff_state = LED_STATE_OFF;
#endif /* KC_LEDS_USE_ALARM_TIMER */

	mutex_lock(&kc_leds_gpio_data.request_lock);

	sscanf(buf, "%d %d %d %d", &led_type, &onoff, &on_time, &off_time);

	pr_err("%s led_type=%d onoff=%d on_time=%d off_time=%d\n",
				__func__, led_type, onoff, on_time, off_time);

	led = container_of(led_cdev, struct kc_led_gpio_aled_info, cdev);
	led->led_type = led_type;
	led->onoff = onoff;
	led->on_time = on_time;
	led->off_time = off_time;
	if (!led->onoff) {
		led->on_time = 0;
		led->off_time = 0;
	}

	led_array = kc_leds_gpio_data.led_array;
	leds_req = &kc_leds_gpio_data.leds_req;
	kc_leds_gpio_leds_req_update(led_array, leds_req);

#ifdef KC_LEDS_USE_ALARM_TIMER
	if (leds_req->off_time < KC_LEDS_MODEM_BLINK_TIME) {
		pr_err("%s #1\n", __func__);
		kc_leds_gpio_modem_ctrl_onoff(&kc_leds_gpio_data.modem_req_state, NULL);

		kc_leds_gpio_onoff(led_array, led_type);

		if ((leds_req->color)&&(leds_req->on_time)&&(leds_req->off_time)) {
			pr_err("%s #2\n", __func__);
			kc_leds_gpio_data.blink_onoff_state = LED_STATE_ON;

			time_on_off = leds_req->on_time;
			time.tv_sec = 0;
			time.tv_nsec = (time_on_off - time.tv_sec * 1000) * 1000000;
			ktime = ktime_set(time.tv_sec, time.tv_nsec);
			alarm_start_relative(&kc_leds_gpio_data.blink_timer, ktime);
		}
	} else {
		pr_err("%s #3\n", __func__);
		kc_leds_gpio_modem_ctrl_onoff(&kc_leds_gpio_data.modem_req_state, leds_req);
	}
#else
	kc_leds_gpio_modem_ctrl_onoff(&kc_leds_gpio_data.modem_req_state, leds_req);
#endif /* KC_LEDS_USE_ALARM_TIMER */

	mutex_unlock(&kc_leds_gpio_data.request_lock);

	return count;
}

static ssize_t gpio_led_ctrl_show(struct device *dev, struct device_attribute *dev_attr, char * buf)
{
	struct led_classdev *led_cdev = dev_get_drvdata(dev);
	struct kc_led_gpio_aled_info *led;

	led = container_of(led_cdev, struct kc_led_gpio_aled_info, cdev);


	return sprintf(buf, "onoff=%d on_time=%d off_time=%d state=%d\n",
				led->onoff, led->on_time, led->off_time, led->state);
}

static DEVICE_ATTR(control, 0664, gpio_led_ctrl_show, gpio_led_ctrl_store);

static struct attribute *gpio_led_attrs[] = {
	&dev_attr_control.attr,
	NULL
};

static const struct attribute_group gpio_led_attr_group = {
	.attrs = gpio_led_attrs,
};


static int kc_leds_gpio_probe(struct platform_device *pdev)
{
	int rc;
	int num_leds = 0;
	int count = 0;
	struct device_node *node, *temp;
	struct kc_led_gpio_aled_info *led, *led_array;
	int ret = 0;

	temp = NULL;
	node = pdev->dev.of_node;
	
	LEDS_DRV_DEBUG("%s\n",__func__);
	
	while ((temp = of_get_next_child(node, temp)))
		num_leds++;
	
	if(!num_leds)
		return -ECHILD;

	LEDS_DRV_DEBUG("%s num_leds=%d\n", __func__, num_leds);

	led_array = devm_kcalloc(&pdev->dev, num_leds, sizeof(struct kc_led_gpio_aled_info),
				GFP_KERNEL);

	if (!led_array)
		return -ENOMEM;

	for_each_child_of_node(node, temp) 
	{
		led = &led_array[count];
		
		rc = of_property_read_string(temp, "kc,name",	&led->name);
		if(rc < 0) {
			pr_err("%s kc,name not found\n",__func__);
			goto fail_id_check;
		}

		led->pdev = pdev;
		led->cdev.brightness_set    = kc_leds_gpio_set;
		led->led_type = 0;
		led->onoff = 0;
		led->on_time = 0;
		led->off_time = 0;
		led->state = LED_STATE_OFF;

		rc = of_property_read_string(temp, "kc,sysfs_name",	&led->cdev.name);
		if(rc < 0) {
			pr_err("%s sysfsname not found\n",__func__);
			goto fail_id_check;
		}

		led->gpio_no = of_get_named_gpio(temp, "gpio_data", 0);
		pr_err("%s: GPIO of_get_named_gpio returns:%d\n", __func__, ret);
		if (led->gpio_no < 0)
		{
			pr_err("%s: of_get_named_gpio fail, use alternative method\n", __func__);
			led->gpio_no = -1;
		}

		rc = led_classdev_register(&pdev->dev, &led->cdev);

		if (sysfs_create_group(&led->cdev.dev->kobj,&gpio_led_attr_group))
			pr_err("%s: failed to create sysfs group\n", __func__);

		count++;
	}

	dev_set_drvdata(&pdev->dev, led_array);

	memset((void *)&kc_leds_gpio_data, 0, sizeof(struct kc_leds_gpio_info));
	kc_leds_gpio_data.led_array = led_array;
	kc_leds_gpio_data.num_leds = num_leds;
	kc_leds_gpio_data.modem_connect_state = LED_STATE_OFF;
	kc_leds_gpio_data.modem_req_state = LED_STATE_OFF;
	mutex_init(&kc_leds_gpio_data.request_lock);
#ifdef KC_LEDS_USE_ALARM_TIMER
	kc_leds_gpio_data.blink_onoff_state = LED_STATE_OFF;
	alarm_init(&kc_leds_gpio_data.blink_timer, ALARM_BOOTTIME, led_timer_function);
#endif /* KC_LEDS_USE_ALARM_TIMER */

	return 0;

fail_id_check:

	return 0;
}

static int kc_leds_gpio_remove(struct platform_device *pdev)
{
	struct kc_led_gpio_aled_info *led_array;
	int i;

	led_array = kc_leds_gpio_data.led_array;

	for (i = 0; i < kc_leds_gpio_data.num_leds; i++) {
		led_classdev_unregister(&led_array->cdev);
		sysfs_remove_group(&led_array->cdev.dev->kobj, &gpio_led_attr_group);
		led_array++;
	}

	return 0;
}

static void kc_leds_gpio_shutdown(struct platform_device *pdev)
{
	return;
}

static const struct of_device_id kc_led_gpio_of_match[] = {
	{ .compatible = "kc,kc_leds_gpio", },
	{}
};

MODULE_DEVICE_TABLE(of, kc_led_gpio_of_match);

static struct platform_driver kc_leds_gpio_driver = {
	.driver = {
		   	.name = "kc_leds_gpio",
		   	.owner = THIS_MODULE,
			.of_match_table = kc_led_gpio_of_match,
		   },
	.probe = kc_leds_gpio_probe,
	.remove = kc_leds_gpio_remove,
	.shutdown = kc_leds_gpio_shutdown,
};


/*******************************************************************************/

static const struct rpmsg_device_id kc_leds_gpio_rpmsg_match[] = {
	{ "apr_ledex_svc" },
	{ },
};

static const struct of_device_id kc_leds_gpio_rpmsg_of_match[] = {
	{ .compatible = "modem-kcled" },
	{ },
};
MODULE_DEVICE_TABLE(of, kc_leds_gpio_rpmsg_of_match);

static struct rpmsg_driver kc_leds_gpio_rpmsg_client = {
	.id_table = kc_leds_gpio_rpmsg_match,
	.probe = kc_leds_gpio_rpmsg_probe,
	.remove = kc_leds_gpio_rpmsg_remove,
	.callback = kc_leds_gpio_rpmsg_callback,
	.drv = {
		.name = "kc_leds_gpio_rpmsg",
		.of_match_table = kc_leds_gpio_rpmsg_of_match,
	}
};
/*******************************************************************************/

static int __init kc_leds_gpio_init(void)
{
	int ret;

	LEDS_DRV_DEBUG("%s +\n", __func__);
	ret = platform_driver_register(&kc_leds_gpio_driver);

	if (ret) {
		LEDS_DRV_DEBUG("kc_leds_gpio_init:drv:E%d\n", ret);

		return ret;
	}

	LEDS_DRV_DEBUG("%s #1\n", __func__);

	ret = register_rpmsg_driver(&kc_leds_gpio_rpmsg_client);
	if (ret) {
		pr_err("[KCLED] %s: register_rpmsg_driver error\n", __func__);
	}

	LEDS_DRV_DEBUG("%s -\n", __func__);

	return ret;
}

static void __exit kc_leds_gpio_exit(void)
{
	platform_driver_unregister(&kc_leds_gpio_driver);
}

late_initcall(kc_leds_gpio_init);
module_exit(kc_leds_gpio_exit);

MODULE_AUTHOR("Kyocera Inc.");
MODULE_DESCRIPTION("KC GPIO_LED driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("kc_leds_gpio_drv");
