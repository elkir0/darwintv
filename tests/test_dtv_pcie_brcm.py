"""The BCM2712 PCIe2 / RP1 read-only core of the kernel, compiled for the host against a fake RC.

``iokit/Kernel/arm/dtv_pcie_brcm.c`` and ``iokit/Kernel/arm/dtv_pcie_brcm.h`` are XNU sources of
ours (gate G3a, patch 0104): they check the BCM2712 PCIe2 link state, decode firmware outbound
and inbound windows, read RP1's configuration space via EXT_CFG_INDEX/EXT_CFG_DATA only when the
link is up, and never write to RP1.

First, the core is built alone with XNU's warning flags and must compile with no output.
Second, it is built unchanged with ``tests/dtv_pcie_brcm_host.c`` under the sanitizers; the fake
prints one line per check and last "N checks, F failed".
"""

from pathlib import Path

from tests.test_dtv_xhci import compile_alone_with_kernel_flags, run_fake, sources

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_pcie_brcm_host.c"
SOURCES = (
    "iokit/Kernel/arm/dtv_pcie_brcm.h",
    "iokit/Kernel/arm/dtv_pcie_brcm.c",
)
MIN_CHECKS = 40


def test_pcie_brcm_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_pcie_brcm.o")


def test_pcie_brcm_on_the_fake_controller(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_pcie_brcm_host")
    assert checks >= MIN_CHECKS, checks
