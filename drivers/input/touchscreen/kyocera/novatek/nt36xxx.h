/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2022 KYOCERA Corporation
 *
 * Copyright (C) 2010 - 2021 Novatek, Inc.
 *
 * $Revision: 85553 $
 * $Date: 2021-07-22 15:15:21 +0800 (週四, 22 七月 2021) $
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 */
#ifndef 	_LINUX_NVT_TOUCH_H
#define		_LINUX_NVT_TOUCH_H

// KCTP_CUST
#include <linux/kctouch.h>

#include <linux/delay.h>
#include <linux/i2c.h>
#include <linux/input.h>
#include <linux/uaccess.h>

#ifdef CONFIG_HAS_EARLYSUSPEND
#include <linux/earlysuspend.h>
#endif

#include "nt36xxx_mem_map.h"
// KCTP_CUST
#include "ktp_drv_novatek.h"

#define NVT_DEBUG 1

//---GPIO number---
#define NVTTOUCH_RST_PIN 980
#define NVTTOUCH_INT_PIN 943


//---INT trigger mode---
//#define IRQ_TYPE_EDGE_RISING 1
//#define IRQ_TYPE_EDGE_FALLING 2
#ifdef KCTP_CUST
#define INT_TRIGGER_TYPE IRQ_TYPE_EDGE_FALLING
#else
#define INT_TRIGGER_TYPE IRQ_TYPE_EDGE_RISING
#endif // KCTP_CUST

//---I2C driver info.---
#define NVT_I2C_NAME "NVT-ts"
#define I2C_BLDR_Address 0x01
#define I2C_FW_Address 0x01
#define I2C_HW_Address 0x62

#ifdef KCTP_CUST
#define CHIP_CHK_RETRY 2

#define GLOVE_OFF_MODE 		0x71
#define GLOVE_ALWAYSON_MODE 0x72
#define GLOVE_AUTO_MODE 	0x73

#define CHARGEMODE_ON 	0x51
#define CHARGEMODE_OFF 	0x53

typedef enum {
	FWUPDETE_STATE_INIT = 0,
	FWUPDETE_STATE_COMPLETE = 1,
} FW_UPDETE_STATE;
#define KTP_FWUPDETE_TIMEOUT		2000

#else
#define CHIP_CHK_RETRY 5
#endif // KCTP_CUST

#ifdef KCTP_CUST

#define NVT_LOG(fmt, args...)	 \
	do { \
		if (nvt_ts_log_level & KCTP_NVT_DEBUG_ENABLE) {\
				pr_err("[%s] %s %d: " fmt, NVT_I2C_NAME, __func__, __LINE__, ##args);\
		}else{ \
				pr_info("[%s] %s %d: " fmt, NVT_I2C_NAME, __func__, __LINE__, ##args);\
		} \
	} while (0)

#define NVT_ERR(fmt, args...)    pr_err("[%s] %s %d: " fmt, NVT_I2C_NAME, __func__, __LINE__, ##args)
#else
#if NVT_DEBUG
#define NVT_LOG(fmt, args...)    pr_err("[%s] %s %d: " fmt, NVT_I2C_NAME, __func__, __LINE__, ##args)
#else
#define NVT_LOG(fmt, args...)    pr_info("[%s] %s %d: " fmt, NVT_I2C_NAME, __func__, __LINE__, ##args)
#endif
#define NVT_ERR(fmt, args...)    pr_err("[%s] %s %d: " fmt, NVT_I2C_NAME, __func__, __LINE__, ##args)
#endif // KCTP_CUST

//---Input device info.---
#define NVT_TS_NAME "NVTCapacitiveTouchScreen"
#define NVT_PEN_NAME "NVTCapacitivePen"

//---Touch info.---
#define TOUCH_DEFAULT_MAX_WIDTH 1080
#ifdef KCTP_CUST
#define TOUCH_DEFAULT_MAX_HEIGHT 2400
#else
#define TOUCH_DEFAULT_MAX_HEIGHT 1920
#endif // KCTP_CUST

#define TOUCH_MAX_FINGER_NUM 10
#define TOUCH_KEY_NUM 0
#if TOUCH_KEY_NUM > 0
extern const uint16_t touch_key_array[TOUCH_KEY_NUM];
#endif
#ifdef KCTP_CUST
#define TOUCH_FORCE_NUM 	KTP_MAX_PRESSURE_SIZE
#define TOUCH_AREA			KTP_MAX_AREA_SIZE
#else
#define TOUCH_FORCE_NUM 1000
#define TOUCH_AREA		255
#endif // KCTP_CUST
//---for Pen---
#define PEN_PRESSURE_MAX (4095)
#define PEN_DISTANCE_MAX (1)
#define PEN_TILT_MIN (-60)
#define PEN_TILT_MAX (60)

/* Enable only when module have tp reset pin and connected to host */
#define NVT_TOUCH_SUPPORT_HW_RST 0

//---Customerized func.---
#define NVT_TOUCH_PROC 1
#define NVT_TOUCH_EXT_PROC 1
#define NVT_TOUCH_MP 1
#define MT_PROTOCOL_B 1
#define WAKEUP_GESTURE 1
#if WAKEUP_GESTURE
extern const uint16_t gesture_key_array[];
#endif
#define BOOT_UPDATE_FIRMWARE 1
#define BOOT_UPDATE_FIRMWARE_NAME "novatek_ts_fw.bin"
#ifdef KCTP_CUST
#define KCTP_FIRMWARE_NAME_PREFIX "novatek_ts_fw"
#define KCTP_FIRMWARE_NAME_SUFFIX ".bin"
#endif // KCTP_CUST

//---ESD Protect.---
#ifdef KCTP_CUST
#define NVT_TOUCH_ESD_PROTECT 1
#define NVT_TOUCH_ESD_CHECK_PERIOD 5000	/* ms */
#else
#define NVT_TOUCH_ESD_PROTECT 0
#define NVT_TOUCH_ESD_CHECK_PERIOD 1500	/* ms */
#endif // KCTP_CUST

#define CHECK_PEN_DATA_CHECKSUM 0

struct nvt_ts_data {
	struct i2c_client *client;
	struct input_dev *input_dev;
#ifdef KCTP_CUST
	struct work_struct restore_pram_work;
	struct work_struct nvt_fwu_work;
#else
	struct delayed_work nvt_fwu_work;
#endif // KCTP_CUST
	uint16_t addr;
	int8_t phys[32];
#ifdef KCTP_CUST
	int fw_update_state;
	struct notifier_block drm_panel_notif;
	int32_t lcd_reset_gpio;
	uint32_t lcd_reset_flags;
	int32_t lcd_det_gpio;
	uint32_t lcd_det_flags;
#else
#if defined(CONFIG_FB)
#if defined(CONFIG_DRM_PANEL)
	struct notifier_block drm_panel_notif;
#elif defined(_MSM_DRM_NOTIFY_H_)
	struct notifier_block drm_notif;
#else
	struct notifier_block fb_notif;
#endif
#elif defined(CONFIG_HAS_EARLYSUSPEND)
	struct early_suspend early_suspend;
#endif
#endif // KCTP_CUST
	uint8_t fw_ver;
	uint8_t x_num;
	uint8_t y_num;
	uint16_t abs_x_max;
	uint16_t abs_y_max;
	uint8_t max_touch_num;
	uint8_t max_button_num;
	uint32_t int_trigger_type;
	int32_t irq_gpio;
	uint32_t irq_flags;
	int32_t reset_gpio;
	uint32_t reset_flags;
	struct mutex lock;
	const struct nvt_ts_mem_map *mmap;
	uint16_t nvt_pid;
	uint8_t *xbuf;
	struct mutex xbuf_lock;
	bool irq_enabled;
	bool pen_support;
	bool stylus_resol_double;
	uint8_t x_gang_num;
	uint8_t y_gang_num;
	struct input_dev *pen_input_dev;
	int8_t pen_phys[32];
};

#if NVT_TOUCH_PROC
struct nvt_flash_data{
	rwlock_t lock;
	struct i2c_client *client;
};
#endif

typedef enum {
	RESET_STATE_INIT = 0xA0,// IC reset
	RESET_STATE_REK,		// ReK baseline
	RESET_STATE_REK_FINISH,	// baseline is ready
	RESET_STATE_NORMAL_RUN,	// normal run
	RESET_STATE_MAX  = 0xAF
} RST_COMPLETE_STATE;

typedef enum {
    EVENT_MAP_HOST_CMD                      = 0x50,
    EVENT_MAP_HANDSHAKING_or_SUB_CMD_BYTE   = 0x51,
    EVENT_MAP_RESET_COMPLETE                = 0x60,
    EVENT_MAP_FWINFO                        = 0x78,
    EVENT_MAP_PROJECTID                     = 0x9A,
} I2C_EVENT_MAP;

#define NVT_XBUF_LEN	(1025)

//---extern structures---
extern struct nvt_ts_data *ts;

//---extern functions---
extern int32_t CTP_I2C_READ(struct i2c_client *client, uint16_t address, uint8_t *buf, uint16_t len);
extern int32_t CTP_I2C_WRITE(struct i2c_client *client, uint16_t address, uint8_t *buf, uint16_t len);
extern void nvt_bootloader_reset(void);
extern void nvt_sw_reset_idle(void);
extern int32_t nvt_check_fw_reset_state(RST_COMPLETE_STATE check_reset_state);
extern int32_t nvt_get_fw_info(void);
extern int32_t nvt_clear_fw_status(void);
extern int32_t nvt_check_fw_status(void);
extern int32_t nvt_set_page(uint16_t i2c_addr, uint32_t addr);
#if NVT_TOUCH_ESD_PROTECT
extern void nvt_esd_check_enable(uint8_t enable);
#endif /* #if NVT_TOUCH_ESD_PROTECT */
extern void nvt_stop_crc_reboot(void);

#endif /* _LINUX_NVT_TOUCH_H */
