#!/usr/bin/env bash
# build-tvos-qemu.sh: a kernel of the tree prelinked with Apple's HFS+ of the kernelcache, packed
# for the guest of scripts/boot-tvos-qemu.sh (the root of tvOS preloaded as a RAM disk).
#
#   scripts/build-tvos-qemu.sh NAME [ROOTS_FILE]
#
# The same kit and the same kernel as scripts/build-xnu.sh leaves in the tree (build it first);
# the roots are the kexts of the kernelcache to prelink, one identifier a line: HFS+ alone
# (docs/patches.md, "Apple's launchd on a root of tvOS").  The image and its log go to
# $DARWINTV_APPLE/prelink/NAME, outside the repository, like the IPSW; the payload to the work
# directory of the boot script.
#
# The payload is packed for 4 GiB of guest RAM, a root at 0x90000000 of the size the boot script
# finds, and the withheld range of patch 0039 (--upper-bank: empty here, filled by the loader
# from /reserved-memory of the device tree).

set -euo pipefail

usage() {
	echo "usage: $0 NAME [ROOTS_FILE]" >&2
	exit 2
}
[ $# -ge 1 ] && [ $# -le 2 ] || usage
name=$1
roots=${2:-/dev/stdin}
root=$(cd "$(dirname "$0")/.." && pwd)
apple=${DARWINTV_APPLE:-$HOME/dev/darwintv-apple}
work=${TVOS_WORK:-${TMPDIR:-/tmp}/darwintv-tvos}
kit=$root/third_party/refs/UniXNU__UniXNU/kits/XnuPrelink/emit_prelink.py
kernel=$root/third_party/xnu/BUILD/obj/RELEASE_ARM64_BCM2712/kernel.release.bcm2712
cache=$apple/extract/kernelcache.release.j42d.macho

[ -f "$kit" ] || {
	echo "$0: $kit: run make refs (the kit is a clone of UniXNU)" >&2
	exit 1
}
[ -f "$kernel" ] || {
	echo "$0: $kernel: build the kernel first" >&2
	exit 1
}
[ -f "$cache" ] || {
	echo "$0: $cache: the decoded kernelcache of tvOS 16.6 (docs/ipsw.md)" >&2
	exit 1
}
out=$apple/prelink/$name
mkdir -p "$out" "$work/kit-run"

args=()
while read -r line; do
	line=${line%%#*}
	[ -n "${line// /}" ] && args+=(--root "$line")
done <"$roots"
[ ${#args[@]} -gt 0 ] || {
	echo "$0: no root in $roots" >&2
	exit 1
}

# The kit runs from an empty directory: it writes beside itself.  The slide puts the kexts after
# the kernel: 0x2300000 was too low once the kernel grew past it (2026-12-08, "Coalesced segment
# collides with existing mapping"); PRELINK_SLIDE overrides it.
( cd "$work/kit-run" && python3 "$kit" --kernel "$kernel" --prelinked "$cache" "${args[@]}" \
	--slide "${PRELINK_SLIDE:-0x2400000}" --output "$out/kernel.macho" ) >"$out/run.log" 2>&1 || true
grep -E '^Experimental|Error|ValueError|Traceback' "$out/run.log" | cut -c1-220 || true
[ -f "$out/kernel.macho" ] || {
	echo "$0: the kit emitted no image ($out/run.log)" >&2
	exit 1
}
# The kit refuses to overwrite a candidate that is already there ("Refuse to overwrite an existing
# candidate") and the script would go on to pack the stale image under a fresh payload name: a boot
# of a kernel that is not the one just built, which is what boot c1 of 2026-12-13 was.
if [ "$out/kernel.macho" -ot "$kernel" ]; then
	echo "$0: $out/kernel.macho is older than $kernel: the kit did not write ($out/run.log);" \
		"remove the directory or build under another name" >&2
	exit 1
fi

cd "$root"
# --machine-identifier: without /chosen/unique-chip-id and chip-id the kernel publishes no
# IOPlatformUUID, configd waits in gethostuuid() forever and lockdownd waits on configd, so no
# client of lockdownd is ever answered.  The card's payloads carry it since 2026-12-07 22:53; the
# QEMU payloads of 2026-12-12 and 13 did not.
.venv/bin/python -m tools.payload pack \
	--kernel "$out/kernel.macho" --phys-base 0x43000000 --mem-size 0xFD000000 --board virt \
	--upper-bank --ramdisk-base 0x90000000 --ramdisk-size 0x9C400000 --machine-identifier \
	--cmdline "${TVOS_CMDLINE:-debug=0xc serial=3 cpus=1 keepsyms=1 -noprogress rd=md0 allow_static_exec}" \
	--out "$work/payload-$name.bin"
