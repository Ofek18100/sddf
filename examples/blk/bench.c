/*
 * Copyright 2026, UNSW
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <os/sddf.h>
#include <sddf/util/printf.h>
#include <sddf/util/util.h>
#include <sddf/util/si_units.h>
#include <sddf/blk/queue.h>
#include <sddf/timer/client.h>
#include "bench.h"

#define LOG_BENCH(...) do{ sddf_printf("BENCH|INFO: "); sddf_printf(__VA_ARGS__); }while(0)
#define LOG_BENCH_ERR(...) do{ sddf_printf("BENCH|ERROR: "); sddf_printf(__VA_ARGS__); }while(0)

#define KIB ((uint64_t)1024)
#define MIB (KIB * KIB)

#define BYTES_PER_RUN (8 * MIB)
#define FIRST_BLOCK_AFTER_BASIC_TEST 16
#define MAX_REQUESTS_IN_FLIGHT 32
#define XORSHIFT_SEED ((uint64_t)0x9E3779B97F4A7C15)

static const uint64_t request_sizes_bytes[] = { 4 * KIB, 32 * KIB, 128 * KIB };
#define NUM_REQUEST_SIZES ARRAY_SIZE(request_sizes_bytes)

typedef enum {
    SEQUENTIAL_WRITE,
    SEQUENTIAL_READ,
    RANDOM_WRITE,
    RANDOM_READ,
    NUM_ACCESS_PATTERNS,
} access_pattern_t;

static const char *access_pattern_names[NUM_ACCESS_PATTERNS] = {
    [SEQUENTIAL_WRITE] = "seq write",
    [SEQUENTIAL_READ] = "seq read",
    [RANDOM_WRITE] = "rand write",
    [RANDOM_READ] = "rand read",
};

typedef struct {
    blk_queue_handle_t *queue;
    uintptr_t data_vaddr;
    uint64_t data_size;
    sddf_channel virt_ch;
    sddf_channel timer_ch;
    uint64_t capacity_blocks;
    bool finished;
} bench_setup_t;

typedef struct {
    uint32_t request_size_idx;
    access_pattern_t pattern;
    uint16_t blocks_per_request;
    uint32_t max_in_flight;
    uint32_t total_requests;
    uint32_t submitted;
    uint32_t completed;
    uint32_t failed;
    uint64_t start_ns;
    uint64_t random_state;
    uint32_t free_data_slots[MAX_REQUESTS_IN_FLIGHT];
    uint32_t num_free_data_slots;
} bench_run_t;

static bench_setup_t setup;
static bench_run_t run;

static uint64_t next_pseudo_random(void)
{
    run.random_state ^= run.random_state << 13;
    run.random_state ^= run.random_state >> 7;
    run.random_state ^= run.random_state << 17;
    return run.random_state;
}

static bool run_is_write(void)
{
    return run.pattern == SEQUENTIAL_WRITE || run.pattern == RANDOM_WRITE;
}

static bool run_is_sequential(void)
{
    return run.pattern == SEQUENTIAL_WRITE || run.pattern == SEQUENTIAL_READ;
}

static uint64_t bytes_per_request(void)
{
    return (uint64_t)run.blocks_per_request * BLK_TRANSFER_SIZE;
}

static uint64_t next_request_block_number(void)
{
    uint64_t request_idx = run_is_sequential() ? run.submitted : next_pseudo_random() % run.total_requests;
    return FIRST_BLOCK_AFTER_BASIC_TEST + request_idx * run.blocks_per_request;
}

static void submit_requests(void)
{
    blk_req_code_t code = run_is_write() ? BLK_REQ_WRITE : BLK_REQ_READ;

    while (run.submitted < run.total_requests && run.num_free_data_slots > 0 && !blk_queue_full_req(setup.queue)) {
        uint32_t slot = run.free_data_slots[--run.num_free_data_slots];
        uintptr_t data_offset = slot * bytes_per_request();
        int err = blk_enqueue_req(setup.queue, code, data_offset, next_request_block_number(),
                                  run.blocks_per_request, slot);
        assert(!err);
        run.submitted++;
    }
}

static void start_run(uint32_t request_size_idx, access_pattern_t pattern)
{
    run.request_size_idx = request_size_idx;
    run.pattern = pattern;
    run.blocks_per_request = request_sizes_bytes[request_size_idx] / BLK_TRANSFER_SIZE;

    uint64_t usable_blocks = setup.capacity_blocks - FIRST_BLOCK_AFTER_BASIC_TEST;
    uint64_t blocks_per_run = MIN(BYTES_PER_RUN / BLK_TRANSFER_SIZE, usable_blocks);
    run.total_requests = blocks_per_run / run.blocks_per_request;

    run.max_in_flight = MIN(MAX_REQUESTS_IN_FLIGHT, setup.data_size / bytes_per_request());
    assert(run.max_in_flight > 0);

    run.num_free_data_slots = 0;
    for (uint32_t slot = 0; slot < run.max_in_flight; slot++) {
        run.free_data_slots[run.num_free_data_slots++] = slot;
    }

    run.submitted = 0;
    run.completed = 0;
    run.failed = 0;
    run.random_state = XORSHIFT_SEED;

    run.start_ns = sddf_timer_time_now(setup.timer_ch);
    submit_requests();
    sddf_notify(setup.virt_ch);
}

static void report_run(uint64_t elapsed_ns)
{
    elapsed_ns = MAX(elapsed_ns, 1);
    uint64_t bytes = run.completed * bytes_per_request();
    uint64_t hundredths_of_mib_per_s = (bytes * 100 * NS_IN_S) / elapsed_ns / MIB;
    uint64_t requests_per_s = (run.completed * NS_IN_S) / elapsed_ns;
    uint64_t elapsed_us = elapsed_ns / NS_IN_US;

    LOG_BENCH("%-10s %4lu KiB x %4u reqs, %2u in flight: %5lu.%02lu MiB/s, %6lu IOPS, %lu us%s\n",
              access_pattern_names[run.pattern], bytes_per_request() / KIB, run.completed, run.max_in_flight,
              hundredths_of_mib_per_s / 100, hundredths_of_mib_per_s % 100, requests_per_s,
              elapsed_us, run.failed ? " (FAILED REQUESTS)" : "");

    if (run.failed) {
        LOG_BENCH_ERR("%u of %u requests failed\n", run.failed, run.completed);
    }
}

static bool start_next_run(void)
{
    access_pattern_t next_pattern = run.pattern + 1;
    uint32_t next_size_idx = run.request_size_idx;
    if (next_pattern == NUM_ACCESS_PATTERNS) {
        next_pattern = SEQUENTIAL_WRITE;
        next_size_idx++;
    }

    if (next_size_idx == NUM_REQUEST_SIZES) {
        return false;
    }

    start_run(next_size_idx, next_pattern);
    return true;
}

static void collect_responses(void)
{
    blk_resp_status_t status;
    uint16_t success_count;
    uint32_t slot;

    while (blk_dequeue_resp(setup.queue, &status, &success_count, &slot) == 0) {
        assert(slot < run.max_in_flight);
        if (status != BLK_RESP_OK || success_count != run.blocks_per_request) {
            run.failed++;
        }
        run.free_data_slots[run.num_free_data_slots++] = slot;
        run.completed++;
    }
}

static void fill_data_region_with_known_bytes(void)
{
    uint8_t *data = (uint8_t *)setup.data_vaddr;
    for (uint64_t i = 0; i < setup.data_size; i++) {
        data[i] = (uint8_t)i;
    }
}

void bench_start(blk_queue_handle_t *queue, uintptr_t data_vaddr, uint64_t data_size, sddf_channel virt_ch,
                 sddf_channel timer_ch, uint64_t capacity_blocks)
{
    setup = (bench_setup_t) {
        .queue = queue,
        .data_vaddr = data_vaddr,
        .data_size = data_size,
        .virt_ch = virt_ch,
        .timer_ch = timer_ch,
        .capacity_blocks = capacity_blocks,
        .finished = false,
    };

    uint64_t largest_request_blocks = request_sizes_bytes[NUM_REQUEST_SIZES - 1] / BLK_TRANSFER_SIZE;
    assert(capacity_blocks > FIRST_BLOCK_AFTER_BASIC_TEST + largest_request_blocks);

    fill_data_region_with_known_bytes();

    LOG_BENCH("starting: %lu MiB per run, from block %u\n", BYTES_PER_RUN / MIB, FIRST_BLOCK_AFTER_BASIC_TEST);
    start_run(0, SEQUENTIAL_WRITE);
}

bool bench_handle_virt_notification(void)
{
    if (setup.finished) {
        return true;
    }

    collect_responses();

    if (run.completed < run.total_requests) {
        submit_requests();
        sddf_notify(setup.virt_ch);
        return false;
    }

    report_run(sddf_timer_time_now(setup.timer_ch) - run.start_ns);

    if (!start_next_run()) {
        LOG_BENCH("finished\n");
        setup.finished = true;
    }
    return setup.finished;
}
