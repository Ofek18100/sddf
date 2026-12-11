#
# Copyright 2026, UNSW
#
# SPDX-License-Identifier: BSD-2-Clause
#
# This Makefile is copied into the build directory
# and operated on from there.
#

ifeq ($(strip $(MICROKIT_SDK)),)
$(error MICROKIT_SDK must be specified)
endif

ifeq ($(strip $(SDDF)),)
$(error SDDF must be specified)
endif

ifeq ($(strip $(TOOLCHAIN)),)
	TOOLCHAIN := clang
endif

BUILD_DIR ?= build
MICROKIT_CONFIG ?= debug

# Makes the board makefile pull in the NVMe driver rules (for nvme_driver.o).
BLK_DRIV_DIR := nvme
QEMU_BLK_ARGS := -device nvme,drive=hd,serial=AARCH64_TEST1234,bus=pcie.0,addr=0x4.0

IMAGE_FILE := loader.img
REPORT_FILE := report.txt
SYSTEM_FILE := nvme_united.system

SUPPORTED_BOARDS := qemu_virt_aarch64

TOP := ${SDDF}/examples/nvme_united
SDDF_CUSTOM_LIBC := 1

include ${SDDF}/tools/make/sddf.mk
include ${SDDF}/benchmark/blk/blk_bench.mk

IMAGES := united.elf serial_virt_tx.elf serial_driver.elf timer_driver.elf
CFLAGS +=  -Wall -Wno-unused-function -Werror -Wno-unused-command-line-argument \
		  -I$(SDDF)/include \
		  -I$(SDDF)/include/microkit \
		  -I$(SDDF)/drivers/blk/nvme \
		  -I$(SDDF)/benchmark/blk

LDFLAGS := -L$(BOARD_DIR)/lib
LIBS := --start-group -lmicrokit -Tmicrokit.ld libsddf_util_debug.a --end-group

METAPROGRAM := $(TOP)/meta.py

all: $(IMAGE_FILE)

${IMAGES}: libsddf_util_debug.a

united.o: ${TOP}/united.c
	$(CC) -c $(CFLAGS) $< -o $@
united.elf: united.o nvme_driver.o blk_bench.o libsddf_util.a
	$(LD) $(LDFLAGS) $^ $(LIBS) -o $@

$(SYSTEM_FILE): $(METAPROGRAM) $(IMAGES) $(DTB)
	$(PYTHON) $(METAPROGRAM) --board $(MICROKIT_BOARD) --dtb $(DTB) --output . --sdf $(SYSTEM_FILE)
	$(OBJCOPY) --update-section .device_resources=timer_driver_device_resources.data timer_driver.elf
	$(OBJCOPY) --update-section .timer_client_config=united_timer_client_config.data united.elf
	$(OBJCOPY) --update-section .device_resources=serial_driver_device_resources.data serial_driver.elf
	$(OBJCOPY) --update-section .serial_driver_config=serial_driver_serial_driver_config.data serial_driver.elf
	$(OBJCOPY) --update-section .serial_virt_tx_config=serial_virt_tx_serial_virt_tx_config.data serial_virt_tx.elf
	$(OBJCOPY) --update-section .serial_client_config=united_serial_client_config.data united.elf
	touch $@

$(IMAGE_FILE) $(REPORT_FILE): $(IMAGES) $(SYSTEM_FILE)
	$(MICROKIT_TOOL) $(SYSTEM_FILE) --search-path $(BUILD_DIR) --board $(MICROKIT_BOARD) --config $(MICROKIT_CONFIG) -o $(IMAGE_FILE) -r $(REPORT_FILE)

qemu_disk:
	$(SDDF)/tools/mkvirtdisk disk 1 512 16777216 GPT

qemu: ${IMAGE_FILE} qemu_disk
	$(QEMU) $(QEMU_ARCH_ARGS) $(QEMU_BLK_ARGS) \
	    -nographic \
	    -d guest_errors \
	    -drive file=disk,if=none,format=raw,id=hd

clean::
	rm -f united.o
clobber:: clean
	rm -f united.elf ${IMAGE_FILE} ${REPORT_FILE}
