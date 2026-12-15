"""tools.tvosroot.sideload on a skeleton root and a bundle and a program of fake bytes.

No Apple file enters the tests: the root is a directory that passes for one, the bundle is three
files and the program is one.  The job is the one of the tree.
"""

from __future__ import annotations

import os
import plistlib
import stat
from pathlib import Path

import pytest

from tools.tvosroot import sideload
from tools.tvosroot.sideload import JOB_REL, JOB_SOURCE, PROGRAM_MODE, PROGRAM_REL, main


def _root(tmp_path: Path) -> Path:
    root = tmp_path / "root"
    (root / "Applications/PineBoard.app").mkdir(parents=True)
    return root


def _bundle(tmp_path: Path) -> Path:
    app = tmp_path / "Fake.app"
    (app / "_CodeSignature").mkdir(parents=True, exist_ok=True)
    (app / "Fake").write_bytes(b"an executable\n")
    (app / "Info.plist").write_bytes(plistlib.dumps({"CFBundleExecutable": "Fake"}))
    (app / "_CodeSignature/CodeResources").write_bytes(b"a signature\n")
    return app


def _program(tmp_path: Path) -> Path:
    program = tmp_path / "dtv-lssync"
    program.write_bytes(b"a program\n")
    return program


def _run(root: Path, app: Path, program: Path, *options: str) -> int:
    return main([str(root), "--app", str(app), "--program", str(program), *options])


def _mode(path: Path) -> int:
    return stat.S_IMODE(os.stat(path).st_mode)


def test_it_installs_the_three_and_then_has_nothing_to_do(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    root, app, program = _root(tmp_path), _bundle(tmp_path), _program(tmp_path)

    assert _run(root, app, program, "--check") == 1
    assert not (root / "Applications/Fake.app").exists()
    assert not (root / PROGRAM_REL).exists()
    assert not (root / JOB_REL).exists()

    assert _run(root, app, program) == 0
    out = capsys.readouterr().out
    assert "app nothing to do" not in out
    assert "program usr/local/bin/dtv-lssync: copied" in out
    assert f"job {JOB_REL}: copied" in out
    assert (root / "Applications/Fake.app/Fake").read_bytes() == b"an executable\n"
    assert (root / "Applications/Fake.app/_CodeSignature/CodeResources").is_file()
    assert (root / PROGRAM_REL).read_bytes() == b"a program\n"
    assert _mode(root / PROGRAM_REL) == PROGRAM_MODE
    assert (root / JOB_REL).read_bytes() == JOB_SOURCE.read_bytes()

    assert _run(root, app, program, "--check") == 0
    assert capsys.readouterr().out.count("in place") == 3
    assert _run(root, app, program) == 0
    assert capsys.readouterr().out.count("nothing to do") == 3


def test_a_file_of_another_build_is_replaced_and_a_stale_one_removed(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    root, app, program = _root(tmp_path), _bundle(tmp_path), _program(tmp_path)
    assert _run(root, app, program) == 0
    capsys.readouterr()
    installed = root / "Applications/Fake.app"
    (installed / "Info.plist").write_bytes(plistlib.dumps({"CFBundleExecutable": "Old"}))
    (installed / "LaunchScreen.storyboardc").mkdir()
    (installed / "LaunchScreen.storyboardc/Old.nib").write_bytes(b"of an older build\n")

    assert _run(root, app, program, "--check") == 1
    out = capsys.readouterr().out
    assert "app: Applications/Fake.app/Info.plist: different from the tree" in out
    assert "app: Applications/Fake.app/LaunchScreen.storyboardc/Old.nib: not in the tree" in out

    assert _run(root, app, program) == 0
    out = capsys.readouterr().out
    assert "Info.plist: copied" in out and "Old.nib: removed" in out
    assert plistlib.loads((installed / "Info.plist").read_bytes()) == {"CFBundleExecutable": "Fake"}
    assert not (installed / "LaunchScreen.storyboardc").exists()
    assert _run(root, app, program, "--check") == 0


def test_the_program_of_another_mode_is_listed_and_fixed(tmp_path: Path) -> None:
    root, app, program = _root(tmp_path), _bundle(tmp_path), _program(tmp_path)
    assert _run(root, app, program) == 0
    os.chmod(root / PROGRAM_REL, 0o700)

    assert _run(root, app, program, "--check") == 1
    assert _run(root, app, program) == 0
    assert _mode(root / PROGRAM_REL) == PROGRAM_MODE


def test_it_refuses_what_is_not_built_and_writes_nothing(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    root, program = _root(tmp_path), _program(tmp_path)
    app = _bundle(tmp_path)
    (app / "Fake").unlink()

    assert _run(root, app, program) == 2
    assert "run make hellotv" in capsys.readouterr().err
    assert not (root / "Applications/Fake.app").exists()
    assert not (root / PROGRAM_REL).exists()

    assert _run(root, _bundle(tmp_path), tmp_path / "not-built") == 2
    assert "run make lssync" in capsys.readouterr().err

    assert _run(tmp_path / "elsewhere", _bundle(tmp_path), program) == 2
    assert "not a root of tvOS" in capsys.readouterr().err


def test_it_refuses_a_job_that_runs_another_program(
    tmp_path: Path, capsys: pytest.CaptureFixture[str], monkeypatch: pytest.MonkeyPatch
) -> None:
    root, app, program = _root(tmp_path), _bundle(tmp_path), _program(tmp_path)
    elsewhere = tmp_path / "job.plist"
    job = plistlib.loads(JOB_SOURCE.read_bytes())
    job["ProgramArguments"][0] = "/usr/bin/other"
    elsewhere.write_bytes(plistlib.dumps(job))
    monkeypatch.setattr(sideload, "JOB_SOURCE", elsewhere)

    assert _run(root, app, program) == 2
    assert "it runs /usr/bin/other" in capsys.readouterr().err
    assert not (root / JOB_REL).exists()


def test_main_usage_errors(capsys: pytest.CaptureFixture[str]) -> None:
    assert main([]) == 2
    assert "usage:" in capsys.readouterr().err
    assert main(["a", "b"]) == 2
    assert main(["a", "--bogus"]) == 2
    assert main(["a", "--app"]) == 2
    assert main(["--help"]) == 0
    assert "tools.tvosroot.sideload" in capsys.readouterr().out
