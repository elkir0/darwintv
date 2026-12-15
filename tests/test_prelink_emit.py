"""Tests for :mod:`tools.prelink.emit` and the command line, end to end on synthetic images."""

from __future__ import annotations

import json
import struct
from pathlib import Path

import pytest
from prelink_fixtures import (
    KERNEL_CODE,
    MARKER_SYMBOL,
    MODULE_SIZE,
    NATIVE_BASE,
    NATIVE_PRELINK_TEXT,
    PAGE,
    Site,
    collection,
    mach_header,
    module_address,
    nat_kernel,
    scene,
)

from tools.prelink.__main__ import main
from tools.prelink.closure import resolve_closure
from tools.prelink.emit import check_native_kernel, emit
from tools.prelink.errors import EmissionError, PrelinkError, SymbolError
from tools.prelink.layout import ALIGNMENT, PRELINK_TEXT, choose_placement
from tools.prelink.macho import MH_FILESET, MachO
from tools.prelink.metadata import (
    collection_info,
    kaslr_offsets,
    prelink_entries,
    read_prelink_info,
    unpack_kaslr_offsets,
    write_prelink_info,
)

FILLED = (
    "__PRELINK_TEXT",
    "__PLK_TEXT_EXEC",
    "__PLK_DATA_CONST",
    "__PRELINK_DATA",
    "__PRELINK_INFO",
)


def _prepare(built=None):
    built = built or scene()
    kernel = MachO(built.kernel)
    collection_image = MachO(built.collection)
    closure = resolve_closure(
        prelink_entries(collection_info(collection_image)), ("com.example.beta",), collection_image
    )
    placement = choose_placement(kernel, closure)
    return built, kernel, collection_image, closure, placement


def test_the_emitted_image_fills_the_five_segments_and_reads_back() -> None:
    built, kernel, collection_image, closure, placement = _prepare()

    emission = emit(kernel, collection_image, closure, placement)
    image = MachO(emission.image)

    for name in FILLED:
        segment = image.segment(name)
        assert segment.size > 0
        assert segment.size % ALIGNMENT == 0
        assert segment.file_size == segment.size
        assert segment.file_offset % ALIGNMENT == 0
        assert segment.max_protection & segment.initial_protection == segment.initial_protection
    assert image.segment("__PLK_TEXT_EXEC").initial_protection & 4  # executable
    assert image.segment(PRELINK_TEXT).address == NATIVE_PRELINK_TEXT
    assert emission.report["output"]["segments"][PRELINK_TEXT]["size"] > 0
    assert emission.report["placement"]["anchor_reason"] == "placeholder"
    assert emission.report["closure"]["components"] == [
        "com.example.alpha",
        "com.example.beta",
    ]
    assert emission.report["closure"]["kernel_interfaces"] == ["com.apple.kpi.libkern"]
    assert len(emission.report["extents"]) == 8
    assert (
        emission.report["inputs"]["kernel"]["sha256"]
        == __import__("hashlib").sha256(built.kernel).hexdigest()
    )


def test_every_pointer_site_is_rebased_or_bound_to_the_native_kernel() -> None:
    built, kernel, collection_image, closure, placement = _prepare()

    emission = emit(kernel, collection_image, closure, placement)
    image = MachO(emission.image)

    native = {
        "_kernel_alpha": NATIVE_BASE + 0x8000 + 0x10,
        "_kernel_beta": NATIVE_BASE + 0x8000 + 0x40,
    }
    seen = {"closure": 0, "kernel": 0}
    for site in built.addresses["sites"]:
        value = struct.unpack("<Q", image.read(site["address"] + placement.delta, 8))[0]
        if placement.family_of(site["target"]) is not None:
            assert value == site["target"] + placement.delta
            seen["closure"] += 1
        else:
            name = next(
                name
                for name, address in built.addresses["kernel"].items()
                if address == site["target"]
            )
            assert value == native[name]
            seen["kernel"] += 1
    assert seen == {"closure": 2, "kernel": 2}
    assert emission.report["sites"] == {
        "total": 4,
        "by_class": {"closure": 2, "kernel": 2, "unresolved": 0},
        "by_family": {"__PLK_DATA_CONST": 2, "__PRELINK_DATA": 2},
        "by_module": {"com.example.alpha": 2, "com.example.beta": 2},
        "kernel_symbol_names": 2,
        "kaslr_offsets": 4,
    }


def test_the_prelink_info_names_every_module_and_rebases_its_kmod() -> None:
    _built, kernel, collection_image, closure, placement = _prepare()

    emission = emit(kernel, collection_image, closure, placement)
    image = MachO(emission.image)
    segment = image.segment("__PRELINK_INFO")
    info = read_prelink_info(
        emission.image[segment.file_offset : segment.file_offset + segment.size]
    )

    assert sorted(info) == ["_PrelinkInfoDictionary", "_PrelinkKCID", "_PrelinkLinkKASLROffsets"]
    assert len(info["_PrelinkKCID"]) == 16
    entries = {entry["CFBundleIdentifier"]: entry for entry in info["_PrelinkInfoDictionary"]}
    assert sorted(entries) == ["com.apple.kpi.libkern", "com.example.alpha", "com.example.beta"]
    for identifier in ("com.example.alpha", "com.example.beta"):
        entry = entries[identifier]
        assert entry["_PrelinkExecutableLoadAddr"] == placement.translate(
            next(c.address for c in closure.components if c.identifier == identifier)
        )
        assert entry["_PrelinkExecutableSize"] == MODULE_SIZE["__TEXT"]
        assert entry["_PrelinkKmodInfo"] == placement.translate(
            next(c.kmod_info for c in closure.components if c.identifier == identifier)
        )
    assert entries["com.apple.kpi.libkern"]["OSKernelResource"] is True
    assert "com.apple.kernel" not in entries  # the kernel entry is not a module to place
    # The kmod's own address field points at its module's new header.
    for identifier in ("com.example.alpha", "com.example.beta"):
        address = entries[identifier]["_PrelinkKmodInfo"]
        offset = image.offset_of(address, 200) + 156
        assert (
            struct.unpack("<Q", emission.image[offset : offset + 8])[0]
            == entries[identifier]["_PrelinkExecutableLoadAddr"]
        )


def test_the_kaslr_offset_table_lists_every_rebased_site_from_prelink_text() -> None:
    _built, kernel, collection_image, closure, placement = _prepare()

    emission = emit(kernel, collection_image, closure, placement)
    image = MachO(emission.image)
    segment = image.segment("__PRELINK_INFO")
    info = read_prelink_info(
        emission.image[segment.file_offset : segment.file_offset + segment.size]
    )
    offsets = unpack_kaslr_offsets(info["_PrelinkLinkKASLROffsets"])
    base = image.segment(PRELINK_TEXT).address

    assert len(offsets) == 4
    assert len(set(offsets)) == 4
    for offset in offsets:
        site = base + offset
        assert image.segment(PRELINK_TEXT).address <= site < 1 << 64
        assert placement.family_of(site - placement.delta) is not None


def test_the_sparse_index_holds_the_module_headers_lowest_first() -> None:
    _built, kernel, collection_image, closure, placement = _prepare()

    emission = emit(kernel, collection_image, closure, placement)
    image = MachO(emission.image)
    prelink = image.segment(PRELINK_TEXT)
    index = next(section for section in prelink.sections if section.name == "__macho_list")

    values = struct.unpack(
        f"<{index.size // 8}Q", emission.image[index.file_offset : index.file_offset + index.size]
    )
    assert list(values) == sorted(address for _identifier, address in placement.headers)
    assert index.address + index.size <= prelink.address + prelink.size
    assert emission.report["sparse_index"]["size"] == index.size


def test_a_site_in_the_middle_of_a_kernel_symbol_is_a_named_error() -> None:
    built = scene(
        sites=(Site("com.example.beta", "__DATA", 0x100, KERNEL_CODE + 0x20),),
    )
    _built, kernel, collection_image, closure, placement = _prepare(built)

    with pytest.raises(SymbolError, match="inside the kernel symbol _kernel_alpha") as refused:
        emit(kernel, collection_image, closure, placement)

    site = module_address("com.example.beta", "__DATA", 0x100)
    assert f"{site:#x}" in str(refused.value)  # the site
    assert "com.example.beta" in str(refused.value)  # the module
    assert f"{KERNEL_CODE + 0x20:#x}" in str(refused.value)  # the address


def test_an_unresolved_kernel_name_is_listed_and_kept_only_when_allowed() -> None:
    symbols = (*collection()[1]["kernel"].items(),)
    del symbols
    from prelink_fixtures import KERNEL_SYMBOLS

    missing = KERNEL_SYMBOLS + (("_kernel_missing", KERNEL_CODE + 0x80, 2),)
    built = scene(
        kernel_symbols=missing,
        sites=(Site("com.example.beta", "__DATA", 0x100, KERNEL_CODE + 0x80),),
    )
    _built, kernel, collection_image, closure, placement = _prepare(built)

    with pytest.raises(SymbolError, match="do not resolve"):
        emit(kernel, collection_image, closure, placement)

    emission = emit(kernel, collection_image, closure, placement, allow_missing=True)
    assert emission.report["unresolved"] == {
        "count": 1,
        "names": ["_kernel_missing"],
        "sites": [
            {
                "site": f"{module_address('com.example.beta', '__DATA', 0x100):#x}",
                "module": "com.example.beta",
                "target": f"{KERNEL_CODE + 0x80:#x}",
                "reason": "no name of the kernel target is defined by the native kernel",
                "names": ["_kernel_missing"],
            }
        ],
    }
    image = MachO(emission.image)
    kept = struct.unpack(
        "<Q", image.read(module_address("com.example.beta", "__DATA", 0x100) + placement.delta, 8)
    )[0]
    assert kept == KERNEL_CODE + 0x80  # left at the address it named in the collection


def test_a_pointer_that_leaves_the_closure_is_an_unresolved_site() -> None:
    built = scene()
    built = built.with_collection(
        collection(
            sites=(
                Site(
                    "com.example.alpha",
                    "__DATA",
                    0x100,
                    module_address("com.example.beta", "__TEXT_EXEC", 0x18),
                ),
            )
        )[0]
    )
    collection_image = MachO(built.collection)
    closure = resolve_closure(
        prelink_entries(collection_info(collection_image)), ("com.example.alpha",), collection_image
    )
    kernel = MachO(built.kernel)
    placement = choose_placement(kernel, closure)

    with pytest.raises(SymbolError, match="neither in the closure nor in the kernel"):
        emit(kernel, collection_image, closure, placement)


def test_the_native_kernel_must_carry_the_sparse_prelink_abi() -> None:
    _built, kernel, _collection, _closure, _placement = _prepare()

    check_native_kernel(kernel)
    with pytest.raises(EmissionError, match=MARKER_SYMBOL):
        check_native_kernel(MachO(nat_kernel(marker=2)))
    with pytest.raises(EmissionError, match="not an MH_EXECUTE"):
        check_native_kernel(MachO(scene().collection))
    assert MachO(scene().collection).filetype == MH_FILESET


def test_the_header_must_have_room_for_the_index_section() -> None:
    built = scene(slack=0)
    _built, kernel, collection_image, closure, placement = _prepare(built)

    with pytest.raises(EmissionError, match="no room for the .* load commands"):
        emit(kernel, collection_image, closure, placement)


def test_the_prelink_info_round_trips_through_apple_signed_integers() -> None:
    address = 0xFFFFFE0007621F70  # bit 63 set: Apple writes this as a negative decimal
    blob = write_prelink_info(
        {
            "_PrelinkInfoDictionary": [
                {"CFBundleIdentifier": "com.example.alpha", "_PrelinkExecutableLoadAddr": address}
            ],
            "_PrelinkKCID": bytes(16),
        }
    )

    assert f">{address - (1 << 64)}<".encode() in blob
    parsed = read_prelink_info(blob)
    assert parsed["_PrelinkInfoDictionary"][0]["_PrelinkExecutableLoadAddr"] == address
    assert unpack_kaslr_offsets(kaslr_offsets([0, 8, 0x10])) == (0, 8, 0x10)


def test_the_command_line_writes_an_image_and_a_report(tmp_path: Path) -> None:
    built = scene()
    kernel_path = tmp_path / "kernel.padded"
    collection_path = tmp_path / "collection.bin"
    kernel_path.write_bytes(built.kernel)
    collection_path.write_bytes(built.collection)
    output = tmp_path / "out" / "kernel.prelinked"

    status = main(
        [
            "--kernel",
            str(kernel_path),
            "--collection",
            str(collection_path),
            "--root",
            "com.example.beta",
            "--output",
            str(output),
        ]
    )

    assert status == 0
    assert output.is_file()
    report = json.loads(output.with_suffix(".json").read_text())
    assert report["tool"] == "tools.prelink"
    assert report["closure"]["components"] == ["com.example.alpha", "com.example.beta"]
    assert MachO(output.read_bytes()).segment(PRELINK_TEXT).size > 0


def test_the_command_line_exits_non_zero_when_it_refuses(tmp_path: Path) -> None:
    from prelink_fixtures import KERNEL_SYMBOLS

    built = scene(
        kernel_symbols=KERNEL_SYMBOLS + (("_kernel_missing", KERNEL_CODE + 0x80, 2),),
        sites=(Site("com.example.beta", "__DATA", 0x100, KERNEL_CODE + 0x80),),
    )
    kernel_path = tmp_path / "kernel.padded"
    collection_path = tmp_path / "collection.bin"
    kernel_path.write_bytes(built.kernel)
    collection_path.write_bytes(built.collection)
    output = tmp_path / "kernel.prelinked"
    arguments = [
        "--kernel",
        str(kernel_path),
        "--collection",
        str(collection_path),
        "--root",
        "com.example.beta",
        "--output",
        str(output),
    ]

    assert main(arguments) == 1
    assert not output.exists()
    assert main([*arguments, "--allow-missing"]) == 0
    assert output.exists()


def test_the_command_line_refuses_a_colliding_anchor(tmp_path: Path) -> None:
    built = scene()
    kernel_path = tmp_path / "kernel.padded"
    collection_path = tmp_path / "collection.bin"
    kernel_path.write_bytes(built.kernel)
    collection_path.write_bytes(built.collection)

    status = main(
        [
            "--kernel",
            str(kernel_path),
            "--collection",
            str(collection_path),
            "--root",
            "com.example.beta",
            "--anchor",
            hex(NATIVE_BASE),
            "--output",
            str(tmp_path / "kernel.prelinked"),
        ]
    )

    assert status == 1
    assert not (tmp_path / "kernel.prelinked").exists()


def test_a_refusal_is_a_prelink_error_so_callers_can_catch_it_in_one_place() -> None:
    assert issubclass(EmissionError, PrelinkError)
    assert issubclass(SymbolError, PrelinkError)
    broken = mach_header(MH_FILESET, 0, 0)
    assert MachO(broken + bytes(PAGE)).filetype == MH_FILESET
