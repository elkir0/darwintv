"""The BCM2712 mip0 + RP1 MSI-X interrupt core, compiled for the host against a fake.

``iokit/Kernel/arm/dtv_rp1_irq.c`` and ``iokit/Kernel/arm/dtv_rp1_irq.h`` are XNU sources of ours
(gate G3b on Pi 5, patch 0107): they probe and configure mip0, RP1's BAR0 MSI-X table, RP1's
PCIE_APBS MSIX_CFG registers (level IACK_EN/IACK and edge modes), and RP1's MSI-X capability.
"""

from pathlib import Path

from tests.test_dtv_xhci import compile_alone_with_kernel_flags, run_fake, sources

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_rp1_irq_host.c"
SOURCES = (
    "iokit/Kernel/arm/dtv_rp1_irq.h",
    "iokit/Kernel/arm/dtv_rp1_irq.c",
)
MIN_CHECKS = 18


def test_rp1_irq_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_rp1_irq.o")


def test_rp1_irq_on_the_fake_controller(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_rp1_irq_host")
    assert checks >= MIN_CHECKS, checks
