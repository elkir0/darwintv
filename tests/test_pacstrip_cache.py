"""Tests for ``tools.pacstrip.cache`` with a synthetic dyld shared cache.

The fixtures are built here, byte by byte: a main cache file with a mapping
table, an image table and one or two images, plus a sub-cache file with its own
mapping table and one image in it.  No Apple byte enters the test.
"""

from __future__ import annotations

import json
import struct
from pathlib import Path

import pytest

from tools.pacstrip.cache import (
    CacheError,
    DyldCache,
    cache_files,
    census_cache,
    rewrite_cache,
)
from tools.pacstrip.cache import (
    main as cli_main,
)
from tools.pacstrip.rewrite import Category

MH_MAGIC_64 = 0xFEEDFACF
CPU_TYPE_ARM64 = 0x0100000C
CPU_SUBTYPE_ARM64E = 0x80000002
LC_SEGMENT_64 = 0x19
S_ATTR_PURE_INSTRUCTIONS = 0x80000000

RETAA = 0xD65F0BFF
RET = 0xD65F03C0
BRAZ = 0xD61F0CFF  # brabz x7 -> br x7
BR = 0xD61F00E0
BLRAA = 0xD73F0821  # blraa x1, x1 -> blr x1
BLR = 0xD63F0020
PACGA = 0x9AC630A4
MOV_X4_XZR = 0xAA1F03E4
PACDA = 0xDAC109AC
XPACD = 0xDAC147E3
NOP = 0xD503201F
LDRAA = 0xF8200420  # ldraa x0, [x1]: left to the EL0 fallback
MSR_DIT = 0xD51B42A2
ADD = 0x8B010020
PACIBSP = 0xD50323DF  # hint-space: a NOP on the A76, left alone

MAIN = "dyld_shared_cache_arm64e"
CODE_OFFSET = 0x200  # where __TEXT,__text starts inside an image of the fixture


def image_blob(address: int, words: list[int], data_words: list[int] | None = None) -> bytes:
    """A thin arm64e Mach-O whose __TEXT,__text holds ``words`` at address + 0x100.

    ``data_words`` go to a second section, __TEXT,__const, which carries no
    instruction flag and must never be touched.
    """
    text = b"".join(struct.pack("<I", w) for w in words)
    data = b"".join(struct.pack("<I", w) for w in data_words or [])
    nsects = 2 if data_words is not None else 1
    sizeofcmds = 72 + 80 * nsects
    body = text + data
    section_bytes = len(body)
    const_addr = address + CODE_OFFSET + len(text)
    sections = [
        struct.pack(
            "<16s16sQQIIIIIIII",
            b"__text",
            b"__TEXT",
            address + CODE_OFFSET,
            len(text),
            CODE_OFFSET,
            2,
            0,
            0,
            S_ATTR_PURE_INSTRUCTIONS,
            0,
            0,
            0,
        )
    ]
    if data_words is not None:
        sections.append(
            struct.pack(
                "<16s16sQQIIIIIIII",
                b"__const",
                b"__TEXT",
                const_addr,
                len(data),
                CODE_OFFSET + len(text),
                2,
                0,
                0,
                0,
                0,
                0,
                0,
            )
        )
    segment = struct.pack(
        "<II16sQQQQIIII",
        LC_SEGMENT_64,
        72 + 80 * nsects,
        b"__TEXT",
        address,
        CODE_OFFSET + section_bytes,
        0,
        CODE_OFFSET + section_bytes,
        5,
        5,
        nsects,
        0,
    )
    header = struct.pack(
        "<IIIIIIII", MH_MAGIC_64, CPU_TYPE_ARM64, CPU_SUBTYPE_ARM64E, 2, 1, sizeofcmds, 0, 0
    )
    blob = header + segment + b"".join(sections)
    assert len(blob) <= CODE_OFFSET
    return blob.ljust(CODE_OFFSET, b"\0") + body


def _header(
    mapping_count: int,
    images_offset: int,
    images_count: int,
    sub_offset: int,
    sub_count: int,
) -> bytes:
    buf = bytearray(0x400)
    buf[0:16] = b"dyld_v1  arm64e "  # 16 bytes, as the cache header
    struct.pack_into("<II", buf, 0x10, 0x200, mapping_count)
    struct.pack_into("<II", buf, 0x18, 0, 0)  # the older layout stays empty
    struct.pack_into("<II", buf, 0x188, sub_offset, sub_count)
    struct.pack_into("<II", buf, 0x1C0, images_offset, images_count)
    return bytes(buf)


def _layout(blobs: list[bytes], start: int = 0x1000) -> tuple[list[int], int]:
    offsets = []
    position = start
    for blob in blobs:
        offsets.append(position)
        position += (len(blob) + 0xFFF) & ~0xFFF
    return offsets, position


def write_cache(
    directory: Path,
    main_images: list[tuple[str, list[int], list[int] | None]],
    sub_images: list[tuple[str, list[int], list[int] | None]] | None = None,
    main_base: int = 0x180000000,
    sub_base: int = 0x190000000,
) -> Path:
    """Write a synthetic cache: a main file, and one sub-cache when asked.

    Every image is listed in the main file's image table, as a real cache does;
    the images of ``sub_images`` simply live in the sub-cache's address range
    and file.
    """
    directory.mkdir(parents=True, exist_ok=True)
    sub_images = sub_images or []
    sub_suffixes = [".01"] if sub_images else []

    main_offsets, main_total = _layout([image_blob(0x100000000, w, d) for _, w, d in main_images])
    main_blobs = [
        image_blob(main_base + offset, w, d)
        for offset, (_, w, d) in zip(main_offsets, main_images, strict=False)
    ]
    sub_offsets, sub_total = _layout([image_blob(0x100000000, w, d) for _, w, d in sub_images])
    sub_blobs = [
        image_blob(sub_base + offset, w, d)
        for offset, (_, w, d) in zip(sub_offsets, sub_images, strict=False)
    ]

    entries = [
        (main_base + o, path) for o, (path, _, _) in zip(main_offsets, main_images, strict=False)
    ]
    entries += [
        (sub_base + o, path) for o, (path, _, _) in zip(sub_offsets, sub_images, strict=False)
    ]
    strings = b"".join(path.encode() + b"\0" for _, path in entries)
    strings_offset = 0x500
    table = b""
    position = strings_offset
    for address, path in entries:
        table += struct.pack("<QQQII", address, 0, 0, position, 0)
        position += len(path.encode()) + 1

    data = bytearray(_header(1, 0x400, len(entries), 0x300, len(sub_suffixes)))
    struct.pack_into("<QQQII", data, 0x200, main_base, main_total, 0, 5, 5)
    for i, suffix in enumerate(sub_suffixes):
        entry = bytearray(56)
        entry[24 : 24 + len(suffix)] = suffix.encode()
        data[0x300 + 56 * i : 0x300 + 56 * (i + 1)] = entry
    data = data.ljust(0x400, b"\0") + table
    data = data.ljust(strings_offset, b"\0") + strings
    data = data.ljust(main_total, b"\0")
    for offset, blob in zip(main_offsets, main_blobs, strict=False):
        data[offset : offset + len(blob)] = blob
    (directory / MAIN).write_bytes(bytes(data))

    if sub_images:
        sub = bytearray(_header(1, 0x400, 0, 0, 0))
        struct.pack_into("<QQQII", sub, 0x200, sub_base, sub_total, 0, 5, 5)
        sub = sub.ljust(sub_total, b"\0")
        for offset, blob in zip(sub_offsets, sub_blobs, strict=False):
            sub[offset : offset + len(blob)] = blob
        (directory / (MAIN + ".01")).write_bytes(bytes(sub))
    return directory


@pytest.fixture
def cache(tmp_path: Path) -> Path:
    return write_cache(
        tmp_path / "cache",
        [
            (
                "/usr/lib/libSystem.B.dylib",
                [RETAA, ADD, BRAZ, PACGA, MSR_DIT, LDRAA, PACIBSP, XPACD],
                [RETAA],  # data that looks like an instruction: never touched
            ),
            ("/usr/lib/libobjc.A.dylib", [RETAA, BLRAA, PACDA, ADD], None),
        ],
        [("/usr/lib/dyld", [RETAA, RETAA, ADD], None)],
    )


def test_cache_files_follow_the_sub_cache_array(cache: Path) -> None:
    main, subs = cache_files(cache)
    assert main.name == MAIN
    assert [p.name for p in subs] == [MAIN + ".01"]


def test_images_and_mappings(cache: Path) -> None:
    parsed = DyldCache(cache)
    assert len(parsed.files) == 2
    assert len(parsed.mappings) == 2
    assert [image.path for image in parsed.images()] == [
        "/usr/lib/libSystem.B.dylib",
        "/usr/lib/libobjc.A.dylib",
        "/usr/lib/dyld",
    ]
    assert parsed.translate(0x180000400) == (MAIN, 0x400)
    assert parsed.translate(0x190000010) == (MAIN + ".01", 0x10)


def test_code_ranges_are_the_instruction_sections(cache: Path) -> None:
    parsed = DyldCache(cache)
    first = parsed.code_ranges(parsed.images()[0])
    assert len(first) == 1
    assert first[0].label == "/usr/lib/libSystem.B.dylib:__TEXT,__text"
    assert first[0].offset == 0x1000 + CODE_OFFSET
    assert first[0].size == 8 * 4


def test_rewrite_counts_and_replaces(cache: Path) -> None:
    report = rewrite_cache(cache)
    assert report.images == 3
    assert report.sections == 3
    assert report.instructions == 8 + 4 + 3
    assert report.count(Category.RET) == 1 + 1 + 2
    assert report.count(Category.BR) == 1
    assert report.count(Category.BLR) == 1
    assert report.count(Category.PACGA) == 1
    assert report.count(Category.PAC_REG) == 2
    assert report.count(Category.PSTATE) == 1
    assert report.count(Category.LDRAA) == 1
    assert report.count(Category.HINT_PAC) == 1
    assert report.pac_total == 4 + 1 + 1 + 1 + 2 + 1


def test_rewrite_leaves_ldraa_and_data_alone(cache: Path) -> None:
    rewrite_cache(cache)
    words = struct.unpack_from("<8I", (cache / MAIN).read_bytes(), 0x1000 + CODE_OFFSET)
    assert words[0] == RET  # retab
    assert words[1] == ADD
    assert words[2] == BR  # brabz x7
    assert words[3] == MOV_X4_XZR  # pacga x4
    assert words[4] == NOP  # msr DIT
    assert words[5] == LDRAA  # left for the EL0 fallback
    assert words[6] == PACIBSP  # hint space: a NOP on the A76
    assert words[7] == NOP  # xpacd
    const = struct.unpack_from("<I", (cache / MAIN).read_bytes(), 0x1000 + CODE_OFFSET + 8 * 4)[0]
    assert const == RETAA  # __const is not an instruction section


def test_audit_is_clean_after_the_rewrite(cache: Path) -> None:
    rewrite_cache(cache)
    report = rewrite_cache(cache, rewrite=False)
    assert report.pac_total == 0
    assert report.count(Category.LDRAA) == 1
    assert report.count(Category.RET) == 0


def test_audit_of_a_raw_cache_reports_the_residual(cache: Path) -> None:
    report = rewrite_cache(cache, rewrite=False)
    assert report.residual == 10
    assert report.changed_pages == {}


def test_file_sizes_never_change(cache: Path) -> None:
    before = {p.name: p.stat().st_size for p in cache.iterdir()}
    report = rewrite_cache(cache)
    after = {p.name: p.stat().st_size for p in cache.iterdir()}
    assert before == after == report.sizes


def test_changed_pages_counts_the_touched_4k_pages(cache: Path) -> None:
    report = rewrite_cache(cache)
    assert report.changed_pages == {MAIN: 2, MAIN + ".01": 1}


def test_rewrite_is_idempotent(cache: Path) -> None:
    rewrite_cache(cache)
    second = rewrite_cache(cache)
    assert second.pac_total == 0
    assert second.changed_pages == {}


def test_not_a_cache(tmp_path: Path) -> None:
    (tmp_path / MAIN).write_bytes(b"not a cache at all")
    with pytest.raises(CacheError):
        cache_files(tmp_path)


def test_missing_sub_cache(tmp_path: Path) -> None:
    directory = write_cache(
        tmp_path / "cache",
        [("/usr/lib/libSystem.B.dylib", [RETAA], None)],
        [("/usr/lib/dyld", [RETAA], None)],
    )
    (directory / (MAIN + ".01")).unlink()
    with pytest.raises(CacheError):
        DyldCache(directory)


def test_a_main_cache_without_sub_caches_is_one_file(tmp_path: Path) -> None:
    directory = write_cache(tmp_path / "cache", [("/usr/lib/libSystem.B.dylib", [RETAA], None)])
    assert len(DyldCache(directory).files) == 1


def test_translate_outside_every_mapping(cache: Path) -> None:
    parsed = DyldCache(cache)
    with pytest.raises(CacheError):
        parsed.translate(0x17FFFFFF0)
    with pytest.raises(CacheError):
        parsed.translate(0x190000000 + 0x400000)


def test_a_section_outside_its_mapping_is_refused(tmp_path: Path) -> None:
    directory = write_cache(tmp_path / "cache", [("/usr/lib/libSystem.B.dylib", [RETAA], None)])
    main = directory / MAIN
    data = bytearray(main.read_bytes())
    # the section table of the first image: __TEXT segment at 0x1000, +72
    struct.pack_into("<Q", data, 0x1000 + 32 + 72 + 32, 0x17FFFF000)
    main.write_bytes(bytes(data))
    with pytest.raises(CacheError):
        DyldCache(directory).code_ranges(DyldCache(directory).images()[0])


def test_cli_reports_and_audits(cache: Path, capsys: pytest.CaptureFixture[str]) -> None:
    assert cli_main([str(cache), "--check"]) == 1
    assert "PAC encodings remain" in capsys.readouterr().err
    assert cli_main([str(cache)]) == 0
    out = capsys.readouterr().out
    assert "3 images" in out
    assert cli_main([str(cache), "--check", "--json"]) == 0
    report = json.loads(capsys.readouterr().out)
    assert report["pac_total"] == 0
    assert report["images"] == 3
    assert len(report["files"]) == 2


def test_cli_refuses_a_directory_that_is_not_a_cache(
    tmp_path: Path, capsys: pytest.CaptureFixture[str]
) -> None:
    assert cli_main([str(tmp_path)]) == 2
    assert "error:" in capsys.readouterr().err


def test_cli_limit_stops_after_n_images(cache: Path, capsys: pytest.CaptureFixture[str]) -> None:
    assert cli_main([str(cache), "--limit", "1"]) == 0
    assert "1 images" in capsys.readouterr().out


def test_jobs_agree_with_one_process(cache: Path) -> None:
    serial = rewrite_cache(
        write_cache(
            cache.parent / "serial",
            [
                ("/usr/lib/libSystem.B.dylib", [RETAA, BRAZ, PACGA], None),
                ("/usr/lib/libobjc.A.dylib", [BLRAA, RETAA], None),
            ],
        )
    )
    parallel = rewrite_cache(
        write_cache(
            cache.parent / "parallel",
            [
                ("/usr/lib/libSystem.B.dylib", [RETAA, BRAZ, PACGA], None),
                ("/usr/lib/libobjc.A.dylib", [BLRAA, RETAA], None),
            ],
        ),
        jobs=2,
    )
    assert serial.counts == parallel.counts
    assert serial.changed_pages == parallel.changed_pages


# The ARMv8.3+ classes the census counts, from the host assembler (2026-12-10).
FJCVTZS = 0x1E7E0020  # fjcvtzs w0, d1
LDAPUR = 0xD9400020  # ldapur x0, [x1]
LDAPURB = 0x195FF0E6  # ldapurb w6, [x7, #-1]
STLUR = 0xD9000020  # stlur x0, [x1]
FCMLA = 0x6E82C420  # fcmla v0.4s, v1.4s, v2.4s, #0
SHA512H = 0xCE628020  # sha512h q0, q1, v2.2d
FMOV_D0_D1 = 0x1E604020  # fmov d0, d1: not FJCVTZS, the old loose mask said so
SQRDMLAH = 0x6E828420  # sqrdmlah v0.4s, v1.4s, v2.4s: not FCMLA, bit 14 is clear


def test_census_counts_the_v83_classes_by_section(tmp_path: Path) -> None:
    directory = write_cache(
        tmp_path / "cache",
        [
            ("/usr/lib/libSystem.B.dylib", [FJCVTZS, LDAPUR, FMOV_D0_D1], [STLUR]),
            ("/usr/lib/libcrypto.dylib", [SHA512H, LDAPURB, FCMLA, FJCVTZS], [SQRDMLAH]),
        ],
    )
    report = census_cache(directory)
    assert report.sections == 2
    assert report.total(Category.V83_FJCVTZS) == 2
    assert report.total(Category.V83_LDAPUR) == 2
    assert report.total(Category.V83_STLUR) == 0  # __const is not code
    assert report.total(Category.V83_CRYPTO) == 1
    assert report.total(Category.V83_FCMLA) == 1
    assert report.top_images(Category.V83_FJCVTZS) == [
        ("/usr/lib/libSystem.B.dylib", 1),
        ("/usr/lib/libcrypto.dylib", 1),
    ]


def test_census_cli_prints_the_totals(cache: Path, capsys: pytest.CaptureFixture[str]) -> None:
    assert cli_main([str(cache), "--census"]) == 0
    out = capsys.readouterr().out
    assert "3 sections" in out
    assert "v83_fjcvtzs: 0" in out
