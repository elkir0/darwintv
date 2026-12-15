"""Put an app of ours, the program that has LaunchServices hold it, and the job of that program
on a mounted root of tvOS (L36).

    python -m tools.tvosroot.sideload ROOT [--check] [--app BUNDLE] [--program FILE]

What goes in, from the tree:

- ``BUNDLE`` (``tools/hellotv/HelloTV.app``, built by ``make hellotv``) is copied to
  ``Applications/<its name>`` of the root, file for file: signed as it is in the tree, and never
  signed here. A file of the bundle already on the root that the new one does not have is
  removed, one by one, and the directories left empty are removed after it.
- ``FILE`` (``tools/lssync/dtv-lssync``, built by ``make lssync``) is copied to
  ``usr/local/bin/dtv-lssync``, mode 0755.
- ``tools/lssync/org.darwintv.lssync.plist`` is copied to
  ``System/Library/LaunchDaemons/org.darwintv.lssync.plist``: the job runs the program at load.

Without ``--check`` what is missing or different is replaced, and one line is printed per change,
prefixed by the step name, and a line says when a step changed nothing. With ``--check`` nothing is
changed: what is missing or different is printed per step, and the exit status is 0 when the root
carries the three as the tree has them, 1 otherwise. Exit 2 is a usage error or a refusal (a ROOT
without ``Applications/PineBoard.app``, a bundle or a program not built), and a refusal writes
nothing: every check is made before the first write.

Nothing of Apple's enters the repository: the tool reads and writes the mount only.
"""

from __future__ import annotations

import filecmp
import os
import plistlib
import shutil
import stat
import sys
from collections.abc import Callable
from pathlib import Path

PINBOARD_APP = "Applications/PineBoard.app"
APPLICATIONS = "Applications"
PROGRAM_REL = "usr/local/bin/dtv-lssync"
PROGRAM_MODE = 0o755
JOB_REL = "System/Library/LaunchDaemons/org.darwintv.lssync.plist"
JOB_LABEL = "org.darwintv.lssync"
TREE = Path(__file__).resolve().parents[2]
DEFAULT_APP = TREE / "tools" / "hellotv" / "HelloTV.app"
DEFAULT_PROGRAM = TREE / "tools" / "lssync" / "dtv-lssync"
JOB_SOURCE = TREE / "tools" / "lssync" / f"{JOB_LABEL}.plist"

USAGE = (
    "usage: python -m tools.tvosroot.sideload ROOT [--check] [--app BUNDLE] [--program FILE]\n"
    f"  BUNDLE:   a bundle built from the tree (default {DEFAULT_APP.relative_to(TREE)})\n"
    f"  FILE:     dtv-lssync built from the tree (default {DEFAULT_PROGRAM.relative_to(TREE)})"
)


class Refusal(Exception):
    """The root or the tree is refused, and nothing was written."""


# A step: the function that applies it and the function that says what is missing, both taking
# the root, the bundle and the program, and returning one line per change (apply) or per missing
# or different piece (check).
Step = tuple[Callable[[Path, Path, Path], list[str]], Callable[[Path, Path, Path], list[str]]]


def _files(base: Path) -> dict[str, Path]:
    """The regular files of a directory tree, by path relative to it; a symbolic link refuses."""
    found: dict[str, Path] = {}
    for directory, subnames, filenames in os.walk(base, followlinks=False):
        here = Path(directory)
        for name in subnames:
            if (here / name).is_symlink():
                raise Refusal(f"{here / name}: a symbolic link")
        for name in filenames:
            path = here / name
            if path.is_symlink():
                raise Refusal(f"{path}: a symbolic link")
            found[path.relative_to(base).as_posix()] = path
    return found


def _bundle_name(app: Path) -> str:
    """The name of the bundle on the root, checked before anything is written."""
    if not app.is_dir() or not app.name.endswith(".app"):
        raise Refusal(f"{app}: not a bundle (.app)")
    try:
        info = plistlib.loads((app / "Info.plist").read_bytes())
    except (OSError, plistlib.InvalidFileException) as error:
        raise Refusal(f"{app}: no readable Info.plist ({error})") from error
    if not isinstance(info, dict) or not isinstance(info.get("CFBundleExecutable"), str):
        raise Refusal(f"{app}: Info.plist has no CFBundleExecutable")
    if not (app / info["CFBundleExecutable"]).is_file():
        raise Refusal(f"{app}: no executable {info['CFBundleExecutable']}: run make hellotv")
    return app.name


def _install_tree(source: Path, target: Path) -> list[str]:
    """Copy a bundle file for file; remove the files of the old one and its empty directories."""
    changes: list[str] = []
    wanted = _files(source)
    for relative, path in wanted.items():
        destination = target / relative
        if destination.is_file() and filecmp.cmp(path, destination, shallow=False):
            continue
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, destination)
        changes.append(f"{target / relative}: copied")
    for relative in sorted(_files(target), reverse=True):
        if relative not in wanted:
            (target / relative).unlink()
            changes.append(f"{target / relative}: removed")
    directories = sorted(
        (path for path in target.rglob("*") if path.is_dir() and not path.is_symlink()),
        key=lambda path: len(path.parts),
        reverse=True,
    )
    for directory in directories:
        if not any(directory.iterdir()):
            directory.rmdir()
    return changes


def _tree_missing(source: Path, target: Path, name: str) -> list[str]:
    wanted = _files(source)
    missing = []
    for relative, path in wanted.items():
        destination = target / relative
        if not destination.is_file():
            missing.append(f"{name}/{relative}: absent")
        elif not filecmp.cmp(path, destination, shallow=False):
            missing.append(f"{name}/{relative}: different from the tree")
    for relative in sorted(_files(target)):
        if relative not in wanted:
            missing.append(f"{name}/{relative}: not in the tree")
    return missing


def _file_missing(source: Path, target: Path, name: str, mode: int | None) -> list[str]:
    if not target.is_file():
        return [f"{name}: absent"]
    missing = []
    if not filecmp.cmp(source, target, shallow=False):
        missing.append(f"{name}: different from the tree")
    if mode is not None and stat.S_IMODE(target.stat().st_mode) != mode:
        missing.append(f"{name}: mode is {stat.S_IMODE(target.stat().st_mode):04o}, not {mode:04o}")
    return missing


def install_app(root: Path, app: Path, program: Path) -> list[str]:
    return _install_tree(app, root / APPLICATIONS / _bundle_name(app))


def app_missing(root: Path, app: Path, program: Path) -> list[str]:
    name = f"{APPLICATIONS}/{_bundle_name(app)}"
    target = root / name
    if not target.is_dir():
        return [f"{name}: absent"]
    return _tree_missing(app, target, name)


def install_program(root: Path, app: Path, program: Path) -> list[str]:
    target = root / PROGRAM_REL
    changes = _file_missing(program, target, PROGRAM_REL, PROGRAM_MODE)
    if changes:
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(program, target)
        os.chmod(target, PROGRAM_MODE)
    return [f"{PROGRAM_REL}: copied"] if changes else []


def program_missing(root: Path, app: Path, program: Path) -> list[str]:
    return _file_missing(program, root / PROGRAM_REL, PROGRAM_REL, PROGRAM_MODE)


def install_job(root: Path, app: Path, program: Path) -> list[str]:
    target = root / JOB_REL
    changes = _file_missing(JOB_SOURCE, target, JOB_REL, None)
    if changes:
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(JOB_SOURCE, target)
    return [f"{JOB_REL}: copied"] if changes else []


def job_missing(root: Path, app: Path, program: Path) -> list[str]:
    return _file_missing(JOB_SOURCE, root / JOB_REL, JOB_REL, None)


STEPS: dict[str, Step] = {
    "app": (install_app, app_missing),
    "program": (install_program, program_missing),
    "job": (install_job, job_missing),
}


def _check_sources(app: Path, program: Path) -> None:
    """Refuse an unbuilt bundle or program, and a job whose program is not the one installed."""
    _bundle_name(app)
    if not program.is_file():
        raise Refusal(f"{program}: not built: run make lssync")
    try:
        job = plistlib.loads(JOB_SOURCE.read_bytes())
    except (OSError, plistlib.InvalidFileException) as error:
        raise Refusal(f"{JOB_SOURCE}: no readable job ({error})") from error
    arguments = job.get("ProgramArguments") if isinstance(job, dict) else None
    if job.get("Label") != JOB_LABEL or not isinstance(arguments, list) or not arguments:
        raise Refusal(f"{JOB_SOURCE}: not the job {JOB_LABEL}")
    if arguments[0] != f"/{PROGRAM_REL}":
        raise Refusal(f"{JOB_SOURCE}: it runs {arguments[0]}, not /{PROGRAM_REL}")


def main(argv: list[str]) -> int:
    """The command line: apply the steps to the root, or check them."""
    check = False
    app = DEFAULT_APP
    program = DEFAULT_PROGRAM
    positional: list[str] = []
    rest = list(argv)
    while rest:
        argument = rest.pop(0)
        if argument == "--check":
            check = True
        elif argument in ("-h", "--help"):
            print(__doc__)
            return 0
        elif argument in ("--app", "--program"):
            if not rest:
                print(f"tools.tvosroot.sideload: {argument}: needs a path", file=sys.stderr)
                return 2
            if argument == "--app":
                app = Path(rest.pop(0))
            else:
                program = Path(rest.pop(0))
        elif argument.startswith("-"):
            print(f"tools.tvosroot.sideload: {argument}: unknown option", file=sys.stderr)
            print(USAGE, file=sys.stderr)
            return 2
        else:
            positional.append(argument)
    if len(positional) != 1:
        print(USAGE, file=sys.stderr)
        return 2
    root = Path(positional[0])
    if not (root / PINBOARD_APP).is_dir():
        print(
            f"tools.tvosroot.sideload: {root}: not a root of tvOS (no {PINBOARD_APP})",
            file=sys.stderr,
        )
        return 2
    try:
        _check_sources(app, program)
    except Refusal as refusal:
        print(f"tools.tvosroot.sideload: {refusal}", file=sys.stderr)
        return 2
    if check:
        status = 0
        for name, (_, missing) in STEPS.items():
            try:
                lines = missing(root, app, program)
            except Refusal as refusal:
                print(f"tools.tvosroot.sideload: {refusal}", file=sys.stderr)
                return 2
            if lines:
                status = 1
                for line in lines:
                    print(f"{name}: {line}")
            else:
                print(f"{name}: in place")
        return status
    for name, (apply, _) in STEPS.items():
        try:
            changes = apply(root, app, program)
        except (OSError, Refusal) as error:
            print(f"tools.tvosroot.sideload: {name}: {error}", file=sys.stderr)
            return 2
        for line in changes or ["nothing to do"]:
            print(f"{name} {line}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
