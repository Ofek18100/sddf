/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <os/sddf.h>
#include <sddf/blk/queue.h>

void bench_start(blk_queue_handle_t *queue, uintptr_t data_vaddr, uint64_t data_size, sddf_channel virt_ch,
                 sddf_channel timer_ch, uint64_t capacity_blocks);

bool bench_handle_virt_notification(void);
