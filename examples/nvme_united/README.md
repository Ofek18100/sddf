<!--
     Copyright 2026, UNSW
     SPDX-License-Identifier: BSD-2-Clause
-->

# United NVMe benchmark

The block throughput benchmark with the application and the NVMe driver in
one protection domain. It replaces `examples/blk`'s `client`, `blk_virt` and
`blk_driver` PDs with a single `united` PD:

| PD | Role |
|---|---|
| `united` | benchmark + NVMe driver; maps the controller and receives its IRQ |
| `serial_driver`, `serial_virt_tx` | console output |
| `timer_driver` | controller init polling and benchmark timing |

A request is a function call into the driver (`nvme_driver_handle_requests`),
and the completion IRQ is delivered to `united` directly, so the I/O path has
no notifications or context switches between PDs. The benchmark itself
(`benchmark/blk/blk_bench.c`) and the driver core (`drivers/blk/nvme/nvme.c`)
are the same code the multi-PD system uses.

Costs of this layout: no isolation between application and driver, the
application can program DMA anywhere in memory (there is no IOMMU), and only
one client can use the device. There is no partition handling either: the
benchmark uses the same device blocks as `examples/blk` does through
partition 0.

## Building and running

QEMU AArch64 only.

```sh
make MICROKIT_SDK=<path/to/sdk> qemu
```

Each run prints throughput and IOPS, for example:

```
BENCH|INFO: seq write     4 KiB x 2048 reqs, 32 in flight:   427.76 MiB/s, 109508 IOPS, 18701 us
```

QEMU timings are only useful for comparing configurations on the same host,
not as real hardware performance.
