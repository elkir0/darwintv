"""Emit a prelinked kernel image: the closure's code in the kernel's coalesced segments.

The output is a *copy* of the native kernel with five empty segments filled and one payload
appended, following the old-format ``emit()`` of the reference kit:

* every coalesced segment gets its ``vmaddr``/``vmsize``/``fileoff``/``filesize``, its one section
  and the protections XNU maps it with (``osfmk/arm64/arm_vm_init.c:1370-1447``);
* every module's Mach-O header sits at its new address inside ``__PRELINK_TEXT`` with rebased
  segment and section ``vmaddr``s -- that is what ``osfmk/kern/kalloc.c`` walks through the
  ``__PRELINK_TEXT,__macho_list`` index this module also writes;
* every chained pointer of the collection whose site is in the closure is rewritten to a *plain*
  64-bit address: ``target + delta`` inside the closure, or the address of the same symbol in the
  native kernel for a target in ``com.apple.kernel``.  A fileset stores pointers as chain words; a
  prelinked kernel stores addresses that XNU slides at boot, so the encoding has to go, and the
  sites are listed in ``_PrelinkLinkKASLROffsets``;
* ``__PRELINK_INFO`` is rebuilt with one entry per module -- ``_PrelinkExecutableLoadAddr``,
  ``_PrelinkExecutableSize``, ``_PrelinkKmodInfo``, the kmod's own ``address`` field rebased -- and
  the kernel-interface entries of the closure copied verbatim.

Only a rigid move keeps the kexts linkable, so ``delta`` is a single number; see
:mod:`tools.prelink.layout`.
"""

from __future__ import annotations

import hashlib
import struct
from bisect import bisect_right
from collections import Counter
from collections.abc import Iterable, Mapping
from dataclasses import dataclass, field
from typing import Any

from tools.prelink.closure import Closure
from tools.prelink.errors import EmissionError, MachOError, SymbolError
from tools.prelink.layout import (
    ALIGNMENT,
    PRELINK_INFO,
    PRELINK_TEXT,
    SEGMENT_TARGETS,
    Placement,
)
from tools.prelink.macho import (
    LC_FILESET_ENTRY,
    LC_SEGMENT_64,
    MASK_64,
    MH_EXECUTE,
    MH_FILESET,
    Fixup,
    MachO,
    SymbolTable,
    align_up,
)
from tools.prelink.metadata import (
    KCID_SIZE,
    PRELINK_DICTIONARY_KEY,
    PRELINK_EXECUTABLE_LOAD_KEY,
    PRELINK_EXECUTABLE_SIZE_KEY,
    PRELINK_EXECUTABLE_SOURCE_KEY,
    PRELINK_KASLR_OFFSETS_KEY,
    PRELINK_KCID_KEY,
    PRELINK_KMOD_INFO_KEY,
    kaslr_offsets,
    write_prelink_info,
)

SPARSE_INDEX_SECTION = "__macho_list"
SPARSE_PRELINK_ABI_SYMBOL = "_kalloc_sparse_prelink_index_version"
SPARSE_PRELINK_ABI_VERSION = 1
KERNEL_ENTRY_IDENTIFIER = "com.apple.kernel"
# osfmk/mach/kmod.h with `#pragma pack(push, 4)`: `address` follows `reference_list`.
KMOD_INFO_ADDRESS_OFFSET = 156
KMOD_INFO_MINIMUM_SIZE = 196
CLOSURE = "closure"
KERNEL = "kernel"
UNRESOLVED = "unresolved"


@dataclass(frozen=True, slots=True)
class Emission:
    """An emitted image and the report that describes how it was built."""

    image: bytes
    report: dict[str, Any]


@dataclass(frozen=True, slots=True)
class _Binding:
    """What one pointer site became."""

    kind: str
    target: int
    name: str | None = None
    reason: str | None = None
    names: tuple[str, ...] = ()


@dataclass(frozen=True, slots=True)
class _SegmentPatch:
    """The numbers a filled coalesced segment declares."""

    address: int
    size: int
    file_offset: int
    max_protection: int
    initial_protection: int
    sections: int


@dataclass
class _Bookkeeping:
    """Counters the report needs, filled while the sites are rewritten."""

    sites: Counter[str] = field(
        default_factory=lambda: Counter({CLOSURE: 0, KERNEL: 0, UNRESOLVED: 0})
    )
    families: Counter[str] = field(default_factory=Counter)
    modules: Counter[str] = field(default_factory=Counter)
    kernel_names: Counter[str] = field(default_factory=Counter)
    unresolved: list[dict[str, Any]] = field(default_factory=list)
    offsets: list[int] = field(default_factory=list)


def emit(
    kernel: MachO,
    collection: MachO,
    closure: Closure,
    placement: Placement,
    *,
    allow_missing: bool = False,
    input_names: Mapping[str, str] | None = None,
) -> Emission:
    """Build the prelinked image and its report.

    ``allow_missing`` keeps going when a pointer target names no export of the native kernel; the
    site keeps the address it named in the collection and the report lists it under ``unresolved``.
    A site that falls inside a kernel symbol is refused either way: the tool will not guess a name.
    """
    check_native_kernel(kernel)
    kernel_symbols = SymbolTable(kernel)
    kernel_image = _collection_kernel_image(collection)
    collection_symbols = SymbolTable(kernel_image)
    owners = _Owners(closure)
    kernel_spans = _SpanIndex(
        (segment.address, segment.end) for segment in kernel_image.segments if segment.mapped
    )
    families = {family.target: family for family in placement.families}
    prelink = families[PRELINK_TEXT]
    prelink_address = placement.translate(prelink.address)
    blobs = _copy_segments(collection, placement)
    book = _rewrite_sites(
        collection,
        placement,
        owners,
        kernel_spans,
        collection_symbols,
        kernel_symbols,
        blobs,
    )
    if book.unresolved and not allow_missing:
        record = book.unresolved[0]
        raise SymbolError(
            f"{len(book.unresolved)} pointer site(s) of the closure do not resolve; first: site "
            f"{record['site']} in {record['module']} targets {record['target']} -- "
            f"{record['reason']}. Rerun with --allow-missing to emit an image anyway"
        )
    _rebase_module_headers(collection, closure, placement, blobs, prelink)
    kmod = _rebase_kmod_addresses(closure, placement, blobs)
    index_address, index_size = _write_sparse_index(placement, blobs, prelink, prelink_address)
    info = _prelink_info_bytes(kernel, collection, closure, placement, book.offsets)
    protections = _protections(placement, kernel)
    output = bytearray(kernel.data)
    patches: dict[str, _SegmentPatch] = {}
    for family in sorted(placement.families, key=lambda item: placement.translate(item.address)):
        file_offset = _append(output, blobs[family.target])
        patches[family.target] = _SegmentPatch(
            address=placement.translate(family.address),
            size=family.size,
            file_offset=file_offset,
            max_protection=protections[family.target][0],
            initial_protection=protections[family.target][1],
            sections=2 if family.target == PRELINK_TEXT else 1,
        )
    highest = max(
        [patch.address + patch.size for patch in patches.values()]
        + [segment.end for segment in kernel.segments if segment.size]
    )
    patches[PRELINK_INFO] = _SegmentPatch(
        address=align_up(highest, ALIGNMENT),
        size=align_up(len(info), ALIGNMENT),
        file_offset=_append_padded(output, info, align_up(len(info), ALIGNMENT)),
        max_protection=protections[PRELINK_INFO][0],
        initial_protection=protections[PRELINK_INFO][1],
        sections=1,
    )
    _rebuild_commands(kernel, output, patches, index_address, index_size)
    image = MachO(bytes(output))
    headers = tuple(address for _identifier, address in placement.headers)
    _verify(image, patches, (index_address, index_size, headers))
    report = _report(
        kernel=kernel,
        collection=collection,
        image=image,
        closure=closure,
        placement=placement,
        book=book,
        patches=patches,
        index=(index_address, index_size),
        kmod=kmod,
        info_size=len(info),
        input_names=input_names or {},
    )
    return Emission(image=bytes(output), report=report)


def check_native_kernel(kernel: MachO) -> None:
    """Refuse a native image that is not the non-fileset kernel this tool can fill."""
    if kernel.filetype != MH_EXECUTE or kernel.command_count_of(LC_FILESET_ENTRY):
        raise EmissionError(
            f"the native kernel is Mach-O filetype {kernel.filetype}, not an MH_EXECUTE "
            f"({MH_EXECUTE}) without fileset entries: this tool fills the coalesced segments of a "
            "kernel, not of a collection"
        )
    symbols = SymbolTable(kernel)
    try:
        address = symbols.address_of(SPARSE_PRELINK_ABI_SYMBOL)
    except SymbolError as exc:
        raise EmissionError(
            f"the native kernel does not export {SPARSE_PRELINK_ABI_SYMBOL}; without the sparse "
            "prelink index XNU walks __PRELINK_TEXT in 16 KiB steps and cannot read this layout"
        ) from exc
    version = struct.unpack("<I", kernel.read(address, 4))[0]
    if version != SPARSE_PRELINK_ABI_VERSION:
        raise EmissionError(
            f"the native kernel reports {SPARSE_PRELINK_ABI_SYMBOL} = {version}, "
            f"not {SPARSE_PRELINK_ABI_VERSION}"
        )


class _SpanIndex:
    """A sorted set of address ranges, queried by containment."""

    def __init__(self, spans: Iterable[tuple[int, int]]) -> None:
        self.spans = sorted(spans)
        self._starts = [start for start, _end in self.spans]

    def contains(self, address: int) -> bool:
        index = bisect_right(self._starts, address) - 1
        return index >= 0 and address < self.spans[index][1]


class _Owners:
    """Which module, and which coalesced family, owns an address of the collection."""

    def __init__(self, closure: Closure) -> None:
        self._spans: list[tuple[int, int, str, str]] = []
        for component in closure.components:
            for segment in component.image.segments:
                if not segment.mapped:
                    continue
                if segment.name not in SEGMENT_TARGETS:
                    raise EmissionError(
                        f"{component.identifier} has a {segment.name} segment, which no coalesced "
                        "target maps"
                    )
                self._spans.append(
                    (
                        segment.address,
                        segment.end,
                        component.identifier,
                        SEGMENT_TARGETS[segment.name],
                    )
                )
        self._spans.sort()
        self._starts = [start for start, _end, _module, _target in self._spans]

    def find(self, address: int) -> tuple[str, str] | None:
        """Return ``(module, coalesced target)`` for ``address``, or ``None`` when it is outside."""
        index = bisect_right(self._starts, address) - 1
        if index < 0:
            return None
        start, end, module, target = self._spans[index]
        return None if address >= end else (module, target)


def _copy_segments(collection: MachO, placement: Placement) -> dict[str, bytearray]:
    """One zero-filled blob per coalesced segment, holding its modules' bytes at their offsets."""
    blobs = {family.target: bytearray(family.size) for family in placement.families}
    for family in placement.families:
        for placed in family.segments:
            start = placed.segment.address - family.address
            data = collection.read(placed.segment.address, placed.segment.file_size)
            blobs[family.target][start : start + len(data)] = data
    return blobs


def _rewrite_sites(
    collection: MachO,
    placement: Placement,
    owners: _Owners,
    kernel_spans: _SpanIndex,
    collection_symbols: SymbolTable,
    kernel_symbols: SymbolTable,
    blobs: dict[str, bytearray],
) -> _Bookkeeping:
    """Rewrite every chained pointer site of the closure into a plain 64-bit address."""
    families = {family.target: family for family in placement.families}
    prelink_address = placement.translate(families[PRELINK_TEXT].address)
    book = _Bookkeeping()
    for fixup in collection.iter_fixups():
        found = owners.find(fixup.site)
        if found is None:
            continue
        module, target = found
        binding = _bind(
            fixup,
            module=module,
            owners=owners,
            placement=placement,
            kernel_spans=kernel_spans,
            collection_symbols=collection_symbols,
            kernel_symbols=kernel_symbols,
        )
        if binding.kind == UNRESOLVED:
            book.unresolved.append(_unresolved(fixup, module, binding))
        book.sites[binding.kind] += 1
        book.families[target] += 1
        book.modules[module] += 1
        if binding.name is not None:
            book.kernel_names[binding.name] += 1
        start = fixup.site - families[target].address
        blobs[target][start : start + 8] = struct.pack("<Q", binding.target & MASK_64)
        book.offsets.append(placement.translate(fixup.site) - prelink_address)
    return book


def _bind(
    fixup: Fixup,
    *,
    module: str,
    owners: _Owners,
    placement: Placement,
    kernel_spans: _SpanIndex,
    collection_symbols: SymbolTable,
    kernel_symbols: SymbolTable,
) -> _Binding:
    if fixup.target is None:
        return _Binding(kind=UNRESOLVED, target=0, reason="foreign-collection")
    target = int(fixup.target)
    if owners.find(target) is not None:
        return _Binding(kind=CLOSURE, target=placement.translate(target))
    if kernel_spans.contains(target):
        names = collection_symbols.names_at(target)
        for name in names:
            try:
                return _Binding(kind=KERNEL, target=kernel_symbols.address_of(name), name=name)
            except SymbolError:
                continue
        if names:
            return _Binding(kind=UNRESOLVED, target=target, reason="kernel-symbol", names=names)
        enclosing = collection_symbols.enclosing(target)
        if enclosing is not None:
            raise SymbolError(
                f"pointer site {fixup.site:#x} in {module} targets {target:#x}, inside the kernel "
                f"symbol {enclosing.name} at {enclosing.value:#x}: the tool cannot name the middle "
                "of a symbol"
            )
        return _Binding(kind=UNRESOLVED, target=target, reason="no-symbol")
    return _Binding(kind=UNRESOLVED, target=target, reason="outside-closure")


def _rebase_module_headers(
    collection: MachO,
    closure: Closure,
    placement: Placement,
    blobs: dict[str, bytearray],
    prelink: Any,
) -> None:
    """Move every module's Mach-O header, and its segment/section addresses, by the one delta."""
    blob = blobs[prelink.target]
    new_headers = dict(placement.headers)
    for component in closure.components:
        address = new_headers[component.identifier]
        header = collection.offset_of(component.address, 32)
        start = component.address - prelink.address
        if address != placement.translate(component.address):  # pragma: no cover - invariant
            raise EmissionError(f"the placement moved {component.identifier} by a different delta")
        for segment in component.image.segments:
            if segment.address:
                offset = start + segment.command_offset - header
                struct.pack_into(
                    "<Q", blob, offset + 24, (segment.address + placement.delta) & MASK_64
                )
            for section in segment.sections:
                if section.address:
                    offset = start + section.command_offset - header
                    struct.pack_into(
                        "<Q", blob, offset + 32, (section.address + placement.delta) & MASK_64
                    )


def _rebase_kmod_addresses(
    closure: Closure,
    placement: Placement,
    blobs: dict[str, bytearray],
) -> dict[str, dict[str, str]]:
    """Point each ``kmod_info.address`` at its module's new header (``OSKext.cpp:2062``)."""
    result: dict[str, dict[str, str]] = {}
    for component in closure.components:
        address = component.kmod_info
        family = next(
            (
                candidate
                for candidate in placement.families
                if any(
                    placed.segment.address <= address < placed.end for placed in candidate.segments
                )
            ),
            None,
        )
        if family is None:
            raise EmissionError(
                f"{component.identifier} declares _PrelinkKmodInfo {address:#x}, which is outside "
                "the closure's own segments"
            )
        blob = blobs[family.target]
        start = address - family.address
        if start + KMOD_INFO_MINIMUM_SIZE > len(blob):
            raise EmissionError(
                f"{component.identifier} has a kmod_info that runs past the end of {family.target}"
            )
        stored = struct.unpack_from("<Q", blob, start + KMOD_INFO_ADDRESS_OFFSET)[0]
        if stored != component.address:
            raise EmissionError(
                f"{component.identifier} kmod_info.address is {stored:#x}, not the module's header "
                f"at {component.address:#x}; its kmod_info is not the packed arm64 layout"
            )
        new_address = placement.translate(component.address)
        struct.pack_into("<Q", blob, start + KMOD_INFO_ADDRESS_OFFSET, new_address)
        result[component.identifier] = {
            "kmod_info": _address(placement.translate(address)),
            "address": _address(new_address),
        }
    return result


def _write_sparse_index(
    placement: Placement,
    blobs: dict[str, bytearray],
    prelink: Any,
    prelink_address: int,
) -> tuple[int, int]:
    """Write the ``__macho_list`` header index at the tail of ``__PRELINK_TEXT``."""
    headers = sorted(address for _identifier, address in placement.headers)
    size = 8 * len(headers)
    address = (prelink_address + prelink.size - size) & ~7
    occupied = max(placement.translate(placed.end) for placed in prelink.segments)
    if address < occupied:
        raise EmissionError(
            f"no room for the {size}-byte sparse header index in {PRELINK_TEXT}: it would start at "
            f"{address:#x}, below the last module end {occupied:#x}"
        )
    blob = blobs[prelink.target]
    start = address - prelink_address
    struct.pack_into(f"<{len(headers)}Q", blob, start, *headers)
    return address, size


def _protections(placement: Placement, kernel: MachO) -> dict[str, tuple[int, int]]:
    """Protections of each coalesced segment: the maximum of the placeholder and its modules."""
    result: dict[str, tuple[int, int]] = {}
    for family in placement.families:
        placeholder = kernel.segment(family.target)
        max_prot = placeholder.max_protection
        init_prot = placeholder.initial_protection
        for placed in family.segments:
            max_prot = max(max_prot, placed.segment.max_protection)
            init_prot = max(init_prot, placed.segment.initial_protection)
        result[family.target] = (max_prot & 7, init_prot & 7)
    if not result.get("__PLK_TEXT_EXEC", (0, 0))[1] & 4:
        raise EmissionError(
            "__PLK_TEXT_EXEC would not be executable; the modules' __TEXT_EXEC segments declare no "
            "execute permission, which a prelinked kext needs"
        )
    result[PRELINK_INFO] = (3, 3)
    return result


def _prelink_info_bytes(
    kernel: MachO,
    collection: MachO,
    closure: Closure,
    placement: Placement,
    offsets: list[int],
) -> bytes:
    """The ``__PRELINK_INFO`` payload: one entry per module and the kernel interfaces verbatim."""
    entries: list[dict[str, Any]] = []
    for component in closure.components:
        entry = dict(component.entry)
        entry[PRELINK_EXECUTABLE_LOAD_KEY] = placement.translate(component.address)
        entry[PRELINK_EXECUTABLE_SOURCE_KEY] = placement.translate(component.address)
        entry[PRELINK_EXECUTABLE_SIZE_KEY] = component.size
        entry[PRELINK_KMOD_INFO_KEY] = placement.translate(component.kmod_info)
        entries.append(entry)
    entries.extend(dict(entry) for entry in closure.interfaces)
    info = {
        PRELINK_DICTIONARY_KEY: entries,
        PRELINK_KASLR_OFFSETS_KEY: kaslr_offsets(offsets),
        PRELINK_KCID_KEY: hashlib.sha256(kernel.data + collection.data).digest()[:KCID_SIZE],
    }
    return write_prelink_info(info)


def _append(output: bytearray, blob: bytes | bytearray) -> int:
    """Append ``blob`` on a 16 KiB file boundary and return its file offset."""
    return _append_padded(output, blob, len(blob))


def _append_padded(output: bytearray, blob: bytes | bytearray, size: int) -> int:
    """Append ``blob`` on a 16 KiB boundary, zero-filled to ``size``, and return its offset.

    A segment declares ``filesize`` = its ``vmsize``; a file that stops at the last byte of the
    payload declares a segment that runs past its end, and every reader of the image says so -- the
    payload packer of this repository stops on ``segment __PRELINK_INFO extends past the file``.
    """
    if size < len(blob):
        raise EmissionError(f"a segment of {size:#x} bytes cannot hold its {len(blob):#x} bytes")
    file_offset = align_up(len(output), ALIGNMENT)
    output.extend(bytes(file_offset - len(output)))
    output.extend(blob)
    output.extend(bytes(size - len(blob)))
    return file_offset


def _rebuild_commands(
    kernel: MachO,
    output: bytearray,
    patches: Mapping[str, _SegmentPatch],
    index_address: int,
    index_size: int,
) -> None:
    """Rewrite the load commands with the filled segments and the sparse index section."""
    index_file_offset = _file_offset_of(patches, index_address)
    commands: list[bytes] = []
    for kind, offset, length in kernel.commands:
        blob = bytearray(output[offset : offset + length])
        if kind == LC_SEGMENT_64:
            name = blob[8:24].split(b"\0", 1)[0].decode()
            patch = patches.get(name)
            if patch is not None:
                struct.pack_into(
                    "<4Q", blob, 24, patch.address, patch.size, patch.file_offset, patch.size
                )
                struct.pack_into("<2I", blob, 56, patch.max_protection, patch.initial_protection)
                struct.pack_into(
                    "<QQI", blob, 72 + 32, patch.address, patch.size, patch.file_offset
                )
                if name == PRELINK_TEXT:
                    struct.pack_into("<I", blob, 64, patch.sections)
                    struct.pack_into("<I", blob, 4, length + 80)
                    blob.extend(
                        struct.pack(
                            "<16s16sQQIIIIIIII",
                            SPARSE_INDEX_SECTION.encode(),
                            PRELINK_TEXT.encode(),
                            index_address,
                            index_size,
                            index_file_offset,
                            3,
                            0,
                            0,
                            0,
                            0,
                            0,
                            0,
                        )
                    )
        commands.append(bytes(blob))
    rebuilt = b"".join(commands)
    first_payload = min(
        section.file_offset
        for segment in kernel.segments
        for section in segment.sections
        if section.size and section.file_offset
    )
    if 32 + len(rebuilt) > first_payload:
        raise EmissionError(
            f"the native Mach-O header has no room for the {len(rebuilt):#x} bytes of load "
            f"commands the sparse index section needs: its first payload starts at "
            f"{first_payload:#x}"
        )
    struct.pack_into("<I", output, 16, len(commands))
    struct.pack_into("<I", output, 20, len(rebuilt))
    output[32 : 32 + len(rebuilt)] = rebuilt


def _file_offset_of(patches: Mapping[str, _SegmentPatch], address: int) -> int:
    for patch in patches.values():
        if patch.address <= address < patch.address + patch.size:
            return patch.file_offset + address - patch.address
    raise EmissionError(f"the sparse index at {address:#x} is outside every filled segment")


def _verify(
    image: MachO,
    patches: Mapping[str, _SegmentPatch],
    index: tuple[int, int, tuple[int, ...]],
) -> None:
    """Read the emitted image back and check the segments and index it now declares."""
    index_address, index_size, headers = index
    if image.filetype != MH_EXECUTE:
        raise EmissionError(
            f"the emitted image is Mach-O filetype {image.filetype}, not MH_EXECUTE"
        )
    for name, patch in patches.items():
        segment = image.segment(name)
        if (segment.address, segment.size, segment.file_offset, segment.file_size) != (
            patch.address,
            patch.size,
            patch.file_offset,
            patch.size,
        ):
            raise EmissionError(f"the emitted {name} segment does not declare what was written")
    sections = [
        section
        for section in image.segment(PRELINK_TEXT).sections
        if section.name == SPARSE_INDEX_SECTION
    ]
    if len(sections) != 1 or sections[0].address != index_address or sections[0].size != index_size:
        raise EmissionError(
            f"the emitted {PRELINK_TEXT} has no {SPARSE_INDEX_SECTION} index of {index_size:#x} "
            f"bytes at {index_address:#x}"
        )
    for segment in image.segments:
        if segment.file_size and segment.file_offset + segment.file_size > len(image.data):
            raise EmissionError(
                f"the emitted {segment.name} declares {segment.file_size:#x} bytes at "
                f"{segment.file_offset:#x}, past the end of the {len(image.data):#x}-byte file"
            )
    written = struct.unpack(f"<{len(headers)}Q", image.read(index_address, index_size))
    if tuple(written) != headers:
        raise EmissionError(
            f"the emitted {SPARSE_INDEX_SECTION} index does not hold the {len(headers)} module "
            "headers"
        )


def _collection_kernel_image(collection: MachO) -> MachO:
    """The ``com.apple.kernel`` entry, whose symbol table names every kernel address."""
    if collection.filetype != MH_FILESET:
        raise EmissionError(
            f"the collection is Mach-O filetype {collection.filetype}, not an MH_FILESET "
            f"({MH_FILESET})"
        )
    found = [entry for entry in collection.entries if entry.identifier == KERNEL_ENTRY_IDENTIFIER]
    if len(found) != 1:
        raise EmissionError(
            f"the collection holds {len(found)} {KERNEL_ENTRY_IDENTIFIER} entries, not one"
        )
    try:
        return MachO(collection.data, found[0].file_offset)
    except MachOError as exc:
        raise EmissionError(
            f"{KERNEL_ENTRY_IDENTIFIER} has no readable Mach-O header: {exc}"
        ) from exc


def _unresolved(fixup: Fixup, module: str, binding: _Binding) -> dict[str, Any]:
    return {
        "site": _address(fixup.site),
        "module": module,
        "target": _address(fixup.target),
        "reason": _reason(binding),
        "names": list(binding.names),
    }


def _reason(binding: _Binding) -> str:
    return {
        "foreign-collection": "the pointer names another kernel collection of this boot",
        "kernel-symbol": "no name of the kernel target is defined by the native kernel",
        "no-symbol": "no kernel symbol starts at the target",
        "outside-closure": "the target is neither in the closure nor in the kernel",
    }.get(binding.reason or "", binding.reason or "unresolved")


def _address(value: int | None) -> str:
    return "unresolved" if value is None else f"0x{value:x}"


def _report(
    *,
    kernel: MachO,
    collection: MachO,
    image: MachO,
    closure: Closure,
    placement: Placement,
    book: _Bookkeeping,
    patches: Mapping[str, _SegmentPatch],
    index: tuple[int, int],
    kmod: Mapping[str, Mapping[str, str]],
    info_size: int,
    input_names: Mapping[str, str],
) -> dict[str, Any]:
    unresolved_names = sorted({name for record in book.unresolved for name in record["names"]})
    misaligned = placement.misaligned_modules()
    warnings: list[str] = []
    if misaligned:
        warnings.append(
            "the collection did not 16 KiB align "
            + ", ".join(f"{identifier} ({address:#x})" for identifier, address in misaligned)
            + "; one delta cannot change a module's own alignment, and the emitted __macho_list "
            "index is what makes it legal (osfmk/kern/kalloc.c)"
        )
    sizes = {target: patch.size for target, patch in patches.items()}
    if bool(sizes.get("__PLK_DATA_CONST")) != bool(sizes.get("__PLK_TEXT_EXEC")):
        warnings.append(
            "only one of __PLK_DATA_CONST and __PLK_TEXT_EXEC holds bytes; arm_vm_init.c:2072 "
            "asserts that both are empty or both are present"
        )
    return {
        "tool": "tools.prelink",
        "abi": {"sparse_prelink_index": SPARSE_PRELINK_ABI_VERSION},
        "inputs": {
            "kernel": {
                "name": input_names.get("kernel", ""),
                "bytes": len(kernel.data),
                "sha256": hashlib.sha256(kernel.data).hexdigest(),
            },
            "collection": {
                "name": input_names.get("collection", ""),
                "bytes": len(collection.data),
                "sha256": hashlib.sha256(collection.data).hexdigest(),
                "kernel_entry": KERNEL_ENTRY_IDENTIFIER,
                "entries": len(collection.entries),
            },
        },
        "closure": {
            "roots": list(closure.roots),
            "components": list(closure.identifiers),
            "kernel_interfaces": list(closure.interface_identifiers),
        },
        "placement": {
            "delta": _address(placement.delta & MASK_64),
            "anchor": _address(placement.anchor),
            "anchor_reason": placement.reason,
            "rigid_move": True,
            "families": [
                {
                    "target": family.target,
                    "sources": list(family.sources),
                    "collection_base": _address(family.address),
                    "image_base": _address(placement.translate(family.address)),
                    "size": family.size,
                    "modules": [placed.module for placed in family.segments],
                }
                for family in placement.families
            ],
            "segments": {
                name: {
                    "address": _address(patch.address),
                    "size": patch.size,
                    "file_offset": patch.file_offset,
                    "max_protection": patch.max_protection,
                    "initial_protection": patch.initial_protection,
                }
                for name, patch in sorted(patches.items())
            },
            "modules": {
                component.identifier: {
                    "collection_address": _address(component.address),
                    "image_address": _address(placement.translate(component.address)),
                    "aligned_16k": not placement.translate(component.address) % ALIGNMENT,
                }
                for component in closure.components
            },
            "misaligned_modules": [
                {"module": identifier, "address": _address(address)}
                for identifier, address in misaligned
            ],
        },
        "extents": [
            {
                "module": component.identifier,
                "segment": segment.name,
                "collection_address": _address(segment.address),
                "image_address": _address(placement.translate(segment.address)),
                "size": segment.size,
            }
            for component in closure.components
            for segment in component.image.segments
            if segment.mapped
        ],
        "sites": {
            "total": sum(book.sites.values()),
            "by_class": dict(sorted(book.sites.items())),
            "by_family": dict(sorted(book.families.items())),
            "by_module": dict(sorted(book.modules.items())),
            "kernel_symbol_names": len(book.kernel_names),
            "kaslr_offsets": len(book.offsets),
        },
        "unresolved": {
            "count": len(book.unresolved),
            "names": unresolved_names,
            "sites": book.unresolved,
        },
        "kmod": dict(kmod),
        "sparse_index": {
            "address": _address(index[0]),
            "size": index[1],
            "headers": [_address(address) for _identifier, address in placement.headers],
        },
        "output": {
            "bytes": len(image.data),
            "sha256": hashlib.sha256(image.data).hexdigest(),
            "info_bytes": info_size,
            "segments": {
                segment.name: {
                    "address": _address(segment.address),
                    "size": segment.size,
                    "file_offset": segment.file_offset,
                }
                for segment in image.segments
                if segment.name in patches
            },
        },
        "warnings": warnings,
    }


__all__ = ["Emission", "check_native_kernel", "emit"]
