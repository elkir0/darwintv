"""Tests for :mod:`tools.prelink.layout`: one delta, four families, no collision."""

from __future__ import annotations

import dataclasses
from types import SimpleNamespace

import pytest
from prelink_fixtures import NATIVE_BASE, NATIVE_PRELINK_TEXT, mach_header, scene

from tools.prelink.closure import resolve_closure
from tools.prelink.errors import PlacementError
from tools.prelink.layout import ALIGNMENT, PRELINK_TEXT, choose_placement
from tools.prelink.macho import MH_EXECUTE, MachO
from tools.prelink.metadata import collection_info, prelink_entries


def _scene_closure() -> tuple[object, MachO, object]:
    built = scene()
    collection = MachO(built.collection)
    closure = resolve_closure(
        prelink_entries(collection_info(collection)), ("com.example.beta",), collection
    )
    return built, MachO(built.kernel), closure


def test_the_four_families_are_16kib_multiples_and_keep_one_delta() -> None:
    built, kernel, closure = _scene_closure()

    placement = choose_placement(kernel, closure)

    assert [family.target for family in placement.families] == [
        PRELINK_TEXT,
        "__PLK_DATA_CONST",
        "__PLK_TEXT_EXEC",
        "__PRELINK_DATA",
    ]
    assert placement.delta % ALIGNMENT == 0
    for family in placement.families:
        assert family.address % ALIGNMENT == 0
        assert family.size % ALIGNMENT == 0
        assert placement.translate(family.address) % ALIGNMENT == 0
    assert placement.anchor == kernel.segment(PRELINK_TEXT).address
    assert placement.reason == "placeholder"
    # One delta for the whole closure: every module keeps its own offsets.
    for family in placement.families:
        for placed in family.segments:
            assert placement.family_of(placed.address) is family
            assert placement.translate(placed.address) == placed.address + placement.delta


def test_the_closure_lands_in_the_48mib_hole_the_linker_reserved() -> None:
    _built, kernel, closure = _scene_closure()

    placement = choose_placement(kernel, closure)

    assert placement.anchor == NATIVE_PRELINK_TEXT
    assert placement.translate(placement.families[0].address) == NATIVE_PRELINK_TEXT


def test_headers_are_reported_lowest_first_and_a_16kib_module_is_named() -> None:
    _built, kernel, closure = _scene_closure()

    placement = choose_placement(kernel, closure)

    addresses = [address for _identifier, address in placement.headers]
    assert addresses == sorted(addresses)
    assert len(addresses) == 2
    # The fixture links its modules 0x100 past a 16 KiB boundary, as macOS's collection does.
    assert placement.misaligned_modules()


def test_an_unaligned_module_is_refused_when_the_caller_requires_alignment() -> None:
    _built, kernel, closure = _scene_closure()

    with pytest.raises(PlacementError, match="16 KiB boundary"):
        choose_placement(kernel, closure, require_aligned=True)


def test_a_pinned_anchor_that_overlaps_a_kernel_segment_is_refused_by_name() -> None:
    _built, kernel, closure = _scene_closure()

    with pytest.raises(PlacementError, match="collides with the kernel's __TEXT"):
        choose_placement(kernel, closure, anchor=NATIVE_BASE)


def test_an_anchor_that_is_not_16kib_aligned_is_refused() -> None:
    _built, kernel, closure = _scene_closure()

    with pytest.raises(PlacementError, match="16 KiB multiple"):
        choose_placement(kernel, closure, anchor=NATIVE_PRELINK_TEXT + 0x100)


def test_a_kernel_that_already_holds_a_prelink_is_refused() -> None:
    built, _kernel, closure = _scene_closure()
    raw = bytearray(built.kernel)
    root = MachO(bytes(raw))
    command = root.segment(PRELINK_TEXT).command_offset
    raw[command + 32 : command + 40] = (0x100).to_bytes(8, "little")  # vmsize

    with pytest.raises(PlacementError, match="not empty"):
        choose_placement(MachO(bytes(raw)), closure)


def test_a_kernel_without_the_placeholders_is_refused() -> None:
    built, _kernel, closure = _scene_closure()
    header = mach_header(MH_EXECUTE, 0, 0)
    del built

    with pytest.raises(PlacementError, match="no __PRELINK_TEXT segment"):
        choose_placement(MachO(header), closure)


def test_a_module_segment_without_a_coalesced_target_is_refused() -> None:
    _built, kernel, closure = _scene_closure()
    component = closure.components[0]
    renamed = dataclasses.replace(component.image.segments[1], name="__KLD")
    image = SimpleNamespace(
        segments=(component.image.segments[0], renamed, *component.image.segments[2:]),
        base_address=component.image.base_address,
    )
    forced = dataclasses.replace(closure, components=(dataclasses.replace(component, image=image),))

    with pytest.raises(PlacementError, match="__KLD segment"):
        choose_placement(kernel, forced)


def test_a_collection_is_not_a_kernel_and_has_no_placeholders() -> None:
    built = scene()
    collection = MachO(built.collection)
    closure = resolve_closure(
        prelink_entries(collection_info(collection)), ("com.example.beta",), collection
    )

    with pytest.raises(PlacementError, match="not empty"):
        choose_placement(collection, closure)
