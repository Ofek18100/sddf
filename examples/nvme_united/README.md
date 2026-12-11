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
setup,pattern,request_kib,requests,in_flight,total_us,mib_per_s,iops,failed
single_pd,seq_write,4,2048,32,18701,427.76,109508,0
```

The rows have the same columns as `examples/blk` built with `NVME=1 BENCH=1`
(setup `separate_pds`), so the two outputs can be concatenated and compared.

QEMU timings are only useful for comparing configurations on the same host,
not as real hardware performance.
