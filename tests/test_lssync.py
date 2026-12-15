"""tools/lssync: the program that has LaunchServices hold an app of ours builds as what Lot H
needs (docs/facts.md, "An app of ours under tvOS"), and its job is one launchd runs at load.

Runs ``make -C tools/lssync`` and reads the program: a Mach-O arm64 for tvOS with a minimum of
16.0, linked to the system only (Foundation and MobileCoreServices among them), an ad hoc
signature; and reads the job and the source.  Skipped without the tvOS SDK of Xcode.
"""

import plistlib
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "lssync"
PROGRAM = TOOL / "dtv-lssync"
JOB = TOOL / "org.darwintv.lssync.plist"
SOURCE = TOOL / "lssync.m"


def have_tvos_sdk() -> bool:
    if not shutil.which("xcrun"):
        return False
    return (
        subprocess.run(
            ["xcrun", "--sdk", "appletvos", "--show-sdk-path"],
            capture_output=True,
            text=True,
            check=False,
        ).returncode
        == 0
    )


@pytest.fixture(scope="module")
def built() -> Path:
    if not have_tvos_sdk():
        pytest.skip("no tvOS SDK: install Xcode with the tvOS platform")
    res = subprocess.run(["make", "-C", str(TOOL)], capture_output=True, text=True, check=False)
    assert res.returncode == 0, res.stdout + res.stderr
    return PROGRAM


def test_the_executable_is_for_tvos_from_16(built: Path) -> None:
    info = subprocess.run(["otool", "-l", str(built)], capture_output=True, text=True, check=True)
    match = re.search(
        r"cmd LC_BUILD_VERSION\s+cmdsize \d+\s+platform (\d+)\s+minos ([\d.]+)", info.stdout
    )
    assert match, info.stdout
    assert match.group(1) == "3", "platform 3 is tvOS"
    assert match.group(2) == "16.0"


def test_it_links_the_system_and_the_framework_of_launch_services(built: Path) -> None:
    linked = subprocess.run(["otool", "-L", str(built)], capture_output=True, text=True, check=True)
    paths = [
        line.strip().split(" (compatibility")[0]
        for line in linked.stdout.splitlines()[1:]
        if line.strip()
    ]
    assert all(p.startswith(("/System/Library/Frameworks/", "/usr/lib/")) for p in paths), paths
    assert "/System/Library/Frameworks/MobileCoreServices.framework/MobileCoreServices" in paths


def test_the_signature_is_ad_hoc(built: Path) -> None:
    shown = subprocess.run(
        ["codesign", "-dvv", str(built)], capture_output=True, text=True, check=False
    )
    assert shown.returncode == 0, shown.stderr
    assert re.search(r"flags=0x2\(adhoc\)", shown.stderr), shown.stderr
    verified = subprocess.run(
        ["codesign", "--verify", str(built)], capture_output=True, text=True, check=False
    )
    assert verified.returncode == 0, verified.stderr


def test_the_job_runs_the_program_at_load_twice_in_the_first_minute() -> None:
    """LaunchServices holds the app 46 to 48 s after it is asked, before the home screen."""
    with JOB.open("rb") as stream:
        job = plistlib.load(stream)
    assert job["Label"] == "org.darwintv.lssync"
    arguments = job["ProgramArguments"]
    assert arguments[0] == "/usr/local/bin/dtv-lssync"
    delays = [int(argument) for argument in arguments[1:]]
    assert len(delays) == 2, delays
    assert all(delay >= 0 for delay in delays), delays
    assert 0 < sum(delays) <= 60, delays
    assert job["RunAtLoad"] is True
    assert job["StandardOutPath"] == job["StandardErrorPath"]


def test_the_private_names_are_taken_by_name() -> None:
    """No private header enters the tree: the class and its method are strings of the source."""
    imported = re.findall(r"^#import <([^>]+)>", SOURCE.read_text(), flags=re.MULTILINE)
    assert imported, "no import found"
    assert all(
        name.startswith(("Foundation/", "objc/", "sys/", "stdio.h", "stdlib.h", "unistd.h"))
        for name in imported
    ), imported
    source = SOURCE.read_text()
    assert 'NSClassFromString(@"LSApplicationWorkspace")' in source
    assert 'NSSelectorFromString(@"defaultWorkspace")' in source
    assert 'NSSelectorFromString(@"_LSPrivateSyncWithMobileInstallation")' in source
    assert "@interface" not in source, "a class of Apple's declared in the tree"
