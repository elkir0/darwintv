"""The recipe of the macOS bench's root image: a tree, plus one dyld shared cache.

The image is a case-sensitive HFS+ volume, attached without a partition map
(``hdiutil create -layout NONE``), holding a tree of Apple's userland and our
own few files, and ``/System/Library/dyld/dyld_shared_cache_*`` copied from the
cache directory given on the command line -- the rewritten cache, or a restored
one, but never a stale copy that happened to sit in the tree.

Why not ``tools/init/mkhfsroot.sh``: that one copies the tree as it is, which
is right for our own small root file system and wrong here, where the cache is
3.4 GB and must be copied once, from the state the run is about, not twice.

The image is written with a name no file has yet: the recipe never overwrites
an image, because an experiment whose control image was silently replaced
measures nothing (mission M2, erratum of 2026-12-10).  After writing, it reads
the six corecrypto code sections back out of the file it produced and prints
their SHA-256, so the digest in the log is the one the guest reads, not the one
the cache directory was believed to hold.

macOS only, as a plain user.  No Apple byte is stored in this repository: the
tree and the cache are inputs, outside the checkout.
"""

from __future__ import annotations

import argparse
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

from tools.pacstrip.cache import CacheError, cache_files
from tools.rootimage.fingerprint import core_crypto_sections, describe, fingerprints

# The size of the M2 image, as hdiutil takes it; the volume holds 3.4 GB of cache
# and 40 MB of userland, and the guest's RAM disk is 3.5 GiB.
DEFAULT_SIZE = "3.7g"
DEFAULT_LABEL = "DTVROOT"


class BuildError(Exception):
    """The image was not written, and nothing on disk was changed."""


def _run(command: list[str]) -> str:
    result = subprocess.run(command, check=False, capture_output=True, text=True)
    if result.returncode != 0:
        raise BuildError(f"{' '.join(command)}: exit {result.returncode}: {result.stderr.strip()}")
    return result.stdout


def skip_the_cache(tree: Path):
    """An ignore function for ``shutil.copytree``: the *directory* ``System/Library/dyld``.

    Not every entry named ``dyld``: ``/usr/lib/dyld`` is the dynamic linker, and
    an image built without it panics before init -- `load_init_program:
    attempting to load /sbin/launchd` then `unexpected SIGKILL of init with
    reason -- namespace 9 code 0x1` (OS_REASON_EXEC, EXEC_EXIT_REASON_BAD_MACHO),
    which is what the first run of this recipe did on 2026-12-10.
    """
    cache_directory = tree / "System" / "Library"

    def ignore(directory: str, names: list[str]) -> set[str]:
        if Path(directory) == cache_directory:
            return {name for name in names if name == "dyld"}
        return set()

    return ignore


def attach(image: Path) -> str:
    """Attach a raw volume image without mounting it, and return its device node."""
    output = _run(["diskutil", "image", "attach", "--noMount", str(image)])
    for line in output.splitlines():
        if line.startswith("/dev/"):
            return line.split()[0]
    raise BuildError(f"{image}: no device node in the attachment")


def build(
    cache: Path,
    tree: Path,
    out: Path,
    size: str = DEFAULT_SIZE,
    label: str = DEFAULT_LABEL,
) -> Path:
    """Write ``out`` from ``tree`` and the cache in ``cache``; never overwrite.

    Returns the path written, ready for ``tools.rootimage.fingerprint``.
    """
    if out.exists():
        raise BuildError(f"{out}: exists already; this recipe never overwrites an image")
    if not tree.is_dir():
        raise BuildError(f"{tree}: not a directory")
    try:
        main, subs = cache_files(cache)
    except (CacheError, OSError) as error:
        raise BuildError(f"{cache}: {error}") from error

    work = Path(tempfile.mkdtemp(prefix="dtv-rootimage."))
    device = ""
    mounted = False
    try:
        image = work / "root.dmg"
        _run(
            [
                "hdiutil",
                "create",
                "-quiet",
                "-size",
                size,
                "-layout",
                "NONE",
                "-fs",
                "Case-sensitive Journaled HFS+",
                "-volname",
                label,
                "-o",
                str(image),
            ]
        )
        device = attach(image)
        mount = work / "mnt"
        mount.mkdir()
        _run(["diskutil", "mount", "-mountPoint", str(mount), device])
        mounted = True

        # The tree without its cache: that one comes from ``cache``, once.
        try:
            shutil.copytree(
                tree,
                mount,
                dirs_exist_ok=True,
                symlinks=True,
                ignore=skip_the_cache(tree),
            )
        except OSError as error:
            raise BuildError(f"{tree}: {error} (is --size {size} too small?)") from error
        dyld = mount / "System/Library/dyld"
        dyld.mkdir(parents=True, exist_ok=True)
        for source in (main, *subs):
            shutil.copyfile(source, dyld / source.name)

        for junk in (".fseventsd", ".Trashes", ".Spotlight-V100"):
            shutil.rmtree(mount / junk, ignore_errors=True)
        for apple_double in mount.rglob("._*"):
            apple_double.unlink()

        os.sync()
        _run(["diskutil", "unmount", device])
        mounted = False
        _run(["hdiutil", "detach", device, "-quiet"])
        device = ""

        # Reserve the name, so two runs cannot write the same image, and so a
        # reader never sees a half-written one under the final name.
        descriptor = os.open(out, os.O_CREAT | os.O_EXCL | os.O_WRONLY, 0o644)
        os.close(descriptor)
        os.replace(image, out)
        return out
    finally:
        if device:
            quiet = {"check": False, "capture_output": True}
            if mounted:
                subprocess.run(["diskutil", "unmount", device], **quiet)
            subprocess.run(["hdiutil", "detach", device, "-quiet"], **quiet)
        shutil.rmtree(work, ignore_errors=True)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="tools.rootimage.build",
        description="Write the root image of the macOS bench: a tree and a dyld shared cache.",
    )
    parser.add_argument("--cache", type=Path, required=True, help="the cache directory to embed")
    parser.add_argument("--tree", type=Path, required=True, help="the userland tree to embed")
    parser.add_argument("--out", type=Path, required=True, help="the image to write; must be new")
    parser.add_argument(
        "--size", default=DEFAULT_SIZE, help=f"hdiutil size (default {DEFAULT_SIZE})"
    )
    parser.add_argument(
        "--label", default=DEFAULT_LABEL, help=f"volume name (default {DEFAULT_LABEL})"
    )
    args = parser.parse_args(argv)
    try:
        image = build(args.cache, args.tree, args.out, args.size, args.label)
        sections = core_crypto_sections(args.cache)
    except (BuildError, CacheError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    print(f"{image}: {image.stat().st_size} bytes")
    for line in describe(image, sections, fingerprints(image, sections)):
        print(line)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
