#!/usr/bin/env bash
# boot-tvos-qemu.sh: boot a payload on a root image under QEMU, the RAM of the guest backed by a
# file.
#
#   scripts/boot-tvos-qemu.sh ROOT.img PAYLOAD NAME [TIMEOUT_S]
#
# QEMU's loader device takes no file over 2 GiB, and a copy by it would double the memory of the
# host.  Here the root is laid once in a sparse file of 4 GiB that backs the whole RAM of the
# guest: the root is at 0x90000000 of the guest, which is 0x50000000 of the file, the RAM of the
# virt machine starting at 0x40000000.  Nothing of it reaches the swap of the host.  The device
# tree carries the range under /reserved-memory for the loader (patch 0039), and the payload
# names the RAM disk (scripts/build-tvos-qemu.sh, whose root size must be the size of the image).
#
# The serial line goes to NAME.log in the work directory (TVOS_WORK, or $TMPDIR/darwintv-tvos).
# QEMU never exits by itself: it is killed four seconds after a panic, or at the timeout, and the
# lines that matter are printed.  The root image must be exactly 0x9C400000 bytes unless the
# payload was packed otherwise.
#
# TVOS_USB=1 gives the guest a keyboard: QEMU's xHCI controller (`-device qemu-xhci`, which
# lands at 00.2 of bus 0, after the host bridge and the default NIC: QEMU 11.1, 2026-12-13) with
# a USB boot keyboard on it (`-device usb-kbd`), and opens QEMU's monitor on the Unix socket
# NAME.monitor in the work directory in place of `-monitor none`, so that scripts/qemu-key.sh can
# type on that keyboard.  Without it the command line is unchanged: no USB, `-monitor none`.
#
# TVOS_USB_DISK=PATH gives the guest a disk beside the keyboard: QEMU's `usb-storage` on the same
# controller, the file read-only (`readonly=on`), found by the kernel with dtvdisk=usb (patch 0110).
#
# Needs qemu-system-aarch64 and dtc.

set -euo pipefail

usage() {
	echo "usage: $0 ROOT.img PAYLOAD NAME [TIMEOUT_S]" >&2
	exit 2
}
[ $# -ge 3 ] && [ $# -le 4 ] || usage
rootimg=$1
payload=$2
name=$3
timeout=${4:-60}
root=$(cd "$(dirname "$0")/.." && pwd)
work=${TVOS_WORK:-${TMPDIR:-/tmp}/darwintv-tvos}
ram=$work/ram.img
log=$work/$name.log
mkdir -p "$work"
rootimg=$(cd "$(dirname "$rootimg")" && pwd)/$(basename "$rootimg")
payload=$(cd "$(dirname "$payload")" && pwd)/$(basename "$payload")

size=$(stat -f %z "$rootimg")
if [ $((0x90000000 + size)) -gt $((0x140000000)) ]; then
	echo "$0: $rootimg ends above 0x140000000 ($size bytes)" >&2
	exit 1
fi
echo "root: $(printf '%#x' "$size") bytes, at 0x90000000..$(printf '%#x' "$((0x90000000 + size))")"

# The RAM of the guest: 4 GiB, sparse, written again before every boot, for the guest writes
# its RAM into it.  The root goes at 0x50000000: forty blocks of 32 MiB.
rm -f "$ram"
dd if=/dev/zero of="$ram" bs=1 count=0 seek=4294967296 2>/dev/null
dd if="$rootimg" of="$ram" bs=33554432 seek=40 conv=notrunc 2>/dev/null

# The device tree of the machine, with the range of the root for the loader.
make -C "$root/bootloader" BOARD=qemu-virt-dtb >"$work/loader-build.log" 2>&1
build=$root/bootloader/build/qemu-virt-dtb
qemu-system-aarch64 -M "virt,gic-version=${TVOS_GIC:-2},dumpdtb=$work/machine.dtb" -m 4G -display none >/dev/null
# The ranges of RAM the guest must not be handed, as children of /reserved-memory: the loader reads
# this node (bootloader/src/fdt.c, fdt_reserved_regions), withholds what it names from the kernel
# (patch 0039), and the kernel never releases those pages to its free lists.  QEMU 11.1.0's tree of
# -M virt has no /reserved-memory node at all, so the node is created here with fdtput instead of
# being inserted into a dump of the tree: the insertion this replaces was an awk anchored on
# `reserved-memory {`, which never fired, and an image of 0x9C400000 bytes at 0x90000000 was
# therefore handed to the kernel as free memory.  Its own allocations then wrote over the root and
# the HFS+ B-trees came back as garbage -- 8,319 `hfs_swap_BTNode: invalid forward link (…)` and 375
# `ChunkCompression.cpp:428: expected size …, found …` in one minute of guest time (2026-12-12).
cp "$work/machine.dtb" "$work/ramdisk.dtb"
fdtput -c "$work/ramdisk.dtb" /reserved-memory
fdtput -c "$work/ramdisk.dtb" /reserved-memory/ramdisk@90000000
fdtput -t x "$work/ramdisk.dtb" /reserved-memory/ramdisk@90000000 reg 0 0x90000000 0 \
	"$(printf '0x%x' "$size")"
# The framebuffer the guest draws into.  The machine of QEMU hands none over, so the tree gets a
# simple-framebuffer -- read by the loader (bootloader/src/fdt.c, fdt_framebuffer) and published by
# the kernel as its console, which is the surface DtvFramebuffer serves -- and a withheld range of
# the same name under /reserved-memory, without which the loader refuses a framebuffer that the
# kernel would allocate.  The address is the one tools.qemufb reads (tools/qemufb/frame.py,
# FB_ADDRESS) at the geometry of tvOS on an Apple TV HD (2026-12-12).
fb_address=0x80000000
fb_width=1920
fb_height=1080
fb_bytes=$((fb_width * fb_height * 4))
fdtput -c "$work/ramdisk.dtb" /framebuffer@80000000
fdtput -t s "$work/ramdisk.dtb" /framebuffer@80000000 compatible simple-framebuffer
fdtput -t x "$work/ramdisk.dtb" /framebuffer@80000000 reg 0 "$fb_address" 0 "$(printf '0x%x' "$fb_bytes")"
fdtput -t i "$work/ramdisk.dtb" /framebuffer@80000000 width "$fb_width"
fdtput -t i "$work/ramdisk.dtb" /framebuffer@80000000 height "$fb_height"
fdtput -t i "$work/ramdisk.dtb" /framebuffer@80000000 stride "$((fb_width * 4))"
fdtput -t s "$work/ramdisk.dtb" /framebuffer@80000000 format a8r8g8b8
fdtput -c "$work/ramdisk.dtb" /reserved-memory/framebuffer@80000000
fdtput -t x "$work/ramdisk.dtb" /reserved-memory/framebuffer@80000000 reg 0 "$fb_address" 0 "$(printf '0x%x' "$fb_bytes")"
dtc -I dtb -O dts -o "$work/ramdisk.dts" "$work/ramdisk.dtb" 2>/dev/null

rm -f "$log"
start=$(date +%s)
# The CPU and the accelerator: `cortex-a76` under TCG is the bench that every log of the tree was
# taken on; `TVOS_ACCEL=hvf TVOS_CPU=host` runs the same guest on the host's own core, which is the
# only way a boot of tvOS is short enough to iterate on (2026-12-12).  Empty TVOS_ACCEL leaves
# QEMU's own choice alone.
#
# The interrupt controller follows the accelerator: `hvf` refuses a GICv2 ("HVF does not support
# GICv2 emulation") and accepts a GICv3, so TVOS_GIC=3 is what makes TVOS_ACCEL=hvf possible
# (ADR 0017, L24).  The faithful bench stays TVOS_GIC=2 under TCG, and it is the one that decides
# a wall.  The payload describes both controllers in one node, so the same payload boots either
# (tools/adt/adt.py, QEMU_VIRT; pexpert/arm/pe_gicv3.c).
cpu=${TVOS_CPU:-cortex-a76}
gic=${TVOS_GIC:-2}
accel=()
[ -n "${TVOS_ACCEL:-}" ] && accel=(-accel "$TVOS_ACCEL")
# The keyboard of TVOS_USB=1 (and monitor for scripts/qemu-key.sh) and optional USB mass storage
# disk of TVOS_USB_DISK=PATH share one qemu-xhci controller.
monitor=(-monitor none)
usb=()
if [ "${TVOS_USB:-0}" = 1 ] || [ -n "${TVOS_USB_DISK:-}" ]; then
	usb=(-device "qemu-xhci,id=xhci")
fi
if [ "${TVOS_USB:-0}" = 1 ]; then
	rm -f "$work/$name.monitor"
	monitor=(-monitor "unix:$work/$name.monitor,server,nowait")
	usb+=(-device "usb-kbd,bus=xhci.0,id=kbd")
fi
if [ -n "${TVOS_USB_DISK:-}" ]; then
	[ -f "$TVOS_USB_DISK" ] || {
		echo "$0: TVOS_USB_DISK not found: $TVOS_USB_DISK" >&2
		exit 1
	}
	usb+=(-drive "if=none,id=usbdisk,format=raw,file=$TVOS_USB_DISK,readonly=on"
		-device "usb-storage,bus=xhci.0,drive=usbdisk")
fi
qemu-system-aarch64 -M "virt,gic-version=$gic" -cpu "$cpu" -smp 4 -m 4G \
	${accel[@]+"${accel[@]}"} \
	-object "memory-backend-file,id=mem,size=4G,mem-path=$ram,share=on" -machine memory-backend=mem \
	-kernel "$build/loader8.img" -initrd "$payload" -dtb "$work/ramdisk.dtb" \
	-serial "file:$log" -display none "${monitor[@]}" ${usb[@]+"${usb[@]}"} \
	</dev/null >"$work/$name.qemu.out" 2>&1 &
qpid=$!
for ((i = 0; i < timeout; i++)); do
	if LC_ALL=C grep -a -q 'panic(cpu' "$log" 2>/dev/null; then
		sleep 4
		break
	fi
	if ! kill -0 "$qpid" 2>/dev/null; then
		break
	fi
	sleep 1
done
kill "$qpid" 2>/dev/null || true
wait "$qpid" 2>/dev/null || true

if [ ! -s "$log" ]; then
	echo "no serial line: $(head -3 "$work/$name.qemu.out")" >&2
	exit 1
fi
echo "== $name: $(wc -l <"$log" | tr -d ' ') serial lines, $(( $(date +%s) - start )) s under QEMU: $log"
LC_ALL=C grep -a -E 'Darwin Kernel|withheld|reserved ranges|memory device|BSD root|mounted|load_init|amfi:|Successfully spawned|service state: running|crashed|panic\(' "$log" |
	cut -c1-240 | tail -40
