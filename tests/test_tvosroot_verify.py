import dataclasses
import os
import shutil
import stat
from pathlib import Path

import pytest

from tools.tvosroot.tvosroot_display import COMPRESSED, Tree
from tools.tvosroot.tvosroot_verify import (
    EXCLUDED,
    OMITTED,
    OVER,
    SYMBOLS,
    Rules,
    kind_name,
    main,
    under,
    verify,
)

CACHE = "System/Library/Caches/com.apple.dyld"
BIG = b"nine byte"
SYMBOLS_FILE = f"{CACHE}/dyld_shared_cache_arm64.symbols"
SUBCACHE = f"{CACHE}/dyld_shared_cache_arm64.01"
LEFT_OUT = [
    "data/big.bin",
    "Excluded",
    "System/Library/Frameworks/F.framework/a.mlmodel",
    "System/Library/Frameworks/F.framework/M.mlmodelc",
    SYMBOLS_FILE,
]
COUNTED = (
    "8 entries of the source are not in the image: 2 in an excluded directory, "
    "4 matched by a pattern, 1 over the threshold, 1 the symbols of the cache\n"
)
RULES = (
    "--exclude",
    "/Excluded/",
    "--cache",
    f"/{CACHE}/",
    "--prune",
    "/System/Library/Frameworks/",
    "--omit",
    "*.mlmodel",
    "--omit",
    "*.mlmodelc",
    "--over",
    "8",
    "--applications",
    "/Applications/",
    "--keep",
    "/usr/share/icu",
    "--added",
    "/private/var/containers",
)


def _rules() -> Rules:
    return Rules(
        excludes=("/Excluded/",),
        cache=f"/{CACHE}/",
        prunes=("/System/Library/Frameworks/",),
        omits=("*.mlmodel", "*.mlmodelc"),
        over=8,
        applications="/Applications/",
        keep=("/usr/share/icu",),
        added=("/private/var/containers",),
    )


def _dir(root: Path, rel: str) -> None:
    (root / rel).mkdir(parents=True, exist_ok=True)


def _file(root: Path, rel: str, data: bytes = b"x") -> None:
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def _source(tmp_path: Path) -> Path:
    """A root in little: one entry for each rule, and what the rule spares beside it."""
    source = tmp_path / "source"
    for rel in ("var/tmp", "var/run", "k", CACHE, "private/var"):
        _dir(source, rel)
    _file(source, "Applications/App.app/big", BIG)
    _file(source, "usr/share/icu/big", BIG)
    _file(source, "data/big.bin", BIG)
    _file(source, "data/small.bin", b"eight by")
    _file(source, "data/mach0", bytes.fromhex("cffaedfe") + b"\0" * 5)
    _file(source, "System/Library/Frameworks/F.framework/a.mlmodel")
    _file(source, "System/Library/Frameworks/F.framework/M.mlmodelc/model/part")
    _file(source, "System/Library/PrivateFrameworks/P.framework/a.mlmodel")
    _file(source, "System/Library/PrivateFrameworks/P.framework/M.mlmodelc/part")
    _file(source, "System/Library/Other/a.mlmodel")
    _file(source, "Excluded/x")
    _file(source, f"{CACHE}/dyld_shared_cache_arm64")
    _file(source, SYMBOLS_FILE)
    _file(source, SUBCACHE)
    _file(source, "plain")
    _file(source, "same")
    (source / "link").symlink_to("plain")
    os.chmod(source / "var/tmp", 0o1755)
    return source


def _good(source: Path, tmp_path: Path) -> Path:
    """The image a builder in accord with the rules makes: the source less what they leave out."""
    image = tmp_path / "good"
    shutil.copytree(source, image, symlinks=True)
    for rel in LEFT_OUT:
        if (image / rel).is_dir():
            shutil.rmtree(image / rel)
        else:
            os.remove(image / rel)
    return image


def _bad(good: Path, tmp_path: Path) -> Path:
    """The image that loses what Q89 is about, and more."""
    image = tmp_path / "bad"
    shutil.copytree(good, image, symlinks=True)
    os.chmod(image / "var/tmp", 0o755)
    os.remove(image / SUBCACHE)
    shutil.rmtree(image / "k")
    _file(image, "k")
    (image / "link").unlink()
    (image / "link").symlink_to("same")
    _file(image, "junk")
    _dir(image, "private/var/containers/Bundle")
    return image


def _reference(tmp_path: Path) -> Path:
    """The system volume: the two directories with the modes that the copies lost."""
    reference = tmp_path / "reference"
    _dir(reference, "var/tmp")
    _dir(reference, "var/run")
    os.chmod(reference / "var/tmp", 0o1777)
    os.chmod(reference / "var/run", 0o775)
    return reference


def test_under_reads_a_path_without_its_slashes_and_covers_what_lies_below() -> None:
    assert under("a", "/a/b/") is False
    assert under("a/b", "/a/b/") is True
    assert under("a/b/c/d", "/a/b") is True
    assert under("a/bc", "/a/b") is False
    assert under("anything", "/") is True


def test_kind_name() -> None:
    assert kind_name(stat.S_IFDIR) == "directory"
    assert kind_name(stat.S_IFREG) == "file"
    assert kind_name(stat.S_IFLNK) == "symlink"
    assert kind_name(stat.S_IFIFO) == "another kind"


def test_rules_name_what_leaves_an_entry_out_and_what_spares_it(tmp_path: Path) -> None:
    source = Tree(_source(tmp_path))

    def reason(rel: str) -> str | None:
        return _rules().reason(rel, source.entries[rel], source.root)

    assert reason("Excluded") == EXCLUDED
    assert reason("Excluded/x") == EXCLUDED
    assert reason(SYMBOLS_FILE) == SYMBOLS
    assert reason(SUBCACHE) is None
    assert reason("System/Library/Frameworks/F.framework/a.mlmodel") == OMITTED
    assert reason("System/Library/Frameworks/F.framework/M.mlmodelc") == OMITTED
    assert reason("System/Library/Frameworks/F.framework/M.mlmodelc/model") == OMITTED
    assert reason("System/Library/Frameworks/F.framework/M.mlmodelc/model/part") == OMITTED
    assert reason("System/Library/PrivateFrameworks/P.framework/a.mlmodel") is None
    assert reason("System/Library/PrivateFrameworks/P.framework/M.mlmodelc/part") is None
    assert reason("data/big.bin") == OVER
    assert reason("data/small.bin") is None
    assert reason("data/mach0") is None
    assert reason("Applications/App.app/big") is None
    assert reason("usr/share/icu/big") is None
    assert reason("var/tmp") is None
    big = source.entries["data/big.bin"]
    assert Rules().reason("data/big.bin", big, source.root) is None


def test_verify_is_silent_before_an_image_in_accord_with_its_rules(tmp_path: Path) -> None:
    source = _source(tmp_path)

    report = verify(Tree(source), Tree(_good(source, tmp_path)), _rules())

    assert report.lines == []
    assert report.ok is True
    assert dict(report.left_out) == {EXCLUDED: 2, OMITTED: 4, SYMBOLS: 1, OVER: 1}
    assert report.added == 0


def test_verify_names_each_difference_of_a_bad_image(tmp_path: Path) -> None:
    source = _source(tmp_path)

    report = verify(Tree(source), Tree(_bad(_good(source, tmp_path), tmp_path)), _rules())

    assert sorted(report.lines) == sorted(
        [
            "mode    /var/tmp: 0755 in the image, 1755 expected",
            "kind    /k: file in the image, directory in the source",
            "link    /link: same in the image, plain in the source",
            "extra   /junk: in the image, in neither the source nor the added paths",
            f"missing /{SUBCACHE}: in the source, not in the image, and no rule leaves it out",
        ]
    )
    assert report.ok is False
    assert report.added == 2
    assert dict(report.left_out) == {EXCLUDED: 2, OMITTED: 4, SYMBOLS: 1, OVER: 1}


def test_verify_takes_the_expected_modes_from_the_reference_first(tmp_path: Path) -> None:
    source = _source(tmp_path)
    bad = _bad(_good(source, tmp_path), tmp_path)

    report = verify(Tree(source), Tree(bad), _rules(), [Tree(_reference(tmp_path))])

    assert "mode    /var/tmp: 0755 in the image, 1777 expected (the source has 1755)" in (
        report.lines
    )
    assert "mode    /var/run: 0755 in the image, 0775 expected (the source has 0755)" in (
        report.lines
    )
    assert "mode    /var/tmp: 0755 in the image, 1755 expected" not in report.lines


def test_verify_ignores_the_mark_of_compression_and_no_other_flag(tmp_path: Path) -> None:
    source = _source(tmp_path)
    good = Tree(_good(source, tmp_path))
    good.entries["plain"] = dataclasses.replace(good.entries["plain"], flags=COMPRESSED)
    compressed = verify(Tree(source), good, _rules())
    good.entries["same"] = dataclasses.replace(good.entries["same"], flags=COMPRESSED | 0o1)

    flagged = verify(Tree(source), good, _rules())

    assert compressed.lines == []
    assert flagged.lines == ["flags   /same: 0x0021 in the image, 0x0000 expected"]


def test_main_exits_by_what_differs_and_says_what_it_counted(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    source = _source(tmp_path)
    good = _good(source, tmp_path)

    assert main([*RULES, str(source), str(good)]) == 0

    out = capsys.readouterr().out
    assert out.endswith(f"{COUNTED}0 difference(s)\n")
    assert "in both, 0 under the added paths" in out

    assert main([*RULES, str(source), str(_bad(good, tmp_path))]) == 1

    out = capsys.readouterr().out
    assert out.endswith(f"{COUNTED}5 difference(s)\n")
    assert "in both, 2 under the added paths" in out


def test_main_says_a_tree_it_cannot_read(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    source = _source(tmp_path)

    assert main([str(source), str(tmp_path / "nowhere")]) == 2

    assert "tools.tvosroot.tvosroot_verify:" in capsys.readouterr().err


def test_audio_excludes_keep_uisounds_and_drop_plugins_tunings_midi(tmp_path: Path) -> None:
    source = tmp_path / "src"
    image = tmp_path / "img"
    _file(source, "System/Library/Audio/UISounds/focus_change_app_icon.caf")
    _file(source, "System/Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin")
    _file(source, "System/Library/Audio/MIDI Drivers/driver.plugin")
    _file(source, "System/Library/Audio/Tunings/default.bin")
    _file(image, "System/Library/Audio/UISounds/focus_change_app_icon.caf")

    rules = Rules(
        excludes=(
            "/System/Library/Audio/MIDI Drivers/",
            "/System/Library/Audio/Plug-Ins/",
            "/System/Library/Audio/Tunings/",
        )
    )
    report = verify(Tree(source), Tree(image), rules)
    assert report.ok is True
    assert report.lines == []

    # Removing UISounds must be reported as missing, not excluded (L34).
    (image / "System/Library/Audio/UISounds/focus_change_app_icon.caf").unlink()
    missing = verify(Tree(source), Tree(image), rules)
    assert missing.ok is False
    assert any("focus_change_app_icon.caf" in line and "missing" in line for line in missing.lines)
