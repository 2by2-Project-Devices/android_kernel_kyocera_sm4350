/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2022 KYOCERA Corporation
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

#include <linux/module.h>
#include <linux/init.h>
#include <linux/slab.h>
#include <linux/mutex.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/irq.h>
#include <linux/input.h>
#include <linux/platform_device.h>

#include <linux/gpio.h>
#include <linux/of_gpio.h>
#include <asm/uaccess.h>
#include <linux/miscdevice.h>
#include <linux/leds.h>
#include <linux/regulator/consumer.h>

#define KCLIGHT_DRV_NAME "kc,kc_light_ktd2687"

#define I2C_RETRIES_NUM				(5)
#define GPIO_REQUEST_RETRIES_NUM	(10)
#define GPIO_REQUEST_RETRIES_DELAY	(20)

#define TORCH_BRIGHTNESS_LEVEL_MAX	5

static uint8_t fled_reg_torch_level[TORCH_BRIGHTNESS_LEVEL_MAX] =
{
	0x0D,	//level 1
	0x1A,	//level 2
	0x28,	//level 3
	0x36,	//level 4
	0x3D,	//level 5
};

struct fled_data {
	struct platform_device			*pdev;
	struct led_classdev			cdev;
	struct mutex				fled_lock;
	int							reset_gpio;
	int							strb0_gpio;
	int							strb1_gpio;
	int							state;

	/* for soft i2c*/
	int							i2c_sda;
	int							i2c_scl;

	struct pinctrl				*pinctrl;
	struct pinctrl_state		*i2c_active;
	struct pinctrl_state		*i2c_suspend;
	struct pinctrl_state		*sda_low;
	struct pinctrl_state		*sda_high;
	struct pinctrl_state		*scl_low;
	struct pinctrl_state		*scl_high;

	/* for request management  */
	bool                        reset_gpio_req;
	bool                        strb0_gpio_req;
	bool                        strb1_gpio_req;
	bool                        i2c_sda_req;
	bool                        i2c_scl_req;
};

static void scl_high(struct fled_data *data,int us_waittime)
{
	pinctrl_select_state(data->pinctrl,data->scl_high);
	udelay(us_waittime);
}


static void scl_low(struct fled_data *data,int us_waittime)
{
	pinctrl_select_state(data->pinctrl,data->scl_low);
	udelay(us_waittime);
}


static void sda_high(struct fled_data *data,int us_waittime)
{
	pinctrl_select_state(data->pinctrl,data->sda_high);
	udelay(us_waittime);
}


static void sda_low(struct fled_data *data,int us_waittime)
{
	pinctrl_select_state(data->pinctrl,data->sda_low);
	udelay(us_waittime);
}

static uint8_t i2c_1byte_send(struct fled_data *data,uint8_t write_data)
{
	int i;
	int ack;
	int retry = 0;

	do {
		for(i = 7 ; i >= 0 ; i--)
		{
			if((write_data & (1 << i) ) > 0)
				sda_high(data,1);
			else
				sda_low(data,1);
			scl_high(data,1);
			scl_low(data,1);
		}

		sda_high(data,1);
		scl_high(data,1);

		ack = gpio_get_value(data->i2c_sda);
		scl_low(data,0);
		if(ack == 1)
		{
			pr_err("[LEDDRV][Leds]%s nack detect\n",__func__);
		}
	} while ((ack == 1) && (++retry < I2C_RETRIES_NUM));

	return ack;
}

/****************************************************************************s
 * DEBUG MACROS
 ***************************************************************************/

// debug
//#define KCLIGHT_DEBUG 1

#ifdef KCLIGHT_DEBUG
#define KCLIGHT_D_LOG(msg, ...)	\
	pr_err("[LEDDRV][%s][D](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#else
#define KCLIGHT_D_LOG(msg, ...)	\
	pr_debug("[LEDDRV][%s][D](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#endif

#define KCLIGHT_E_LOG(msg, ...)	\
	pr_err   ("[LEDDRV][%s][E](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)
#define KCLIGHT_N_LOG(msg, ...)	\
	pr_notice("[LEDDRV][%s][N](%d): " msg "\n", __func__, __LINE__, ## __VA_ARGS__)


#define FLED_OFF_VAL 0x00
#define FLED_FLASH_DEFAULT_REG 0x03
#define FLED_FLASH_DEFAULT_VAL 0x54
#define FLED_TORCH_REG 0x05
#define FLED_TORCH_DEFAULT_VAL 0x28
#define FLED_FLASH_TIMER_DEFAULT_REG 0x08
#define FLED_FLASH_TIMER_DEFAULT_VAL 0x1D
#define FLED_SIGNAL_LED1_DEFAULT_REG 0x01
#define FLED_SIGNAL_LED1_DEFAULT_VAL 0x31

static int kclight_i2c_gpio_request(struct fled_data *data)
{
	int ret = 0;
	int retry = 0;

	KCLIGHT_N_LOG("[IN] data=0x%p", data);
	if (!data) {
		KCLIGHT_E_LOG("Invalid parameter!");
		ret = -EINVAL;
		goto exit;
	}

	do {
		if (retry != 0) {
			mdelay(GPIO_REQUEST_RETRIES_DELAY);
		}
		data->pinctrl = devm_pinctrl_get(&data->pdev->dev);
	} while ((IS_ERR_OR_NULL(data->pinctrl)) && (++retry < GPIO_REQUEST_RETRIES_NUM));

	if (IS_ERR_OR_NULL(data->pinctrl)) {
		pr_err("%s: failed to get pinctrl\n", __func__);
		return PTR_ERR(data->pinctrl);
	}

	if (false == data->reset_gpio_req) {
		retry = 0;
		do {
			if (retry != 0) {
				mdelay(GPIO_REQUEST_RETRIES_DELAY);
			}
			ret = gpio_request(data->reset_gpio, KCLIGHT_DRV_NAME);
		} while ((ret < 0) && (++retry < GPIO_REQUEST_RETRIES_NUM));

		if (ret < 0) {
			KCLIGHT_E_LOG("failed to request GPIO=%d, ret=%d",
					data->reset_gpio, ret);
			goto fail_fled_req_reset_gpio;
		}
		data->reset_gpio_req = true;
	}

	if (false == data->strb0_gpio_req) {
		retry = 0;
		do {
			if (retry != 0) {
				mdelay(GPIO_REQUEST_RETRIES_DELAY);
			}
			ret = gpio_request(data->strb0_gpio, KCLIGHT_DRV_NAME);
		} while ((ret < 0) && (++retry < GPIO_REQUEST_RETRIES_NUM));
		if (ret < 0) {
			KCLIGHT_E_LOG("failed to request GPIO=%d, ret=%d",
					data->strb0_gpio, ret);
			goto fail_fled_req_strb0_gpio;
		}
		data->strb0_gpio_req = true;
	}

	if (false == data->strb1_gpio_req) {
		retry = 0;
		do {
			if (retry != 0) {
				mdelay(GPIO_REQUEST_RETRIES_DELAY);
			}
			ret = gpio_request(data->strb1_gpio, KCLIGHT_DRV_NAME);
		} while ((ret < 0) && (++retry < GPIO_REQUEST_RETRIES_NUM));
		if (ret < 0) {
			KCLIGHT_E_LOG("failed to request GPIO=%d, ret=%d",
					data->strb1_gpio, ret);
			goto fail_fled_req_strb1_gpio;
		}
		data->strb1_gpio_req = true;
	}

	if (false == data->i2c_sda_req) {
		retry = 0;
		do {
			if (retry != 0) {
				mdelay(GPIO_REQUEST_RETRIES_DELAY);
			}
			ret = gpio_request(data->i2c_sda, KCLIGHT_DRV_NAME);
		} while ((ret < 0) && (++retry < GPIO_REQUEST_RETRIES_NUM));
		if (ret < 0) {
			KCLIGHT_E_LOG("failed to request GPIO=%d, ret=%d",
					data->i2c_sda, ret);
			goto fail_fled_req_sda_gpio;
		}
		data->i2c_sda_req = true;
	}

	if (false == data->i2c_scl_req) {
		retry = 0;
		do {
			if (retry != 0) {
				mdelay(GPIO_REQUEST_RETRIES_DELAY);
			}
			ret = gpio_request(data->i2c_scl, KCLIGHT_DRV_NAME);
		} while ((ret < 0) && (++retry < GPIO_REQUEST_RETRIES_NUM));
		if (ret < 0) {
			KCLIGHT_E_LOG("failed to request GPIO=%d, ret=%d",
					data->i2c_scl, ret);
			goto fail_fled_req_scl_gpio;
		}
		data->i2c_scl_req = true;
	}

	if (!IS_ERR_OR_NULL(data->pinctrl)) {
		data->i2c_active = pinctrl_lookup_state(data->pinctrl,"i2c_active");

		if (IS_ERR_OR_NULL(data->i2c_active))
		{
			pr_err("%s: i2c_active can not get pinstate\n", __func__);
			goto exit;
		}

		data->i2c_suspend = pinctrl_lookup_state(data->pinctrl,"i2c_suspend");

		if (IS_ERR_OR_NULL(data->i2c_suspend))
		{
			pr_err("%s: i2c_suspend can not get pinstate\n", __func__);
			goto exit;
		}
		data->sda_low = pinctrl_lookup_state(data->pinctrl,"i2c_sda_low_set");

		if (IS_ERR_OR_NULL(data->sda_low))
		{
			pr_err("%s: sda_low can not get pinstate\n", __func__);
			goto exit;
		}
		data->sda_high = pinctrl_lookup_state(data->pinctrl,"i2c_sda_high_set");

		if (IS_ERR_OR_NULL(data->sda_high))
		{
			pr_err("%s:sda_high  can not get pinstate\n", __func__);
			goto exit;
		}
		data->scl_high = pinctrl_lookup_state(data->pinctrl,"i2c_scl_high_set");

		if (IS_ERR_OR_NULL(data->scl_high))
		{
			pr_err("%s:scl_high  can not get pinstate\n", __func__);
			goto exit;
		}

		data->scl_low = pinctrl_lookup_state(data->pinctrl,"i2c_scl_low_set");

		if (IS_ERR_OR_NULL(data->scl_low))
		{
			pr_err("%s:scl_low  can not get pinstate\n", __func__);
			goto exit;
		}
	}

	KCLIGHT_N_LOG("[OUT]");
	return ret;

fail_fled_req_scl_gpio:
	KCLIGHT_D_LOG("gpio_free. i2c_sda");
	gpio_free(data->i2c_sda);
	data->i2c_sda_req = false;
fail_fled_req_sda_gpio:
	KCLIGHT_D_LOG("gpio_free. strb1_gpio");
	gpio_free(data->strb1_gpio);
	data->strb1_gpio_req = false;
fail_fled_req_strb1_gpio:
	KCLIGHT_D_LOG("gpio_free. strb0_gpio");
	gpio_free(data->strb0_gpio);
	data->strb0_gpio_req = false;
fail_fled_req_strb0_gpio:
	KCLIGHT_D_LOG("gpio_free. reset_gpio");
	gpio_free(data->reset_gpio);
	data->reset_gpio_req = false;
fail_fled_req_reset_gpio:
exit:
	KCLIGHT_E_LOG("[OUT] ret=%d", ret);
	return ret;
}

static int kclight_i2c_gpio_free(struct fled_data *data)
{
	int ret = 0;

	KCLIGHT_N_LOG("[IN] data=0x%p", data);
	if (!data) {
		KCLIGHT_E_LOG("Invalid parameter!");
		ret = -EINVAL;
		goto exit;
	}

	if (true == data->i2c_scl_req) {
		KCLIGHT_D_LOG("gpio_free. i2c_scl");
		gpio_free(data->i2c_scl);
		data->i2c_scl_req = false;
	}

	if (true == data->i2c_sda_req) {
		KCLIGHT_D_LOG("gpio_free. i2c_sda");
		gpio_free(data->i2c_sda);
		data->i2c_sda_req = false;
	}

	if (true == data->strb1_gpio_req) {
		KCLIGHT_D_LOG("gpio_free. strb1_gpio");
		gpio_free(data->strb1_gpio);
		data->strb1_gpio_req = false;
	}

	if (true == data->strb0_gpio_req) {
		KCLIGHT_D_LOG("gpio_free. strb0_gpio");
		gpio_free(data->strb0_gpio);
		data->strb0_gpio_req = false;
	}

	if (true == data->reset_gpio_req) {
		KCLIGHT_D_LOG("gpio_free. reset_gpio");
		gpio_free(data->reset_gpio);
		data->reset_gpio_req = false;
	}
	if (data->pinctrl) {
		devm_pinctrl_put(data->pinctrl);
	}

	KCLIGHT_N_LOG("[OUT]");
	return ret;

exit:
	KCLIGHT_E_LOG("[OUT] ret=%d", ret);
	return ret;
}

static int kclight_i2c_gpio_set_non_i2c_gpio(struct fled_data *data, int val)
{
	int ret = 0;

	KCLIGHT_N_LOG("[IN] data=0x%p", data);
	if (!data) {
		KCLIGHT_E_LOG("Invalid parameter!");
		ret = -EINVAL;
		goto exit;
	}

	KCLIGHT_D_LOG("reset_gpio==%d", val);
	gpio_set_value(data->reset_gpio, val);
	KCLIGHT_D_LOG("strb0_gpio==%d", val);
	gpio_set_value(data->strb0_gpio, val);
	KCLIGHT_D_LOG("strb1_gpio==%d", val);
	gpio_set_value(data->strb1_gpio, val);

	KCLIGHT_N_LOG("[OUT]");
	return ret;

exit:
	KCLIGHT_E_LOG("[OUT] ret=%d", ret);
	return ret;
}

static void kclight_i2c_write(struct fled_data *fled_data, uint8_t addr, uint8_t write_data)
{
	sda_low(fled_data,1);
	scl_low(fled_data,1);

	if(i2c_1byte_send(fled_data,0xC6)  == 0)
	{
		i2c_1byte_send(fled_data,addr);
		i2c_1byte_send(fled_data,write_data);

		KCLIGHT_N_LOG("addr:[0x%x], data:[0x%x]", addr, write_data);
	}

	sda_low(fled_data,1);
	scl_high(fled_data,1);
	sda_high(fled_data,2);
}

static void fled_common(struct fled_data *data)
{
	KCLIGHT_D_LOG("[IN]");
	KCLIGHT_D_LOG("reset_gpio=H");

	gpio_set_value(data->reset_gpio, 1);

/* change pinctrl for i2c */
	KCLIGHT_D_LOG("pinctrl_select_state. i2c_scl=H, i2c_sda=H");
	pinctrl_select_state(data->pinctrl,data->i2c_active);
	udelay(1);

/* change Flash mA */
	kclight_i2c_write(data, FLED_FLASH_DEFAULT_REG, FLED_FLASH_DEFAULT_VAL);
/* change torch mA */
	kclight_i2c_write(data, FLED_TORCH_REG, FLED_TORCH_DEFAULT_VAL);
/* change Flash timer */
	kclight_i2c_write(data, FLED_FLASH_TIMER_DEFAULT_REG, FLED_FLASH_TIMER_DEFAULT_VAL);
/* change Flash sig. LED1 enable */
	kclight_i2c_write(data, FLED_SIGNAL_LED1_DEFAULT_REG, FLED_SIGNAL_LED1_DEFAULT_VAL);

	KCLIGHT_D_LOG("[OUT]");
}

static void fled_off(struct fled_data *data)
{
	KCLIGHT_D_LOG("[IN]");

	KCLIGHT_D_LOG("reset_gpio=H");
	gpio_set_value(data->reset_gpio, 1);
	usleep_range(100, 200);

	KCLIGHT_D_LOG("strb0_gpio=L");
	gpio_set_value(data->strb0_gpio, 0);

	KCLIGHT_D_LOG("strb1_gpio=L");
	gpio_set_value(data->strb1_gpio, 0);

	usleep_range(100, 200);

	KCLIGHT_D_LOG("reset_gpio=L");
	gpio_set_value(data->reset_gpio, 0);

	KCLIGHT_D_LOG("[OUT]");
}

static void fled_on_flash(struct fled_data *data)
{
	KCLIGHT_D_LOG("[IN]");

	KCLIGHT_D_LOG("strb0_gpio=H");
	gpio_set_value(data->strb0_gpio, 1);
	usleep_range(100, 200);

	KCLIGHT_D_LOG("[OUT]");
}

static void fled_on_torch(struct fled_data *data, int level)
{
	KCLIGHT_D_LOG("[IN] level=[%d]", level);

/* set torch mA */
	kclight_i2c_write(data, FLED_TORCH_REG, fled_reg_torch_level[level]);

	KCLIGHT_D_LOG("strb1_gpio=H");
	gpio_set_value(data->strb1_gpio, 1);
	usleep_range(100, 200);

	pinctrl_select_state(data->pinctrl,data->i2c_suspend);

	KCLIGHT_D_LOG("[OUT]");
}

static void led_set(struct led_classdev *cdev, enum led_brightness value)
{
	struct fled_data *data =
		container_of(cdev, struct fled_data, cdev);

	KCLIGHT_D_LOG("[IN] name=%s value=0x%08x", cdev->name, value);
	mutex_lock(&data->fled_lock);

	if(!kclight_i2c_gpio_request(data)) {
		kclight_i2c_gpio_set_non_i2c_gpio(data, 0);
		fled_off(data);
		if ((value > 0)&&(value <= TORCH_BRIGHTNESS_LEVEL_MAX)) {
			fled_common(data);
			fled_on_torch(data, value-1);
		} else if (value == 0x10) {
			fled_common(data);
			fled_on_flash(data);
		}
		kclight_i2c_gpio_free(data);
	}

	mutex_unlock(&data->fled_lock);

	KCLIGHT_D_LOG("[OUT]");
}

static enum led_brightness led_get(struct led_classdev *cdev)
{
	int32_t lret = 0;
	struct fled_data *data =
		container_of(cdev, struct fled_data, cdev);

	KCLIGHT_D_LOG("[IN] name=%s", cdev->name);

	lret = data->cdev.brightness;

	KCLIGHT_D_LOG("[OUT] lret=0x%08x", lret);

	return lret;
}

static int kc_light_ktd2687_probe(struct platform_device *pdev)
{
	struct fled_data *data;
	int ret = 0;

	KCLIGHT_N_LOG("[IN] pdev=0x%p", pdev);

	data = kzalloc(sizeof(struct fled_data), GFP_KERNEL);
	if (!data) {
		KCLIGHT_E_LOG("Failed kzalloc");
		ret = -ENOMEM;
		goto exit;
	}

	mutex_init(&data->fled_lock);
	data->pdev = pdev;
	platform_set_drvdata(pdev, data);

	data->cdev.name			  = "mobilelightinfo";
	data->cdev.brightness_set = led_set;
	data->cdev.brightness_get = led_get;
	data->cdev.brightness     = 0;
	data->cdev.max_brightness = 0xffffffff;

	data->reset_gpio_req = false;
	data->strb0_gpio_req = false;
	data->strb1_gpio_req = false;
	data->i2c_sda_req = false;
	data->i2c_scl_req = false;

	ret = led_classdev_register(&pdev->dev, &data->cdev);
	if (ret < 0) {
		KCLIGHT_E_LOG("unable to register led %s", data->cdev.name);
		goto fail_led_classdev_register;
	}

	data->reset_gpio = of_get_named_gpio(pdev->dev.of_node, "kc,flash_reset", 0);
	if (!gpio_is_valid(data->reset_gpio)) {
		KCLIGHT_E_LOG("No valid RESET GPIO specified %d", data->reset_gpio);
		ret = -ENODEV;
		goto fail_fled_get_gpio;
	}
	KCLIGHT_E_LOG("reset_gpio = %d", data->reset_gpio);

	data->strb0_gpio = of_get_named_gpio(pdev->dev.of_node, "kc,flash_strb0", 0);
	if (!gpio_is_valid(data->strb0_gpio)) {
		KCLIGHT_E_LOG("No valid STRB0 GPIO specified %d", data->strb0_gpio);
		ret = -ENODEV;
		goto fail_fled_get_gpio;
	}
	KCLIGHT_E_LOG("strb0_gpio = %d", data->strb0_gpio);

	data->strb1_gpio = of_get_named_gpio(pdev->dev.of_node, "kc,flash_strb1", 0);
	if (!gpio_is_valid(data->strb1_gpio)) {
		KCLIGHT_E_LOG("No valid STRB1 GPIO specified %d", data->strb1_gpio);
		ret = -ENODEV;
		goto fail_fled_get_gpio;
	}
	KCLIGHT_E_LOG("strb1_gpio = %d", data->strb1_gpio);

	data->i2c_sda = of_get_named_gpio(pdev->dev.of_node, "kc,flash_sda", 0);
	if (!gpio_is_valid(data->i2c_sda)) {
		KCLIGHT_E_LOG("No valid SDA GPIO specified %d", data->i2c_sda);
		ret = -ENODEV;
		goto fail_fled_get_gpio;
	}
	KCLIGHT_E_LOG("i2c_sda = %d", data->i2c_sda);

	data->i2c_scl = of_get_named_gpio(pdev->dev.of_node, "kc,flash_scl", 0);
	if (!gpio_is_valid(data->i2c_scl)) {
		KCLIGHT_E_LOG("No valid SCL GPIO specified %d", data->i2c_scl);
		ret = -ENODEV;
		goto fail_fled_get_gpio;
	}
	KCLIGHT_E_LOG("i2c_scl = %d", data->i2c_scl);

    ret = kclight_i2c_gpio_request(data);
    if (ret) {
    	goto fail_fled_get_gpio;
    }




	KCLIGHT_D_LOG("reset_gpio=L");
	gpio_set_value(data->reset_gpio, 0);
	KCLIGHT_D_LOG("strb0_gpio=L");
	gpio_set_value(data->strb0_gpio, 0);
	KCLIGHT_D_LOG("strb1_gpio=L");
	gpio_set_value(data->strb1_gpio, 0);

	KCLIGHT_D_LOG("pinctrl_select_state. i2c_scl=H, i2c_sda=H");
	pinctrl_select_state(data->pinctrl,data->i2c_active);

	kclight_i2c_gpio_free(data);

	data->state = 0;

	KCLIGHT_N_LOG("[OUT]");
	return 0;

fail_fled_get_gpio:
fail_led_classdev_register:
	mutex_destroy(&data->fled_lock);

exit:
	KCLIGHT_E_LOG("[OUT] ret=%d", ret);
	return ret;
}

static int kc_light_ktd2687_remove(struct platform_device *pdev)
{
	struct fled_data *data = platform_get_drvdata(pdev);
	int ret = 0;
	int retry = 0;

	KCLIGHT_D_LOG("[IN]");

	KCLIGHT_D_LOG("reset_gpio=L");
	mutex_lock(&data->fled_lock);
	do {
		if (retry != 0) {
			mdelay(GPIO_REQUEST_RETRIES_DELAY);
		}
		ret = gpio_request(data->reset_gpio, KCLIGHT_DRV_NAME);
	} while ((ret < 0) && (++retry < GPIO_REQUEST_RETRIES_NUM));
	if (ret < 0) {
		KCLIGHT_E_LOG("failed to request GPIO=%d, ret=%d",
			data->reset_gpio, ret);
	} else {
		gpio_set_value(data->reset_gpio, 0);
		usleep_range(3000, 4000);
		gpio_free(data->reset_gpio);
	}
	mutex_unlock(&data->fled_lock);
	mutex_destroy(&data->fled_lock);

	KCLIGHT_D_LOG("[OUT]");

	return 0;
}

static struct of_device_id kclight_match_table[] = {
	{ .compatible = KCLIGHT_DRV_NAME,},
	{}
};
MODULE_DEVICE_TABLE(of, kclight_match_table);

static struct platform_driver kc_light_ktd2687_driver = {
	.driver = {
		.name   = "kc_light_ktd2687",
		.owner  = THIS_MODULE,
		.of_match_table = kclight_match_table,
	},
	.probe  = kc_light_ktd2687_probe,
	.remove = kc_light_ktd2687_remove,
};

static int __init kc_light_ktd2687_init(void)
{
	int32_t rc = 0;
	KCLIGHT_D_LOG("[IN]");
	rc = platform_driver_register(&kc_light_ktd2687_driver);
	if (rc != 0) {
		KCLIGHT_E_LOG("can't add platform driver");
		rc = -ENOTSUPP;
		return rc;
	}
	KCLIGHT_D_LOG("[OUT]");
	return 0;
}

static void __exit kc_light_ktd2687_exit(void)
{
	KCLIGHT_D_LOG("[IN]");
	platform_driver_unregister(&kc_light_ktd2687_driver);
	KCLIGHT_D_LOG("[OUT]");
}

module_init(kc_light_ktd2687_init);
module_exit(kc_light_ktd2687_exit);

MODULE_AUTHOR("Kyocera Inc.");
MODULE_DESCRIPTION("KC LED driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("leds-kinetic");

