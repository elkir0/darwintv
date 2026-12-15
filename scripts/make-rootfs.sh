#!/usr/bin/env bash
set -euo pipefail

cat <<'PLAN'
The tvOS root-image builder is not implemented yet.

Planned pipeline (M4):
  1. dmg2img / 7z the LZFSE-compressed UDIF from the IPSW's OS entry.
  2. apfs-fuse the APFS system volume and any cryptex volumes.
  3. Copy the system volume, dyld shared cache and required cryptexes into a
     case-sensitive journaled HFS+ image.
  4. Apply the tweaks of the root that the tree carries: the daemons of
     hardware that does not exist, the panic keys of the launchd jobs, and the
     modes of the system volume.
  5. fsck.hfsplus -fy and img2simg for the SD card.

Inputs: your own AppleTV5,3 16.6 IPSW. No Apple files are committed.
See docs/tvos.md and ios-sweet's tools/mkiosroot.sh for the reference pipeline.
PLAN
exit 2
