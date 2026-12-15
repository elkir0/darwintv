"""Which corecrypto code an image holds: six digests, found by their own bytes.

The FIPS self-test of macOS hashes corecrypto, and ``tools/pacstrip`` rewrites
the words of that library: an image built from the rewritten cache and one
built from a restored cache hold different code while both boot.  A boot log
therefore records, before QEMU starts, the SHA-256 of the six sections the
mission watches -- ``__text`` and ``__auth_stubs`` of ``libcorecrypto``, of
``libcorecrypto_noasm`` and of ``libcorecrypto_trace`` -- taken *from the file
the guest is about to read*.

A section is located by its content, never by an offset: the HFS+ volume of
the root image fragments its files, so the same section sits at a different
place in every image, and adding up offsets across the cache's two files is
how an earlier session convinced itself that a restoration had happened.  A
section that is not found is reported, not guessed.

No Apple byte is stored here: the sections come from the cache directory given
on the command line.
"""

from __future__ import annotations

import argparse
import hashlib
import mmap
import sys
from collections.abc import Sequence
from dataclasses import dataclass
from pathlib import Path

from tools.pacstrip.cache import CacheError, DyldCache, cache_files


@dataclass(frozen=True)
class Section:
    """One instruction section: where it belongs, and the bytes it holds."""

    label: str
    data: bytes

    @property
    def digest(self) -> str:
        return hashlib.sha256(self.data).hexdigest()


@dataclass(frozen=True)
class Found:
    """A section searched in a file: where it sits in the volume, and how many copies.

    ``offset`` is the first hit at or after ``base`` -- the copy the guest reads
    from the volume -- and None when the volume holds none.  ``copies`` counts
    every hit in the file, including the ones below ``base``: a running guest
    writes its own copies of a page into the RAM image, and a log that hid them
    would look like an image with one copy where it has three.
    """

    label: str
    offset: int | None
    digest: str | None
    copies: int = 0

    @property
    def ok(self) -> bool:
        return self.offset is not None


def core_crypto_sections(cache_dir: Path) -> list[Section]:
    """The instruction sections of the three corecrypto images of a cache directory.

    Raises ``tools.pacstrip.cache.CacheError`` (or ``OSError``) when the
    directory is not a cache this tool understands.
    """
    main, subs = cache_files(cache_dir)
    dyld = DyldCache(cache_dir)
    files = {main.name: main, **{sub.name: sub for sub in subs}}
    sections: list[Section] = []
    for image in dyld.images():
        if "corecrypto" not in image.path:
            continue
        for code in dyld.code_ranges(image):
            with files[code.file].open("rb") as handle:
                handle.seek(code.offset)
                sections.append(Section(code.label, handle.read(code.size)))
    return sections


def fingerprints(path: Path, sections: Sequence[Section], base: int = 0) -> list[Found]:
    """Where each section sits in ``path``, and the digest of the bytes found there.

    ``base`` is the address the volume starts at, for a boot image that holds
    it apart from zero (the bench's ``.ram.img`` holds it at 0x50000000); a hit
    below it belongs to the guest's own pages, and is counted, not reported.
    """
    found: list[Found] = []
    with path.open("rb") as handle, mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ) as blob:
        for section in sections:
            hits: list[int] = []
            position = 0
            while (offset := blob.find(section.data, position)) >= 0:
                hits.append(offset)
                position = offset + 1
            inside = [offset - base for offset in hits if offset >= base]
            found.append(
                Found(
                    section.label,
                    inside[0] if inside else None,
                    section.digest if inside else None,
                    len(hits),
                )
            )
    return found


def describe(path: Path, sections: Sequence[Section], found: Sequence[Found]) -> list[str]:
    """The lines a boot log keeps: one per section, offset and digest, or MISSING."""
    lines = [f"{path}: {len(sections)} sections of corecrypto"]
    for section, hit in zip(sections, found, strict=True):
        if hit.ok:
            copies = f"{hit.copies} copies" if hit.copies > 1 else "1 copy"
            lines.append(f"  {hit.offset:#010x}  {hit.digest}  ({copies})  {section.label}")
        else:
            lines.append(f"  {'MISSING':>10}  {'-' * 64}  {hit.copies} copies  {section.label}")
    return lines


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="tools.rootimage.fingerprint",
        description="Print the corecrypto code sections of an image, found by content.",
    )
    parser.add_argument("--cache", type=Path, required=True, help="the cache directory to measure")
    parser.add_argument(
        "--base",
        type=lambda value: int(value, 0),
        default=0,
        help="subtract this from every offset (a boot image holds the volume at 0x50000000)",
    )
    parser.add_argument("files", type=Path, nargs="+", metavar="FILE", help="image to search")
    args = parser.parse_args(argv)
    try:
        sections = core_crypto_sections(args.cache)
    except (CacheError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    if not sections:
        print(f"error: {args.cache}: no corecrypto image", file=sys.stderr)
        return 2
    status = 0
    for path in args.files:
        try:
            found = fingerprints(path, sections, args.base)
        except OSError as error:
            print(f"error: {error}", file=sys.stderr)
            return 2
        for line in describe(path, sections, found):
            print(line)
        if not all(hit.ok for hit in found):
            status = 1
    return status


if __name__ == "__main__":
    raise SystemExit(main())
