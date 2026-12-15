"""The xHCI core of the kernel, compiled for the host against a fake xHCI controller.

``iokit/Kernel/arm/dtv_xhci.c`` and ``iokit/Kernel/arm/dtv_xhci.h`` are XNU sources of ours: a
controller-agnostic xHCI driver core that finds a USB HID boot keyboard on a root port,
enumerates and configures it, turns its boot reports into key events and, when the same device
holds a boot mouse, drives its endpoint too and hands its reports to a callback.  The clone of
XNU is not in the repository (``scripts/fetch-xnu.sh``), so the tests take the two files out of
the patches, as the series leaves them: for each, the part of every patch that touches it,
applied in order to a temporary directory.  When ``DTV_XHCI_TREE`` names an XNU tree (absolute,
or relative to the repository), the files are read from that tree instead, as they are before a
patch carries them.

First, the core is built alone with XNU's warning flags and must compile with no output: that is
what says it compiles in the kernel.  Second, it is built unchanged with
``tests/dtv_xhci_host.c``, the fake controller and its fake devices (a boot keyboard, a
composite transceiver that holds a boot mouse beside it), under the sanitizers; the fake prints
one line per check and last "N checks, F failed".
"""

import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.test_dtv_v3d import KERNEL_WFLAGS, compiler, is_clang, part_of_patch

ROOT = Path(__file__).resolve().parents[1]
HOST_SOURCE = ROOT / "tests" / "dtv_xhci_host.c"
PATCHES = ROOT / "patches"
TREE_VARIABLE = "DTV_XHCI_TREE"
# The xHCI core in XNU, header first and implementation last.
SOURCES = (
    "iokit/Kernel/arm/dtv_xhci.h",
    "iokit/Kernel/arm/dtv_xhci.c",
)
# The checks tests/dtv_xhci_host.c runs today, 280; fewer means a check went missing.
MIN_CHECKS = 277


def xnu_tree() -> Path | None:
    """The XNU tree ``DTV_XHCI_TREE`` names, or None when the variable is unset or empty."""
    value = os.environ.get(TREE_VARIABLE, "")
    if not value:
        return None
    path = Path(value).expanduser()
    return path if path.is_absolute() else ROOT / path


def file_of_patches(directory: Path, path: str) -> bytes | None:
    """The content of ``path`` as the patches leave it: None when none touches it."""
    patches = sorted(PATCHES.glob("*.patch"))
    if not patches:
        return None
    if not shutil.which("git"):
        pytest.skip("no git: the parts of the patches are applied with git apply")
    touched = False
    for patch in patches:
        part = part_of_patch(patch, path)
        if part is None:
            continue
        # Outside a repository, git apply changes the files of the directory, as patch does.
        (directory / "part.patch").write_bytes(part)
        applied = subprocess.run(
            ["git", "apply", "--whitespace=nowarn", "part.patch"],
            cwd=directory,
            capture_output=True,
            check=False,
        )
        assert applied.returncode == 0, f"{patch.name}: {applied.stderr.decode(errors='replace')}"
        touched = True
    return (directory / path).read_bytes() if touched else None


def sources(directory: Path, paths: tuple[str, ...]) -> list[Path]:
    """The files at ``paths`` of XNU, from the tree of DTV_XHCI_TREE or else from the patches,
    written flat in the directory."""
    tree = xnu_tree()
    files: list[Path] = []
    for path in paths:
        if tree is not None:
            source = tree / path
            if not source.is_file():
                pytest.fail(f"{TREE_VARIABLE}={tree} has no {path}")
            content = source.read_bytes()
        else:
            content = file_of_patches(directory, path)
            if content is None:
                pytest.skip(f"no patch of {PATCHES} touches {path}; {TREE_VARIABLE} is not set")
        destination = directory / Path(path).name
        destination.write_bytes(content)
        files.append(destination)
    return files


def compile_alone_with_kernel_flags(files: list[Path], obj: Path) -> None:
    """Build the last of ``files`` alone with XNU's warning flags: no output at all."""
    cc = compiler()
    if not is_clang(cc):
        pytest.skip(f"{cc} is not clang: -Weverything requires clang")
    built = subprocess.run(
        [cc, *KERNEL_WFLAGS, f"-I{files[0].parent}", "-c", str(files[-1]), "-o", str(obj)],
        capture_output=True,
        check=False,
    )
    assert built.returncode == 0, built.stderr.decode(errors="replace")
    assert built.stdout == b"", built.stdout.decode(errors="replace")
    assert built.stderr == b"", built.stderr.decode(errors="replace")


def run_fake(files: list[Path], host_source: Path, binary: Path) -> int:
    """Build the last of ``files`` unchanged with the fake under the sanitizers, run it, and
    return the number of checks of its last line, "N checks, 0 failed"."""
    cc = compiler()
    built = subprocess.run(
        [
            cc,
            "-std=c11",
            "-O1",
            "-g",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-fsanitize=address,undefined",
            "-fno-sanitize-recover=all",
            f"-I{files[0].parent}",
            str(host_source),
            str(files[-1]),
            "-o",
            str(binary),
        ],
        capture_output=True,
        check=False,
    )
    assert built.returncode == 0, built.stderr.decode(errors="replace")
    ran = subprocess.run([str(binary)], capture_output=True, check=False)
    lines = ran.stdout.decode().splitlines()
    failures = [line for line in lines if line.startswith("FAIL")]
    assert ran.returncode == 0, "\n".join(failures) + ran.stderr.decode()
    assert lines, "the fake printed nothing"
    match = re.fullmatch(r"(\d+) checks, 0 failed", lines[-1])
    assert match is not None, lines[-10:]
    return int(match.group(1))


def test_xhci_core_compiles_with_kernel_warning_flags(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    compile_alone_with_kernel_flags(files, tmp_path / "dtv_xhci.o")


def test_xhci_core_on_the_fake_controller(tmp_path: Path) -> None:
    files = sources(tmp_path, SOURCES)
    checks = run_fake(files, HOST_SOURCE, tmp_path / "dtv_xhci_host")
    assert checks >= MIN_CHECKS, checks
