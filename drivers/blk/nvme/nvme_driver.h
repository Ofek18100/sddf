/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * NVMe driver core, independent of which protection domain it runs in.
 *
 * nvme_pd.c wraps it as the standalone sDDF block driver PD, which talks to
 * blk_virt. A PD can instead link nvme.c in directly and talk to the device
 * itself (see examples/nvme_united).
 *
 * Requests are taken from, and responses put on, an sDDF blk queue. The
 * request's io_or_offset must be the physical (DMA) address of the data.
 */

#pragma once

#include <stdbool.h>
#include <os/sddf.h>
#include <sddf/blk/queue.h>
#include <sddf/blk/storage_info.h>

typedef struct nvme_driver_env {
    /* Requests to the device and responses from it. */
    blk_queue_handle_t *queue;
    /* Filled in, and set ready, once the controller is initialised. */
    blk_storage_info_t *storage_info;
    /* sDDF timer channel, used to poll the controller during initialisation. */
    sddf_channel timer_ch;
    /* Called after responses have been put on the queue. */
    void (*notify_client)(void);
} nvme_driver_env_t;

/* Set up PCI and start controller initialisation. */
void nvme_driver_init(const nvme_driver_env_t *env);

/* Handle a notification on the NVME_IRQ channel, including the IRQ ack. */
void nvme_driver_handle_irq(void);

/* Handle a notification from the timer channel. */
void nvme_driver_handle_timeout(void);

/* Submit all queued requests to the device. Does nothing until the driver is ready. */
void nvme_driver_handle_requests(void);
