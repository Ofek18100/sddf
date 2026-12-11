/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

/*
 * The block benchmark, the block virtualiser's job and the NVMe driver, all in
 * one protection domain. The application talks to the device itself: a request
 * is a function call into the driver, and a completion IRQ is delivered
 * straight to this PD. There is no blk_virt and no blk_driver PD, so no
 * notifications or context switches on the I/O path.
 *
 * Compare with examples/blk (NVME=1 BENCH=1), where the same benchmark goes
 * client -> blk_virt -> blk_driver.
 */

#include <os/sddf.h>
#include <sddf/util/printf.h>
#include <sddf/blk/queue.h>
#include <sddf/blk/storage_info.h>
#include <sddf/serial/queue.h>
#include <sddf/serial/config.h>
#include <sddf/timer/config.h>

#include "nvme.h"
#include "nvme_driver.h"
#include "blk_bench.h"

#define LOG_UNITED(...) do{ sddf_printf("UNITED|INFO: "); sddf_printf(__VA_ARGS__); }while(0)

/* Must match the "united_data" region in meta.py. */
#define DATA_VADDR 0x10400000
#define DATA_PADDR 0x5E000000
#define DATA_SIZE  0x200000

/*
 * examples/blk benchmarks the start of partition 0, which mkvirtdisk places at
 * 1 MiB (block 256), from block 16 of the partition. There is no blk_virt to
 * translate partition blocks here, so use the same device blocks directly.
 */
#define PARTITION_0_FIRST_BLOCK 256
#define BENCH_FIRST_BLOCK (PARTITION_0_FIRST_BLOCK + 16)

/* Same size as an examples/blk client queue. */
#define BLK_QUEUE_CAPACITY 128

__attribute__((__section__(".serial_client_config"))) serial_client_config_t serial_config;
__attribute__((__section__(".timer_client_config"))) timer_client_config_t timer_config;

static serial_queue_handle_t serial_tx_queue_handle;

/* The blk queues are ordinary memory in this PD; nothing else maps them. */
static uint8_t req_queue_memory[sizeof(blk_req_queue_t) + BLK_QUEUE_CAPACITY * sizeof(blk_req_t)]
    __attribute__((aligned(8)));
static uint8_t resp_queue_memory[sizeof(blk_resp_queue_t) + BLK_QUEUE_CAPACITY * sizeof(blk_resp_t)]
    __attribute__((aligned(8)));
static blk_queue_handle_t blk_queue;
static blk_storage_info_t storage_info;

static bool bench_started = false;
static bool responses_pending = false;

/* The driver calls this from inside its handlers, so only note that there is work. */
static void driver_has_responses(void)
{
    responses_pending = true;
}

static void start_bench(void)
{
    LOG_UNITED("device ready, %lu blocks\n", storage_info.capacity);

    blk_bench_start(&(blk_bench_config_t) {
        .setup_name = "single_pd",
        .queue = &blk_queue,
        .data_vaddr = DATA_VADDR,
        .data_io_base = DATA_PADDR,
        .data_size = DATA_SIZE,
        .first_block = BENCH_FIRST_BLOCK,
        .capacity_blocks = storage_info.capacity,
        .timer_ch = timer_config.driver_id,
        .notify_server = nvme_driver_handle_requests,
    });
    bench_started = true;
}

void init(void)
{
    assert(serial_config_check_magic(&serial_config));
    assert(timer_config_check_magic(&timer_config));

    serial_queue_init(&serial_tx_queue_handle, serial_config.tx.queue.vaddr, serial_config.tx.data.size,
                      serial_config.tx.data.vaddr);
    serial_putchar_init(serial_config.tx.id, &serial_tx_queue_handle);

    LOG_UNITED("starting\n");

    blk_queue_init(&blk_queue, (blk_req_queue_t *)req_queue_memory, (blk_resp_queue_t *)resp_queue_memory,
                   BLK_QUEUE_CAPACITY);

    nvme_driver_init(&(nvme_driver_env_t) {
        .queue = &blk_queue,
        .storage_info = &storage_info,
        .timer_ch = timer_config.driver_id,
        .notify_client = driver_has_responses,
    });
}

void notified(sddf_channel ch)
{
    if (ch == NVME_IRQ) {
        nvme_driver_handle_irq();
    } else if (ch == timer_config.driver_id) {
        nvme_driver_handle_timeout();
    }

    if (!bench_started) {
        if (!blk_storage_is_ready(&storage_info)) {
            return;
        }
        start_bench();
    }

    /* Handling responses submits new requests, which the driver may answer straight away. */
    while (responses_pending) {
        responses_pending = false;
        blk_bench_handle_responses();
    }
}
