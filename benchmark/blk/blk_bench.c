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
#include "blk_bench.h"

#define LOG_BENCH(...) do{ sddf_printf("BENCH|INFO: "); sddf_printf(__VA_ARGS__); }while(0)
#define LOG_BENCH_ERR(...) do{ sddf_printf("BENCH|ERROR: "); sddf_printf(__VA_ARGS__); }while(0)

#define KIB ((uint64_t)1024)
#define MIB (KIB * KIB)

#define BYTES_PER_RUN (8 * MIB)
#define MAX_REQUESTS_IN_FLIGHT 32
#define XORSHIFT_SEED ((uint64_t)0x9E3779B97F4A7C15)

#define CSV_HEADER "setup,pattern,request_kib,requests,in_flight,total_us,mib_per_s,iops,failed\n"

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
    [SEQUENTIAL_WRITE] = "seq_write",
    [SEQUENTIAL_READ] = "seq_read",
    [RANDOM_WRITE] = "rand_write",
    [RANDOM_READ] = "rand_read",
};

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

static blk_bench_config_t config;
static bool finished;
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
    return config.first_block + request_idx * run.blocks_per_request;
}

static void submit_requests(void)
{
    blk_req_code_t code = run_is_write() ? BLK_REQ_WRITE : BLK_REQ_READ;

    while (run.submitted < run.total_requests && run.num_free_data_slots > 0 && !blk_queue_full_req(config.queue)) {
        uint32_t slot = run.free_data_slots[--run.num_free_data_slots];
        uintptr_t data_io_addr = config.data_io_base + slot * bytes_per_request();
        int err = blk_enqueue_req(config.queue, code, data_io_addr, next_request_block_number(),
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

    uint64_t usable_blocks = config.capacity_blocks - config.first_block;
    uint64_t blocks_per_run = MIN(BYTES_PER_RUN / BLK_TRANSFER_SIZE, usable_blocks);
    run.total_requests = blocks_per_run / run.blocks_per_request;

    run.max_in_flight = MIN(MAX_REQUESTS_IN_FLIGHT, config.data_size / bytes_per_request());
    assert(run.max_in_flight > 0);

    run.num_free_data_slots = 0;
    for (uint32_t slot = 0; slot < run.max_in_flight; slot++) {
        run.free_data_slots[run.num_free_data_slots++] = slot;
    }

    run.submitted = 0;
    run.completed = 0;
    run.failed = 0;
    run.random_state = XORSHIFT_SEED;

    run.start_ns = sddf_timer_time_now(config.timer_ch);
    submit_requests();
    config.notify_server();
}

static void report_run(uint64_t elapsed_ns)
{
    elapsed_ns = MAX(elapsed_ns, 1);
    uint64_t bytes = run.completed * bytes_per_request();
    uint64_t hundredths_of_mib_per_s = (bytes * 100 * NS_IN_S) / elapsed_ns / MIB;
    uint64_t requests_per_s = (run.completed * NS_IN_S) / elapsed_ns;
    uint64_t elapsed_us = elapsed_ns / NS_IN_US;
    uint64_t request_kib = bytes_per_request() / KIB;

    sddf_printf("%s,%s,%lu,%u,%u,%lu,%lu.%02lu,%lu,%u\n", config.setup_name, access_pattern_names[run.pattern],
                request_kib, run.completed, run.max_in_flight, elapsed_us, hundredths_of_mib_per_s / 100,
                hundredths_of_mib_per_s % 100, requests_per_s, run.failed);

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

    while (blk_dequeue_resp(config.queue, &status, &success_count, &slot) == 0) {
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
    uint8_t *data = (uint8_t *)config.data_vaddr;
    for (uint64_t i = 0; i < config.data_size; i++) {
        data[i] = (uint8_t)i;
    }
}

void blk_bench_start(const blk_bench_config_t *bench_config)
{
    config = *bench_config;
    finished = false;

    uint64_t largest_request_blocks = request_sizes_bytes[NUM_REQUEST_SIZES - 1] / BLK_TRANSFER_SIZE;
    assert(config.capacity_blocks > config.first_block + largest_request_blocks);

    fill_data_region_with_known_bytes();

    LOG_BENCH("starting '%s': %lu MiB per run, from block %lu\n", config.setup_name, BYTES_PER_RUN / MIB,
              config.first_block);
    sddf_printf(CSV_HEADER);
    start_run(0, SEQUENTIAL_WRITE);
}

bool blk_bench_handle_responses(void)
{
    if (finished) {
        return true;
    }

    collect_responses();

    if (run.completed < run.total_requests) {
        submit_requests();
        config.notify_server();
        return false;
    }

    report_run(sddf_timer_time_now(config.timer_ch) - run.start_ns);

    if (!start_next_run()) {
        LOG_BENCH("finished '%s'\n", config.setup_name);
        finished = true;
    }
    return finished;
}
