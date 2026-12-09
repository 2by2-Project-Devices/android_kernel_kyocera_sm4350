
/*******************************************************************************
* Copyright (C) 2021 Maxim Integrated Products, Inc., All Rights Reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining a
* copy of this software and associated documentation files (the "Software"),
* to deal in the Software without restriction, including without limitation
* the rights to use, copy, modify, merge, publish, distribute, sublicense,
* and/or sell copies of the Software, and to permit persons to whom the
* Software is furnished to do so, subject to the following conditions:
*
* The above copyright notice and this permission notice shall be included
* in all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS
* OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
* IN NO EVENT SHALL MAXIM INTEGRATED BE LIABLE FOR ANY CLAIM, DAMAGES
* OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
* ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
* OTHER DEALINGS IN THE SOFTWARE.
*
* Except as contained in this notice, the name of Maxim Integrated
* Products, Inc. shall not be used except as stated in the Maxim Integrated
* Products, Inc. Branding Policy.
*
* The mere transfer of this software does not imply any licenses
* of trade secrets, proprietary technology, copyrights, patents,
* trademarks, maskwork rights, or any other form of intellectual
* property whatsoever. Maxim Integrated Products, Inc. retains all
* ownership rights.
*******************************************************************************
*/
/*
 * This software is contributed or developed by KYOCERA Corporation.
 * (C) 2022 KYOCERA Corporation
 */

#include <linux/init.h>
#include <linux/module.h>
#include <linux/slab.h>
#include <linux/i2c.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/mod_devicetable.h>
#include <linux/power_supply.h>
#include <linux/of.h>
#include <linux/irq.h>
#include <linux/gpio.h>
#include <linux/mfd/max77729-private.h>
#include <linux/platform_device.h>
#include <linux/workqueue.h>
#include <linux/usb/typec.h>
#include <linux/usb/typec/maxim/max77729_usbc.h>
#include <linux/usb/typec/maxim/max77729_alternate.h>

#include <linux/extcon-provider.h>

#if IS_ENABLED(CONFIG_KC_USB_SWIC)
#include <misc/swic/swic.h>
#endif

extern void stop_usb_host(void *data);
extern void stop_usb_peripheral(void *data);
extern void start_usb_host(void *data, bool ss);
extern void start_usb_peripheral(void *data);

extern struct max77729_usbc_platform_data *g_usbc_data;


int max77729_process_check_accessory(void *data){
	//to do something.


	return 0;
}


void max77729_dp_detach(void *data)
{
	struct max77729_usbc_platform_data *usbpd_data = data;
	pr_info("%s: dp_is_connect %d\n", __func__, usbpd_data->dp_is_connect);
	usbpd_data->dp_is_connect = 0;
	usbpd_data->dp_hs_connect = 0;
	usbpd_data->is_sent_pin_configuration = 0;
}


void max77729_set_cc_open(int enable)
{
	usbc_cmd_data value;
	u8 op_data = 0x00;

	init_usbc_cmd_data(&value);
	value.opcode = OPCODE_FW_CC_OPEN;
	value.write_data[0] = enable;
	value.write_length = 1;
	value.read_length = 0;
	max77729_usbc_opcode_write(g_usbc_data, &value);
	pr_info("%s : OPCODE(0x%02x) W_LENGTH(%d) R_LENGTH(%d) AUTOIBUS(0x%x)\n",
		__func__, value.opcode, value.write_length, value.read_length, op_data);
}
EXPORT_SYMBOL(max77729_set_cc_open);


static irqreturn_t max77729_vconncop_irq(int irq, void *data)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;
	max77729_read_reg(usbc_data->muic, REG_CC_STATUS1, &cc_data->cc_status1);
	cc_data->vconnocp = (cc_data->cc_status1 & BIT_VCONNOCPI)
			>> FFS(BIT_VCONNOCPI);
	msg_maxim("New VCONNOCP Status Interrupt (%d)",
		cc_data->vconnocp);
	return IRQ_HANDLED;
}

static irqreturn_t max77729_vsafe0v_irq(int irq, void *data)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;
	u8 ccpinstat = 0;
	/* pr_debug("%s: IRQ(%d)_IN\n", __func__, irq); */
	max77729_read_reg(usbc_data->muic, REG_BC_STATUS, &cc_data->bc_status);
	max77729_read_reg(usbc_data->muic, REG_CC_STATUS0, &cc_data->cc_status0);
	max77729_read_reg(usbc_data->muic, REG_CC_STATUS1, &cc_data->cc_status1);
	ccpinstat = (cc_data->cc_status0 & BIT_CCPinStat)
				>> FFS(BIT_CCPinStat);
	cc_data->vsafe0v = (cc_data->cc_status1 & BIT_VSAFE0V)
				>> FFS(BIT_VSAFE0V);

	msg_maxim("New VSAFE0V Status Interrupt (%d)",
		cc_data->vsafe0v);
	/* pr_debug("%s: IRQ(%d)_OUT\n", __func__, irq); */

	return IRQ_HANDLED;
}



static irqreturn_t max77729_moisture_irq(int irq, void *data)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;
	u8 connstat = 0;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
	union power_supply_propval pvalue ={0,};
#endif

	max77729_read_reg(usbc_data->muic, REG_CC_STATUS1, &cc_data->cc_status1);
	connstat = (cc_data->cc_status1 & BIT_ConnStat)
				>> FFS(BIT_ConnStat);

	switch (connstat) {
	case DRY:
		msg_maxim("== RUN-DRY DETECT ==");
		if (usbc_data->current_connstat != DRY) {
			usbc_data->prev_connstat = usbc_data->current_connstat;
			usbc_data->current_connstat = DRY;
			//to do something
			usbc_data->typec_cap.type = TYPEC_PORT_DRP;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
			pvalue.intval = 0;
			psy_do_property("usb", set, (enum power_supply_property) POWER_SUPPLY_PROP_MOISTURE_DETECTED, pvalue);
#endif
		}
		break;

	case WATER:
		msg_maxim("== WATER DETECT ==");
		if (usbc_data->current_connstat != WATER) {
			usbc_data->prev_connstat = usbc_data->current_connstat;
			usbc_data->current_connstat = WATER;
			//to do something
			usbc_data->typec_cap.type = TYPEC_PORT_SNK;
#if IS_BUILTIN(CONFIG_KC_UEVENT)
			pvalue.intval = 1;
			psy_do_property("usb", set, (enum power_supply_property) POWER_SUPPLY_PROP_MOISTURE_DETECTED, pvalue);
#endif
		}
		break;
	default:
		break;

	}
	return IRQ_HANDLED;
}


static irqreturn_t max77729_ccpinstat_irq(int irq, void *data)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;
	/* union power_supply_propval val; */
	u8 ccpinstat = 0;

	max77729_read_reg(usbc_data->muic, REG_CC_STATUS0, &cc_data->cc_status0);

	/* pr_debug("%s: IRQ(%d)_IN\n", __func__, irq); */
	ccpinstat = (cc_data->cc_status0 & BIT_CCPinStat)
		>> FFS(BIT_CCPinStat);

	switch (ccpinstat) {
	case NO_DETERMINATION:
			msg_maxim("CCPINSTAT (NO_DETERMINATION)");
			break;
	case CC1_ACTIVE:
			msg_maxim("CCPINSTAT (CC1_ACTIVE)");
			break;

	case CC2_ACTVIE:
			msg_maxim("CCPINSTAT (CC2_ACTIVE)");
			break;

	default:
			msg_maxim("CCPINSTAT [%d]", ccpinstat);
			break;

	}
	cc_data->ccpinstat = ccpinstat;
	usbc_data->cc_pin_status  = ccpinstat;
	return IRQ_HANDLED;
}

static irqreturn_t max77729_ccistat_irq(int irq, void *data)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;

#if IS_ENABLED(CONFIG_EXTCON)
	union extcon_property_value eval;
#endif
	u8 ccistat = 0;

	max77729_read_reg(usbc_data->muic, REG_CC_STATUS0, &cc_data->cc_status0);
	pr_debug("%s: IRQ(%d)_IN\n", __func__, irq);
	ccistat = (cc_data->cc_status0 & BIT_CCIStat) >> FFS(BIT_CCIStat);
	switch (ccistat) {
	case NOT_IN_UFP_MODE:
		msg_maxim("Not in UFP");
		break;

	case CCI_500mA:
		msg_maxim("Vbus Current is 500mA!");
		break;

	case CCI_1_5A:
		msg_maxim("Vbus Current is 1.5A!");
		break;

	case CCI_3_0A:
		msg_maxim("Vbus Current is 3.0A!");
		break;

	default:
		msg_maxim("CCINSTAT(Never Call this routine) !");
		break;

	}
	cc_data->ccistat = ccistat;
	pr_debug("%s: IRQ(%d)_OUT\n", __func__, irq);

#if IS_ENABLED(CONFIG_EXTCON)
	eval.intval = cc_data->ccistat > CCI_500mA ? 1 : 0;
//	extcon_set_property(usbc_data->extcon, EXTCON_USB, EXTCON_PROP_USB_TYPEC_MED_HIGH_CURRENT, eval);
	extcon_set_property(usbc_data->extcon, EXTCON_USB, EXTCON_PROP_USB_MAX, eval);
#endif	
	max77729_notify_rp_current_level(usbc_data);

	return IRQ_HANDLED;
}


static irqreturn_t max77729_ccvnstat_irq(int irq, void *data)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;
	u8 ccvcnstat = 0;

	max77729_read_reg(usbc_data->muic, REG_CC_STATUS0, &cc_data->cc_status0);

	pr_debug("%s: IRQ(%d)_IN\n", __func__, irq);
	ccvcnstat = (cc_data->cc_status0 & BIT_CCVcnStat) >> FFS(BIT_CCVcnStat);

	switch (ccvcnstat) {
	case 0:
		msg_maxim("Vconn Disabled");
		if (cc_data->current_vcon != OFF) {
			cc_data->previous_vcon = cc_data->current_vcon;
			cc_data->current_vcon = OFF;
		}
		break;

	case 1:
		msg_maxim("Vconn Enabled");
		if (cc_data->current_vcon != ON) {
			cc_data->previous_vcon = cc_data->current_vcon;
			cc_data->current_vcon = ON;
		}
		break;

	default:
		msg_maxim("ccvnstat(Never Call this routine) !");
		break;

	}
	cc_data->ccvcnstat = ccvcnstat;
	pr_debug("%s: IRQ(%d)_OUT\n", __func__, irq);


	return IRQ_HANDLED;
}

static void max77729_ccstat_irq_handler(void *data, int irq)
{
	struct max77729_usbc_platform_data *usbc_data = data;
	struct max77729_cc_data *cc_data = usbc_data->cc_data;
	u8 ccstat = 0;
	static u8 last_ccstat = cc_No_Connection;
	u8 ccpinstat = 0;

	/* int prev_power_role = usbc_data->typec_power_role; */
	/* union power_supply_propval val; */

	max77729_read_reg(usbc_data->muic, REG_CC_STATUS0, &cc_data->cc_status0);
	ccstat =  (cc_data->cc_status0 & BIT_CCStat) >> FFS(BIT_CCStat);
	if (irq == CCIC_IRQ_INIT_DETECT) {
		if (ccstat == cc_SINK)
			msg_maxim("initial time : SNK");
		else
			return;
	}
	if (ccstat == cc_No_Connection)
		usbc_data->pd_state = max77729_State_PE_Initial_detach;
	else if (ccstat == cc_SOURCE)
		usbc_data->pd_state = max77729_State_PE_SRC_Send_Capabilities;
	else if (ccstat == cc_SINK)
		usbc_data->pd_state = max77729_State_PE_SNK_Wait_for_Capabilities;


	if (!ccstat) {
		if (usbc_data->plug_attach_done) {
			msg_maxim("PLUG_DETACHED ---");
				usbc_data->typec_power_role = TYPEC_SINK;
				usbc_data->typec_data_role = TYPEC_DEVICE;
				usbc_data->pwr_opmode = TYPEC_PWR_MODE_USB;
			if (usbc_data->typec_try_state_change == TRY_ROLE_SWAP_PR ||
				usbc_data->typec_try_state_change == TRY_ROLE_SWAP_DR) {
				/* Role change try and new mode detected */
				msg_maxim("typec_reverse_completion, detached while pd_swap");
				usbc_data->typec_try_state_change = TRY_ROLE_SWAP_NONE;
				complete(&usbc_data->typec_reverse_completion);
			}

			if (usbc_data->pd_data->current_dr == UFP)
				stop_usb_peripheral(usbc_data);
			else if (usbc_data->pd_data->current_dr == DFP)
				stop_usb_host(usbc_data);

			usbc_data->plug_attach_done = 0;
			usbc_data->is_hvdcp = false;
			usbc_data->cc_data->current_pr = 0xFF;
			usbc_data->pd_data->current_dr = 0xFF;
			usbc_data->cc_data->current_vcon = 0xFF;
			usbc_data->detach_done_wait = 1;
		}
	} else {
		if (!usbc_data->plug_attach_done) {
			msg_maxim("PLUG_ATTACHED +++");
			usbc_data->plug_attach_done = 1;
		}
	}

	switch (ccstat) {
	case cc_No_Connection:
			msg_maxim("ccstat : cc_No_Connection");
			usbc_data->adapter_svid	= 0x0;
			usbc_data->adapter_id	= 0x0;
			usbc_data->xid	= 0x0;
			usbc_data->send_vdm_identity = 0;
			usbc_data->sink_Ready = false;
			usbc_data->source_Ready = false;
			if (usbc_data->typec_try_pps_enable == TRY_PPS_ENABLE){
				usbc_data->typec_try_pps_enable = TRY_PPS_NONE;
				complete(&usbc_data->pps_in_wait);
			}

			usbc_data->src_cap_flag = 0x0;
			usbc_data->pd_data->cc_status = CC_NO_CONN;
			usbc_data->is_samsung_accessory_enter_mode = 0;
			usbc_data->pn_flag = false;
			usbc_data->pd_support = false;
			usbc_data->srcccap_request_retry = false;
			usbc_data->acc_type = 0;

			if (!usbc_data->typec_try_state_change)
				max77729_usbc_clear_queue(usbc_data);

			usbc_data->typec_power_role = TYPEC_SINK;

#if IS_ENABLED(CONFIG_KC_USB_SWIC)
			swic_detect_audio(false);
			if (last_ccstat == cc_Audio_Accessory) {
				swic_notify(SWIC_MODE_AUDIO_TO_PLUGOUT);
			} else {
				swic_notify(SWIC_MODE_USB_TO_PLUGOUT);
			}
#endif
			max77729_detach_pd(usbc_data);
			usbc_data->pd_pr_swap = cc_No_Connection;
			max77729_vbus_turn_on_ctrl(usbc_data, OFF, false);
			cancel_delayed_work(&usbc_data->vbus_hard_reset_work);

			break;
	case cc_SINK:
			msg_maxim("ccstat : cc_SINK");
			usbc_data->pd_data->cc_status = CC_SNK;
			usbc_data->pn_flag = false;
			ccpinstat = (cc_data->cc_status0 & BIT_CCPinStat) >> FFS(BIT_CCPinStat);
			cc_data->ccpinstat = ccpinstat;
			usbc_data->cc_pin_status  = ccpinstat;
			usbc_data->typec_power_role = TYPEC_SINK;
			if (cc_data->current_pr != SNK) {
				cc_data->previous_pr = cc_data->current_pr;
				cc_data->current_pr = SNK;
				/* if (prev_power_role == TYPEC_SOURCE) */

			}
#if IS_ENABLED(CONFIG_KC_USB_SWIC)
			swic_detect_audio(false);
			swic_notify(SWIC_MODE_PLUGOUT_TO_USB);
#endif
			if (usbc_data->pd_data->current_dr == DFP)
				stop_usb_host(usbc_data);
			else
				stop_usb_peripheral(usbc_data);

			max77729_vbus_turn_on_ctrl(usbc_data, OFF, true);

			if (usbc_data->pd_data->current_dr == DFP)
				start_usb_host(usbc_data, true);
			else
				start_usb_peripheral(usbc_data);


			max77729_notify_rp_current_level(usbc_data);
			break;
	case cc_SOURCE:
			msg_maxim("ccstat : cc_SOURCE");
			usbc_data->pd_data->cc_status = CC_SRC;
			usbc_data->pn_flag = false;
			usbc_data->srcccap_request_retry = false;

			usbc_data->typec_power_role = TYPEC_SOURCE;
			if (cc_data->current_pr != SRC) {
				cc_data->previous_pr = cc_data->current_pr;
				cc_data->current_pr = SRC;

				/* if (prev_power_role == TYPEC_SINK) */
			}

			if (usbc_data->pd_data->current_dr == UFP)
				stop_usb_peripheral(usbc_data);
			else
				stop_usb_host(usbc_data);

			max77729_vbus_turn_on_ctrl(usbc_data, ON, false);

			if (usbc_data->pd_data->current_dr == UFP)
				start_usb_peripheral(usbc_data);
			else
				start_usb_host(usbc_data, true);

			break;
	case cc_Audio_Accessory:
			msg_maxim("ccstat : cc_Audio_Accessory");
			usbc_data->acc_type = 1;
			max77729_process_check_accessory(usbc_data);
#if IS_ENABLED(CONFIG_KC_USB_SWIC)
			swic_detect_audio(true);
			swic_notify(SWIC_MODE_PLUGOUT_TO_AUDIO);
#endif
			break;
	case cc_Debug_Accessory:
			msg_maxim("ccstat : cc_Debug_Accessory");
			break;
	case cc_Error:
			msg_maxim("ccstat : cc_Error");
			break;
	case cc_Disabled:
			msg_maxim("ccstat : cc_Disabled");
			break;
	case cc_RFU:
			msg_maxim("ccstat : cc_RFU");
			break;
	default:
			break;
	}
	last_ccstat = ccstat;
}

static irqreturn_t max77729_ccstat_irq(int irq, void *data)
{
	pr_debug("%s: IRQ(%d)_IN\n", __func__, irq);
	max77729_ccstat_irq_handler(data, irq);
	pr_debug("%s: IRQ(%d)_OUT\n", __func__, irq);
	return IRQ_HANDLED;
}

int max77729_cc_init(struct max77729_usbc_platform_data *usbc_data)
{
	struct max77729_cc_data *cc_data = NULL;
	int ret;

	msg_maxim("IN");

	cc_data = usbc_data->cc_data;

	cc_data->irq_vconncop = usbc_data->irq_base + MAX77729_CC_IRQ_VCONNCOP_INT;
	if (cc_data->irq_vconncop) {
		ret = request_threaded_irq(cc_data->irq_vconncop,
			   NULL, max77729_vconncop_irq,
			   0,
			   "cc-vconncop-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}

	cc_data->irq_vsafe0v = usbc_data->irq_base + MAX77729_CC_IRQ_VSAFE0V_INT;
	if (cc_data->irq_vsafe0v) {
		ret = request_threaded_irq(cc_data->irq_vsafe0v,
			   NULL, max77729_vsafe0v_irq,
			   0,
			   "cc-vsafe0v-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}

	cc_data->irq_moisture = usbc_data->irq_base + MAX77729_CC_IRQ_MOISTURE_INT;
	if (cc_data->irq_moisture) {
		ret = request_threaded_irq(cc_data->irq_moisture,
			   NULL, max77729_moisture_irq,
			   0,
			   "cc-moisture-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}


	cc_data->irq_ccpinstat = usbc_data->irq_base + MAX77729_CC_IRQ_CCPINSTAT_INT;
	if (cc_data->irq_ccpinstat) {
		ret = request_threaded_irq(cc_data->irq_ccpinstat,
			   NULL, max77729_ccpinstat_irq,
			   0,
			   "cc-ccpinstat-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}
	cc_data->irq_ccistat = usbc_data->irq_base + MAX77729_CC_IRQ_CCISTAT_INT;
	if (cc_data->irq_ccistat) {
		ret = request_threaded_irq(cc_data->irq_ccistat,
			   NULL, max77729_ccistat_irq,
			   0,
			   "cc-ccistat-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}
	cc_data->irq_ccvcnstat = usbc_data->irq_base + MAX77729_CC_IRQ_CCVCNSTAT_INT;
	if (cc_data->irq_ccvcnstat) {
		ret = request_threaded_irq(cc_data->irq_ccvcnstat,
			   NULL, max77729_ccvnstat_irq,
			   0,
			   "cc-ccvcnstat-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}
	cc_data->irq_ccstat = usbc_data->irq_base + MAX77729_CC_IRQ_CCSTAT_INT;
	if (cc_data->irq_ccstat) {
		ret = request_threaded_irq(cc_data->irq_ccstat,
			   NULL, max77729_ccstat_irq,
			   0,
			   "cc-ccstat-irq", usbc_data);
		if (ret) {
			pr_err("%s: Failed to Request IRQ (%d)\n", __func__, ret);
			goto err_irq;
		}
	}
	/* check CC Pin state for cable attach booting scenario */
	max77729_ccstat_irq_handler(usbc_data, CCIC_IRQ_INIT_DETECT);
	msg_maxim("OUT");

	return 0;

err_irq:
	kfree(cc_data);
	return ret;

}
