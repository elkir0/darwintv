"""The RP1 Cadence GEM core of the kernel, compiled for the host against a fake GEM + PHY.

``iokit/Kernel/arm/dtv_gem.c`` and ``iokit/Kernel/arm/dtv_gem.h`` are XNU sources of ours
(gate G3c on Pi 5, patch 0106): they probe RP1's Cadence GEM and Clause 22 PHY, manage 64-bit
and 32-bit DMA descriptor rings with wrap-around, flush PCIe posted writes, and drive TX/RX.
"""

from pathlib import Path

from tests.test_dtv_xhci import compile_alone_with_kernel_flags, run_fake, sources

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_gem_host.c"
SOURCES = (
    "iokit/Kernel/arm/dtv_gem.h",
    "iokit/Kernel/arm/dtv_gem.c",
)
MIN_CHECKS = 30


def test_gem_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_gem.o")


def test_gem_on_the_fake_controller(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_gem_host")
    assert checks >= MIN_CHECKS, checks
