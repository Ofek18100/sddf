# Copyright 2026, UNSW
# SPDX-License-Identifier: BSD-2-Clause
#
# One PD ("united") holds the block benchmark and the NVMe driver, replacing
# examples/blk's client, blk_virt and blk_driver PDs. Serial and timer are the
# usual sDDF subsystems. QEMU AArch64 only.
import os, sys
import argparse
from acacia import (
    System,
    ProtectionDomain,
    MemoryRegion,
    DeviceTreeBlob,
    Map,
    ConventionalIRQ,
)
from acacia.arch import aarch64

sys.path.append(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../"))
from acacia_sddf import BOARDS, sDDFSerial, sDDFTimer


def generate(sdf_file: str, output_dir: str):
    # Lower than serial_virt_tx (199), which serial clients must be.
    united = ProtectionDomain(
        sdf, "united", "united.elf", priority=150, stack_size=0x2000
    )

    serial = sDDFSerial(
        sdf,
        board.serial.compatible,
        board.serial.node_path,
        driver_prio=200,
        virt_tx_prio=199,
        allow_rx=False,
        enable_color=False,
        baud_rate=board.baud_rate if board.baud_rate else 115200,
    )
    serial.add_client(united)

    timer = sDDFTimer(sdf, board.timer.compatible, board.timer.node_path)
    timer.add_client(united)

    # NVMe queues and command buffers, accessed by DMA so mapped uncached.
    # Addresses must match drivers/blk/nvme/nvme.h.
    dma_regions = [
        ("nvme_admin_sq", 0x5EDF0000, 0x10100000, 0x1000),
        ("nvme_admin_cq", 0x5EDF1000, 0x10101000, 0x1000),
        ("nvme_io_sq", 0x5EDF2000, 0x10102000, 0x1000),
        ("nvme_io_cq", 0x5EDF3000, 0x10103000, 0x1000),
        ("nvme_identify", 0x5EDF4000, 0x10104000, 0x2000),
        ("nvme_prp_list", 0x5F800000, 0x10200000, 0x80000),
    ]
    for name, paddr, vaddr, size in dma_regions:
        mr = MemoryRegion(sdf, name, size, paddr=paddr, cached=False)
        united.add_map(Map(mr, vaddr, "rw"))

    # Benchmark data the device DMAs to and from. Cached, like an examples/blk
    # client's data region, and the same size (2 MiB).
    # Addresses must match united.c.
    data_mr = MemoryRegion(sdf, "united_data", 0x200000, paddr=0x5E000000)
    united.add_map(Map(data_mr, 0x10400000, "rw"))

    # BAR0 (controller registers) and ECAM config page.
    nvme_bar0_mr = MemoryRegion(
        sdf, "nvme_bar0", 0x4000, paddr=0x10000000, cached=False
    )
    united.add_map(Map(nvme_bar0_mr, 0x10000000, "rw"))
    nvme_ecam_mr = MemoryRegion(
        sdf, "nvme_ecam", 0x1000, paddr=0x4010020000, cached=False
    )
    united.add_map(Map(nvme_ecam_mr, 0x10300000, "rw"))

    # Slot 4 INT_A -> PCI irq line (1+4)%4 = 1 -> SPI 3 -> GIC IRQ 35
    united.add_irq(ConventionalIRQ(35, ConventionalIRQ.Trigger.LEVEL, id=35))

    out_file = f"{output_dir}/{sdf_file}"
    sdf.make_config_structs()
    print(f"Saving to {out_file}")
    sdf.write_xml_file(out_file)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--dtb", required=True)
    parser.add_argument("--board", required=True, choices=["qemu_virt_aarch64"])
    parser.add_argument("--output", required=True)
    parser.add_argument("--sdf", required=True)

    args = parser.parse_args()

    board = next(filter(lambda b: b.name == args.board, BOARDS))

    dtb = DeviceTreeBlob(args.dtb)
    sdf = System(board.arch, board.paddr_top, dtb)
    assert board.arch == aarch64
    generate(args.sdf, args.output)
