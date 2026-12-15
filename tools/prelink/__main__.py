"""Command-line interface for ``python -m tools.prelink``.

    python -m tools.prelink --kernel kernel.padded --collection kc.bin \\
        --root com.apple.filesystems.hfs.kext --output out/kernel.prelinked

Reads a non-fileset kernel whose five coalesced segments are empty and a kernel collection, closes
the ``--root`` kexts over ``OSBundleLibraries``, places the closure with one delta and writes the
prelinked image plus a JSON report next to it.  Nothing of Apple's is stored here: both inputs are
read from the paths given on the command line, and the image is written where asked.

Exit status: 0 when an image was written, 1 when the tool refused (the message names the address,
module or site it refused), 2 when the command line itself is wrong.
"""

from __future__ import annotations

import argparse
import json
import sys
from collections.abc import Sequence
from pathlib import Path

from tools.prelink.closure import resolve_closure
from tools.prelink.emit import emit
from tools.prelink.errors import PrelinkError
from tools.prelink.layout import choose_placement
from tools.prelink.macho import MachO
from tools.prelink.metadata import collection_info, prelink_entries

PROGRAM = "python -m tools.prelink"


def parse_address(text: str) -> int:
    """Parse a hexadecimal (``0x...``) or decimal address."""
    try:
        value = int(text, 0)
    except ValueError as exc:
        raise argparse.ArgumentTypeError(f"{text!r} is not an address") from exc
    if not 0 <= value < 1 << 64:
        raise argparse.ArgumentTypeError(f"{text!r} does not fit in 64 bits")
    return value


def build_parser() -> argparse.ArgumentParser:
    """The command line this tool accepts."""
    parser = argparse.ArgumentParser(
        prog=PROGRAM, description=__doc__.splitlines()[0] if __doc__ else None
    )
    parser.add_argument(
        "--kernel",
        required=True,
        type=Path,
        help="non-fileset kernel with five empty coalesced segments",
    )
    parser.add_argument(
        "--collection",
        required=True,
        type=Path,
        help="MH_FILESET collection to take the closure from",
    )
    parser.add_argument(
        "--root",
        required=True,
        action="append",
        metavar="BUNDLE_ID",
        help="bundle identifier to close over; repeat for several roots",
    )
    parser.add_argument("--output", required=True, type=Path, help="prelinked image to write")
    parser.add_argument(
        "--report",
        type=Path,
        help="JSON report to write (default: the output path with a .json suffix)",
    )
    parser.add_argument(
        "--anchor",
        type=parse_address,
        metavar="ADDRESS",
        help="pin where the closure's lowest segment lands; must be a 16 KiB multiple",
    )
    parser.add_argument(
        "--allow-missing",
        action="store_true",
        help="emit an image even when a pointer target names no export of the kernel",
    )
    parser.add_argument(
        "--require-aligned-modules",
        action="store_true",
        help="refuse a module the collection did not 16 KiB align (the emitted "
        "__macho_list index is what makes that legal, osfmk/kern/kalloc.c)",
    )
    parser.add_argument("--quiet", action="store_true", help="write nothing on success")
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    """Run the prelinker; return the process exit status."""
    args = build_parser().parse_args(argv)
    try:
        kernel = MachO.from_path(args.kernel)
        collection = MachO.from_path(args.collection)
        entries = prelink_entries(collection_info(collection))
        closure = resolve_closure(entries, tuple(args.root), collection)
        placement = choose_placement(
            kernel, closure, anchor=args.anchor, require_aligned=args.require_aligned_modules
        )
        emission = emit(
            kernel,
            collection,
            closure,
            placement,
            allow_missing=args.allow_missing,
            input_names={"kernel": str(args.kernel), "collection": str(args.collection)},
        )
    except PrelinkError as exc:
        print(f"{PROGRAM}: {exc}", file=sys.stderr)
        return 1
    except OSError as exc:
        print(f"{PROGRAM}: {exc}", file=sys.stderr)
        return 1
    report_path = args.report or args.output.with_suffix(".json")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_bytes(emission.image)
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(emission.report, indent=1) + "\n")
    if not args.quiet:
        sites = emission.report["sites"]
        unresolved = emission.report["unresolved"]["count"]
        print(
            f"{args.output}: {len(emission.image)} bytes, "
            f"{len(closure)} module(s) from {len(closure.roots)} root(s), "
            f"{sites['total']} pointer site(s), {unresolved} unresolved"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
