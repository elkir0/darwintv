#!/usr/bin/env bash
# tvosroot-qemu-writable.sh: give the daemons of a root of tvOS, built for QEMU by a plain user,
# the directories they must write.
#
#   scripts/tvosroot-qemu-writable.sh [--check] MOUNTPOINT
#
# The image of scripts/mktvosroot-display.sh is built by the account that runs it: every file
# belongs to that account, and patch 0046 reports them as root's, so `mobile`, `_securityd` and
# `accountsd` find nothing they may write and the data migration stops before `PineBoard` checks in
# (docs/facts.md, "Why `tccd` dies", Q60).  The board answers this with real owners
# (scripts/tvosroot-card-owners.sh, which needs root); QEMU cannot, so this writes the modes
# instead: the writable state under /private/var becomes writable by all, and the two modes of the
# system volume are restored exactly (/private/var/tmp 1777, /private/var/run 0775).
#
# It is a bring-up step of a throwaway image, outside the repository, and it is named in the note of
# every boot that runs it.  Nothing under /System is touched.  --check prints the two measured modes
# and changes nothing.

set -euo pipefail

usage() {
	echo "usage: $0 [--check] MOUNTPOINT" >&2
	exit 2
}

action="write"
if [ "${1:-}" = "--check" ]; then
	action=check
	shift
fi
[ $# -eq 1 ] || usage
mnt=$1
[ -d "$mnt/private/var" ] || {
	echo "$0: $mnt: not a root of tvOS (no private/var)" >&2
	exit 2
}

if [ "$action" = "check" ]; then
	stat -f '%Sp %N' "$mnt/private/var/tmp" "$mnt/private/var/run"
	exit 0
fi

find "$mnt/private/var" -type d -exec chmod a+rwx {} +
find "$mnt/private/var" -type f -exec chmod a+rw {} +
chmod 1777 "$mnt/private/var/tmp"
chmod 0775 "$mnt/private/var/run"
stat -f '%Sp %N' "$mnt/private/var/tmp" "$mnt/private/var/run"
