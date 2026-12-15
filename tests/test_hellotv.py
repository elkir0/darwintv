"""tools/hellotv: the tvOS app of ours builds as what Lot H needs (docs/facts.md, "An app of ours
under tvOS").

Runs ``make -C tools/hellotv`` and reads the bundle: a Mach-O arm64 for tvOS with a minimum of
16.0, an identifier and a device family of tvOS, an ad hoc signature, and nothing linked from
outside the system.  Skipped without the tvOS SDK of Xcode.
"""

import json
import plistlib
import re
import shutil
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "hellotv"
BUNDLE = TOOL / "HelloTV.app"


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
    return BUNDLE / "HelloTV"


def test_the_executable_is_for_tvos_from_16(built: Path) -> None:
    info = subprocess.run(["otool", "-l", str(built)], capture_output=True, text=True, check=True)
    match = re.search(
        r"cmd LC_BUILD_VERSION\s+cmdsize \d+\s+platform (\d+)\s+minos ([\d.]+)", info.stdout
    )
    assert match, info.stdout
    assert match.group(1) == "3", "platform 3 is tvOS"
    assert match.group(2) == "16.0"


def test_it_links_the_system_only(built: Path) -> None:
    linked = subprocess.run(["otool", "-L", str(built)], capture_output=True, text=True, check=True)
    paths = [
        line.strip().split(" (compatibility")[0]
        for line in linked.stdout.splitlines()[1:]
        if line.strip()
    ]
    assert paths, linked.stdout
    assert all(p.startswith(("/System/Library/Frameworks/", "/usr/lib/")) for p in paths), paths
    assert not any("swift" in p.lower() for p in paths), paths


def test_the_bundle_says_what_it_is() -> None:
    with (BUNDLE / "Info.plist").open("rb") as stream:
        info = plistlib.load(stream)
    assert info["CFBundleIdentifier"] == "org.darwintv.HelloTV"
    assert info["CFBundlePackageType"] == "APPL"
    assert info["CFBundleExecutable"] == "HelloTV"
    assert info["CFBundleSupportedPlatforms"] == ["AppleTVOS"]
    assert info["UIDeviceFamily"] == [3], "3 is Apple TV"
    assert info["MinimumOSVersion"] == "16.0"
    assert info["CFBundleIcons"]["CFBundlePrimaryIcon"] == "App Icon - Apple TV Light"
    assert info["TVTopShelfImage"]["TVTopShelfPrimaryImageWide"] == "Top Shelf Image Wide"


def test_the_icon_is_in_the_bundle(built: Path) -> None:
    """The asset catalog is compiled into the bundle: the home screen of tvOS shows an icon."""
    assert (BUNDLE / "Assets.car").is_file()


def test_the_info_plist_names_a_stack_of_the_catalog(built: Path) -> None:
    """CFBundlePrimaryIcon names an image stack of Assets.car, as the apps of Apple's do.

    The name of the brand assets is not a stack: named so, the shell showed its placeholder grid
    in place of the icon (cycle 40).
    """
    with (BUNDLE / "Info.plist").open("rb") as stream:
        info = plistlib.load(stream)
    shown = subprocess.run(
        ["xcrun", "--sdk", "appletvos", "assetutil", "--info", str(BUNDLE / "Assets.car")],
        capture_output=True,
        text=True,
        check=True,
    )
    stacks = {
        rendition["Name"]
        for rendition in json.loads(shown.stdout)
        if rendition.get("AssetType") == "ImageStack"
    }
    assert info["CFBundleIcons"]["CFBundlePrimaryIcon"] in stacks, stacks


def test_the_launch_screen_is_in_the_bundle() -> None:
    """tvOS shows the launch screen from the click on the tile to the first frame of the app."""
    with (BUNDLE / "Info.plist").open("rb") as stream:
        info = plistlib.load(stream)
    name = info["UILaunchStoryboardName"]
    compiled = BUNDLE / f"{name}.storyboardc"
    assert (compiled / "Info.plist").is_file(), sorted(p.name for p in BUNDLE.iterdir())
    assert sorted(p.name for p in compiled.iterdir()) != ["Info.plist"], "no scene was compiled"


def test_the_signature_is_ad_hoc(built: Path) -> None:
    shown = subprocess.run(
        ["codesign", "-dvv", str(BUNDLE)], capture_output=True, text=True, check=False
    )
    assert shown.returncode == 0, shown.stderr
    assert re.search(r"flags=0x2\(adhoc\)", shown.stderr), shown.stderr
    assert "Identifier=org.darwintv.HelloTV" in shown.stderr, shown.stderr
    verified = subprocess.run(
        ["codesign", "--verify", str(BUNDLE)], capture_output=True, text=True, check=False
    )
    assert verified.returncode == 0, verified.stderr
