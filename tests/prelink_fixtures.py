"""Synthetic Mach-O images for the ``tools.prelink`` tests.

Every byte here is built by this module: no extract of Apple's IPSW, kernelcache or kext ever enters
the repository.  The fixtures model the two shapes the tool reads:

* a non-fileset kernel -- :func:`nat_kernel` -- with a symbol table, a sparse-prelink ABI marker and
  the five empty coalesced placeholders;
* a kernel collection -- :func:`collection` -- whose root is an ``MH_FILESET`` holding a
  ``com.apple.kernel`` entry with the kernel's symbols, two kext modules linked at collection
  addresses, a ``__PRELINK_INFO`` property list and one ``LC_DYLD_CHAINED_FIXUPS`` table that names
  every pointer site of the whole collection, as a real one does.

The primitives (:func:`mach_header`, :func:`segment_command`, :func:`chained_pointer`) are exported
too, so a test can rewrite one field without rebuilding a whole image.
"""

from __future__ import annotations

import struct
from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass, replace
from typing import Any

from tools.prelink.metadata import write_prelink_info

MH_MAGIC_64 = 0xFEEDFACF
CPU_TYPE_ARM64 = 0x0100000C
MH_EXECUTE = 2
MH_KEXT_BUNDLE = 11
MH_FILESET = 12
LC_SEGMENT_64 = 0x19
LC_SYMTAB = 0x2
LC_DYLD_CHAINED_FIXUPS = 0x80000034
LC_FILESET_ENTRY = 0x80000035
N_SECT = 0x0E

NATIVE_BASE = 0xFFFFFFF007004000
NATIVE_PRELINK_TEXT = 0xFFFFFFF004004000
COLLECTION_BASE = 0xFFFFFE0007004000
MARKER_SYMBOL = "_kalloc_sparse_prelink_index_version"
PAGE = 0x4000
SLACK = 0x100

# The regions are two 16 KiB pages apart so that rounding a family up to 16 KiB, or growing
# __PRELINK_TEXT for the sparse index, can never make two families overlap in the fixture.
ROOT_SEGMENTS = {
    "__TEXT": 0x00000,
    "__PRELINK_TEXT": 0x08000,
    "__DATA_CONST": 0x10000,
    "__TEXT_EXEC": 0x20000,
    "__DATA": 0x30000,
    "__PRELINK_INFO": 0x40000,
    "__LINKEDIT": 0x50000,
}
ROOT_SIZE = 0x54000
KERNEL_CODE = COLLECTION_BASE + ROOT_SEGMENTS["__TEXT_EXEC"]
KERNEL_DATA = COLLECTION_BASE + ROOT_SEGMENTS["__DATA"]
KERNEL_SYMBOLS = (("_kernel_alpha", KERNEL_CODE + 0x08, 2), ("_kernel_beta", KERNEL_CODE + 0x40, 2))
# Past the root's own load commands, inside the root's __TEXT payload.
KERNEL_HEADER_OFFSET = 0x1000

MODULE_LAYOUT = {
    "com.example.alpha": {
        "__TEXT": 0x8100,
        "__TEXT_EXEC": 0x21000,
        "__DATA_CONST": 0x10100,
        "__DATA": 0x31000,
    },
    "com.example.beta": {
        "__TEXT": 0x9000,
        "__TEXT_EXEC": 0x22000,
        "__DATA_CONST": 0x10600,
        "__DATA": 0x32000,
    },
}
MODULE_SIZE = {"__TEXT": 0x800, "__TEXT_EXEC": 0x800, "__DATA_CONST": 0x400, "__DATA": 0x400}
MODULE_SECTION = {
    "__TEXT": "__const",
    "__TEXT_EXEC": "__text",
    "__DATA_CONST": "__const",
    "__DATA": "__data",
}
MODULE_PROTECTION = {
    "__TEXT": (1, 1),
    "__TEXT_EXEC": (5, 5),
    "__DATA_CONST": (1, 1),
    "__DATA": (3, 3),
}
KMOD_INFO_SIZE = 200
KMOD_ADDRESS_OFFSET = 156


def align(value: int, alignment: int = 8) -> int:
    """Round ``value`` up to ``alignment``."""
    return (value + alignment - 1) & ~(alignment - 1)


def mach_header(filetype: int, ncmds: int, sizeofcmds: int, *, subtype: int = 0) -> bytes:
    """A 64-bit little-endian ARM64 ``mach_header_64``."""
    return struct.pack(
        "<8I", MH_MAGIC_64, CPU_TYPE_ARM64, subtype, filetype, ncmds, sizeofcmds, 0, 0
    )


def section_record(
    name: str,
    segment: str,
    address: int,
    size: int,
    offset: int = 0,
    *,
    alignment: int = 0,
    flags: int = 0,
) -> bytes:
    """One 80-byte ``section_64``."""
    return struct.pack(
        "<16s16sQQIIIIIIII",
        name.encode(),
        segment.encode(),
        address,
        size,
        offset,
        alignment,
        0,
        0,
        flags,
        0,
        0,
        0,
    )


def segment_command(
    name: str,
    address: int,
    size: int,
    file_offset: int,
    file_size: int,
    *,
    max_protection: int = 1,
    initial_protection: int = 1,
    sections: Sequence[bytes] = (),
) -> bytes:
    """One ``segment_command_64`` followed by its sections."""
    header = struct.pack(
        "<II16s4Q4I",
        LC_SEGMENT_64,
        72 + 80 * len(sections),
        name.encode(),
        address,
        size,
        file_offset,
        file_size,
        max_protection,
        initial_protection,
        len(sections),
        0,
    )
    return header + b"".join(sections)


def symtab_command(symoff: int, count: int, stroff: int, strsize: int) -> bytes:
    """One ``symtab_command``."""
    return struct.pack("<II4I", LC_SYMTAB, 24, symoff, count, stroff, strsize)


def fileset_entry(identifier: str, address: int, file_offset: int) -> bytes:
    """One ``LC_FILESET_ENTRY`` naming ``identifier``."""
    name = identifier.encode() + b"\0"
    length = align(32 + len(name), 8)
    blob = bytearray(length)
    struct.pack_into("<IIQQII", blob, 0, LC_FILESET_ENTRY, length, address, file_offset, 32, 0)
    blob[32 : 32 + len(name)] = name
    return bytes(blob)


def symbol_table(symbols: Iterable[tuple[str, int, int, bool]]) -> tuple[bytes, bytes]:
    """``(nlist_64 array, string table)`` from ``(name, value, section, external)`` tuples."""
    strings = bytearray(b"\0")
    entries = bytearray()
    for name, value, section, external in symbols:
        index = len(strings)
        strings += name.encode() + b"\0"
        entries += struct.pack(
            "<IBBHQ", index, N_SECT | (0x01 if external else 0), section, 0, value
        )
    return bytes(entries), bytes(strings)


def chained_pointer(target: int, base: int, *, next_words: int = 0) -> int:
    """Encode one ``DYLD_CHAINED_PTR_64_KERNEL_CACHE`` (format 8) rebase word."""
    offset = target - base
    if not 0 <= offset < 1 << 30:
        raise ValueError(f"target {target:#x} is not within 1 GiB of the collection base {base:#x}")
    return (next_words & 0xFFF) << 51 | offset


def chained_starts(
    segments: Sequence[tuple[int, int, Mapping[int, int]]],
    *,
    pointer_format: int = 8,
    page_size: int = PAGE,
) -> bytes:
    """A ``LC_DYLD_CHAINED_FIXUPS`` payload from ``(segment_offset, max_valid, {page: start})``."""
    live = [entry for entry in segments if entry[2]]
    count = len(live)
    starts_table = 7 * 4
    entries = bytearray()
    offsets: list[int] = []
    for segment_offset, max_valid, pages in live:
        # dyld_chained_starts_in_image offsets are relative to the starts table itself.
        offsets.append(4 + 4 * count + len(entries))
        last_page = max(pages)
        entries += struct.pack(
            "<IHHQIH",
            22 + 2 * (last_page + 1),
            page_size,
            pointer_format,
            segment_offset,
            max_valid,
            last_page + 1,
        )
        for page in range(last_page + 1):
            entries += struct.pack("<H", pages.get(page, 0xFFFF))
    tail = starts_table + 4 + 4 * count + len(entries)
    header = struct.pack("<7I", 0, starts_table, tail, tail, 0, 1, 0)
    table = struct.pack("<I", count) + b"".join(struct.pack("<I", offset) for offset in offsets)
    return header + table + bytes(entries)


@dataclass(frozen=True)
class Site:
    """One pointer site of the collection: a module segment offset that names ``target``."""

    module: str
    segment: str
    offset: int
    target: int


@dataclass(frozen=True)
class Scene:
    """A built fixture: the kernel, the collection and the addresses a test wants to name."""

    kernel: bytes
    collection: bytes
    addresses: dict[str, Any]

    def with_collection(self, collection: bytes) -> Scene:
        return replace(self, collection=collection)


class Container:
    """A collection file under construction: write bytes at collection addresses."""

    def __init__(self, size: int = ROOT_SIZE) -> None:
        self.data = bytearray(size)
        self.regions = {
            name: (COLLECTION_BASE + offset, offset) for name, offset in ROOT_SEGMENTS.items()
        }

    def offset(self, address: int) -> int:
        """File offset of the collection address ``address``."""
        for base, offset in self.regions.values():
            if base <= address < base + PAGE:
                return offset + address - base
        raise ValueError(f"{address:#x} is outside the fixture's collection regions")

    def set(self, address: int, blob: bytes) -> None:
        """Write ``blob`` at the collection address ``address``."""
        start = self.offset(address)
        if start + len(blob) > len(self.data):
            raise ValueError(f"{address:#x} runs past the fixture file")
        self.data[start : start + len(blob)] = blob

    def set_word(self, address: int, value: int) -> None:
        self.set(address, struct.pack("<Q", value))


def nat_kernel(*, marker: int = 1, slack: int = SLACK) -> bytes:
    """A non-fileset kernel with five empty placeholders, a symbol table and the ABI marker."""
    plan = (
        ("__TEXT", NATIVE_BASE, 0x4000, 1, 1),
        ("__DATA_CONST", NATIVE_BASE + 0x4000, 0x4000, 1, 1),
        ("__TEXT_EXEC", NATIVE_BASE + 0x8000, 0x4000, 5, 5),
        ("__DATA", NATIVE_BASE + 0xC000, 0x4000, 3, 3),
    )
    payloads = {
        "__TEXT": bytes(0x4000),
        "__DATA_CONST": struct.pack("<I", marker) + bytes(0x4000 - 4),
        "__TEXT_EXEC": bytes(0x4000),
        "__DATA": bytes(0x4000),
    }
    symbols = (
        (MARKER_SYMBOL, NATIVE_BASE + 0x4000, 2, True),
        ("_kernel_alpha", NATIVE_BASE + 0x8000 + 0x10, 3, True),
        ("_kernel_beta", NATIVE_BASE + 0x8000 + 0x40, 3, True),
        ("_kernel_gamma", NATIVE_BASE + 0xC000, 4, True),
    )
    empties = (
        ("__PRELINK_TEXT", NATIVE_PRELINK_TEXT, "__text"),
        ("__PLK_TEXT_EXEC", NATIVE_BASE + 0x10000, "__text"),
        ("__PLK_DATA_CONST", NATIVE_BASE + 0x10000, "__data"),
        ("__PRELINK_DATA", NATIVE_BASE + 0x10000, "__data"),
        ("__PRELINK_INFO", NATIVE_BASE + 0x10000, "__info"),
    )
    return _standalone(MH_EXECUTE, plan, payloads, symbols, empties, slack=slack)


def _standalone(
    filetype: int,
    plan: Sequence[tuple[str, int, int, int, int]],
    payloads: Mapping[str, bytes],
    symbols: Sequence[tuple[str, int, int, bool]],
    empties: Sequence[tuple[str, int, str]],
    *,
    slack: int = SLACK,
) -> bytes:
    """Build a self-contained image whose payloads follow its load commands."""
    section_names = {
        "__TEXT": "__const",
        "__DATA_CONST": "__const",
        "__TEXT_EXEC": "__text",
        "__DATA": "__data",
    }
    commands_size = sum(72 + 80 for _entry in plan) + sum(72 + 80 for _entry in empties) + 24
    cursor = align(32 + commands_size + slack, 8)
    offsets: dict[str, int] = {}
    for name, _address, _size, _max, _init in plan:
        offsets[name] = cursor
        cursor += len(payloads[name])
    nlist, strings = symbol_table(symbols)
    symtab_offset = cursor
    commands = bytearray()
    for name, address, size, max_prot, init_prot in plan:
        commands += segment_command(
            name,
            address,
            size,
            offsets[name],
            len(payloads[name]),
            max_protection=max_prot,
            initial_protection=init_prot,
            sections=[section_record(section_names[name], name, address, size, offsets[name])],
        )
    for name, address, section_name in empties:
        commands += segment_command(
            name,
            address,
            0,
            0,
            0,
            max_protection=3,
            initial_protection=3,
            sections=[section_record(section_name, name, address, 0)],
        )
    commands += symtab_command(
        symtab_offset, len(symbols), symtab_offset + len(nlist), len(strings)
    )
    image = bytearray(mach_header(filetype, len(plan) + len(empties) + 1, len(commands)))
    image += commands
    image += bytes(align(32 + len(commands) + slack, 8) - len(image))
    for name, _address, _size, _max, _init in plan:
        image += payloads[name]
    image += nlist + strings
    return bytes(image)


def collection(
    *,
    sites: Sequence[Site] = (),
    pointer_format: int = 8,
    module_bases: Mapping[str, int] | None = None,
    kernel_symbols: Sequence[tuple[str, int, int]] = KERNEL_SYMBOLS,
    info_entries: Sequence[Mapping[str, Any]] | None = None,
    modules: Sequence[str] = ("com.example.alpha", "com.example.beta"),
) -> tuple[bytes, dict[str, Any]]:
    """Build an ``MH_FILESET`` collection and the addresses a test wants to name."""
    container = Container()
    bases = {
        identifier: COLLECTION_BASE + MODULE_LAYOUT[identifier]["__TEXT"] for identifier in modules
    }
    bases.update(module_bases or {})
    addresses: dict[str, Any] = {"bases": dict(bases), "kmod": {}, "sites": []}
    entries: list[tuple[str, int, int]] = []

    kernel_commands = bytearray()
    for name, address, size, file_offset, max_prot, init_prot, section in (
        # Every segment of the kernel entry carries one section, so a symbol's n_sect ordinal is
        # __TEXT = 1, __TEXT_EXEC = 2, __DATA = 3, as in the symbols above.
        ("__TEXT", COLLECTION_BASE, 0x4000, KERNEL_HEADER_OFFSET, 1, 1, "__const"),
        ("__TEXT_EXEC", KERNEL_CODE, 0x800, container.offset(KERNEL_CODE), 5, 5, "__text"),
        ("__DATA", KERNEL_DATA, 0x800, container.offset(KERNEL_DATA), 3, 3, "__data"),
        (
            "__LINKEDIT",
            COLLECTION_BASE + ROOT_SEGMENTS["__LINKEDIT"],
            0x4000,
            ROOT_SEGMENTS["__LINKEDIT"],
            1,
            1,
            None,
        ),
    ):
        sections = (
            () if section is None else (section_record(section, name, address, size, file_offset),)
        )
        kernel_commands += segment_command(
            name,
            address,
            size,
            file_offset,
            0x4000 - KERNEL_HEADER_OFFSET if name == "__TEXT" else size,
            max_protection=max_prot,
            initial_protection=init_prot,
            sections=sections,
        )
    nlist, strings = symbol_table(
        [(name, value, section, True) for name, value, section in kernel_symbols]
    )
    symtab_offset = ROOT_SEGMENTS["__LINKEDIT"] + 0x100
    kernel_commands += symtab_command(
        symtab_offset, len(kernel_symbols), symtab_offset + len(nlist), len(strings)
    )
    container.data[symtab_offset : symtab_offset + len(nlist)] = nlist
    container.data[symtab_offset + len(nlist) : symtab_offset + len(nlist) + len(strings)] = strings
    container.set(
        COLLECTION_BASE + KERNEL_HEADER_OFFSET,
        mach_header(MH_EXECUTE, 5, len(kernel_commands)) + kernel_commands,
    )
    entries.append(("com.apple.kernel", COLLECTION_BASE, KERNEL_HEADER_OFFSET))

    for identifier in modules:
        base = bases[identifier]
        layout = MODULE_LAYOUT[identifier]
        commands = bytearray()
        for name in ("__TEXT", "__TEXT_EXEC", "__DATA_CONST", "__DATA"):
            address = base + layout[name] - layout["__TEXT"]
            size = MODULE_SIZE[name]
            max_prot, init_prot = MODULE_PROTECTION[name]
            commands += segment_command(
                name,
                address,
                size,
                layout[name],
                size,
                max_protection=max_prot,
                initial_protection=init_prot,
                sections=[section_record(MODULE_SECTION[name], name, address, size, layout[name])],
            )
        commands += segment_command("__LINKEDIT", base + 0x10000, 0, ROOT_SEGMENTS["__LINKEDIT"], 0)
        container.set(base, mach_header(MH_KEXT_BUNDLE, 5, len(commands)) + commands)
        kmod = base + layout["__DATA"] - layout["__TEXT"] + 0x10
        container.set(kmod, _kmod_info(identifier, base))
        addresses["kmod"][identifier] = kmod
        entries.append((identifier, base, layout["__TEXT"]))
        addresses["bases"][identifier] = base

    starts: dict[str, dict[int, int]] = {}
    for region, page, chunk in _chain_pages(sites, bases):
        for index, item in enumerate(chunk):
            following = chunk[index + 1] if index + 1 < len(chunk) else None
            step = (following[0] - item[0]) // 4 if following else 0
            container.set_word(item[0], chained_pointer(item[1], COLLECTION_BASE, next_words=step))
            addresses["sites"].append({"module": item[2], "address": item[0], "target": item[1]})
        starts.setdefault(region, {})[page] = chunk[0][0] % PAGE
    chained = chained_starts(
        [(ROOT_SEGMENTS[region], 0, dict(pages)) for region, pages in starts.items()],
        pointer_format=pointer_format,
    )
    chained_offset = ROOT_SEGMENTS["__LINKEDIT"] + 0x2000
    container.data[chained_offset : chained_offset + len(chained)] = chained

    entries_payload = (
        info_entries if info_entries is not None else default_entries(modules, addresses)
    )
    container.set(COLLECTION_BASE + ROOT_SEGMENTS["__PRELINK_INFO"], _prelink_info(entries_payload))
    root_commands = bytearray()
    for name, offset in ROOT_SEGMENTS.items():
        address = COLLECTION_BASE + offset
        sections = (
            ()
            if name == "__LINKEDIT"
            else (section_record(_root_section(name), name, address, PAGE, offset),)
        )
        root_commands += segment_command(
            name,
            address,
            PAGE,
            offset,
            PAGE,
            max_protection=3,
            initial_protection=3,
            sections=sections,
        )
    root_commands += struct.pack("<IIII", LC_DYLD_CHAINED_FIXUPS, 16, chained_offset, len(chained))
    for identifier, address, file_offset in entries:
        root_commands += fileset_entry(identifier, address, file_offset)
    container.set(
        COLLECTION_BASE,
        mach_header(MH_FILESET, len(ROOT_SEGMENTS) + 1 + len(entries), len(root_commands))
        + root_commands,
    )
    addresses["kernel"] = {name: value for name, value, _section in kernel_symbols}
    addresses["collection_base"] = COLLECTION_BASE
    addresses["regions"] = {
        name: COLLECTION_BASE + offset for name, offset in ROOT_SEGMENTS.items()
    }
    return bytes(container.data), addresses


def _chain_pages(
    sites: Sequence[Site], bases: Mapping[str, int]
) -> Iterable[tuple[str, int, list[tuple[int, int, str]]]]:
    """Group sites by the root region and page that back them, lowest address first."""
    grouped: dict[tuple[str, int], list[tuple[int, int, str]]] = {}
    for site in sites:
        layout = MODULE_LAYOUT[site.module]
        address = bases[site.module] + layout[site.segment] - layout["__TEXT"] + site.offset
        region = _region_of(site.segment)
        grouped.setdefault((region, address // PAGE), []).append(
            (address, site.target, site.module)
        )
    ordered = sorted(grouped.items(), key=lambda item: (ROOT_SEGMENTS[item[0][0]], item[0][1]))
    for (region, page), chunk in ordered:
        yield region, page - (COLLECTION_BASE + ROOT_SEGMENTS[region]) // PAGE, sorted(chunk)


def _root_section(name: str) -> str:
    if name in ("__TEXT", "__PRELINK_TEXT", "__TEXT_EXEC"):
        return "__text"
    if name == "__PRELINK_INFO":
        return "__info"
    return "__data"


def _region_of(segment: str) -> str:
    return {
        "__TEXT": "__PRELINK_TEXT",
        "__TEXT_EXEC": "__TEXT_EXEC",
        "__DATA_CONST": "__DATA_CONST",
        "__DATA": "__DATA",
    }[segment]


def _kmod_info(identifier: str, address: int) -> bytes:
    blob = bytearray(KMOD_INFO_SIZE)
    struct.pack_into("<II", blob, 8, 1, 0xFFFFFFFF)
    name = identifier.replace(".", "-").encode()
    blob[16 : 16 + len(name)] = name
    blob[80] = ord("1")
    struct.pack_into("<i", blob, 144, -1)
    struct.pack_into("<Q", blob, KMOD_ADDRESS_OFFSET, address)
    return bytes(blob)


def default_entries(modules: Sequence[str], addresses: Mapping[str, Any]) -> list[dict[str, Any]]:
    """The ``__PRELINK_INFO`` entries of a fixture collection."""
    entries: list[dict[str, Any]] = []
    for identifier in modules:
        libraries = {"com.apple.kpi.libkern": "8.0.0"}
        if identifier != "com.example.alpha":
            libraries["com.example.alpha"] = "1.0.0"
        entries.append(
            {
                "CFBundleIdentifier": identifier,
                "CFBundleExecutable": identifier.rsplit(".", 1)[-1],
                "OSBundleLibraries": libraries,
                "_PrelinkExecutableLoadAddr": addresses["bases"][identifier],
                "_PrelinkExecutableSize": MODULE_SIZE["__TEXT"],
                "_PrelinkKmodInfo": addresses["kmod"][identifier],
            }
        )
    entries.append(
        {
            "CFBundleIdentifier": "com.apple.kpi.libkern",
            "OSKernelResource": True,
            "CFBundleVersion": "8.0.0",
        }
    )
    return entries


def _prelink_info(entries: Sequence[Mapping[str, Any]]) -> bytes:
    return write_prelink_info(
        {
            "_PrelinkInfoDictionary": [dict(entry) for entry in entries],
            "_PrelinkKCID": bytes(range(16)),
        }
    )


__all__ = [
    "COLLECTION_BASE",
    "Container",
    "KERNEL_CODE",
    "KERNEL_DATA",
    "KERNEL_SYMBOLS",
    "KMOD_ADDRESS_OFFSET",
    "module_address",
    "MARKER_SYMBOL",
    "MH_FILESET",
    "MODULE_LAYOUT",
    "MODULE_SIZE",
    "NATIVE_BASE",
    "NATIVE_PRELINK_TEXT",
    "PAGE",
    "ROOT_SEGMENTS",
    "Scene",
    "Site",
    "chained_pointer",
    "chained_starts",
    "collection",
    "default_entries",
    "fileset_entry",
    "mach_header",
    "nat_kernel",
    "section_record",
    "segment_command",
    "symbol_table",
    "symtab_command",
]


def module_address(module: str, segment: str, offset: int = 0) -> int:
    """Collection address of ``offset`` bytes into one module segment."""
    layout = MODULE_LAYOUT[module]
    return COLLECTION_BASE + layout[segment] + offset


def scene(
    *,
    sites: Sequence[Site] | None = None,
    pointer_format: int = 8,
    module_bases: Mapping[str, int] | None = None,
    kernel_symbols: Sequence[tuple[str, int, int]] = KERNEL_SYMBOLS,
    info_entries: Sequence[Mapping[str, Any]] | None = None,
    modules: Sequence[str] = ("com.example.alpha", "com.example.beta"),
    marker: int = 1,
    slack: int = SLACK,
) -> Scene:
    """A kernel plus a collection, with one pointer site of each interesting kind by default."""
    if sites is None:
        sites = (
            Site(
                "com.example.alpha",
                "__DATA_CONST",
                0x08,
                module_address("com.example.alpha", "__TEXT", 0x10),
            ),
            Site(
                "com.example.alpha",
                "__DATA",
                0x100,
                module_address("com.example.beta", "__TEXT_EXEC", 0x18),
            ),
            Site("com.example.beta", "__DATA_CONST", 0x08, KERNEL_CODE + 0x08),
            Site("com.example.beta", "__DATA", 0x100, KERNEL_CODE + 0x40),
        )
    collection_bytes, addresses = collection(
        sites=sites,
        pointer_format=pointer_format,
        module_bases=module_bases,
        kernel_symbols=kernel_symbols,
        info_entries=info_entries,
        modules=modules,
    )
    return Scene(
        kernel=nat_kernel(marker=marker, slack=slack),
        collection=collection_bytes,
        addresses=addresses,
    )
