# IPSW extraction

No Apple firmware is committed. Download the IPSW yourself and keep it outside the repository.

## Target

```text
AppleTV5,3_16.6_20M73_Restore.ipsw
```

Verify the hashes before using it:

```text
SHA1    51da650aa4858042c0a6d7bb85674e304114a3d0
SHA256  dc1bac6533e61f92cf98a2b29507088d385d823e9764ab0bffc7a02b08b6cdc4
```

```sh
sha1sum "$IPSW_PATH"
sha256sum "$IPSW_PATH"
# or, with the expected values:
python -m tools.ipsw verify "$IPSW_PATH" \
  --sha1 51da650aa4858042c0a6d7bb85674e304114a3d0 \
  --sha256 dc1bac6533e61f92cf98a2b29507088d385d823e9764ab0bffc7a02b08b6cdc4
```

Both are listed by `ipsw.me` for AppleTV5,3 16.6 (20M73).

The file is on the bench's Mac since 2026-12-06, outside the repository, at
`../darwintv-apple/AppleTV5,3_16.6_20M73_Restore.ipsw` (the directory beside the checkout),
3,887,550,686 bytes, archive tested whole, and its SHA-256 is the one above.
Keep it there: `tests/test_layout.py` refuses any `.ipsw`, `.dmg` or `.im4p` file under the
repository's root, ignored or not.
It was fetched once from `updates.cdn-apple.com`, at Anthony's request.
Nothing below talks to Apple: every step runs on that file.

## Roles (verified from the ZIP central directory, `BuildManifest.plist` and `Restore.plist`)

| Entry | Role |
|---|---|
| `096-56462-077.dmg` (3.6 GB) | `OS`: the tvOS system volume, LZFSE inside a UDIF; a case-sensitive APFS volume of 6.1 GB, 5.7 GB used, 203,908 files |
| `096-56444-077.dmg` (79.7 MB) | `RestoreRamDisk` |
| `096-56456-077.dmg` (116 MB) | a second APFS restore image (`Restore.plist` lists it under `SystemRestoreImageFileSystems`); exact role still to verify |
| `Firmware/all_flash/DeviceTree.j42dap.im4p` | the device tree records of the board (see below) |
| `kernelcache.release.j42d` (19 MB) | the stock kernel in an IM4P container of type `krnl`; payload not examined, not needed if you build XNU |
| `Firmware/all_flash/iBoot...`, `iBSS`, `iBEC`, `LLB`, `sep-firmware...` | Apple boot chain / SEP; not used |
| `BuildManifest.plist`, `Restore.plist` | role map; `Restore.plist` gives the identity: `AppleTV5,3`, board `j42dap`, `BDID` 52 (`0x34`), `CPID` 28672 (`0x7000`, `t7000`), `SDOM` 1 |

`BuildManifest.plist` names one build identity: `j42dap`, build `20M73`, train `ParisG`,
`Customer Erase Install (IPSW)`.

## Local list and extract

```sh
python -m tools.ipsw list "$IPSW_PATH"
python -m tools.ipsw extract "$IPSW_PATH" \
    Firmware/all_flash/DeviceTree.j42dap.im4p --out build/ipsw
python -m tools.ipsw extract "$IPSW_PATH" BuildManifest.plist --out build/ipsw
```

The extractor works on a local ZIP. Remote range extraction is a future feature; the initial
survey used HTTP range requests to read the central directory without downloading 3.9 GB.

## Device tree

```sh
ipsw img4 im4p extract \
  build/ipsw/DeviceTree.j42dap.im4p \
  -o build/ipsw/DeviceTree.j42dap.bin
```

The IM4P payload is **not** a flattened device tree (no `0xd00dfeed`): it is LZFSE from byte 53
of the file, and it decodes to 97,416 bytes of records.
A record is a name, a big-endian length and a value; a length with bit 31 set introduces a path
such as `syscfg/MdlC`; the bytes of zeros between a name and its length are not understood.
It is read from the file on a Mac, with Apple's decoder and nothing else:

```sh
tail -c +54 build/ipsw/DeviceTree.j42dap.im4p | compression_tool -decode \
    > build/ipsw/DeviceTree.j42dap.bin
```

What the records say about the board (read on 2026-12-06):

| Property | Value |
|---|---|
| `name` (root) | `device-tree` |
| `target-type` | `J42d` |
| `target-sub-type` | `J42dAP` |
| `compatible` | `J42dAP`, `AppleTV5,3`, `AppleARM` |
| `model` | `AppleTV5,3` |
| `manufacturer` | `Apple Inc.` |
| `secure-root-prefix` | `md` |
| `firmware-min-capacity` | `0x4000` |
| `time-stamp` | `Tue Jun 27 20:43:22 PDT 2023` |
| `board-id`, `chip-id` | empty in the file; iBoot fills them (`0x34` and `0x7000` per `Restore.plist`) |

These are what a Pi ADT has to claim to be taken for an Apple TV HD (ADR 0003: an A8, `t7000`,
a 1080p UI); what XNU and launchd read is
the list of [the ios-sweet notes](research/2026-12-06-ios-sweet-notes.md), whose `mkadt.py` writes
the same kind of identity for an iPhone.
Do not expect an FDT, and do not copy Apple's hardware nodes: they describe a t7000.

## `OS` DMG

The `OS` entry is an LZFSE-compressed UDIF that holds a case-sensitive APFS volume.
On a Mac it mounts read-only, without any other tool, on macOS 14 and earlier:

```sh
unzip -j "$IPSW_PATH" 096-56462-077.dmg -d ../darwintv-apple/extract
hdiutil attach -readonly -nobrowse -noautoopen ../darwintv-apple/extract/096-56462-077.dmg
# -> /Volumes/ParisG20M73.J42dOS
hdiutil detach /dev/diskN
```

On macOS 27.0.1 the volume no longer mounts with `hdiutil attach` alone
(`hdiutil: attach failed - aucun système de fichiers montable`): attach the device without a file
system, then mount the volume:

```sh
hdiutil attach -readonly -nomount ../darwintv-apple/extract/096-56462-077.dmg
# -> /dev/disk21s1
diskutil mount readOnly /dev/disk21s1
# -> /Volumes/ParisG20M73.J42dOS
```

On Linux:

```sh
# one of:
dmg2img 096-56462-077.dmg os.img
7z x 096-56462-077.dmg -obuild/os
```

Then inspect the APFS volumes:

```sh
apfs-fuse os.img /mnt/apfs
```

What the volume holds (2026-12-06):

- `SystemVersion.plist`: `Apple TVOS`, `16.6`, `20M73`.
- `/sbin/launchd`: 524,640 bytes; 313 plists in `/System/Library/LaunchDaemons`.
- The shared cache in `/System/Library/Caches/com.apple.dyld/`: `dyld_shared_cache_arm64` split
  into subcaches `.01` to `.26`, with `.dylddata` and `.dyldlinkedit` files; 1.9 GB in all.
- `/Applications`: the home screen and the apps of the system, `PineBoard.app` among them, with
  `AppleTV.app`, `TVSettings.app` and `Setup.app`.
- `/System/Library/Extensions`: 12 bundles only (`IOHIDFamily`, `IOUSBHostFamily`,
  `IOUSBDeviceFamily`, `AppleHPM`, the AGX bundles and five others): the drivers are in the
  kernelcache, not on the disk.
- 138 frameworks, 1,040 private frameworks; in `/usr/libexec`: `amfid`, `backboardd`,
  `launchd_cache_loader`, `MobileGestaltHelper`.

The system volume is APFS, and Apple's APFS driver is not in the published XNU tree, so this
volume cannot be the root as it is: its files are copied into a root of our own.
The plan was an HFS+ root (`tools/rootfs/README.md`), with `ios-sweet/tools/mkiosroot.sh` as the
reference pipeline; ios-sweet builds an HFS+ root because the iPhone X it imitates has one.
The 3.6 GB root is never transferred over UART; see `docs/large-images.md`.

## Legal

The IPSW, device tree, kernelcache and userland are Apple's copyrighted material. Use them for
personal research; do not redistribute them. XNU is APSL-2.0. Nothing here is legal advice.
