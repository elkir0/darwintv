#!/usr/bin/env bash
# tvosroot-image-metal.sh: put DarwinTV's Metal device into a root image of the QEMU bench.
#
#   scripts/tvosroot-image-metal.sh IMAGE [--bundle DIR] [--library FILE] [--dry-run]
#
# Copies DtvMetal.bundle to System/Library/Extensions/DtvMetal.bundle and libdtv-air.dylib to
# usr/local/lib/libdtv-air.dylib -- the two paths patch 0071 has the Metal of tvOS read -- signs
# both copies ad hoc, syncs and detaches.  The same two files the card gets from
# scripts/tvosroot-card-metal.sh, written into an image instead; a plain user can do it, macOS
# mounting image volumes with their owners ignored.
#
# A boot that carries the device names it, once per process that takes it: "dtvmetal[NAME PID]:
# the compiler library softpipe" (QEMU) or "the compiler library V3D 7.1.10.2" (the board).  A boot
# whose log has no such line has no device, whatever "dtv metal: IOAcceleratorES registered" says:
# that line is the kernel publishing the plugin's name from the boot argument, not the file.
#
#   --bundle DIR    DtvMetal.bundle directory to copy (default: build/gpu/metal/DtvMetal.bundle)
#   --library FILE  Mach-O arm64 dylib to copy (default: build/gpu/libdtv-air.dylib)
#   --dry-run       say what would be done and write nothing
#   --help          print this usage and exit 0
#
# macOS only (hdiutil, ditto, codesign, file).  Exit 2 on a usage error or a refusal, 1 on a
# failure, 0 otherwise.

set -euo pipefail

name=${0##*/}

usage() {
	echo "usage: $name IMAGE [--bundle DIR] [--library FILE] [--dry-run]" >&2
	exit 2
}

print_usage() {
	cat <<EOF
usage: $name IMAGE [--bundle DIR] [--library FILE] [--dry-run]

Install DarwinTV's Metal device bundle and AIR library into a root image of the QEMU bench.

  --bundle DIR    DtvMetal.bundle directory (default: build/gpu/metal/DtvMetal.bundle)
  --library FILE  Mach-O arm64 dylib (default: build/gpu/libdtv-air.dylib)
  --dry-run       print what would be done without writing anything
  --help          print this usage and exit 0
EOF
}

[ $# -ge 1 ] || usage
case "$1" in
--help) print_usage; exit 0 ;;
-*) usage ;;
esac
image=$1
shift

bundle=
library=
dry_run=0

while [ $# -gt 0 ]; do
	case "$1" in
	--help) print_usage; exit 0 ;;
	--bundle)
		[ $# -ge 2 ] || usage
		bundle=$2
		shift 2
		;;
	--library)
		[ $# -ge 2 ] || usage
		library=$2
		shift 2
		;;
	--dry-run) dry_run=1; shift ;;
	*) usage ;;
	esac
done

refuse() {
	echo "$name: $*" >&2
	exit 2
}

fail() {
	echo "$name: $*" >&2
	exit 1
}

root=$(cd "$(dirname "$0")/.." && pwd)
bundle=${bundle:-$root/build/gpu/metal/DtvMetal.bundle}
library=${library:-$root/build/gpu/libdtv-air.dylib}

[ -f "$image" ] || refuse "image not found: $image"
image=$(cd "$(dirname "$image")" && pwd -P)/$(basename "$image")
[ -d "$bundle" ] || refuse "bundle directory not found: $bundle"
[ -f "$bundle/DtvMetal" ] || refuse "bundle binary not found: $bundle/DtvMetal"
[ -f "$library" ] || refuse "library not found: $library"
file -b "$bundle/DtvMetal" | grep -Eq 'Mach-O 64-bit bundle arm64' ||
	refuse "$bundle/DtvMetal is not a Mach-O 64-bit bundle arm64"
file -b "$library" | grep -Eq 'Mach-O 64-bit dynamically linked shared library arm64' ||
	refuse "$library is not a Mach-O 64-bit dynamically linked shared library arm64"

# One mount point per image name, under the temporary directory, removed on the way out however
# the script ends: a mount left behind makes the next boot see a busy image.
mnt=$(mktemp -d "${TMPDIR:-/tmp}/tvosroot-metal.XXXXXX")
attached=0

cleanup() {
	if [ "$attached" = 1 ]; then
		hdiutil detach "$mnt" >/dev/null 2>&1 || true
	fi
	rmdir "$mnt" 2>/dev/null || true
}
trap cleanup EXIT

if [ "$dry_run" = 1 ]; then
	echo "[dry-run] would attach $image read-write on $mnt"
	echo "[dry-run] would ditto $bundle -> $mnt/System/Library/Extensions/DtvMetal.bundle"
	echo "[dry-run] would copy $library -> $mnt/usr/local/lib/libdtv-air.dylib"
	echo "[dry-run] would codesign --force --sign - the two copies, sync and detach"
	exit 0
fi

hdiutil attach -readwrite -nobrowse -mountpoint "$mnt" "$image" >/dev/null ||
	fail "hdiutil attach $image failed"
attached=1

extensions=$mnt/System/Library/Extensions
target_bundle=$extensions/DtvMetal.bundle
target_library_dir=$mnt/usr/local/lib
target_library=$target_library_dir/libdtv-air.dylib

[ -d "$extensions" ] || fail "$image has no System/Library/Extensions"

rm -rf "$target_bundle"
ditto "$bundle" "$target_bundle" || fail "ditto $bundle $target_bundle failed"
mkdir -p "$target_library_dir" || fail "mkdir -p $target_library_dir failed"
cp "$library" "$target_library" || fail "cp $library $target_library failed"

codesign --force --sign - "$target_bundle" || fail "codesign $target_bundle failed"
codesign --force --sign - "$target_library" || fail "codesign $target_library failed"

sync
hdiutil detach "$mnt" >/dev/null || fail "hdiutil detach $mnt failed"
attached=0

echo "$name: $image now carries System/Library/Extensions/DtvMetal.bundle and usr/local/lib/libdtv-air.dylib"
