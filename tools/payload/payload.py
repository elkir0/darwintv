"""DarwinTV payload format.

The bootloader loads ``payload.bin`` (from TFTP/FAT, usually at ``0x08000000``)
and validates it before copying anything. Layout, little-endian::

    header      128 bytes
    segments    nsegs * 40 bytes
    ADT         aligned 16
    cmdline     aligned 16, NUL-terminated
    segment data aligned 16

The segments are the kernel Mach-O's, then the RAM disk image when there is
one (``pack --ramdisk``): the bootloader copies it behind the kernel and the
ADT names that address as ``/chosen/memory-map/RAMDisk``, which XNU picks up
as ``/dev/md0`` (``IOFindBSDRoot``).

The base, ``virt_base``, is the address of the lowest segment: the bootloader
puts it at ``phys_base + 16 KiB``, and no segment may sit below it. In a kernel
without kexts that is the segment of the Mach-O header. A kernel with kexts
prelinked below its header (XnuPrelink, with a negative slide) has segments
below that one: the base is the lowest of them, and the header lands at
``phys_base + 16 KiB + (its vmaddr - virt_base)``.

The header's CRC32 covers the whole file with the CRC field zeroed. The
bootloader can compute it without allocating a second copy.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from dataclasses import dataclass, replace
from pathlib import Path

from tools.adt.adt import (
    BOARDS,
    build_adt,
    has_machine_identifier,
    has_no_effaceable_storage,
    reserved_ranges_text,
)

MAGIC = b"DTVPLD01"
VERSION = 1
HEADER_SIZE = 128
SEGMENT_SIZE = 40
ALIGN = 16
HEADER_FORMAT = "<8sII9QII32s"
CRC_OFFSET = 92
PAGE_16K = 0x4000
# Where the bootloader puts the Mach-O header above the base it is given
# (bootloader/src/boot.c); the bytes of a segment at vmaddr V follow at
# phys_base + KERNEL_HEADER_OFFSET + (V - virt_base).
KERNEL_HEADER_OFFSET = PAGE_16K
# The loader maps the image with blocks of this size, whose index comes from the
# virtual address (bootloader/src/boot.c, L2_BLOCK_32M). The page below the image
# must sit at the same place in a block as its link address does, or the loader stops.
L2_BLOCK_32M = 0x2000000
# The boot-arg that makes the RAM disk of the ADT the root device.
RAMDISK_ROOT = "rd=md0"

LC_SEGMENT_64 = 0x19
LC_UNIXTHREAD = 0x5
LC_MAIN = 0x80000028
MH_MAGIC_64 = 0xFEEDFACF
# How the kernel begins: magic, CPU type arm64, CPU subtype 0, MH_EXECUTE. A prelinked
# kext begins with MH_KEXT_BUNDLE (11), which this does not match.
KERNEL_HEADER_PREFIX = struct.pack("<IIII", MH_MAGIC_64, 0x0100000C, 0, 2)


def align_up(value: int, alignment: int = ALIGN) -> int:
    return (value + alignment - 1) & ~(alignment - 1)


@dataclass(frozen=True)
class Segment:
    """One Mach-O segment copied by the bootloader."""

    file_offset: int
    file_size: int
    vmaddr: int
    vmsize: int
    reserved: int = 0

    def pack(self) -> bytes:
        return struct.pack(
            "<5Q", self.file_offset, self.file_size, self.vmaddr, self.vmsize, self.reserved
        )

    @classmethod
    def unpack_from(cls, data: bytes, offset: int) -> Segment:
        return cls(*struct.unpack_from("<5Q", data, offset))


@dataclass(frozen=True)
class PayloadHeader:
    magic: bytes
    version: int
    header_size: int
    total_size: int
    entry_va: int
    virt_base: int
    phys_base: int
    mem_size: int
    adt_offset: int
    adt_size: int
    cmdline_offset: int
    cmdline_size: int
    nsegs: int
    crc32: int = 0
    reserved: bytes = b"\0" * 32

    def pack(self) -> bytes:
        return struct.pack(
            HEADER_FORMAT,
            self.magic,
            self.version,
            self.header_size,
            self.total_size,
            self.entry_va,
            self.virt_base,
            self.phys_base,
            self.mem_size,
            self.adt_offset,
            self.adt_size,
            self.cmdline_offset,
            self.cmdline_size,
            self.nsegs,
            self.crc32,
            self.reserved,
        )

    @classmethod
    def unpack(cls, data: bytes) -> PayloadHeader:
        if len(data) < HEADER_SIZE:
            raise ValueError("payload header is truncated")
        fields = struct.unpack_from(HEADER_FORMAT, data, 0)
        return cls(*fields)


@dataclass(frozen=True)
class MachOSegment:
    """A segment in the source Mach-O file."""

    source_offset: int
    file_size: int
    vmaddr: int
    vmsize: int
    name: str = ""


@dataclass(frozen=True)
class MachO:
    entry: int
    segments: tuple[MachOSegment, ...]
    # The vmaddr of the segment that holds the Mach-O header, the first byte of the file.
    header_vmaddr: int


def compute_crc(data: bytes) -> int:
    """CRC32 of the whole payload with the header CRC field zeroed."""
    if len(data) < HEADER_SIZE:
        raise ValueError("payload is shorter than the header")
    raw = bytearray(data)
    raw[CRC_OFFSET : CRC_OFFSET + 4] = b"\0\0\0\0"
    return zlib.crc32(raw) & 0xFFFFFFFF


def parse_macho(data: bytes) -> MachO:
    """Extract loadable segments and the entry point from an arm64 Mach-O."""
    if len(data) < 32:
        raise ValueError("Mach-O header is truncated")
    magic, _cputype, _cpusubtype, _filetype, ncmds, sizeofcmds, _flags, _res = struct.unpack_from(
        "<IiiIIIII", data, 0
    )
    if magic != MH_MAGIC_64:
        raise ValueError(f"not a little-endian 64-bit Mach-O: 0x{magic:08x}")
    if 32 + sizeofcmds > len(data):
        raise ValueError("Mach-O load commands extend past the file")

    segments: list[MachOSegment] = []
    entry = 0
    text_vmaddr = 0
    header_vmaddr = 0
    offset = 32
    for _ in range(ncmds):
        if offset + 8 > len(data):
            raise ValueError("Mach-O load command is truncated")
        cmd, cmdsize = struct.unpack_from("<II", data, offset)
        if cmdsize < 8 or offset + cmdsize > len(data):
            raise ValueError(f"invalid load command size {cmdsize}")
        if cmd == LC_SEGMENT_64:
            if cmdsize < 72:
                raise ValueError("LC_SEGMENT_64 is too small")
            name = data[offset + 8 : offset + 24].split(b"\0")[0].decode(errors="replace")
            vmaddr, vmsize, fileoff, filesize = struct.unpack_from("<4Q", data, offset + 24)
            if name == "__TEXT":
                text_vmaddr = vmaddr
            if filesize:
                if fileoff + filesize > len(data):
                    raise ValueError(f"segment {name} extends past the file")
                segments.append(MachOSegment(fileoff, filesize, vmaddr, vmsize, name))
                # The header is the first byte of the file: it lies in the segment that has
                # bytes there, which is the lowest one only when no kext is prelinked below it.
                if fileoff == 0:
                    header_vmaddr = vmaddr
        elif cmd == LC_UNIXTHREAD:
            if cmdsize < 288:
                raise ValueError("LC_UNIXTHREAD is too small")
            entry = struct.unpack_from("<Q", data, offset + 272)[0]
        elif cmd == LC_MAIN:
            if cmdsize < 16:
                raise ValueError("LC_MAIN is too small")
            entryoff = struct.unpack_from("<Q", data, offset + 8)[0]
            entry = text_vmaddr + entryoff
        offset += cmdsize

    if not segments:
        raise ValueError("Mach-O has no loadable segments")
    if entry == 0:
        raise ValueError("Mach-O has no entry point (LC_UNIXTHREAD or LC_MAIN)")
    if not header_vmaddr:
        # No segment has its bytes at the first byte of the file: take the lowest one.
        header_vmaddr = min(seg.vmaddr for seg in segments)
    return MachO(entry=entry, segments=tuple(segments), header_vmaddr=header_vmaddr)


def build_payload(
    kernel: bytes,
    *,
    virt_base: int | None = None,
    phys_base: int = 0x03000000,
    mem_size: int = 0x0FE000000,
    cmdline: str = "debug=0xc serial=3 cpus=1 keepsyms=1 -noprogress",
    adt: bytes | None = None,
    ramdisk: tuple[int, int] | None = None,
    timebase: int | None = None,
    board: str | None = None,
    ramdisk_image: bytes | None = None,
    upper_bank: bool = False,
    no_effaceable_storage: bool = False,
    machine_identifier: bool = False,
) -> tuple[bytes, PayloadHeader]:
    """Pack a kernel Mach-O, an ADT and a command line into payload.bin.

    ``virt_base`` is the address of the lowest segment: the bootloader places
    the bytes of a segment at vmaddr V at ``phys_base + 16 KiB + (V -
    virt_base)`` and reports ``virt_base - 16 KiB`` to XNU as
    ``boot_args.virtBase``. It defaults to the kernel's own value rather than
    to a constant, because XNU maps its image as ``VA = virtBase + (PA -
    physBase)``: a ``virt_base`` that is not the kernel's own would run the
    kernel shifted.

    The Mach-O header is the first byte of the file, so it is in the lowest
    segment of a kernel without kexts, and ``virt_base`` is its link address.
    A kernel with kexts prelinked below its header has segments below it: the
    base is the lowest of those, and the header lands at ``phys_base + 16 KiB +
    (its vmaddr - virt_base)``. The header's address cannot be the base then,
    since no segment may sit below the base.

    ``phys_base`` has to sit in its 32 MiB block as ``virt_base - 16 KiB`` sits
    in its own: the loader maps the image with 32 MiB blocks and stops on a
    base that does not ("kernel base is not aligned like its link address").
    A kernel whose lowest segment is not the one of its header needs a
    ``--phys-base`` chosen for it.

    ``board`` selects the ADT built here (the Raspberry Pi 5 by default);
    ``adt`` gives one built elsewhere instead.

    ``ramdisk_image`` is a RAM disk image. It becomes the last segment, behind
    the kernel, and the ADT names its address: this needs the ADT to be built
    here and ``rd=md0`` in ``cmdline``, the boot-arg under which XNU mounts it
    as root. ``ramdisk`` names an image placed by other means.

    ``upper_bank`` asks the ADT built here for ``/chosen/reserved-ranges``,
    empty: the bootloader then widens the kernel's window to the top of the
    highest ``/memory`` bank of the firmware's tree, capped by ``phys_base +
    mem_size``, and fills the property with the RAM it withholds there, which
    the kernel never releases (patches/0039). Without the property the window
    is the bank of ``phys_base``, as before.

    ``no_effaceable_storage`` asks the ADT built here for
    ``/defaults/no-effaceable-storage``, the property of a device without
    effaceable storage. Without it, the tree is as before.

    ``machine_identifier`` asks the ADT built here for ``/chosen/unique-chip-id`` and
    ``/chosen/chip-id`` of ours, the two properties the kernel derives IOPlatformUUID
    from. Without it, the tree is as before.
    """
    macho = parse_macho(kernel)
    if virt_base is None:
        virt_base = min(seg.vmaddr for seg in macho.segments)

    segments = list(macho.segments)
    ramdisk_segment: MachOSegment | None = None
    if ramdisk_image is not None:
        if not ramdisk_image:
            raise ValueError("the RAM disk image is empty")
        if adt is not None:
            raise ValueError("a RAM disk image needs the ADT built here, which names its address")
        if ramdisk is not None:
            raise ValueError("give the RAM disk either as an image or by address, not both")
        if RAMDISK_ROOT not in cmdline.split():
            raise ValueError(
                f"a RAM disk image is the root device under {RAMDISK_ROOT}, "
                "which the command line does not carry"
            )
        vmaddr = align_up(max(seg.vmaddr + seg.vmsize for seg in macho.segments), PAGE_16K)
        size = align_up(len(ramdisk_image), PAGE_16K)
        ramdisk_segment = MachOSegment(source_offset=0, file_size=size, vmaddr=vmaddr, vmsize=size)
        segments.append(ramdisk_segment)
        # Where the bootloader will have copied the image when the kernel runs.
        ramdisk = (phys_base + KERNEL_HEADER_OFFSET + (vmaddr - virt_base), size)

    if upper_bank and adt is not None:
        raise ValueError(
            "--upper-bank needs the ADT built here, which carries /chosen/reserved-ranges"
        )
    if no_effaceable_storage and adt is not None:
        raise ValueError(
            "--no-effaceable-storage needs the ADT built here, which carries /defaults"
        )
    if machine_identifier and adt is not None:
        raise ValueError(
            "--machine-identifier needs the ADT built here, which carries /chosen/unique-chip-id "
            "and /chosen/chip-id"
        )

    if adt is None:
        adt = build_adt(
            BOARDS[board or "pi5"],
            dram_base=phys_base,
            dram_size=mem_size,
            cmdline=cmdline,
            timebase=timebase,
            ramdisk=ramdisk,
            reserved_ranges=upper_bank,
            no_effaceable_storage=no_effaceable_storage,
            machine_identifier=machine_identifier,
        )
    cmdline_bytes = cmdline.encode() + b"\0"

    if virt_base < KERNEL_HEADER_OFFSET:
        raise ValueError("virt_base is below the page the loader keeps under the image")
    lowest = min(seg.vmaddr for seg in segments)
    for seg in segments:
        if seg.vmaddr < virt_base:
            raise ValueError(
                f"segment 0x{seg.vmaddr:x} is below virt_base 0x{virt_base:x}: the base is the "
                f"address of the lowest segment, 0x{lowest:x} here; the Mach-O header is at "
                f"0x{macho.header_vmaddr:x}"
            )
        if seg.vmaddr - virt_base + seg.vmsize > mem_size:
            raise ValueError("segment does not fit in the kernel memory window")
    if macho.entry < virt_base:
        raise ValueError("entry point is below virt_base")
    # The rule the loader applies before it writes anything (bootloader/src/boot.c,
    # boot_handoff: "kernel base is not aligned like its link address").
    if (phys_base ^ (virt_base - KERNEL_HEADER_OFFSET)) & (L2_BLOCK_32M - 1):
        raise ValueError(
            f"phys_base 0x{phys_base:x} does not sit in its 32 MiB block as the image's link "
            f"address 0x{virt_base - KERNEL_HEADER_OFFSET:x} does in its own: the loader would "
            'stop with "kernel base is not aligned like its link address"'
        )

    nsegs = len(segments)
    table_end = HEADER_SIZE + nsegs * SEGMENT_SIZE
    adt_offset = align_up(table_end)
    adt_size = len(adt)
    cmdline_offset = align_up(adt_offset + adt_size)
    cmdline_size = len(cmdline_bytes)
    data_offset = align_up(cmdline_offset + cmdline_size)

    out = bytearray(data_offset)
    out[adt_offset : adt_offset + adt_size] = adt
    out[cmdline_offset : cmdline_offset + cmdline_size] = cmdline_bytes

    built: list[Segment] = []
    for seg in segments:
        out += b"\0" * (-len(out) & (ALIGN - 1))
        file_offset = len(out)
        if seg is ramdisk_segment:
            assert ramdisk_image is not None
            out += ramdisk_image.ljust(seg.file_size, b"\0")
        else:
            out += kernel[seg.source_offset : seg.source_offset + seg.file_size]
        built.append(
            Segment(
                file_offset=file_offset,
                file_size=seg.file_size,
                vmaddr=seg.vmaddr,
                vmsize=seg.vmsize,
            )
        )

    header = PayloadHeader(
        magic=MAGIC,
        version=VERSION,
        header_size=HEADER_SIZE,
        total_size=len(out),
        entry_va=macho.entry,
        virt_base=virt_base,
        phys_base=phys_base,
        mem_size=mem_size,
        adt_offset=adt_offset,
        adt_size=adt_size,
        cmdline_offset=cmdline_offset,
        cmdline_size=cmdline_size,
        nsegs=nsegs,
        crc32=0,
    )
    out[0:HEADER_SIZE] = header.pack()
    for index, seg in enumerate(built):
        struct.pack_into(
            "<5Q",
            out,
            HEADER_SIZE + index * SEGMENT_SIZE,
            seg.file_offset,
            seg.file_size,
            seg.vmaddr,
            seg.vmsize,
            seg.reserved,
        )
    header = replace(header, crc32=compute_crc(bytes(out)))
    out[0:HEADER_SIZE] = header.pack()
    return bytes(out), header


def parse_payload(data: bytes) -> tuple[PayloadHeader, tuple[Segment, ...], bytes, bytes]:
    """Validate and decode a payload. Raises ValueError on any inconsistency."""
    header = PayloadHeader.unpack(data)
    if header.magic != MAGIC:
        raise ValueError(f"bad payload magic: {header.magic!r}")
    if header.version != VERSION:
        raise ValueError(f"unsupported payload version {header.version}")
    if header.header_size < HEADER_SIZE:
        raise ValueError("payload header size is too small")
    if header.total_size != len(data):
        raise ValueError(f"payload size mismatch: header {header.total_size}, file {len(data)}")
    if header.nsegs == 0 or header.nsegs > 64:
        raise ValueError(f"invalid segment count {header.nsegs}")
    table_end = header.header_size + header.nsegs * SEGMENT_SIZE
    if table_end > header.total_size:
        raise ValueError("segment table extends past the payload")
    if header.adt_offset + header.adt_size > header.total_size:
        raise ValueError("ADT extends past the payload")
    if header.cmdline_offset + header.cmdline_size > header.total_size:
        raise ValueError("command line extends past the payload")
    if compute_crc(data) != header.crc32:
        raise ValueError("payload CRC mismatch")

    segments = tuple(
        Segment.unpack_from(data, header.header_size + i * SEGMENT_SIZE)
        for i in range(header.nsegs)
    )
    for seg in segments:
        if seg.file_offset + seg.file_size > header.total_size:
            raise ValueError("segment data extends past the payload")
        if seg.vmaddr < header.virt_base:
            raise ValueError("segment is below virt_base")
        if seg.vmaddr - header.virt_base + seg.vmsize > header.mem_size:
            raise ValueError("segment does not fit in the kernel window")
    if header.entry_va < header.virt_base:
        raise ValueError("entry point is below virt_base")

    adt = data[header.adt_offset : header.adt_offset + header.adt_size]
    cmdline = data[header.cmdline_offset : header.cmdline_offset + header.cmdline_size].rstrip(
        b"\0"
    )
    return header, segments, adt, cmdline


def macho_header_vmaddr(data: bytes, segments: tuple[Segment, ...]) -> int | None:
    """The vmaddr of the segment whose bytes begin with the kernel's Mach-O header, if one does."""
    end = len(KERNEL_HEADER_PREFIX)
    for seg in segments:
        if data[seg.file_offset : seg.file_offset + end] == KERNEL_HEADER_PREFIX:
            return seg.vmaddr
    return None


def info_text(data: bytes) -> str:
    header, segments, adt, cmdline = parse_payload(data)
    lines = [
        f"magic:      {header.magic.decode(errors='replace')} v{header.version}",
        f"size:       {header.total_size} bytes",
        f"entry:      0x{header.entry_va:016x}",
        f"virt_base:  0x{header.virt_base:016x}",
        f"phys_base:  0x{header.phys_base:016x}",
        f"mem_size:   0x{header.mem_size:016x}",
        f"adt:        offset 0x{header.adt_offset:x}, {header.adt_size} bytes",
        f"cmdline:    {cmdline.decode(errors='replace')!r}",
        f"segments:   {header.nsegs}",
    ]
    lines.append(reserved_ranges_text(adt))
    if has_no_effaceable_storage(adt):
        lines.append("defaults:   no-effaceable-storage (a device without effaceable storage)")
    if has_machine_identifier(adt):
        lines.append("chosen:     machine identifier of ours (IOPlatformUUID)")
    header_va = macho_header_vmaddr(data, segments)
    if header_va is not None:
        below = sum(seg.vmaddr < header_va for seg in segments)
        if below:
            plural = "s" if below != 1 else ""
            place = f"{below} segment{plural} below it"
        else:
            place = "in the lowest segment"
        lines.append(f"header:     0x{header_va:016x}, {place}")
    for i, seg in enumerate(segments):
        lines.append(
            f"  [{i}] file 0x{seg.file_offset:08x}+0x{seg.file_size:x} "
            f"va 0x{seg.vmaddr:016x}+0x{seg.vmsize:x}"
        )
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="DarwinTV payload packer")
    sub = parser.add_subparsers(dest="command", required=True)

    pack = sub.add_parser("pack", help="pack a kernel Mach-O")
    pack.add_argument("--kernel", type=Path, required=True)
    pack.add_argument("--out", type=Path, required=True)
    source = pack.add_mutually_exclusive_group()
    source.add_argument(
        "--adt",
        type=Path,
        help="ADT built elsewhere (default: built here for --board)",
    )
    source.add_argument(
        "--ramdisk",
        type=Path,
        help="RAM disk image, loaded behind the kernel and named in the ADT as the root "
        f"device of a command line that carries {RAMDISK_ROOT}",
    )
    pack.add_argument(
        "--board", choices=sorted(BOARDS), help="machine the ADT describes (default: pi5)"
    )
    pack.add_argument("--cmdline", default="debug=0xc serial=3 cpus=1 keepsyms=1 -noprogress")
    pack.add_argument(
        "--virt-base",
        type=lambda x: int(x, 0),
        help=(
            "address of the lowest segment, the one the loader puts at phys_base + 16 KiB "
            "(default: the kernel's own; the Mach-O header's when no segment lies below it)"
        ),
    )
    pack.add_argument(
        "--phys-base",
        type=lambda x: int(x, 0),
        default=0x03000000,
        help="page below the kernel image; must sit in a 32 MiB block like the link base",
    )
    pack.add_argument("--mem-size", type=lambda x: int(x, 0), default=0x0FE000000)
    pack.add_argument("--ramdisk-base", type=lambda x: int(x, 0))
    pack.add_argument("--ramdisk-size", type=lambda x: int(x, 0))
    pack.add_argument(
        "--timebase",
        type=lambda x: int(x, 0),
        help="timer frequency of the ADT (default: the board's)",
    )
    pack.add_argument(
        "--upper-bank",
        action="store_true",
        help=(
            "carry /chosen/reserved-ranges in the ADT, empty: the bootloader widens the "
            "kernel's window to the top of the highest /memory bank, capped by --mem-size"
        ),
    )
    pack.add_argument(
        "--no-effaceable-storage",
        action="store_true",
        help=(
            "carry /defaults/no-effaceable-storage in the ADT, the property of a device without "
            "effaceable storage"
        ),
    )
    pack.add_argument(
        "--machine-identifier",
        action="store_true",
        help=(
            "carry /chosen/unique-chip-id and chip-id of ours in the ADT: the kernel derives "
            "IOPlatformUUID from them"
        ),
    )

    info = sub.add_parser("info", help="validate and print a payload")
    info.add_argument("payload", type=Path)

    args = parser.parse_args(argv)

    if args.command == "info":
        print(info_text(args.payload.read_bytes()))
        return 0

    ramdisk = None
    if args.ramdisk_base is not None or args.ramdisk_size is not None:
        if args.ramdisk_base is None or args.ramdisk_size is None:
            parser.error("--ramdisk-base and --ramdisk-size must be given together")
        ramdisk = (args.ramdisk_base, args.ramdisk_size)
    if args.ramdisk is not None and ramdisk is not None:
        parser.error("--ramdisk places the image itself; give no --ramdisk-base or --ramdisk-size")

    try:
        blob, header = build_payload(
            args.kernel.read_bytes(),
            virt_base=args.virt_base,
            phys_base=args.phys_base,
            mem_size=args.mem_size,
            cmdline=args.cmdline,
            adt=args.adt.read_bytes() if args.adt else None,
            ramdisk=ramdisk,
            timebase=args.timebase,
            board=args.board,
            ramdisk_image=args.ramdisk.read_bytes() if args.ramdisk else None,
            upper_bank=args.upper_bank,
            no_effaceable_storage=args.no_effaceable_storage,
            machine_identifier=args.machine_identifier,
        )
    except ValueError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_bytes(blob)
    print(f"wrote {args.out} ({header.total_size} bytes, {header.nsegs} segments)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
