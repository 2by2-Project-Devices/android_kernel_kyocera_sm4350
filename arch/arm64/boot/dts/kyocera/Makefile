# SPDX-License-Identifier: GPL-2.0
# Kyocera OHAGI (SM4350)

dtb-$(CONFIG_MACH_KYOCERA_OHAGI) += holi.dtb

ifeq ($(CONFIG_BUILD_ARM64_DT_OVERLAY),y)
dtbo-$(CONFIG_MACH_KYOCERA_OHAGI) += \
	sm4350-OHAGI00-rev00-overlay.dtbo \
	sm4350-OHAGI00-rev01-overlay.dtbo \
	sm4350-OHAGI00-rev02-overlay.dtbo \
	sm4350-OHAGI01-rev00-overlay.dtbo \
	sm4350-OHAGI01-rev20-overlay.dtbo \
	sm4350-OHAGI02-rev00-overlay.dtbo \
	sm4350-OHAGI03-rev00-overlay.dtbo \
	sm4350-OHAGI04-rev00-overlay.dtbo \
	sm4350-OHAGI04-rev10-overlay.dtbo \
	sm4350-OHAGI05-rev00-overlay.dtbo \
	sm4350-OHAGI05-rev10-overlay.dtbo \
	sm4350-OHAGI06-rev00-overlay.dtbo \
	sm4350-OHAGI06-rev10-overlay.dtbo \
	sm4350-OHAGI07-rev05-overlay.dtbo \
	sm4350-OHAGI07-rev10-overlay.dtbo \
	sm4350-OHAGI08-rev50-overlay.dtbo \
	sm4350-OHAGI10-rev10-overlay.dtbo \
	sm4350-OHAGI11-rev10-overlay.dtbo

sm4350-OHAGI00-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI00-rev01-overlay.dtbo-base := holi.dtb
sm4350-OHAGI00-rev02-overlay.dtbo-base := holi.dtb
sm4350-OHAGI01-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI01-rev20-overlay.dtbo-base := holi.dtb
sm4350-OHAGI02-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI03-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI04-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI04-rev10-overlay.dtbo-base := holi.dtb
sm4350-OHAGI05-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI05-rev10-overlay.dtbo-base := holi.dtb
sm4350-OHAGI06-rev00-overlay.dtbo-base := holi.dtb
sm4350-OHAGI06-rev10-overlay.dtbo-base := holi.dtb
sm4350-OHAGI07-rev05-overlay.dtbo-base := holi.dtb
sm4350-OHAGI07-rev10-overlay.dtbo-base := holi.dtb
sm4350-OHAGI08-rev50-overlay.dtbo-base := holi.dtb
sm4350-OHAGI10-rev10-overlay.dtbo-base := holi.dtb
sm4350-OHAGI11-rev10-overlay.dtbo-base := holi.dtb
endif

always		:= $(dtb-y)
subdir-y	:= $(dts-dirs)
clean-files	:= *.dtb *.dtbo
