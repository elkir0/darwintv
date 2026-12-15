#!/usr/bin/env bash
# mktvosroot-display.sh: the root of the display under QEMU (D1), in 2500 MiB: the whole cache of
# dyld (no subcache cut nor stubbed), the applications, the frameworks and the private frameworks
# with their plists and their resources.
#
#   scripts/mktvosroot-display.sh [-s SIZE] [-t MIB] [-r MOUNTPOINT] -o IMAGE MOUNTPOINT_OF_THE_FULL_ROOT
#   scripts/mktvosroot-display.sh [-r MOUNTPOINT] -V MOUNTPOINT_OF_AN_IMAGE MOUNTPOINT_OF_THE_FULL_ROOT
#
# The source is a whole root of tvOS (an image kept outside the repository), mounted
# read-only, with the key _PanicOnCrash of its jobs renamed (tools/tvosroot/nopanic.py).  The
# guest of scripts/boot-tvos-qemu.sh holds a root of 0x9c400000 bytes (2500 MiB) at 0x90000000.
#
# - The cache (System/Library/Caches/com.apple.dyld): the main file and the 26 subcaches, whole,
#   stored compressed (ditto --hfsCompression): backboardd and PineBoard link twelve subcaches and
#   dyld refuses a cache with a subcache missing or cut.  The kernel reads compressed files when
#   it is prelinked with Apple's AppleFSCompressionTypeZlib (a roots file of two lines).  The
#   symbol file (.symbols, 367 MB) is left out: debuggers alone read it.
# - Outside the cache: everything, the applications whole (Setup.app, PineBoard.app...), the
#   frameworks and the private frameworks with their resources, the bundles of the first setup, of
#   the preferences and of the menu of the system, less what is plainly not the interface:
#     - the spelling and speech models, the preinstalled assets, the audio and photos samples,
#       the assistant, the screen reader, the notification bundles, the fonts of the languages of
#       Asia, the stand-alone firmware;
#     - in the frameworks: the models of machine learning (.weights, .weights_nonane, .mlmodel,
#       .mlmodelc), the sounds (.m4a, .pcm), the data of the speech synthesis (TTSResources/*.dat);
#     - the files over MIB MiB (default 8), except in the applications, a Mach-O of any size (a
#       program or a library the cache does not hold), and what KEEP names: the data of ICU, the
#       glyphs of SF Symbols, the pipelines of QuartzCore, the configuration of CoreAnalytics,
#       the fonts of the core (the emoji, the glyphs of Japanese and Korean), the language data.
#   The language data stays, whole: usr/share/langid, usr/share/tokenizer, usr/share/morphun and
#   System/Library/LinguisticData, about 300 MiB that KEEP spares the threshold, because lockdownd
#   aborts in _langid_create_with_datapath_internal when usr/share/langid is missing
#   (docs/facts.md); the 2500 MiB volume still has about 260 MiB free with them.
#
# The modes.  A plain user builds the image, and two copies lose bits of the modes of the system
# volume of the IPSW:
#   - a root copied without its modes has lost the write bits of the group and of the others,
#     which the umask of the Mac took at the creation (/private/var/tmp is 1777 on the system
#     volume, 1755 on the full root; /private/var/run, 0775 and 0755);
#   - ditto, by a plain user, drops the set-user-ID, the set-group-ID and the sticky bit of every
#     entry it creates (/private/var/tmp, 1755 on the full root and in the staging directory of
#     rsync -a, 0755 on the volume).
# tccd runs as mobile and dies when /private/var/tmp is not writable to it (docs/facts.md, "Why
# tccd dies").  So the builder ends with two steps.  tools/tvosroot/tvosroot_display.py gives every
# entry of the volume the mode of the first tree that holds the same path with the same kind of
# entry: the system volume of the IPSW where -r names its mount (docs/ipsw.md), then the full
# root.  tools/tvosroot/tvosroot_verify.py then compares the volume with the full root, entry by
# entry, with the rules of this script, and the image is handed over only when nothing differs.
# -V runs that comparison alone on an image already mounted.
#
# The owners.  A plain user builds the image, so every record of its catalog says 501:20, and
# kernel patch 0046 then reports every file of such a root as root's: `accountsd` could not
# write /var/mobile/Library/Accounts and died of it (docs/facts.md, "Why `accountsd` dies
# (Q88)").  With -r, the builder ends, once the image is detached, with one more step:
# tools/tvosroot/hfsowners.py --apply writes the owners of the system volume of the IPSW (the
# reference of -r) into the catalog of the unmounted image and prints its summary; without -r,
# the owners are not written.
#
# macOS only.  The image stays outside the repository, like the root it comes from.
#
#   SIZE        the volume, as hdiutil takes it (2500m: what the recipe under QEMU holds)
#   MIB         the threshold of the files left out, outside /Applications and the cache
#   MOUNTPOINT  -r: the system volume of the IPSW, mounted read-only (the modes, the owners);
#               -V: the image to check

set -euo pipefail

usage() {
	echo "usage: $0 [-s SIZE] [-t MIB] [-r MOUNTPOINT] -o IMAGE MOUNTPOINT_OF_THE_FULL_ROOT" >&2
	echo "       $0 [-r MOUNTPOINT] -V MOUNTPOINT_OF_AN_IMAGE MOUNTPOINT_OF_THE_FULL_ROOT" >&2
	exit 2
}

size=2500m
threshold=8
reference=
check=
out=
cache=System/Library/Caches/com.apple.dyld
# What the threshold spares, by path from the root of the image.
keep=(usr/share/icu
	usr/share/langid usr/share/tokenizer usr/share/morphun
	System/Library/LinguisticData
	System/Library/Fonts/Core
	System/Library/PrivateFrameworks/SFSymbols.framework
	System/Library/Frameworks/QuartzCore.framework
	System/Library/PrivateFrameworks/CoreAnalytics.framework/defaultConfig.json)
# The directories left out whole, by path from the root of the image: what the Mac leaves on a
# volume and what is plainly not the interface.
left_out=(.fseventsd .Trashes .Spotlight-V100
	System/DriverKit
	System/Library/CoreServices/RawCameraSupport.bundle
	System/Library/CoreServices/VoiceOverTouch.app
	Library/Audio
	usr/standalone
	System/Library/SpellingKeyboardSpeechModels
	System/Library/PreinstalledAssetsV2
	# Keep System/Library/Audio/UISounds (focus_change_*.caf needed by UIKit
	# _UIFocusSoundPool, L34) while leaving Plug-Ins/HAL/VirtualAudio.plugin (L7),
	# Tunings (57 MiB) and MIDI Drivers out.
	"System/Library/Audio/MIDI Drivers"
	System/Library/Audio/Plug-Ins
	System/Library/Audio/Tunings
	System/Library/Photos
	System/Library/Assistant
	System/Library/ScreenReader
	System/Library/UserNotifications
	System/Library/Fonts/LanguageSupport)
# The trees where the patterns of the models, the sounds and the speech data apply, and the
# patterns themselves.
pruned=(System/Library/Frameworks System/Library/PrivateFrameworks)
omits=('*.weights' '*.weights_nonane' '*.mlmodel' '*.mlmodelc' '*.m4a' '*.pcm' '*/TTSResources/*.dat')
# The directories that live on the data volume of a device and that the daemons of tvOS look for
# on the root when there is no data volume (ios-sweet NOTES.md, image v9): the containers.
containers=(private/var/containers
	private/var/containers/Bundle
	private/var/containers/Data/System
	private/var/containers/Shared/SystemGroup
	private/var/containers/Temp)
while getopts "s:t:r:o:V:h" opt; do
	case "$opt" in
	s) size=$OPTARG ;;
	t) threshold=$OPTARG ;;
	r) reference=$OPTARG ;;
	o) out=$OPTARG ;;
	V) check=$OPTARG ;;
	*) usage ;;
	esac
done
shift $((OPTIND - 1))
[ $# -eq 1 ] || usage
[ -n "$check" ] || [ -n "$out" ] || usage
[ -z "$check" ] || [ -z "$out" ] || usage
src=$1
[ -d "$src/$cache" ] || {
	echo "$0: $src: no dyld cache under it" >&2
	exit 1
}
src=$(cd "$src" && pwd)
if [ -n "$reference" ]; then
	[ -d "$reference" ] || {
		echo "$0: $reference: not a directory" >&2
		exit 1
	}
	reference=$(cd "$reference" && pwd)
fi
if [ -n "$check" ]; then
	[ -d "$check" ] || {
		echo "$0: $check: not a directory" >&2
		exit 1
	}
	check=$(cd "$check" && pwd)
else
	out=$(cd "$(dirname "$out")" && pwd)/$(basename "$out")
fi
root=$(cd "$(dirname "$0")/.." && pwd)
# The Python that runs the tools of the repository, called from its root.
python=python3

# The rules of the copy, once for rsync and once for the verifier.
rsync_rules=()
verify_rules=()
for path in "${left_out[@]}"; do
	rsync_rules+=(--exclude "/$path/")
	verify_rules+=(--exclude "/$path/")
done
rsync_rules+=(--exclude "/$cache/")
# The Mac leaves a `/.file` at the root of a volume of the IPSW, owned by root and unreadable to the
# account that builds the image; it is a marker of the medium, no boot reads it, and counting it as
# a missing entry made the verifier fail on an otherwise complete image (2026-12-12).
rsync_rules+=(--exclude "/.file")
verify_rules+=(--exclude "/.file")
for path in "${pruned[@]}"; do
	verify_rules+=(--prune "/$path/")
done
for pattern in "${omits[@]}"; do
	verify_rules+=(--omit "$pattern")
done
verify_rules+=(--cache "/$cache/" --over "$((threshold * 1024 * 1024))" --applications /Applications/)
for path in "${keep[@]}"; do
	verify_rules+=(--keep "/$path")
done
for path in "${containers[@]}"; do
	verify_rules+=(--added "/$path")
done
if [ -n "$reference" ]; then
	verify_rules+=(-r "$reference")
fi

# The verifier of the repository, on a mount, with the rules of this script.
verify() {
	(
		cd "$root"
		"$python" -m tools.tvosroot.tvosroot_verify "${verify_rules[@]}" "$src" "$1"
	)
}

# -V: the image is built and mounted; it is checked and nothing is written.
if [ -n "$check" ]; then
	verify "$check"
	exit $?
fi

# A Mach-O, thin or fat, of either byte order (mach-o/loader.h, the magic numbers).
macho() {
	local magic
	magic=$(head -c 4 "$1" | xxd -p)
	case "$magic" in
	cffaedfe | feedfacf | cefaedfe | feedface | cafebabe | bebafeca) return 0 ;;
	esac
	return 1
}

kept_path() {
	local path=${1#"$stage"/}
	local entry
	for entry in "${keep[@]}"; do
		case "$path" in
		"$entry" | "$entry"/*) return 0 ;;
		esac
	done
	return 1
}

# The image is built beside the one it becomes, and handed over by a rename: no image of Apple's
# is written elsewhere.
work=$(mktemp -d "$(dirname "$out")/.$(basename "$out").XXXXXX")
dev=
cleanup() {
	if [ -n "$dev" ]; then
		hdiutil detach "$dev" -quiet >/dev/null 2>&1 || true
	fi
	rm -rf "$work"
}
trap cleanup EXIT

used() {
	df -k "$mnt" | tail -1 | awk '{ print $3 }'
}

echo "start $(date +%H:%M:%S)"
hdiutil create -quiet -size "$size" -layout NONE -fs "Case-sensitive Journaled HFS+" \
	-volname TVOS -o "$work/root.dmg"
dev=$(hdiutil attach -nobrowse -nomount "$work/root.dmg" | awk '/^\/dev\// { print $1; exit }')
[ -n "$dev" ] || {
	echo "$0: hdiutil attached no device" >&2
	exit 1
}
mnt=$work/mnt
mkdir "$mnt"
hdiutil attach -nobrowse -mountpoint "$mnt" "$work/root.dmg" >/dev/null

# 1. Outside the cache, through a staging directory.  rsync answers 23 when it could not read
# something: the copy goes on, and its errors name what was missed.
stage=$work/stage
mkdir "$stage"
limit=$((threshold * 1024 * 1024))
rsync_status=0
rsync -a "${rsync_rules[@]}" "$src"/ "$stage"/ || rsync_status=$?
[ "$rsync_status" -eq 0 ] || echo "rsync exit $rsync_status: unreadable entries skipped"

# In the frameworks: the models of machine learning, the sounds, the data of the speech synthesis.
pruned_paths=()
find_rules=()
for path in "${pruned[@]}"; do
	pruned_paths+=("$stage/$path")
done
for pattern in "${omits[@]}"; do
	case "$pattern" in
	*/*) find_rules+=(-path "$pattern") ;;
	*) find_rules+=(-name "$pattern") ;;
	esac
done
expression=("${find_rules[0]}" "${find_rules[1]}")
for ((i = 2; i < ${#find_rules[@]}; i += 2)); do
	expression+=(-o "${find_rules[i]}" "${find_rules[i + 1]}")
done
models=0
while IFS= read -r -d '' path; do
	rm -rf "$path"
	models=$((models + 1))
done < <(find "${pruned_paths[@]}" \( "${expression[@]}" \) -print0)

# The files over the threshold stay out, except in the applications, a Mach-O and what KEEP names.
left_out_count=0
while IFS= read -r -d '' path; do
	if [[ "$path" == "$stage"/Applications/* ]] || kept_path "$path" || macho "$path"; then
		continue
	fi
	rm -f "$path"
	left_out_count=$((left_out_count + 1))
done < <(find "$stage" -type f -size +"$limit"c -print0)

# 2. Onto the volume, every file that gains room stored compressed.
ditto --hfsCompression "$stage"/ "$mnt"/

# The directories that live on the data volume of a device: the containers.
for path in "${containers[@]}"; do
	mkdir -p "$mnt/$path"
done
find "$mnt" -name '._*' -delete
sync
echo "outside the cache: $(( ($(used) + 1023) / 1024 )) MiB, $(find "$mnt" | wc -l | tr -d ' ') entries, $models model(s), sound(s) and speech data left out, $left_out_count file(s) over $threshold MiB left out, $(find "$mnt" -type f -flags +compressed | wc -l | tr -d ' ') stored compressed"

# 3. The cache: whole, compressed, without its symbols.
mkdir "$mnt/$cache"
main=$cache/dyld_shared_cache_arm64
ditto --hfsCompression "$src/$main" "$mnt/$main"
for path in "$src/$main".*; do
	case "${path##*/}" in
	*.symbols) continue ;;
	esac
	ditto --hfsCompression "$path" "$mnt/$cache/${path##*/}"
done
sync
used_kib=$(used)
echo "the cache: $(( (used_kib + 1023) / 1024 )) MiB on the volume in all"

# 4. The modes: those of the reference where it holds the entry, then those of the full root.
if [ -n "$reference" ]; then
	mode_trees=("$reference" "$src")
else
	mode_trees=("$src")
	echo "$0: no -r: the modes are those of the full root alone" >&2
fi
(
	cd "$root"
	"$python" -m tools.tvosroot.tvosroot_display "$mnt" "${mode_trees[@]}"
)

# 5. The log of the Mac's fseventsd, on every volume it mounts, goes out as the last change on the
# volume; then the volume is compared with the full root and detached at once.
rm -rf "$mnt/.fseventsd"
sync
verify "$mnt"

# 5b. The store of accountsd, after the check and before the detach, because it is an entry the
# reference does not have: a valid CoreData store of the guest's own model (accounts.momd, current
# version accounts29), built on the host and left mode 666 so that a guest which is not its owner can
# write it. Without it the daemon cannot add its persistent store, asserts "Unexpected number of
# persistent stores (0), expected 1" on the queue NSManagedObjectContext, and dies fifteen
# milliseconds after launchd starts it, a hundred times a boot (docs/limits.md, L27).
if [ -n "$reference" ]; then
	momd="$reference/System/Library/PrivateFrameworks/AccountsDaemon.framework/accounts.momd"
	accounts="$mnt/private/var/mobile/Library/Accounts"
	if [ -d "$momd" ] && command -v swift >/dev/null; then
		mkdir -p "$accounts"
		rm -f "$accounts/Accounts3.sqlite" "$accounts/Accounts3.sqlite-wal" "$accounts/Accounts3.sqlite-shm"
		swift "$root/tools/tvosroot/mkaccountsstore.swift" "$momd" "$accounts/Accounts3.sqlite"
		rm -f "$accounts/Accounts3.sqlite-wal" "$accounts/Accounts3.sqlite-shm"
		chmod 666 "$accounts/Accounts3.sqlite"
		echo "the store of accountsd: $(stat -f %z "$accounts/Accounts3.sqlite") bytes, mode 666"
	else
		echo "$0: no $momd or no swift: the store of accountsd is not seeded" >&2
	fi
fi
hdiutil detach "$dev" -quiet
dev=

mv "$work/root.dmg" "$out"
bytes=$(stat -f %z "$out")
echo "$out: $bytes bytes ($((bytes / 1024 / 1024)) MiB), $(( (used_kib + 1023) / 1024 )) MiB of it used, the modes kept, checked against $src, at $(date +%H:%M:%S)"

# 6. The owners: those of the reference, written into the catalog of the detached image; a
# failure of the tool fails the script.
if [ -n "$reference" ]; then
	(
		cd "$root"
		"$python" -m tools.tvosroot.hfsowners --reference "$reference" "$out" --apply
	)
else
	echo "$0: no -r: the owners were not written" >&2
fi
