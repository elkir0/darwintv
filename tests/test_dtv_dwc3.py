"""The RP1 DWC3 helper of the kernel, compiled for the host against a fake DWC3 block.

``iokit/Kernel/arm/dtv_dwc3.c`` and ``iokit/Kernel/arm/dtv_dwc3.h`` are XNU sources of ours
(gate G3d on Pi 5, patch 0105): they read-only probe the Synopsys DWC3 global registers of RP1's
USBHOST0 and USBHOST1 and apply host-mode / Pi 5 DTB quirks without writing unchanged registers.
"""

from pathlib import Path

from tests.test_dtv_xhci import compile_alone_with_kernel_flags, run_fake, sources

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_dwc3_host.c"
SOURCES = (
    "iokit/Kernel/arm/dtv_dwc3.h",
    "iokit/Kernel/arm/dtv_dwc3.c",
)
MIN_CHECKS = 15


def test_dwc3_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_dwc3.o")


def test_dwc3_on_the_fake_controller(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_dwc3_host")
    assert checks >= MIN_CHECKS, checks
