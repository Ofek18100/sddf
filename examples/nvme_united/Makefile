#
# Copyright 2026, UNSW
#
# SPDX-License-Identifier: BSD-2-Clause
#

ifeq ($(strip $(MICROKIT_SDK)),)
$(error MICROKIT_SDK must be specified)
endif

MICROKIT_BOARD ?= qemu_virt_aarch64
ifneq ($(MICROKIT_BOARD),qemu_virt_aarch64)
$(error nvme_united only supports MICROKIT_BOARD=qemu_virt_aarch64)
endif

BUILD_DIR ?= build
override BUILD_DIR := $(abspath ${BUILD_DIR})
export BUILD_DIR
export SDDF := $(abspath ../..)
export MICROKIT_BOARD
override MICROKIT_SDK := $(abspath ${MICROKIT_SDK})

IMAGE_FILE := ${BUILD_DIR}/loader.img
REPORT_FILE := ${BUILD_DIR}/report.txt

all: ${IMAGE_FILE}

qemu ${IMAGE_FILE} ${REPORT_FILE} clean clobber: ${BUILD_DIR}/Makefile FORCE
	${MAKE} -C ${BUILD_DIR}  MICROKIT_SDK=${MICROKIT_SDK} $(notdir $@)

${BUILD_DIR}/Makefile: nvme_united.mk
	mkdir -p ${BUILD_DIR}
	cp nvme_united.mk $@

FORCE:
