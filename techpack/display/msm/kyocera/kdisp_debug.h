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

#ifndef __KDISP_DEBUG_H__
#define __KDISP_DEBUG_H__

extern uint32_t kdisp_debug;

#define KDISP_DEBUG
#define KDISP_DEBUG_NONE		0x00
#define KDISP_DEBUG_SEQ			0x01
#define KDISP_DEBUG_PERFORM		0x02

#define KCDISP_LOG_SEQ(fmt, ...)							\
	do {													\
		if (kdisp_debug & KDISP_DEBUG_SEQ)					\
			pr_err(fmt, ##__VA_ARGS__);					\
	} while (0)

uint32_t kdisp_get_debug(int flag);

#endif /* __KDISP_DEBUG_H__ */
