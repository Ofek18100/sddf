#
# Copyright 2026, UNSW
#
# SPDX-License-Identifier: BSD-2-Clause
#
# Include this snippet in your project Makefile to build blk_bench.o,
# the block throughput benchmark. Link it into the PD that drives the
# benchmark and include ${SDDF}/benchmark/blk in its CFLAGS.
#

BLK_BENCH_DIR := $(realpath $(dir $(lastword $(MAKEFILE_LIST))))

blk_bench.o: ${BLK_BENCH_DIR}/blk_bench.c ${BLK_BENCH_DIR}/blk_bench.h
	$(CC) -c $(CFLAGS) -I${BLK_BENCH_DIR} $< -o $@

-include blk_bench.d

clean::
	rm -f blk_bench.o
