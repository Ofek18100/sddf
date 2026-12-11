/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

/* The NVMe driver as a standalone sDDF block driver PD, serving blk_virt. */

#include <os/sddf.h>
#include <sddf/blk/queue.h>
#include <sddf/blk/config.h>
#include <sddf/resources/device.h>
#include <sddf/timer/config.h>

#include "nvme.h"
#include "nvme_driver.h"

__attribute__((__section__(".device_resources"))) device_resources_t device_resources;
__attribute__((__section__(".blk_driver_config"))) blk_driver_config_t blk_config;
__attribute__((__section__(".timer_client_config"))) timer_client_config_t timer_config;

static blk_queue_handle_t blk_queue;

static void notify_virt(void)
{
    sddf_notify(blk_config.virt.id);
}

void init(void)
{
    assert(device_resources_check_magic(&device_resources));
    assert(blk_config_check_magic(&blk_config));
    assert(timer_config_check_magic(&timer_config));

    blk_queue_init(&blk_queue, blk_config.virt.req_queue.vaddr, blk_config.virt.resp_queue.vaddr,
                   blk_config.virt.num_buffers);

    nvme_driver_init(&(nvme_driver_env_t) {
        .queue = &blk_queue,
        .storage_info = blk_config.virt.storage_info.vaddr,
        .timer_ch = timer_config.driver_id,
        .notify_client = notify_virt,
    });
}

void notified(sddf_channel ch)
{
    if (ch == NVME_IRQ) {
        nvme_driver_handle_irq();
    } else if (ch == timer_config.driver_id) {
        nvme_driver_handle_timeout();
    } else if (ch == blk_config.virt.id) {
        nvme_driver_handle_requests();
    }
}
