#!/usr/bin/env bash
# qemu-key.sh: type keys on the USB keyboard of a QEMU bench booted with TVOS_USB=1.
#
#   scripts/qemu-key.sh [-d SECONDS] NAME KEY...
#
# Each KEY goes to QEMU's monitor as `sendkey KEY 100`: QEMU's name of the key (a, ret, spc,
# shift-a, ctrl-alt-delete...), held 100 ms.  The monitor is the Unix socket NAME.monitor that
# scripts/boot-tvos-qemu.sh opens in the work directory with TVOS_USB=1 (TVOS_WORK, or
# $TMPDIR/darwintv-tvos, as there).  The keys go one second apart, or SECONDS apart with -d, all
# through one connection of `nc -U`.  A KEY is letters, digits, '-' and '_', so that nothing
# but a sendkey reaches the monitor.
#
# Needs nc.

set -euo pipefail

usage() {
	echo "usage: $0 [-d SECONDS] NAME KEY..." >&2
	exit 2
}

delay=1
while getopts "d:h" opt; do
	case $opt in
	d) delay=$OPTARG ;;
	*) usage ;;
	esac
done
shift $((OPTIND - 1))
[ $# -ge 2 ] || usage
name=$1
shift
case $delay in
'' | *[!0-9.]* | *.*.* | .)
	echo "$0: -d takes a number of seconds, not '$delay'" >&2
	exit 2
	;;
esac
for key in "$@"; do
	case $key in
	'' | *[!A-Za-z0-9_-]*)
		echo "$0: '$key' is not a key name of QEMU's sendkey" >&2
		exit 2
		;;
	esac
done

work=${TVOS_WORK:-${TMPDIR:-/tmp}/darwintv-tvos}
socket=$work/$name.monitor
if [ ! -S "$socket" ]; then
	echo "$0: no monitor socket at $socket: boot the bench with TVOS_USB=1" \
		"(scripts/boot-tvos-qemu.sh)" >&2
	exit 1
fi

# One connection: the keys spaced here, on the side of nc's input.  -w ends a connection that
# stays idle, which an nc that does not close at the end of its input would keep open; it must
# outlast the spacing, or nc closes between two keys and the next one is lost (seen with -w 1 and
# the default spacing of one second, 2026-12-13).
idle=$((${delay%.*} + 2))
if ! {
	first=1
	for key in "$@"; do
		[ "$first" = 1 ] || sleep "$delay"
		first=0
		printf 'sendkey %s 100\n' "$key"
	done
} | nc -U -w "$idle" "$socket" >/dev/null; then
	echo "$0: could not write to $socket: is QEMU still running?" >&2
	exit 1
fi
