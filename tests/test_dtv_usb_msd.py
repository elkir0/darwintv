"""The USB Mass Storage BOT/SCSI core of the kernel, tested against a fake SCSI BOT disk.

``iokit/Kernel/arm/dtv_usb_msd.c`` and ``iokit/Kernel/arm/dtv_usb_msd.h`` are XNU sources of ours
(gate G3g, Lot F): controller-agnostic Bulk-Only Transport and SCSI block reads (INQUIRY,
TEST UNIT READY / REQUEST SENSE, READ CAPACITY 10/16, READ 10/16, STALL & Phase Error recovery,
and 4096-byte logical sector slicing).
"""

from pathlib import Path

from tests.test_dtv_xhci import compile_alone_with_kernel_flags, run_fake, sources

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_usb_msd_host.c"
SOURCES = (
    "iokit/Kernel/arm/dtv_usb_msd.h",
    "iokit/Kernel/arm/dtv_usb_msd.c",
)
MIN_CHECKS = 25


def test_usb_msd_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_usb_msd.o")


def test_usb_msd_on_the_fake_disk(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_usb_msd_host")
    assert checks >= MIN_CHECKS, checks
