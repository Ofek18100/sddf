#
# Copyright 2026, UNSW
#
# SPDX-License-Identifier: BSD-2-Clause
#

BLK_BENCH_DIR := $(realpath $(dir $(lastword $(MAKEFILE_LIST))))

blk_bench.o: ${BLK_BENCH_DIR}/blk_bench.c ${BLK_BENCH_DIR}/blk_bench.h
	$(CC) -c $(CFLAGS) -I${BLK_BENCH_DIR} $< -o $@

-include blk_bench.d

clean::
	rm -f blk_bench.o
