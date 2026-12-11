/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <os/sddf.h>
#include <sddf/blk/queue.h>

typedef struct blk_bench_config {
    const char *setup_name;
    blk_queue_handle_t *queue;
    uintptr_t data_vaddr;
    uintptr_t data_io_base;
    uint64_t data_size;
    uint64_t first_block;
    uint64_t capacity_blocks;
    sddf_channel timer_ch;
    void (*notify_server)(void);
} blk_bench_config_t;

void blk_bench_start(const blk_bench_config_t *config);

bool blk_bench_handle_responses(void);
