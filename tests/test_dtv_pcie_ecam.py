"""The PCIe ECAM helper of the kernel, compiled for the host against a fake bus 0.

``iokit/Kernel/arm/dtv_pcie_ecam.c`` and ``iokit/Kernel/arm/dtv_pcie_ecam.h`` are XNU sources of
ours: they find a function by class code on bus 0 through ECAM, size and assign its BAR0, enable
it, and swizzle its INTx pin.  They are taken as ``tests/test_dtv_xhci.py`` takes the xHCI core:
from the patches, or from the XNU tree ``DTV_XHCI_TREE`` names.

First, the helper is built alone with XNU's warning flags and must compile with no output.
Second, it is built unchanged with ``tests/dtv_pcie_ecam_host.c``, a fake bus 0 (QEMU 11.1's
``-M virt`` with ``-device qemu-xhci``, then a bus with a multi-function device), under the
sanitizers; the fake prints one line per check and last "N checks, F failed".
"""

from pathlib import Path

from tests.test_dtv_xhci import compile_alone_with_kernel_flags, run_fake, sources

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_pcie_ecam_host.c"
# The ECAM helper in XNU, header first and implementation last.
SOURCES = (
    "iokit/Kernel/arm/dtv_pcie_ecam.h",
    "iokit/Kernel/arm/dtv_pcie_ecam.c",
)
# The checks tests/dtv_pcie_ecam_host.c runs today, 47; fewer means a check went missing.
MIN_CHECKS = 45


def test_pcie_ecam_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_pcie_ecam.o")


def test_pcie_ecam_on_the_fake_bus(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_pcie_ecam_host")
    assert checks >= MIN_CHECKS, checks
