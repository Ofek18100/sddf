/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * Block throughput benchmark: sequential and random reads and writes at
 * several request sizes, reporting MiB/s and IOPS for each run.
 *
 * It only talks to an sDDF blk queue, so the same code drives the device
 * through blk_virt (examples/blk) or straight through a linked-in driver
 * (examples/nvme_united).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <os/sddf.h>
#include <sddf/blk/queue.h>

typedef struct blk_bench_config {
    /* Queue the requests go on and the responses come back on. */
    blk_queue_handle_t *queue;
    /* Where the data region is mapped in this PD. */
    uintptr_t data_vaddr;
    /*
     * What a request's io_or_offset is measured from: 0 when requests go to
     * blk_virt (offsets into the data region), or the data region's physical
     * address when requests go straight to the driver.
     */
    uintptr_t data_io_base;
    uint64_t data_size;
    /* Blocks [first_block, capacity_blocks) may be overwritten. */
    uint64_t first_block;
    uint64_t capacity_blocks;
    /* sDDF timer channel used for timing. */
    sddf_channel timer_ch;
    /* Called after requests have been put on the queue. */
    void (*notify_server)(void);
} blk_bench_config_t;

void blk_bench_start(const blk_bench_config_t *config);

/* Call when responses may be on the queue. Returns true once every run has finished. */
bool blk_bench_handle_responses(void);
