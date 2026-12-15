# AI handoff

You are an AI agent picking up DarwinTV. This page tells you how to continue without guessing or
breaking the project.

## One branch, and where things live (2026-12-14)

At the author's word, after the close of the session of 2026-12-14: **the work is in one local branch,
`hil/pi5-bringup`.** No other local branch is kept.
What the six removed branches held is an ancestor of it, a head on a remote, or a tag:

| Ref | Commit | What it is |
|---|---|---|
| `hil/pi5-bringup` | its own head | the work: the patches, the bench, the documents. Private; `forgejo` is its backup |
| `public-pr13-2026-12-06` | `f6bd7b0` | the head of `Vincas94/darwintv#13`, the fork's `hil/pi5-bringup`. Nothing after it is public |
| `public-pr14-2026-12-08` | `66e44bc` | the head of the draft `#14`, the fork's `pi5-tvos-gpu` |
| `public-fork-home-2026-12-08` | `14c2b48` | the fork's `main`, its home page: `docs/legal.md`, `proofs.md` and `walls.md` live only there |
| `ready-pr13-ci-2026-12-14` | `ab34f61` | `f6bd7b0` plus the two fixes of the loader for the upstream's CI; was the branch `pr13/ci-loader` |
| `evidence-2026-12-08` | `4827c06` | the state shown to the legal review |
| `tvos-pause-2026-12-11` | `4b3aaca` | the commit the repository `darwin-pi5` (the route macOS) was imported from |

- **The fork's `hil/pi5-bringup` is the head of PR #13, at `f6bd7b0`:** the two branches of that name
  have diverged. A branch for a public pull request is built from `origin/main` or from a public tag,
  in a detached worktree (`git worktree add --detach /tmp/pr14 public-pr14-2026-12-08`), and pushed
  from there; the fork's home page is edited the same way from `github/main`. The push and the
  publication are the author's.
- **The kernel tree is derived.** `third_party/xnu` (ignored, branch `darwintv`, 84 commits off the
  remote) has the tree that `git am patches/*.patch` gives on `xnu-8796.141.3`: the same tree object,
  `a6a2a0d`, measured on 2026-12-14. The patches are the record.
- **On the author's disk**, outside the repository: `notes-loth/boot-sets/` (the two netboot sets to
  boot next), `notes-publish/` (the publication note and its scan), `notes-t3/` and `notes-lotf/` (the
  notes of past lots), `prelink/` (149 build directories of prelinked kernels, 2026-12-06 to 14),
  `root/` (the images), `extract/` (the kernelcache and the device tree of tvOS 16.6), and `backup/`
  (a copy dated 2026-12-10 of the two volumes of the card, `BOOT` and `TVOS`, and the bundle of the
  refs taken before the branches were removed).
  **The IPSW of tvOS 16.6 is no longer on the disk** (looked for on 2026-12-14): nothing derived from
  it is rebuilt without downloading it again.
  The route macOS has its own repository, outside the repository, and its own folders there
  (`macos27/`, `m5/`, `macos135/`).

## The work resumed behind two gates (2026-12-06, evening)

The author closed the work on 2026-12-06, had it published (the fork `elkir0/darwintv` and the
pull request `Vincas94/darwintv#13`, at `f6bd7b0`), and resumed it the same evening after
[the study of the GPU](research/2026-12-06-gpu-through-mesa.md):
[ADR 0012](decisions/0012-resume-behind-two-gates.md). The order is gate 1 (Apple's `launchd`
under QEMU within three or four sessions, then on the board, then a frame of Apple's interface
drawn by the processor), then gate 2 (the GPU through Mesa). A gate that is not passed within its
budget stops the work. A local `BNCH` is accepted. The register of the limits is
[`docs/limits.md`](limits.md), and the two legal ones do not move: this repository carries no
FairPlay, activation or DRM circumvention code, and nothing in it contacts an Apple server (L1, L2).
The new work stays on the author's Forgejo: nothing goes to the
public fork or to another repository without his go. He gave it once, on 2026-12-08: the work
since `f6bd7b0` as a separate draft pull request on `Vincas94/darwintv` (ADR 0012, third
amendment). `STATUS.md` counts the sessions spent on
G1a and carries the snapshot of the work; the session of 2026-12-14, on the hardware of the Pi 5, was
closed at the author's word.

**Gate G1a is passed** (2026-12-06, 23:01 Atlantic time, in session 1 of three or four): under
QEMU, Apple's `launchd` of tvOS 16.6 is process 1 and starts the daemons of tvOS. What the boot
still lacks is in `docs/patches.md`, "Apple's launchd on a root of tvOS", and in the P2 table
of `docs/open-questions.md`.

**Gate G1b is passed** (2026-12-07, 07:59 Atlantic time, in session 2): on the Pi 5, the same
`launchd` and its daemons, from a root of 616 MiB that the firmware reads from the SD card
behind the kernel (`docs/facts.md`, "The root of tvOS from the card"; `HIL_JOURNAL.md`, the entry
of 06:25). What made it: Apple's decompressor `AppleFSCompressionTypeZlib`, prelinked beside HFS+
(`scripts/build-tvos-qemu.sh`, a roots file of two lines: no patch of the kernel); the nine text
subcaches that must stay, `.25` and `.26`, stored compressed; `.07`, `.11` and `.19` as stubs
(`scripts/mktvosroot-g1b.sh`, `tools/tvosroot/dyldstub.py`). **G1c is next, and asks for the
driver of the card** (SDHCI) and for the root on the card itself: the daemons that draw link the
whole cache (1.59 GiB), and QEMU does not model that controller. The rules that stay: never cut
or delete a subcache of the dyld cache; a stub keeps the first 224 KiB of it; `.01`, `.23`,
`.25` and `.26` must be whole; build the loader of the bench with `LOAD_ADDR=0x00080000`; to
boot from the card, the netboot service stays uninstalled; TFTP carries 100 MB (the firmware ends
a read 30 s after its request), and the card is read in 29.5 s for the present payload (Q66).
The budget of G1c is six sessions, set by the author on 2026-12-07 (`PineBoard` on the HDMI
output being the goal he names), and that of gate 2 is six sessions, G2a being passed by the
third (ADR 0012, amendments).

**The third session (2026-12-07, 08:30 to 18:05) went to G1c: one of its six sessions is spent,
and the gate is not passed.** Done: the whole root of tvOS 16.6 is on the HFS+ volume `TVOS` of
the card (09:04: 7,528,020 KiB used, 162,197 files of the name and the size of the image's, the
28 files of the directory of the dyld cache of the same digest), and `BOOT` has its current
`README.txt`. The driver of the card (plan row 0049: patches 0049, 0050 and 0061) reads that root
on the board: the controller answers where the tree of the firmware says (SPI 273), `TVOS` is
mounted at boot +44.64 s and `launchd` says `hello` at +53.02 s, at 4.01 MiB/s, one block by CMD17
(`docs/facts.md`, "The card read by its driver on the board"; `HIL_JOURNAL.md`, the entry of 08:30).
The services of the display are in the tree (patches 0051 to 0060, from ios-sweet: `IOSurface` and
`IOMobileFramebuffer` on the framebuffer the loader hands over, a crash diagnostic, a sampler of
threads, a RAM root read-write, AMFI answering `csops`), and on the board their four test bands
are on HDMI (14:42: `logs/screen_20261207-144207.jpg`). **Three walls before a frame of Apple's:**
(1) on the root of the card, `launchd` runs `/sbin/mount -P 1` as pid 3 and its non-zero exit
panics the kernel; three knobs, each found by a boot, are the author's decision (Q70); (2) under
QEMU, on a RAM root that userland can write to (`dtv_root_rw=1`), `backboardd` stays up and
presents, but the frame is black: `PineBoard` waits on the data migration of tvOS, which does not
end. The migration is a chain, each link a defect of ours, read in the stack reports the
guest writes: the migrator of the keychain answers NO, with or without a key store, for a reason
not read (Q87); the kernel had no key store, and the one of ios-sweet is now built in (patch
0062, MIT: taken by 25 processes, 285 calls of 287 answered, on QEMU and registered on the Pi 5
at 17:57); the migration waits on `tccd`, which dies for a mode lost by the image of QEMU (Q89);
that mode restored, it waits on `accountsd` (Q88); a platform identity alone changes nothing
(measured); (3) that RAM root of the
interface (1,935 MiB used: a payload of 2.5 GiB) does not fit `BOOT`, a FAT32 volume of 1 GiB: a
repartition at the next pass of the card in the reader, and whether the firmware reads 2.5 GiB
from the card is not measured (Q66). The payload on `BOOT` still boots the RAM root of G1b, with
the kernel that has neither the driver nor the display: every boot of them on the board took the
kernel over TFTP. The card is written in the reader of the Mac only, at the level of files (`ditto`
from the image mounted read-only): this macOS has no `asr`, and the session has no `sudo`. A second
checkout, outside the repository (branch `display`, its XNU tree on the same series), held nothing
left to integrate; it was removed on 2026-12-14, its branch being an ancestor of `hil/pi5-bringup`.

**The fourth session (2026-12-07, 18:22 to 21:50; Claude took it over from ZCode at 21:05) is the second of G1c, and the gate is not passed.** On the board, from the root of the card made writable in memory (patches 0063 and 0064: `dtv_cow=1 dtv_root_rw=1`, nothing written to the card), every boot task of `launchd` passes and Apple's `backboardd` presents its first frame on HDMI at boot +324.57 s (`logs/uart_20261207-214048.log`): black, as under QEMU, while the data migration runs. What it took: the program of ours as `/sbin/mount` (Q70), `launchd_unsecure_cache=1` (`launchd_cache_loader` asks otherwise for an AMFI service of Apple's), and `_PanicOnCrash` renamed in the job cache of `launchd` too (`tools/tvosroot/nopanic.py`). The one wall left before a frame of Apple's is the migration (`accountsd`, Q88; the migrator of the keychain, Q87; Q91). Everything of that session is uncommitted until the author asks for a commit.

**The night of 2026-12-07 (Claude, alone at the author's request) read the chain that kept the frame black.** Under QEMU: the owners of the system volume written into the image (`tools/tvosroot/hfsowners.py`), a class of data protection answered on a volume without content protection (0065), one CPU and the per-CPU walks (0066), and a machine identifier of ours (`tools.payload pack --machine-identifier`, the author's decision at 22:53) carry the boot to `PineBoard`, which launches `Setup`, the first setup of tvOS; `Setup` waits on `lockdownd`, which waits on FairPlay. On the board the reads of several blocks (0067) bring `backboardd` to the display at +82.92 s. The tools of the night: `tools/dyldcache` (frames of the samples placed and named in the dyld cache), `tools/qemufb` (the screen of the QEMU guest), `scripts/tvosroot-card-owners.sh` (the owners on the card, with sudo); `launchd_log_serial=1` puts the log of `launchd` on the serial line.

If you pick it up, everything below still holds, and the bench of the author does not come with
it unless he hands it to you. QEMU is the test bed (`docs/building-xnu.md`); a board of your own
needs the harness of `hil_tools/` and the rules of "The bench" below.

## Read in this order

1. `STATUS.md` — what exists, what is blocked, the task queue.
2. `docs/facts.md` — canonical facts, sources, confidence.
3. `docs/open-questions.md` — what is unknown and how to answer it.
4. `AGENTS.md` — hard rules.
5. `ARCHITECTURE.md` and `docs/boot-flow.md`.
6. `docs/patches.md` — the kernel plan.
7. [The other ports of XNU](research/2026-12-06-comparable-projects.md) and
   [ADR 0010](decisions/0010-port-from-the-ecosystem.md) — what is ported and what is written
   again; [the study of the two roads for the root](research/2026-12-06-tvos-root-two-roads.md)
   and [ADR 0011](decisions/0011-the-root-for-tvos-two-roads.md).
8. `docs/hardware/test-rig.md` — fill in the actual hardware.

## Current state in one paragraph

XNU `xnu-8796.141.3` plus `patches/0001`–`0068` builds with Xcode alone, as the `BCM2712`
configuration of the Raspberry Pi 5 (`scripts/build-xnu.sh`), and it **boots on a real Pi 5 to
a root shell** since 2026-12-06 09:43: through our loader, fetched over the network from the
PiKVM, it prints its banner, takes its timer interrupt and, since 18:46, the receive interrupt of
its console through a GICv2 driver of pexpert (0041, 0042: the first shared peripheral
interrupt of the BCM2712 taken by our kernel on the board), registers its
platform expert, mounts a FAT RAM disk as root, and its `launchd` runs four test programs
(fork, exec, a pipe, threads) before the shell `dtv# `. Since 10:41 the kernel needs no help
for FP/SIMD (0035, its own `isb`, validated with a loader that enables nothing) and since 10:43
it has a PRNG of its own (0036, the first patch ported from `ios-sweet` under ADR 0010),
and 0037 and 0038 give the prelinking kit the two exports it looks for (gate B0 of ADR 0011
passed on the host). Gate B1 stands at the node `/options`: `BNCH` of our own is written (Q53 closed at 21:22)
and so is `/product`, but `AppleImage4` asks for the NVRAM next, which XNU will not serve
without a bank in Apple's format. The evening took Road A instead, with Apple's closed HFS+ of
the kernelcache prelinked alone (0043): **under QEMU, Apple's `launchd` of tvOS 16.6 is process
1 and starts the daemons of tvOS since 23:01 (gate G1a passed)**, on a pruned copy of the
system volume made by a plain user, with patches 0044 to 0047 (`docs/patches.md`, "Apple's
launchd on a root of tvOS"). With the key `_PanicOnCrash` of the jobs renamed
(`tools/tvosroot/nopanic.py`) and the sandbox policy of 0048, that boot runs for five minutes:
49 daemons spawned, `PineBoard` and `backboardd` starting and leaving. Since 2026-12-07 07:59
that `launchd` and its daemons run on the Pi 5 too, from a root of 616 MiB read from the card
(gate G1b). Since 12:50 the
kernel has the whole memory of the board (Q37 closed: a window of `0xfd000000` from the kernel's
base, the hole between the banks withheld by 0039, 255,606 free pages). The
loader reads the firmware's tree alike everywhere and reports PSCI (`smc`), the four cores, the
interrupt of the console as the firmware's tree gives it (INTID 153) and the banks, while
the ADT gives the console SPI 120 (INTID 152) since 18:46: on the board the line of the UART is
not where the trees say (Q54); no secondary core enters it (Q39 closed at 10:58). The framebuffer that the EEPROM bootloader sets (`0x3f400000`, 1920×1080, over the
network) is live on HDMI after the handoff: the test stub painted four bands there at 11:11, the
first frame of the bench; `start4.elf` is never loaded. The framebuffer is in no node of the
tree: the loader reads it in the log of the bootloader (`/chosen/log`, records of 12 bytes of
header and text) and fills `boot_args.Video`; since 14:07 the console of the kernel is on HDMI
with a boot line `serial=2` (the serial line keeps the input), without a patch of the kernel.
Since 2026-12-07 14:42 the services of the display are in the kernel and their test pattern is on
HDMI; userland has not reached them on the board (Q70).
Under QEMU `virt` the same kernel runs the same image to the prompt at boot +0.55 s. The kernel
has one CPU, the interrupts of the timer and of the console, the whole memory of the board (`dtv-page` wrote and
read 2.5 GiB of it on the board at 13:44), no entropy source measured (Q49), and no driver for
the SD card, HFS+, HID or RP1; the bench types into the shell of the board (`hil-uart --send`, Q38 closed).
No tvOS root exists; the IPSW of tvOS 16.6 is on the bench Mac (outside the repository, never
committed), verified and inventoried (`docs/ipsw.md`). Two roads are open for its root
([the study](research/2026-12-06-tvos-root-two-roads.md)): Road A copies the system volume
into an HFS+ root of our own (ADR 0010, point 5); Road B prelinks Apple's own kexts from the
kernelcache, as UniXNU does. [ADR 0011](decisions/0011-the-root-for-tvos-two-roads.md) tries
Road B behind the gates B0 to B3 and keeps Road A whole; it is proposed, for Anthony to
confirm. The kernelcache was built from `xnu-8796.143.1`, not from our pin: a measured risk,
carried by the gates. The notes of 2026-12-06 under `docs/research/` say what to take from each
port, and `make refs` clones them.

Mission M3 (2026-12-10 to 11, [the note](research/2026-12-11-m3-macos-card.md)) then moved the macOS
route and left three things behind it. The console input never stopped working: `serial=` is a mask
and bit 1 is the input, so `serial=1` — the default of M2r's payloads — is a port with no reader; the
bench's line is `serial=3` now (Q106 closed, `docs/facts.md`). The multi-user half of the same card
runs twenty `launchd` boot tasks on the board and stops at `EndpointSecurity` (2026-12-11, 06:13,
`logs/uart_20261211-061256.log`); that wall is counted — 1,087 kernel symbols needed, 919 exported,
168 not. A review the same day corrected what M3 concluded from that count: the 151 `_RESERVED*`
slots are macOS's vtable ABI (an embedded build declares no padding, `OSMetaClass.h:165-169`), the
seventeen macOS entry points are an export patch and two shims, and `availability.pl` is in the
bench's overlay SDK, so road (a′) of Q107 — a kernel of ours with padding and macOS's container
alignment, macOS's own HFS+, a `__PLK_*` prelinker of ours — needs no `PLATFORM=MacOSX` and no new
SDK; it is mission M4. The intermittent `Kernel data abort`
at `IODTGetCellCounts+0x28` is a device-tree entry whose `copyParentEntry(gIODTPlane)` answers NULL:
patch 0093 ends the walk there and prints one line naming the entry, patch 0094 counts what the boot
reads from the disk (`sysctl dtv.disk`). `tools.cardimage` writes the image of a whole card (MBR, `p1`
FAT32, `p2` HFS+), `scripts/mkcard-macos.sh` fills it from the repository's pieces, and under QEMU the
kernel takes `rd=disk0s2` out of that image, prints the master boot record's two entries, mounts the
HFS+ root read-write and gives `-sh-3.2#` — the root of macOS from a disk, not from a ramdisk. The
multiuser line still stops at `EndpointSecurity`: the kext is `com.apple.iokit.EndpointSecurity`, Apple
publishes no source for it, and the prelinker refuses to lay our kernel's code beside the system
collection's kexts. The real Pi 5 has not booted any of this yet: the bench's PiKVM did not answer on
the night of 2026-12-11 and the card is in the Mac's reader.

## Hard rules (short version)

- **Never commit Apple binaries.** No IPSW, DMG, kernelcache, IM4P payload, device tree, userland,
  keys or certificates. The IPSW and what is extracted from it stay outside the repository: a test
  refuses any `.ipsw`, `.dmg` or `.im4p` file under its root, ignored or not.
- **This repository carries no FairPlay, activation or DRM circumvention code**, and nothing in it
  talks to Apple's servers.
- **Do not invent facts.** Every address, clock, IRQ or register claim needs a row in
  `docs/facts.md` with a source and confidence.
- **Copy no code without a licence** (ADR 0010). `ios-sweet` (MIT) and
  `Inokinoki/xnu-bcm2711-hackintosh` (Apache-2.0, on our tag) are ported with their notice and
  their upstream number; `xnu-on-pi` declares no licence, so it is
  read and written again, and so are HakiOS (MIT, and APSL-2.0 for its kernel parts) and UniXNU
  (BSD-2-Clause-Patent). What their code says of the Pi 5 is a lead at confidence `C` until the
  device tree, a datasheet or a serial log confirms it.
- **Do not run destructive hardware commands.** No `dd` to a device, no EEPROM writes, no
  repartitioning without an explicit human confirmation. The one EEPROM write of the project was
  made on 2026-12-05; never run `rpi-eeprom-update` on the Pi 5 of the bench.
- **QEMU before hardware.** If a change cannot be tested under QEMU, say exactly what hardware
  test is required.
- **Kernel changes go in `patches/`**, one logical change per patch, exported with
  `git format-patch`.
- **Do not change the XNU pin** (`xnu-8796.141.3`) without an ADR.
- **Do not add a dependency** without updating `pyproject.toml`, `scripts/bootstrap.sh`, and CI.

## The bench

The bench is a Pi 5 (the DarwinTV card in its slot since 2026-12-06; the owner's NAS card,
NasPi, is out of the board), a PiKVM that serves DHCP and TFTP and captures the UART and the
HDMI, and one smart plug. `hil_tools/README.md` is the reference; `HIL_JOURNAL.md` holds every
run. What an agent must know before the first command:

- Everything that identifies the bench is in the gitignored `hil_tools/hil.env`. Never edit the
  user's `~/.ssh/config` or `~/.ssh/known_hosts`.
- The EEPROM tries the network first: whatever the PiKVM's TFTP root serves as `kernel8.img`
  replaces the card's boot. So a run starts with `./hil_tools/hil setup` and ends with the TFTP
  root emptied (`./hil_tools/hil-deploy --empty`: no `kernel8.img`, no armstub),
  `./hil_tools/hil setup --uninstall`, and the plug off (`./hil_tools/hil-power off --wait-sd 0`).
- `hil-uart` is started at least 4 s before the plug is acted on; `hil-power cycle` keeps the
  plug off for at least 3 s; `hil-power off` shuts the NAS OS down over SSH first, and needs
  `--wait-sd 0` when a DarwinTV image is running.
- To type into the board: `hil run --settle 4 --wait-sd 0 --send 'dtv-fork\r' --at 52`, the
  delay counting from the start of the capture (the prompt of the FAT image is at boot +40.6 s
  over the network). The text typed is recorded as `>> sent` lines; `--expect` reads the lines
  of the DUT only.
- `./hil_tools/hil-deploy` with no argument deploys `build/netboot/darwintv`: always name the
  set (`./hil_tools/hil-deploy --help`).
- Two cards exist. The NAS card (NasPi) must keep working: never run `rpi-eeprom-update` on that
  board. The DarwinTV card (prepared 2026-12-06: `configs/pi5/config-sdcard.txt`,
  `configs/pi5/SD_CARD_README.txt`) boots the loader and a known-good payload from its FAT32
  volume when the network boot fails. **Since 2026-12-11 there is no tvOS card any more**: the
  DarwinTV card was rewritten as a card of macOS (5,047,844,864 bytes, `p2` holding the root of
  13.5), its two former volumes copied file by file to a backup outside the repository
  (`backup/card-darwintv/{BOOT,TVOS}`), and that card is in the Pi 5. A tvOS
  root for the bench is rebuilt with `scripts/mktvosroot.sh` and `scripts/mktvosroot-g1b.sh`, and
  its boot line carries `dtv_cow=1 dtv_root_rw=1` (`docs/facts.md`, "The line of the next tvOS
  card"). Read the UART at the start of a session to know what is in the board.
- On 2026-12-10 at 23:02 neither the PiKVM (192.0.2.152) nor the plug (192.0.2.29) answered
  from the Mac; on 2026-12-11 at 05:14 both did, and the card was written with the macOS image
  (`card-macos-5g-m7.img`) and booted on the board to `-sh-3.2#` (see `HIL_JOURNAL.md`, 05:14 to
  05:58). Its two tvOS volumes were copied file by file, outside the repository, to
  `backup/card-darwintv/` (`BOOT`, `TVOS`) before the write; a card read back
  after a `dd` is checked with `tools.cardimage --verify` **and** by comparing the files, because
  macOS auto-mounts the volumes and writes a `/.fseventsd` on the HFS+ one.
- The loader is built at `0x80000` for the stock path of the firmware
  (`make -C bootloader BOARD=pi5 LOAD_ADDR=0x00080000 BUILD_NAME=pi5-0x80000`).

## Definition of done

For a code change:

- `make check` passes.
- `make loader BOARD=pi5`, `BOARD=qemu-raspi4b`, and `BOARD=qemu-virt` build.
- New host code has a test; new C code is `clang-format` clean and builds with `-Werror`.
- The change is documented in `CHANGELOG.md`; a milestone change updates `ROADMAP.md`.

For a fact/research change:

- A row in `docs/facts.md` with source and confidence.
- If the fact is `C`, an entry in `docs/open-questions.md` with a test.
- If it is a decision, an ADR in `docs/decisions/`.

## How to answer a question

1. Check `docs/facts.md` first.
2. Check `docs/open-questions.md` — someone may have tried it.
3. Check the notes under `docs/research/`: another port may have solved it.
4. Prefer a primary source: DTS line, datasheet, XNU source, measured serial log, inspected file.
5. If you cannot answer, add/keep it in `docs/open-questions.md` with a concrete test. Do not
   invent a number to "unblock" yourself.
6. If a source contradicts a fact, fix the fact and note the contradiction in the commit.

## Where to write

- New research: `docs/research/YYYY-MM-DD-short-title.md`, and a line in the navigation of
  `mkdocs.yml`.
- New fact: `docs/facts.md`.
- New unknown: `docs/open-questions.md`.
- New decision: `docs/decisions/NNNN-title.md` and the index.
- New hardware detail: `docs/hardware/pi5.md` + `docs/facts.md`.
- A run on the bench: `HIL_JOURNAL.md`.

## Testing protocol

- L0: `pytest`, `ruff`, `shellcheck`, `clang-format`, `mkdocs --strict` (`make check`).
- L1: QEMU `virt` with the `BCM2712` kernel: the shell of `tools/init/rootfs.img` is the
  regression test of the kernel (`docs/building-xnu.md`).
- L2: Pi 5 over TFTP, UART capture, power cycle (`docs/network-boot.md`).
- L3: driver-specific hardware runs, batched, with logs.
- L4: full tvOS `PineBoard`, milestone only.

See `docs/testing.md` for the exact commands.

## Safety and legal

- 3.3 V only on the debug connector; no VCC.
- Keep a known-good payload slot and a bootable SD fallback.
- Do not distribute Apple firmware/userland; see `NOTICE`, `THIRD_PARTY_LICENSES.md`, `docs/tvos.md`.
- Nothing here is legal advice.

## If you are stuck

Record the question in `docs/open-questions.md`, state what you tried, and leave the repo in a
building state. A precise unknown is more useful than a confident guess.
After five boots that fail on the same panic or the same hang, stop patching blind: compare
with the Linux sources of the Pi 5 and with the reference ports, instrument, and write it down.
