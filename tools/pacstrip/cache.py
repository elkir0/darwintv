"""The dyld shared cache of macOS 13.5, rewritten in place (mission M1).

A cache image lives at its cache address, not in a file of its own: the main
file carries the image table (address and path of every image) and its
mappings, each sub-cache file carries its own mapping table.  A section of an
image is translated address -> (file, file offset) through those tables and
rewritten four bytes for four bytes, exactly like ``tools.pacstrip`` does on a
Mach-O file; the file sizes never change.

``ldraa``/``ldrab`` are counted but left alone: the cache builder strips
``LC_DATA_IN_CODE``, so a jump table or a literal inside ``__text`` can look
like one, and patch 0084 emulates the real ones at EL0.  The audit therefore
asks for zero PAC encoding of every other class.

Layouts are those of macOS 13.5 (``dyld_cache_header``): the image table is at
0x1C0, the sub-cache array at 0x188, the mapping table at 0x10.  Every
structure is read from the file; nothing is assumed beyond the field offsets,
and a cache whose fields do not parse is refused rather than half-rewritten.

No Apple binary enters the repository: the tool reads and writes the files
given on the command line, and the tests build a synthetic cache.
"""

from __future__ import annotations

import argparse
import json
import mmap
import struct
import sys
from array import array
from collections.abc import Sequence
from dataclasses import dataclass, field
from pathlib import Path

from tools.pacstrip.rewrite import (
    Category,
    MachOError,
    classify_word,
    rewrite_word,
)

CACHE_MAGIC_PREFIX = b"dyld_v1"
MH_MAGIC_64 = 0xFEEDFACF
LC_SEGMENT_64 = 0x19
LC_SEGMENT = 0x1
S_ATTR_PURE_INSTRUCTIONS = 0x80000000
S_ATTR_SOME_INSTRUCTIONS = 0x00000400

MAPPING_OFFSET_FIELD = 0x10
SUB_CACHE_FIELD = 0x188
IMAGES_OFFSET_FIELD = 0x1C0
IMAGES_OFFSET_FALLBACK = 0x18

MAPPING_ENTRY_SIZE = 32
SUB_CACHE_ENTRY_SIZE = 56
IMAGE_ENTRY_SIZE = 32
CACHE_HEADER_SIZE = 0x400

# Top byte of every encoding the classifier names, a cheap pre-filter before
# the full classification, which makes the scan of 437 M words affordable.
# 0x9A/0xD5-0xD7/0xDA/0xF8 are the PAC space; 0x1E (FJCVTZS), 0x19/0x59/0x99/
# 0xD9 (LDAPUR/STLUR and their sized and signed forms), 0x6E (FCMLA/FCADD) and
# 0xCE (SHA-3, SHA-512, SM3, SM4) are the ARMv8.3+ classes the census counts.
PREFIX = frozenset((0x19, 0x1E, 0x59, 0x6E, 0x99, 0x9A, 0xCE, 0xD5, 0xD6, 0xD7, 0xD9, 0xDA, 0xF8))

# The classes a census reports, in the order of the report.
CENSUS_CLASSES = (
    Category.V83_CRYPTO,
    Category.V83_FCMLA,
    Category.V83_FJCVTZS,
    Category.V83_LDAPUR,
    Category.V83_STLUR,
)

# Classes the audit requires to be zero after a rewrite.  LDRAA stays.
RESIDUAL = (
    Category.RET,
    Category.ERET,
    Category.BR,
    Category.BLR,
    Category.PACGA,
    Category.PAC_REG,
    Category.PSTATE,
)


class CacheError(ValueError):
    """Raised when the directory is not a dyld shared cache we can rewrite."""


@dataclass(frozen=True)
class Mapping:
    """One mapping of one cache file."""

    address: int
    size: int
    file_offset: int
    init_prot: int
    file: str

    @property
    def end(self) -> int:
        return self.address + self.size


@dataclass(frozen=True)
class ImageEntry:
    """One image of the cache: its cache address and its path."""

    address: int
    path: str


@dataclass(frozen=True)
class CodeRange:
    """One instruction section of one image, as a file range."""

    file: str
    offset: int
    size: int
    label: str


@dataclass
class CacheReport:
    """What a rewrite pass or an audit saw."""

    files: list[str] = field(default_factory=list)
    mappings: int = 0
    images: int = 0
    sections: int = 0
    instructions: int = 0
    code_bytes: int = 0
    counts: dict[Category, int] = field(default_factory=dict)
    changed_pages: dict[str, int] = field(default_factory=dict)
    sizes: dict[str, int] = field(default_factory=dict)

    def count(self, category: Category) -> int:
        return self.counts.get(category, 0)

    @property
    def pac_total(self) -> int:
        """PAC instructions rewritten or to be rewritten (LDRAA excluded)."""
        return sum(self.counts.get(c, 0) for c in RESIDUAL)

    @property
    def residual(self) -> int:
        """PAC encodings the audit still finds in the instruction sections."""
        return self.pac_total

    def as_dict(self) -> dict[str, object]:
        out: dict[str, object] = {
            "files": self.files,
            "sizes": self.sizes,
            "mappings": self.mappings,
            "images": self.images,
            "sections": self.sections,
            "instructions": self.instructions,
            "code_bytes": self.code_bytes,
            "pac_total": self.pac_total,
            "counts": {
                c.value: n for c, n in sorted(self.counts.items(), key=lambda kv: kv[0].value)
            },
        }
        if self.changed_pages:
            out["changed_pages"] = self.changed_pages
        return out


def _read_header(path: Path) -> dict[str, int | str]:
    with path.open("rb") as handle:
        buf = handle.read(CACHE_HEADER_SIZE)
    if len(buf) < CACHE_HEADER_SIZE or not buf.startswith(CACHE_MAGIC_PREFIX):
        raise CacheError(f"{path}: not a dyld shared cache file")
    magic = bytes(buf[:16]).split(b"\0")[0].decode("latin-1")
    mapping_offset, mapping_count = struct.unpack_from("<II", buf, MAPPING_OFFSET_FIELD)
    images_offset, images_count = struct.unpack_from("<II", buf, IMAGES_OFFSET_FIELD)
    if images_count == 0:
        images_offset, images_count = struct.unpack_from("<II", buf, IMAGES_OFFSET_FALLBACK)
    sub_offset, sub_count = struct.unpack_from("<II", buf, SUB_CACHE_FIELD)
    return {
        "magic": magic,
        "mapping_offset": mapping_offset,
        "mapping_count": mapping_count,
        "images_offset": images_offset,
        "images_count": images_count,
        "sub_cache_offset": sub_offset,
        "sub_cache_count": sub_count,
    }


def _read_mappings(path: Path) -> list[Mapping]:
    header = _read_header(path)
    with path.open("rb") as handle:
        handle.seek(int(header["mapping_offset"]))
        raw = handle.read(int(header["mapping_count"]) * MAPPING_ENTRY_SIZE)
    if len(raw) != int(header["mapping_count"]) * MAPPING_ENTRY_SIZE:
        raise CacheError(f"{path}: mapping table truncated")
    out = []
    for i in range(int(header["mapping_count"])):
        address, size, file_offset, _maxprot, initprot = struct.unpack_from(
            "<QQQII", raw, i * MAPPING_ENTRY_SIZE
        )
        out.append(Mapping(address, size, file_offset, initprot, path.name))
    return out


def cache_files(directory: Path) -> tuple[Path, list[Path]]:
    """The main cache file of ``directory`` and its sub-cache files, in order."""
    directory = Path(directory)
    if not directory.is_dir():
        raise CacheError(f"{directory}: not a directory")
    candidates = [
        p
        for p in sorted(directory.iterdir())
        if p.name.startswith("dyld_shared_cache_")
        and p.suffix != ".map"
        and p.suffix != ".symbols"
        and p.suffix != ".atlas"
        and p.suffix != ".dylddata"
        and not p.name.endswith((".01", ".02", ".03", ".04", ".05", ".06", ".07", ".08", ".09"))
    ]
    if not candidates:
        raise CacheError(f"{directory}: no dyld_shared_cache_* file")
    if len(candidates) > 1:
        raise CacheError(f"{directory}: several main cache files: {[p.name for p in candidates]}")
    main = candidates[0]
    header = _read_header(main)
    subs: list[Path] = []
    if int(header["sub_cache_count"]):
        with main.open("rb") as handle:
            handle.seek(int(header["sub_cache_offset"]))
            raw = handle.read(int(header["sub_cache_count"]) * SUB_CACHE_ENTRY_SIZE)
        if len(raw) != int(header["sub_cache_count"]) * SUB_CACHE_ENTRY_SIZE:
            raise CacheError(f"{main}: sub-cache table truncated")
        for i in range(int(header["sub_cache_count"])):
            entry = raw[i * SUB_CACHE_ENTRY_SIZE : (i + 1) * SUB_CACHE_ENTRY_SIZE]
            suffix = entry[24:56].split(b"\0")[0].decode("latin-1")
            if not suffix:
                raise CacheError(f"{main}: sub-cache entry {i} has no suffix")
            sub = main.with_name(main.name + suffix)
            if not sub.is_file():
                raise CacheError(f"{main}: sub-cache {sub.name} is missing")
            subs.append(sub)
    return main, subs


def _parse_image_sections(path: Path, offset: int) -> list[tuple[str, int, int, int]]:
    """(label, address, size, flags) of every section of the image at ``offset``."""
    with path.open("rb") as handle:
        handle.seek(offset)
        head = handle.read(32)
        if len(head) != 32:
            raise CacheError(f"{path}: truncated Mach-O header at {offset:#x}")
        magic, _cputype, _cpusub, _filetype, ncmds, sizeofcmds = struct.unpack_from("<IiiIII", head)
        if magic != MH_MAGIC_64:
            raise CacheError(f"{path}: no Mach-O at {offset:#x} (magic {magic:#x})")
        commands = handle.read(sizeofcmds)
    if len(commands) != sizeofcmds:
        raise CacheError(f"{path}: truncated load commands at {offset:#x}")
    out: list[tuple[str, int, int, int]] = []
    pos = 0
    for _ in range(ncmds):
        if pos + 8 > len(commands):
            raise CacheError(f"{path}: truncated load command at {offset:#x}")
        cmd, cmdsize = struct.unpack_from("<II", commands, pos)
        if cmdsize < 8 or pos + cmdsize > len(commands):
            raise CacheError(f"{path}: malformed load command at {offset:#x}")
        if cmd in (LC_SEGMENT_64, LC_SEGMENT):
            if cmd != LC_SEGMENT_64:
                raise CacheError(f"{path}: 32-bit segment in an arm64 cache image")
            segname = commands[pos + 8 : pos + 24].split(b"\0")[0].decode("latin-1")
            nsects = struct.unpack_from("<I", commands, pos + 64)[0]
            for i in range(nsects):
                start = pos + 72 + 80 * i
                if start + 80 > pos + cmdsize:
                    raise CacheError(f"{path}: truncated section table at {offset:#x}")
                sectname = commands[start : start + 16].split(b"\0")[0].decode("latin-1")
                address, size = struct.unpack_from("<QQ", commands, start + 32)
                flags = struct.unpack_from("<I", commands, start + 64)[0]
                out.append((f"{segname},{sectname}", address, size, flags))
        pos += cmdsize
    return out


class DyldCache:
    """The files, mappings and images of one dyld shared cache directory."""

    def __init__(self, directory: Path):
        self.directory = Path(directory)
        self.main, self.subcaches = cache_files(self.directory)
        self.files = [self.main, *self.subcaches]
        self.mappings: list[Mapping] = []
        for path in self.files:
            self.mappings.extend(_read_mappings(path))
        self.mappings.sort(key=lambda m: m.address)
        for previous, current in zip(self.mappings, self.mappings[1:], strict=False):
            if current.address < previous.end:
                raise CacheError(
                    f"{current.file}: mapping at {current.address:#x} overlaps "
                    f"{previous.file} ending at {previous.end:#x}"
                )

    def translate(self, address: int, size: int = 1) -> tuple[str, int]:
        """The (file, file offset) of ``[address, address + size)``."""
        lo, hi = 0, len(self.mappings)
        while lo < hi:
            middle = (lo + hi) // 2
            if self.mappings[middle].address <= address:
                lo = middle + 1
            else:
                hi = middle
        if lo == 0:
            raise CacheError(f"address {address:#x} is below every mapping")
        mapping = self.mappings[lo - 1]
        if address + size > mapping.end:
            raise CacheError(
                f"[{address:#x}, {address + size:#x}) crosses the mapping at {mapping.address:#x}"
            )
        return mapping.file, mapping.file_offset + (address - mapping.address)

    def images(self) -> list[ImageEntry]:
        header = _read_header(self.main)
        offset, count = int(header["images_offset"]), int(header["images_count"])
        entries: list[ImageEntry] = []
        with self.main.open("rb") as handle:
            handle.seek(offset)
            raw = handle.read(count * IMAGE_ENTRY_SIZE)
            if len(raw) != count * IMAGE_ENTRY_SIZE:
                raise CacheError(f"{self.main}: image table truncated")
            for i in range(count):
                address, _mod_time, _inode, path_offset, _pad = struct.unpack_from(
                    "<QQQII", raw, i * IMAGE_ENTRY_SIZE
                )
                handle.seek(path_offset)
                path = handle.read(1024).split(b"\0")[0].decode("latin-1")
                entries.append(ImageEntry(address, path))
        return entries

    def code_ranges(self, image: ImageEntry) -> list[CodeRange]:
        """The instruction sections of ``image``, as ranges of their cache files."""
        file, offset = self.translate(image.address, 32)
        ranges: list[CodeRange] = []
        for label, address, size, flags in _parse_image_sections(self.main.with_name(file), offset):
            if not size or not flags & (S_ATTR_PURE_INSTRUCTIONS | S_ATTR_SOME_INSTRUCTIONS):
                continue
            if size % 4:
                raise CacheError(
                    f"{image.path}:{label}: {size} bytes is not a whole number of words"
                )
            section_file, section_offset = self.translate(address, size)
            ranges.append(CodeRange(section_file, section_offset, size, f"{image.path}:{label}"))
        return ranges


def _rewrite_ranges(
    path: str, ranges: Sequence[tuple[int, int]], rewrite: bool
) -> tuple[str, dict[Category, int], int, set[int]]:
    """Rewrite (or only count) the words of ``ranges`` in ``path``.

    Returns the file name, the per-class counts, the number of words seen and
    the 4 KiB pages that changed.
    """
    counts: dict[Category, int] = {}
    words_seen = 0
    changed: set[int] = set()
    with open(path, "r+b" if rewrite else "rb") as handle:
        mapped = mmap.mmap(
            handle.fileno(), 0, access=mmap.ACCESS_WRITE if rewrite else mmap.ACCESS_READ
        )
        try:
            for start, size in ranges:
                words = array("I")
                words.frombytes(mapped[start : start + size])
                words_seen += len(words)
                dirty = False
                for index, word in enumerate(words):
                    if (word >> 24) not in PREFIX:
                        continue
                    category = classify_word(word)
                    if category is Category.OTHER:
                        continue
                    counts[category] = counts.get(category, 0) + 1
                    if not rewrite or category in (Category.LDRAA, Category.LDRAA_NO_EQUIV):
                        continue  # left to the EL0 trap fallback (patch 0084)
                    new_word, _ = rewrite_word(word)
                    if new_word != word:
                        words[index] = new_word
                        changed.add((start + index * 4) >> 12)
                        dirty = True
                if dirty:
                    mapped[start : start + size] = words.tobytes()
        finally:
            if rewrite:
                mapped.flush()
            mapped.close()
    return path, counts, words_seen, changed


def rewrite_cache(
    directory: Path,
    rewrite: bool = True,
    jobs: int = 1,
    limit: int = 0,
) -> CacheReport:
    """Rewrite (or audit) every instruction section of every image of the cache.

    ``rewrite=False`` only counts, and the caller audits the result.  ``jobs``
    above one hands the ranges of each file to a pool of processes: the ranges
    of one file never overlap, so the writes commute.
    """
    cache = DyldCache(directory)
    images = cache.images()
    if limit:
        images = images[:limit]
    per_file: dict[str, list[tuple[int, int]]] = {}
    report = CacheReport(files=[p.name for p in cache.files], mappings=len(cache.mappings))
    report.images = len(images)
    sizes_before = {p.name: p.stat().st_size for p in cache.files}
    for image in images:
        for code in cache.code_ranges(image):
            per_file.setdefault(code.file, []).append((code.offset, code.size))
            report.sections += 1
            report.code_bytes += code.size
    jobs_list: list[tuple[str, list[tuple[int, int]]]] = []
    for name, ranges in per_file.items():
        ranges.sort()
        chunk = max(1, len(ranges) // max(1, jobs) + 1) if jobs > 1 else len(ranges)
        for start in range(0, len(ranges), chunk):
            jobs_list.append((str(cache.directory / name), ranges[start : start + chunk]))

    results: list[tuple[str, dict[Category, int], int, set[int]]] = []
    if jobs > 1 and len(jobs_list) > 1:
        from multiprocessing import Pool

        with Pool(min(jobs, len(jobs_list))) as pool:
            results = pool.starmap(_rewrite_ranges, [(p, r, rewrite) for p, r in jobs_list])
    else:
        results = [_rewrite_ranges(path, ranges, rewrite) for path, ranges in jobs_list]

    for path, counts, words_seen, changed in results:
        report.instructions += words_seen
        for category, number in counts.items():
            report.counts[category] = report.counts.get(category, 0) + number
        name = Path(path).name
        if changed:
            report.changed_pages[name] = len(changed)

    sizes_after = {p.name: p.stat().st_size for p in cache.files}
    if sizes_after != sizes_before:
        raise CacheError(
            f"{cache.directory}: a rewrite changed a file size: {sizes_before} -> {sizes_after}"
        )
    report.sizes = sizes_after
    return report


def audit_cache(directory: Path, jobs: int = 1) -> CacheReport:
    """Count the PAC encodings that remain in the instruction sections."""
    return rewrite_cache(directory, rewrite=False, jobs=jobs)


@dataclass
class CensusReport:
    """The ARMv8.3+ classes of a cache, per instruction section.

    ``by_section`` is keyed by ``<image path>:<segment>,<section>``, the label
    ``DyldCache.code_ranges()`` gives; ``by_image`` aggregates it by dropping
    the part after the last colon.
    """

    sections: int = 0
    instructions: int = 0
    by_section: dict[str, dict[str, int]] = field(default_factory=dict)

    def _bump(self, label: str, category: Category) -> None:
        counts = self.by_section.setdefault(label, {})
        counts[category.value] = counts.get(category.value, 0) + 1

    def total(self, category: Category) -> int:
        return sum(counts.get(category.value, 0) for counts in self.by_section.values())

    def by_image(self) -> dict[str, dict[str, int]]:
        out: dict[str, dict[str, int]] = {}
        for label, counts in self.by_section.items():
            image = label.rsplit(":", 1)[0]
            merged = out.setdefault(image, {})
            for name, number in counts.items():
                merged[name] = merged.get(name, 0) + number
        return out

    def top_images(self, category: Category, count: int = 8) -> list[tuple[str, int]]:
        images = self.by_image()
        ranked = sorted(
            ((path, counts.get(category.value, 0)) for path, counts in images.items()),
            key=lambda item: (-item[1], item[0]),
        )
        return [(path, number) for path, number in ranked[:count] if number]


def census_cache(directory: Path) -> CensusReport:
    """Count the ARMv8.3+ instruction classes of every instruction section.

    One pass, one process, section by section: the census is a measurement, not
    a rewrite, and the section a hit belongs to is part of the answer (a
    crypto routine in one library is not the same finding as one in libSystem).
    """
    cache = DyldCache(directory)
    report = CensusReport()
    mapped: dict[str, mmap.mmap] = {}
    handles: list[object] = []
    try:
        for image in cache.images():
            for code in cache.code_ranges(image):
                if code.file not in mapped:
                    handle = open(cache.directory / code.file, "rb")  # noqa: SIM115
                    handles.append(handle)
                    mapped[code.file] = mmap.mmap(handle.fileno(), 0, access=mmap.ACCESS_READ)
                body = mapped[code.file][code.offset : code.offset + code.size]
                words = array("I")
                words.frombytes(body)
                report.sections += 1
                report.instructions += len(words)
                for word in words:
                    if (word >> 24) not in PREFIX:
                        continue
                    category = classify_word(word)
                    if category in CENSUS_CLASSES:
                        report._bump(code.label, category)  # noqa: SLF001
    finally:
        for mapping in mapped.values():
            mapping.close()
        for handle in handles:
            handle.close()  # type: ignore[attr-defined]
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        prog="tools.pacstrip.cache",
        description="Rewrite (or audit) the instruction sections of a dyld shared cache.",
    )
    parser.add_argument("directory", type=Path, help="directory holding dyld_shared_cache_*")
    parser.add_argument(
        "--check", action="store_true", help="audit only: fail if a PAC encoding remains"
    )
    parser.add_argument("--json", action="store_true", help="print the report as one JSON object")
    parser.add_argument(
        "--jobs", type=int, default=1, help="processes used for the scan (default 1)"
    )
    parser.add_argument("--limit", type=int, default=0, help="only the first N images (testing)")
    parser.add_argument(
        "--census",
        action="store_true",
        help="count the ARMv8.3+ instruction classes per section, change nothing",
    )
    args = parser.parse_args(argv)

    if args.census:
        try:
            census = census_cache(args.directory)
        except (CacheError, MachOError, OSError) as error:
            print(f"error: {error}", file=sys.stderr)
            return 2
        if args.json:
            print(
                json.dumps(
                    {
                        "sections": census.sections,
                        "instructions": census.instructions,
                        "totals": {c.value: census.total(c) for c in CENSUS_CLASSES},
                        "by_section": census.by_section,
                    },
                    sort_keys=True,
                )
            )
            return 0
        print(f"{args.directory}: {census.sections} sections, {census.instructions} instructions")
        for category in CENSUS_CLASSES:
            total = census.total(category)
            print(f"  {category.value}: {total}")
            for path, number in census.top_images(category):
                print(f"    {number:>8}  {path}")
        return 0

    try:
        report = rewrite_cache(
            args.directory, rewrite=not args.check, jobs=args.jobs, limit=args.limit
        )
    except (CacheError, MachOError, OSError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2

    if args.check and report.residual:
        print(
            f"{args.directory}: {report.residual} PAC encodings remain "
            f"in {report.sections} sections",
            file=sys.stderr,
        )
        return 1
    if args.json:
        print(json.dumps(report.as_dict(), sort_keys=True))
        return 0
    counts = ", ".join(
        f"{c.value}={n}" for c, n in sorted(report.counts.items(), key=lambda kv: kv[0].value)
    )
    print(
        f"{args.directory}: {len(report.files)} files, {report.mappings} mappings, "
        f"{report.images} images, {report.sections} sections, "
        f"{report.instructions} instructions, {report.code_bytes >> 20} MiB of code"
    )
    print(f"  {counts}")
    print(
        f"  pac_total={report.pac_total} "
        f"ldraa_left={report.count(Category.LDRAA) + report.count(Category.LDRAA_NO_EQUIV)} "
        f"hint_pac={report.count(Category.HINT_PAC)} "
        + " ".join(f"{c.value}={report.count(c)}" for c in CENSUS_CLASSES)
    )
    if report.changed_pages:
        print(f"  changed pages: {report.changed_pages}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
