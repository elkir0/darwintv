# Changelog

All notable changes to this project are documented here.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

Branch `hil/pi5-bringup`, 2026-12-06 to 2026-12-08:

### Fixed (the loader under the compilers and the smoke job of the CI, 2026-12-14)

- `bootloader/src/adt.c`: `name_equal()` ended with a read at index 32 of a name of 32 bytes at most
  (`return name[ADT_NAME_MAX] == '\0';`), which the cross compilers of the CI refuse (`src/adt.c:25:20:
  error: array subscript 32 is outside array bounds of 'char[5]'` with GCC 15.2.0 on linux/arm64, then
  the same with `'char[32]'`): the jobs `bootloader` and `qemu smoke` failed there. The names are equal
  when the 32 bytes match and `name` has not ended in them: the function returns 1.
- `bootloader/src/boot.c`, `fdt.c`, `main.c`: the job `qemu smoke` boots the loader of `virt` (`-m 2G`,
  RAM from 0x40000000) with a payload packed by the defaults of the tool (`--phys-base 0x03000000`, the
  base of the Pi 5, whose RAM starts at 0). The loader copied the ADT of that payload to 0x3008000,
  outside the RAM, walked what it read back, and faulted on a read at 0xc0000020. `fdt_base_in_ram()`
  says whether a bank of `/memory` holds the base, and `boot_handoff()` refuses one outside every bank
  ("load error: kernel base is not in the RAM the firmware describes") before it writes anything; the
  loader prints "payload valid" once the payload is checked, the third line the job reads. The boot of
  the job on the Mac (QEMU 11.1.0, TCG): the three lines are found, then the refusal, and no fault. Two
  tests in `tests/test_loader_fdt.py`.

### Added
- **Gate G2b, 2026-12-08: CoreAnimation of tvOS draws the boot screen through the GPU of the Pi 5.**
  ADR 0013's four steps in one session: HakiOS's Metal device (`tools/gpu/metal/`, APSL-2.0) and its
  AIR front end on our Mesa (`tools/gpu/air/`, `libdtv-air`, MIT) answer the Metal of tvOS 16.6; under
  QEMU `backboardd` composes through them and `softpipe`, then on the Pi 5 through `v3d`, the logo
  and its bar on HDMI at 16:58 (`HIL_JOURNAL.md`, the entries of 06:40 and 14:20). For `v3d`:
  Mesa patches 0007 (the 5551 formats with alpha on top) and 0008 (`lower_flrp16`); constant buffer
  n at slot n + 1; 8- and 16-bit values widened; the IO of every stage left to v3d. Kernel patches
  0072 (`dtvmetal=2` names our device at start) and 0073 (`dtv kill:`). The device answers no to
  tile shaders and to the GPU families Apple2 to 9, and the library serves Apple's private formats
  550 and 551; `scripts/tvosroot-card-metal.sh` puts the bundle and the library on the card
  (delegated to AGY Neon, reviewed); probes switched by boot-args (`dtvmetal_sync`, `_white`,
  `_stderr`, `_v3d_debug`). The kernel used on the board also carries the scaler of the `Setup`
  session, not yet a patch.
- **Gate G2a, 2026-12-08: the GPU of the Pi 5 clears the HDMI frame through Mesa.** A probe of the GPU
  in the test payload of the loader (`bootloader/test/gpuprobe.c`; Q56 closed: the firmware's mailbox
  answers with no `start4.elf`, V3D 7.1 wakes at the firmware's clock); a driver of the GPU in the
  kernel, `DtvV3D` (`dtvgpu=1`: one GPU address space, buffer objects, synchronous submissions, the
  HDMI framebuffer as buffer object 1); `dtvfb_hold=1` for the display; Mesa's gallium `v3d` built
  for tvOS arm64 over a libdrm of ours that talks to IOKit (`tools/gpu/`, `scripts/build-mesa.sh`);
  `tools/tvosroot/addjob.py` and `scripts/tvosroot-card-gpu.sh` to put a job of ours on the card.
  On the board `dtv-v3d-clear` clears 1920×1080 in 7.8 ms. The loader now reads the framebuffer
  statement when it is the last record of the firmware's log. Delegated to AGY Neon, reviewed.
- **The night of 2026-12-07: from a black frame to the first setup of tvOS, under QEMU, and the wall of
  FairPlay.** `tools/tvosroot/hfsowners.py` writes the owners of the system volume into the catalog of
  an image (`accountsd` could not write its home); patch 0065 answers a class of data protection asked
  of a volume without content protection (`installcoordinationd`); patch 0066 empties the walks of the
  secondary per-CPU slots with one CPU (a panic in `mbuf_drain_locked()`); `tools.payload pack
  --machine-identifier` carries a machine identifier of ours, the author's decision (`configd` waited
  forever in `gethostuuid()`, `lockdownd` on `configd`, `PineBoard` on `lockdownd`). Then `PineBoard`
  launches `Setup`, which waits on `lockdownd`, which waits on FairPlay; going further is DRM
  circumvention, for the author to decide (Q40). Patch 0067 reads the card by CMD18 (on the board
  `backboardd` opens the display at +82.92 s instead of +266.35 s). Tools: `tools/dyldcache`,
  `tools/qemufb`, `scripts/tvosroot-card-owners.sh`. Patch 0068 gives `watchdogd` an `IOWatchdog` of
  ours that arms nothing (ios-sweet 0040, 0045, MIT): it no longer dies (Q62). Delegated to AGY Neon
  and Mistral Large, reviewed.
- **On the Pi 5, every boot task passes and `backboardd` presents (2026-12-07, 21:40):** from the
  root of the card, with the kernel through 0064 over TFTP, `dtv_cow=1 dtv_root_rw=1
  launchd_unsecure_cache=1 rd=disk0s2`, the system keybag on `TVOS` and the job cache renamed:
  `System Keybag loaded`, `Early boot complete` at boot +89.35 s, and `backboardd` presents its
  first frame on HDMI at +324.57 s. The frame is black while the data migration of tvOS runs
  (Q76): gate G1c is not passed (`logs/uart_20261207-214048.log`).
- **The root of the card writable in memory (2026-12-07, patches 0063 and 0064, ours):**
  `dtv_cow=1` makes the disk of DarwinTV keep what is written in memory, in chunks of 4096 bytes,
  and never write the medium; `dtv_root_rw=1` mounts that root read-write. `tests/test_dtv_cow.py`
  builds the layer from the patches on the host, under the sanitizers. With it `tzinit` passes,
  which a read-only root stopped.
- **`launchd_unsecure_cache=1` (2026-12-07, night):** `launchd_cache_loader` asks for the service
  `AppleMobileFileIntegrity`, which our kernel has not, unless that boot argument is given (the
  road of ios-sweet); `tools/tvosroot/nopanic.py` now renames `_PanicOnCrash` in the job cache
  `System/Library/xpc/launchd.plist` too, which `launchd` reads in that mode: without it, the third
  death of `watchdogd` panicked the kernel.
- **The property of the tree for the keybag of the root (2026-12-07, evening, Q94):** on the
  board, the boot task `keybag` of `launchd` fails for want of `/private/var/keybags/systembag.kb`
  and asks a reboot into recovery. The author chose the road of ios-sweet (MIT): a system keybag
  of ours on the root. **Under QEMU the file alone passes the boot task**, the tree of the guest
  holding no `/defaults` (`logs/qemu_20261207-s4q-d-disk-keybag.log`); the next wall is `tzinit`,
  on a read-only root. `scripts/tvosroot-keybag.sh` writes the file on a root mounted on the Mac
  (`--check`, `--remove`), as `scripts/tvosroot-mount-shim.sh` does for the mount program, and
  `tools.payload pack --no-effaceable-storage` puts `/defaults/no-effaceable-storage` in the tree
  (`tools/adt/adt.py`), as the reference carries it: what it changes on the board is not shown.
  No such file is on the card: it goes there after the rehearsal under QEMU.
- **The modes of a root of tvOS given back (2026-12-07, evening, Q89):** two copies lose bits of
  the modes of the system volume of the IPSW: a root copied without its modes loses the write bits
  of the group and of the others, and `ditto` by a plain user drops the set-user-ID, the
  set-group-ID and the sticky bit. `scripts/mktvosroot-display.sh`, the builder of the root of the
  display, now in the repository, ends with a pass of `tools/tvosroot/tvosroot_display.py`
  (`tvos-root-display-d3.img`: 0 of 102,769 shared entries differ from Apple's volume), and
  `tools/tvosroot/tvosroot_verify.py` compares an image with its sources. **On the card**, with it
  in the reader: 5,999 entries changed, 0 differing after; the loader and the kernel through 0062
  in `BOOT`, the root being read from the card (`configs/pi5/SD_CARD_README.txt`).
- **A program of ours in place of Apple's `mount` on a root of tvOS (2026-12-07, evening, Q70):**
  tvOS 16.6 has no shell, so the two scripts of the OnePlus port cannot run there;
  `tools/init/shim_mount.c` (`make -C tools/init shim`) answers 0 to `mount -P` and gives every
  other call to Apple's `mount`, renamed `mount.real`; `scripts/tvosroot-mount-shim.sh` installs
  it on a root mounted on the Mac and puts Apple's file back with `--remove`. `launchd` reads the
  identifier of the signature of each boot task and stops the machine when it is not Apple's, so
  the program is signed ad hoc `com.apple.mount`. Under QEMU, on the root of a disk, the boot goes
  on through ten boot tasks to `keybag`, which fails for want of the system keybag and of a SEP:
  the next wall, for the author to decide. **Closed:** Q66: the ramdisk of the firmware has 653 MiB
  of room, the root of the interface cannot come by it.
- **A new reference (2026-12-07), asked by the author: macOS 27.3 on a OnePlus Pad 2 Pro**
  (`yzddmr6/onepluspad-2pro-macos`, BSD-2-Clause-Patent for its own code): another XNU
  (`xnu-12377`), macOS where we run tvOS, a tablet where we have a Pi. It answers the boot tasks
  of `launchd` with two scripts over the root, gives its machine an identity at each boot and
  carries a key store in software. `scripts/fetch-refs.sh` clones it;
  `docs/research/2026-12-07-oneplus-pad-2pro-macos.md`.
- **AppleKeyStore, a store of ours in software (2026-12-07, patch 0062, from ios-sweet 0038,
  MIT):** the service Apple's userland asks for the keybags, built in: it says on the console that
  it is software, with no hardware key store behind it, and logs each call (`dtv aks:`). The
  selector map was read again on tvOS 16.6. Under QEMU 285 calls of 287 are answered, from 25
  processes; the data migration ends no more than without it (it stops on `tccd`, then on
  `accountsd`: Q76, Q87, Q88). On the Pi 5 (17:57): registered at boot +49.57 s; no call before
  the boot task `mount -P 1` panics (Q70).
- **The disk of DarwinTV and its driver (2026-12-07, patches 0049, 0050 and 0061):** the microSD
  card as a block device with its MBR slices, read-only, and as the root (`rd=disk0s2`: under QEMU,
  behind a fake host, the second partition is mounted and `launchd` says `hello`); the SD Host
  Controller of the BCM2712 behind the slot, written from the two specifications, by PIO, one
  block by CMD17; the node of the controller in the ADT; `sdhstrate=<MiB>` measures the rate.
  **On the Pi 5 (13:46):** the controller answers where the tree of the firmware says, the card is
  identified at boot +44.44 s, `TVOS` is the root at +44.64 s and `launchd` says `hello` at
  +53.02 s; 64 MiB read in 15.955 s (4.01 MiB/s), no error; one block failed its CRC at 25 MHz
  in a later boot and the driver fell back to 12.5 MHz (Q86). With a root on a block device,
  `launchd` runs `/sbin/mount -P 1` and its exit panics the kernel: Q70.
- **The display (2026-12-07, patches 0051 to 0060, from ios-sweet):** `IOSurface` and
  `IOMobileFramebuffer` on the framebuffer the loader hands over (the loader reads a
  `simple-framebuffer` node of its tree; `/chosen/display-scale` and `/arm-io/disp0` in the ADT);
  a crash diagnostic on the console (`dtvcrash=1`, `dtvcrashscan=`), a sampler of threads
  (`dtvsample=`), a RAM root read-write (`dtv_root_rw=1`), and AMFI answering `csops` with the XML
  entitlements (two null hooks panicked at 331 s). Under QEMU, on a RAM root that userland can
  write to, `backboardd` stays up, creates its surfaces and presents: a black frame while
  `PineBoard` waits on the data migration (Q76, Q77). **On the Pi 5 (14:42), with
  `dtvfb_pattern=1`, the four bands of the service are on the capture of HDMI**:
  `logs/screen_20261207-144207.jpg`. Nothing of Apple's interface is drawn yet (G1c).
- **The loader takes a root behind the payload** (2026-12-07): the file the firmware loads as
  its ramdisk is the packed payload, then the image of a root at the next multiple of 16 KiB.
  The loader reads `/chosen/linux,initrd-start` and `-end` whatever their width (4 or 8 bytes
  each: the firmware of the bench does not write two cells), names what follows the payload
  as `/chosen/memory-map/RAMDisk`, withholds it through `/chosen/reserved-ranges`, and copies
  nothing. Under QEMU, on a guest whose RAM is backed by a file, XNU mounts that root as `md0`
  and the daemons of tvOS start (`logs/qemu_20261207-g1b-q2.log`); on the board the region is
  read (`initrd: 0x0000000008000000+0x0000000000100000`). 138 tests on the reader of the tree.
- **Gate G1b passed on the Pi 5 (2026-12-07, 07:59):** Apple's `launchd` of tvOS 16.6 is
  process 1 on the board and its daemons run: at boot +106.8 s at the latest,
  `(system/com.apple.notifyd [49]) <Notice>: service state: running`, with `configd`, `logd`,
  `remoted`, `mediaserverd` and `distnoted.xpc.daemon`; `notifyd`, `distnoted.xpc.daemon` and
  `timed` up at the end of a capture of 330 s, and in a second boot (`HIL_JOURNAL.md`, the entry
  of 07:59). The firmware reads `payload.bin` (651 MiB: the kernel, then the root) from the SD
  card in 29.5 s, at `ramfsaddr=0x06000000`, with the netboot service uninstalled.
- `scripts/mktvosroot-g1b.sh`: a root of tvOS of 616 MiB for that file: nine text subcaches of
  the dyld cache, `.25` and `.26`, whole and stored compressed; `.07`, `.11` and `.19` as stubs;
  outside the cache, the files of 1 MiB or less.
- `tools/tvosroot/dyldstub.py`: a stub of a subcache that keeps its size, its first 224 KiB
  (the table of its images), its code signature and the ranges asked for; tests.
- Apple's `AppleFSCompressionTypeZlib` prelinked beside HFS+ (`scripts/build-tvos-qemu.sh`, a
  roots file of two lines): the kernel reads the files stored compressed by
  `ditto --hfsCompression`; no patch of the kernel.
- `configs/pi5/config-sdcard.txt`: `ramfsaddr=0x06000000`; `configs/pi5/SD_CARD_README.txt`
  describes the card as it boots. Q59 and Q64 closed; Q65 and Q66 opened.
- **Measured for G1b in the first session (2026-12-07, before 01:00):** the firmware of the bench
  refuses its ramdisk in the upper bank (`ramfsaddr=0x40000000`: `Failed to load ... initramfs
  disabled`) and keeps it in the lower bank, about 948 MiB of room; the cache of dyld of the
  root is 1.59 GiB and dyld refuses it with any subcache missing or cut; HFS+ has no sparse
  file, and a compressed file asks for a decompressor that the kernel does not carry
  (`unregistered type 8`). Three routes left (Q59, Q64). Eight boots were spent on one
  configuration, a script having pushed each trial under its own name.
- The budget of gate 2: six sessions, G2a being passed by the third (ADR 0012, amendment).
- The budget of gate G1c: six sessions, set by the author on 2026-12-07 (ADR 0012, second
  amendment).

- **Gate G1a passed under QEMU (2026-12-06, 23:01): Apple's `launchd` of tvOS 16.6 is process 1
  and starts the daemons of tvOS** — `Successfully spawned watchdogd[28]`,
  `service state: running`, and the daemon's own `watchdogd: ERROR: failed to discover watchdog
  KEXT service`; more than 25 daemons in the first 37 seconds, `PineBoard` and `backboardd` exec'd
  and crashing, the boot ending on `watchdogd[68] exited`. Four patches of the kernel, one boot
  each: 0044 the shared cache of a root made by a plain user maps; 0045 the SHA-1 of the kernel
  image (ours, from FIPS 180-4, checked against CommonCrypto on the host); 0046 the files of such
  a root reported as root's; 0047 AMFI with entitlements and the binaries of the root as platform
  binaries (ios-sweet 0035 and 0036, MIT). In session 1 of the three or four allowed
  (`docs/patches.md`, "Apple's launchd on a root of tvOS").
- XNU 0048, a policy named `Sandbox`, which runs without one (ios-sweet 0050, MIT), and
  `tools/tvosroot/nopanic.py`, which renames `_PanicOnCrash` in the job plists of the root (the
  idea of a tool of ios-sweet): under QEMU the boot of tvOS then runs five minutes without a
  panic, 49 daemons spawned, `PineBoard` and `backboardd` starting and leaving (23:32).
- The recipe of that boot, in three scripts: `scripts/mktvosroot.sh` (the pruned copy of the
  system volume, outside the repository), `scripts/build-tvos-qemu.sh` (the kernel of the tree
  prelinked with HFS+, packed for 4 GiB of guest RAM) and `scripts/boot-tvos-qemu.sh` (the RAM
  of the guest backed by a file, the root at `0x90000000`).
- On the way, a fact corrected: the ceiling of 64 MiB on a payload is the loader's own
  (`PAYLOAD_MAX_SIZE`), not a limit of QEMU's `-initrd`.

- `BNCH`, the boot nonce hash, a value of our own in the ADT: 48 bytes, the SHA-384 of one
  sentence of ours, a property of the node `/chosen/manifest-properties` and not of `/chosen`
  (the first boot with it in `/chosen` panicked as before; the kext reads it in that node, a
  length of 48 in and out). ADR 0012, point 4. Under QEMU the prelinked `AppleImage4` passes
  the nonce (Q53 closed) and asks next for a node `/product`, then for a node `/options`: gate
  B1 continues one boot at a time (`docs/patches.md`, "Under QEMU, the gate resumed").
  `MANIFEST_PROPERTIES_OF_OURS` in `tools/adt/adt.py`; one test more in `tests/test_adt.py`.
- XNU 0043, mockfs claims only a device that holds a Mach-O (the part on mockfs of ios-sweet
  0026, MIT): `vfs_mountroot()` calls every file system of `vfsconf` in the order they
  registered, and mockfs, built into the image, took any device before a file system that came
  as a kext. With it, **Apple's closed HFS+ of the tvOS 16.6 kernelcache, prelinked by the kit as
  its only component, mounts a case-sensitive HFS+ volume of ours as the root under QEMU**:
  `hfs: mounted DTVROOT on device b(1, 0)`, then fork, exec, a pipe, threads and the shell from
  the files of that volume (2026-12-06, 21:50 and 21:53). That is Road A's root with no port of
  the open-source HFS+, and without the closure of APFS (AppleImage4, CoreTrust,
  AppleEffaceableStorage). `make -C tools/init root-hfs.img` (`tools/init/mkhfsroot.sh`).
  Measured on the way: the loader takes a payload up to 64 MiB only.
- An empty node `/product` in the ADT: `AppleImage4` looks it up by its path and stops with
  `ENODEV` without it ("failed to get ephemeral data mode property: 19"); with it, the boot
  under QEMU passes that demand and stops on the next, the node `/options` ("unexpected nvram
  read return: 19"). One test more.
- The branch was published on 2026-12-06: the fork `elkir0/darwintv`, the pull request
  `Vincas94/darwintv#13`, and a note to each project this one read.
- A study of the GPU of the Pi 5 through Mesa (`docs/research/2026-12-06-gpu-through-mesa.md`):
  what HakiOS, UniXNU and `metal2vulkan` built, with sizes and licences; what Mesa and Linux have
  for this GPU; the node of the GPU in the firmware tree; what nobody has.
- ADR 0012: the work resumes behind two exit gates, gate 1 Apple's userland drawn by the
  processor, gate 2 the GPU through Mesa. A local `BNCH` is accepted (Q53 decided); Q56 to Q58
  opened; the rows of the GPU and of the IOMMU in `docs/facts.md` and `docs/hardware/pi5.md`.
- XNU 0041, the entry of the IRQ gives each shared peripheral interrupt of the GIC to the handler
  installed for its ID (`pe_gicv2_configure()`, `pe_gicv2_install()`, `pe_gicv2_enable()`,
  `pexpert/pexpert/arm/gicv2.h`; `GICD_IGROUPR` is never written for an SPI), and 0042, the
  receive interrupt of the PL011 feeds the console's input (a buffer of 1024 bytes that the
  poll reads first; `uartirq=0` keeps the console polled). `Board.uart_spi` in `tools/adt/adt.py`
  gives `uart0` its `interrupt-parent` and `interrupts`. Under QEMU: `armed: INTID 33`, then
  `taken (INTID 33)` at the first line typed. On the Pi 5 at 18:46: `armed: INTID 152`, `taken
  (INTID 152)`; the line of the console is SPI 120 on that board, where the trees say 121.
  Two tests more in `tests/test_adt.py`.
- `scripts/apply-patches.sh` knows an applied series on a clone where the patches are committed,
  or where a later patch changed the lines of an earlier one: a patch is applied when the
  clone holds its commit or when it can be reversed, and a patch that is applied proves that
  every patch before it is. Six tests in `tests/test_apply_patches.py`.
- XNU 0039, the loader and the packer give the kernel the whole memory of the Pi 5 (Q37): the
  payload of `tools.payload pack --upper-bank` carries `/chosen/reserved-ranges`, empty, as a mark;
  the loader widens the kernel's window to the top of the highest bank of the firmware's tree and
  fills the property with the ranges that lie inside (up to eight, 16 KiB aligned, none within
  64 MiB of the image); the kernel keeps those pages out of its free lists. First boot on the
  Pi 5 at 12:50: `mem 0xfd000000`, `ram end 0x100000000`, `255606 free pages`, the 768 pages of
  the hole between the banks withheld. 21 tests more in `tests/test_loader_fdt.py` (104)
  and ten in `tests/test_upper_bank.py`; `QEMU_MEMORY` in `scripts/run-qemu.sh`.
- The console of the kernel on the HDMI of the Pi 5, without a patch of the kernel: the loader
  reads the framebuffer in the log of the bootloader (`/chosen/log`: a `GOLV` head, then records
  of 12 bytes of header, the time in microseconds, the flags and `0x00010000`, and the text;
  `fdt_fb_from_log`), refuses one the kernel could allocate, and fills `boot_args.Video`: a
  physical address with bit 0 set, as `initialize_screen` reads it, and no display. With
  `serial=3` the screen shows the log of the early boot (14:05); with `serial=2` the console of
  the kernel is on HDMI and the serial line keeps the input (14:07); at 16 bpp the loader follows
  the bootloader (14:10). 31 tests more in `tests/test_loader_fdt.py`, with the bytes of the dump.
- `dtv-page`, a program of the RAM disk: maps 2560 MiB and writes and reads each page of 16 KiB.
  On the Pi 5 at 13:44: 163,840 pages, 0 wrong, the upper bank under a program (Q37).
- XNU 0040: the slid window of a native prelink reaches the kexts a prelink keeps above
  `__PRELINK_INFO`; under QEMU a prelinked kext runs its module start (gate B1 of ADR 0011).
- The ADT carries three facts of `/chosen` that `AppleImage4` of tvOS 16.6 panics without, each
  with the value of the IPSW's own device tree (`crypto-hash-method`, `mix-n-match-prevention-status`,
  the node `manifest-properties`), each proven by a boot under QEMU. The fourth demand, the boot
  nonce hash, has no source in the IPSW: gate B1 stops there (Q53).
- XNU 0037 and 0038, the two exports the kit XnuPrelink looks for in a kernel (taken from
  UniXNU's kit, BSD-2-Clause-Patent): with them the kit emits, on the host, an image of our
  kernel prelinked with the 9 kexts of the APFS root set of tvOS 16.6's kernelcache, with no
  unresolved binding (gate B0 of ADR 0011). `tools.payload pack` takes a kernel whose kexts
  are not below its header and says where the header is; seven tests.
- The loader reads the firmware's tree alike everywhere (the cells of `/memory`, of the children
  of `/reserved-memory` and of the initrd are inherited from the parent nodes) and reports what a
  port of the secondary CPUs and of drivers needs: `fdt:     cells`, `/psci` (`smc` on the board),
  one line per core (`0x0` to `0x300`), the interrupt of the console (`uart intid: 153`) and the
  total of the banks (`0xff400000`). `mpidr:` and `secondaries entered:` join the banner; a core
  whose Aff0 or Aff1 is not 0 is kept out of the boot path. First boot on the Pi 5 10:58.
  `tests/test_loader_fdt.py`: 83 tests on the host, with ASan and UBSan.
- `hil-uart --send TEXT --at SEC` (and the same flags on `hil run`): the capture types TEXT on
  the Pi 5's console, since it is what holds the serial port. First real write 10:01, Pi 5 off;
  at 10:03 and 10:07 `echo`, `dtv-fork` and `dtv-echo` typed at the prompt of the board ran
  there: the wire of the serial input was already in place (Q38 closed). Twenty-nine tests
  offline.
- `hil-deploy --empty`: removes every entry of the TFTP root of the PiKVM (`rw`, `find -delete`,
  `ro`, and `ro` again from the `EXIT` trap if anything fails), and exits non-zero if anything
  survived: what leaves the bench neutral. First real run 09:45. Fifteen tests offline.
- XNU boots on a real Pi 5 (04:46 Atlantic time): through the loader over the network, the kernel
  prints its banner at boot +27 s, registers its platform expert, mounts a RAM disk as root and
  starts a first process, which exits with a reason that is not decoded (Q36).
  `HIL_JOURNAL.md` has the entry of the night (the EEPROM change, the network boot, nine boots
  without a line from the kernel, the first XNU boot) and `docs/facts.md` fourteen rows measured
  on the board: the timer at 54 MHz, `CTR_EL0`, the ID registers, the memory banks, the GIC, the
  load address `0x80000`, the PXE option, the boot timings.
- BCM2712 port, fourth step (`patches/0031`–`0034`): IOKit matching completes, the platform
  expert registers itself, MD5 and Apple's msdosfs are built into the kernel.
- `tools/init`: a userland of our own for the RAM disk (`launchd`, a shell, test programs, a
  runtime on raw syscalls) and `tools/init/rootfs.img`, a FAT volume. Under QEMU the kernel boots
  to the prompt `dtv#` at boot +0.55 s; console input is the boot argument `serial=3`.
- [The survey of the other ports of XNU](docs/research/2026-12-06-comparable-projects.md) and
  three notes (ios-sweet; xnu-on-pi on the Pi 5; HakiOS, UniXNU and the Pi 4 ports): what each
  solved, under which licence, and what DarwinTV takes.
- A card of its own for the bench (2026-12-06, 08:10): a 16 GB microSD card partitioned as
  `docs/updates.md` plans, with a FAT32 boot volume that holds the loader, a known-good
  payload and the device tree, and an empty HFS+ volume for the root. Its configuration and
  its readme are `configs/pi5/config-sdcard.txt` and `configs/pi5/SD_CARD_README.txt`;
  `configs/pi5/README.md` now describes the stock path of the firmware (loader at `0x80000`).
- `NEXT_TASK.md`: the prompt that resumes the work in a new task, with the state of the
  board, the rules of the bench and the order of the steps.
- `make refs` (`scripts/fetch-refs.sh`): clones the seven reference repositories into
  `third_party/refs/` (ignored), at the commits the notes were written from.
- ADR 0010: the patches of `ios-sweet` (MIT) are ported from `0035` instead of being derived
  again; a source without a licence is read and written again. It supersedes point 4 of ADR 0001.
- The IPSW of tvOS 16.6 is on the bench Mac (`../darwintv-apple/`, outside the repository), with its SHA-256 equal to the
  published one. `docs/ipsw.md` tells how to mount its system volume read-only on a Mac, what the
  volume holds, and what the records of `DeviceTree.j42dap.im4p` say of the identity of the
  board (`J42d`, `J42dAP`, `AppleTV5,3`).

### Fixed

- **Q39, the reservation above the range given to XNU:** the range had nothing to fix (the 55
  bytes sit in the hole above the first bank), and the reader of `/reserved-memory` did read its
  cells from defaults: it now inherits them from the parent nodes, with the tests that fail on
  the reader of before (42 of 83).
- **The shell on the real Pi 5** (2026-12-06, 09:43 Atlantic time): `launchd`, the four test
  programs of the RAM disk and the prompt `dtv# ` on the board's serial port, from a FAT RAM disk
  fetched over the network. Process 1 died of a SIGBUS (Q36): the kernel hands a static
  executable a stack pointer aligned to eight bytes, and it checks its alignment to sixteen,
  which QEMU does not. The entry point of `tools/init` (`dtv_start.S`, now shared by `init.c`)
  aligns it. `docs/facts.md` has the two source rows and the boot; `HIL_JOURNAL.md` the captures.

### Changed

- `hil_tools/hil.env.example`, the inventory of the bench and the journal no longer name the LAN,
  the plug, the MAC addresses or the serial numbers of the author's bench: documentation
  addresses and placeholders stand in.
- `NEXT_TASK.md` is the mission of task 3, in French again: the two gates, their budgets, the
  bench rules and the method. `STATUS.md`, `docs/ai-handoff.md`, `ROADMAP.md` and
  `HIL_JOURNAL.md` follow the resumption; `STATUS.md` counts the sessions spent on gate G1a.
- `STATUS.md` and `docs/ai-handoff.md` describe the bench after the night: the EEPROM tries the
  network first, the loader runs at `0x80000`, the NAS OS boots again when nothing is served.
- `docs/patches.md`: the fourth step is applied and the board series is planned from `0035`,
  starting with the `isb` the kernel still lacks after its FP/SIMD enable.
- `hil eeprom check` reads the installed bootloader release, and the dnsmasq template carries the
  PXE option the EEPROM bootloader needs to send its `REQUEST`.
- The research note on storage: the PERSTB mask of the Pi 5 is `0x4`, and a 0 in a direction bit
  of the AON GPIO block means output.

Branch `hil/pi5-bringup`, 2026-12-05:

### Added

- HIL bench harness (`hil_tools/`): four non-interactive tools run from the host (`hil-power`,
  `hil-uart`, `hil-screen`, `hil-deploy`), PiKVM provisioning (`hil setup`: static `eth0`, dnsmasq
  DHCP + TFTP bound to it), and the one-command loop `hil run`. Bench addresses and passwords
  live in a gitignored `hil.env`.
- `HIL_JOURNAL.md`: every run on the real Pi 5, dead ends, and the plan for the EEPROM change.
- The loader reads the firmware device tree (`/memory`, `/reserved-memory`, the reservation
  block, `/chosen`), reports the memory map and `CNTFRQ_EL0`, and takes the payload from
  `/chosen/linux,initrd-start` when the firmware loaded one.
- The loader hands off to XNU: segments copied to `phys_base + 16 KiB`, ADT patched
  (`dram-base`, `dram-size`, `timebase-frequency`, `random-seed`), `boot_args` built, jump at
  EL1 with `x0` = physical `boot_args`. Checked under QEMU with a test stub (`make testpayload`).
- Board `qemu-virt-dtb`: the `virt` machine booted the way the Pi firmware boots (raw image,
  device tree in `x0`). `tools/payload/macho.py` wraps a flat binary as a Mach-O.
- Cross-compilation on macOS through Android NDK wrappers (`hil_tools/cross/`).
- `docs/research/2026-12-05-xnu-8796-boot-contract.md` and
  `docs/research/2026-12-05-xnu-on-pi-reference.md`.
- Facts measured on the bench unit (4 GB, `c04171`, bootloader `086b83e3`, boot timings, what
  `SD_OC: 0` really means) in `docs/facts.md`.
- XNU build without the KDK: `scripts/build-xnu.sh` compiles `xnu-8796.141.3` plus
  `patches/0001`–`0013` with Xcode 27.2 alone into `RELEASE_ARM64_BCM2837` (9.6 MB, no undefined
  symbol, 92 s on an M4). `scripts/xnu/deps.sh` replaces what the KDK ships: an SDK overlay,
  `availability.pl`, `libfirehose_kernel.a` compiled from libdispatch, `libcc_kext.a` from Xcode.
  The kernel is not booted, and `BCM2837` is not the Pi 5's SoC.
- BCM2712 port, first step (`patches/0014`–`0018`): the `BCM2712` machine configuration of XNU
  (`-mcpu=cortex-a76`, 16 KiB pages), a PL011 console that takes its address from the device
  tree, and three fixes the published tree needs to reach its banner. Under QEMU `virt` the
  kernel prints `Darwin Kernel Version` and stops at `Unable to find driver for this platform`.
  Nothing has run on a Pi 5.
- BCM2712 port, second step (`patches/0019`–`0021`): a platform expert in the kernel, matched by
  the root `compatible` of the Pi 5 and of the QEMU `virt` tree; the kernel's random numbers
  without the crypto module; the timer's interrupt taken through a GICv2 driver of pexpert, as an
  IRQ. Under QEMU the kernel reaches `bsd_init` and stops at the pthread panic.
- `tools/adt/adt.py` takes a board: `--board pi5` (the default) or `--board virt`; the tests
  parse the tree and check what XNU reads before its first panic.
- The loader prints `CTR_EL0` (`ctr:`), the cache line sizes the kernel assumes for the board.
- The loader prints `ID_AA64MMFR1_EL1`, `ID_AA64ISAR0_EL1` and `ID_AA64PFR0_EL1` (`mmfr1:`,
  `isar0:`, `pfr0:`): PAN, the architected random number generator and the exception levels the
  core reports.
- BCM2712 port, third step (`patches/0022`–`0030`): the kernel half of libpthread linked into the
  kernel image (`scripts/xnu/deps.sh` builds it from Apple's published libpthread), mockfs built,
  a RAM disk as root, a static executable as the first process, and the fixes the boot needed on
  the way (no Fast Open without the crypto module, SHA-256 from the kernel's own corecrypto, PAN).
  Under QEMU `virt` the kernel mounts the RAM disk, runs `/sbin/launchd` and a static program
  prints as process 1.
- `tools.payload pack --ramdisk FILE`: the RAM disk as the last segment of the payload, named in
  the ADT as the root device; `--board virt|pi5` chooses the addresses and the timebase.
- `tools/init/dtv-init`: a static arm64 program (`make -C tools/init`) that opens the console and
  ticks; the first userland process of the port.
- `docs/research/2026-12-06-pi5-storage-pcie-rp1.md`: the microSD slot, the PCIe root complexes
  and RP1 read from the firmware's device tree and from the Linux sources at the commit that
  built it (`raspberrypi/linux` `c9052a63`). The slot is the SoC's own SDHCI controller on SPI
  273 (`sdhci-brcmstb.c`), so the microSD driver does not wait for PCIe; RP1 is `1de4:0001` on
  `pcie2`, its interrupts MSI-X through `mip0` on SPIs 128 to 191. Rows added to `docs/facts.md`
  and `docs/hardware/pi5.md`; Q16 and Q23 are partly answered.
- A read-only probe of the test payload (`bootloader/test/probe.c`, `make testpayload
  VARIANT=probe`): it prints, one register a line, the state in which the firmware leaves the
  GIC-400, the core's system registers and, on the Pi 5, the always-on GPIO block, the SDHCI
  controller with its `cfg` block, the PCIe root complex `pcie2` and its two reset controllers,
  and writes nothing. The stub built without `VARIANT` is unchanged byte for byte. The GIC lines
  are checked under QEMU `virt`; the Pi 5 blocks have not run on a board.
- The loader enables floating point and SIMD at EL1 just before the jump to the kernel, and the
  test stub prints what it left (`cpacr:`). XNU's `start.s` enables them with one write to
  `CPACR_EL1` and no context synchronization event after it; QEMU applies the write at once, and
  on the bench Pi 5 the kernel took an SIMD trap from kernel mode in its first instructions and
  printed nothing (9 boots, `HIL_JOURNAL.md`). Under QEMU the stub reads `0x300000`.
- The loader can be built for `0x80000`, the address the Pi 5 firmware gives an arm64 kernel
  when nothing says otherwise: `make BOARD=pi5 LOAD_ADDR=0x00080000 BUILD_NAME=pi5-0x80000`.

### Changed

- `xnu-on-pi` is 23 commits on top of `xnu-12377.121.6`; the "33 ahead, merge base
  `xnu-8796.101.5`" of the compare view counts 10 release snapshots. `docs/facts.md`,
  `docs/patches.md`, `docs/building-xnu.md`, `docs/tvos.md` and a dated note under ADR 0009.
- `make qemu` passes a `qemu-*` `BOARD` to the runner; before, every board ran `raspi4b`.
- The network-boot configs set `arm_64bit=1` and say the file is served at the TFTP root.
- `make testpayload BOARD=pi5` builds the handoff stub for the Pi 5.
- `check-yaml` checks syntax only: it could not build mkdocs-material's `!!python/name:` tag.
- `trailing-whitespace` and `end-of-file-fixer` skip `patches/`: they rewrote the 13 patch files
  in place (blank context lines of a unified diff are one space long).
- The board patch series is planned from `patches/0031`. `docs/patches.md` lists the build series
  (0001–0013) and the three steps of the board series (0014–0030), and puts IOKit matching
  before the interrupt controller, because no driver matches while it never completes.
- `scripts/build-xnu.sh`: a make variable that names one of its settings (`MACHINE_CONFIGS=BCM2712`
  for instance) can be given as an argument; the board define of the library the script compiles
  itself follows the first machine configuration.

### Fixed

- The row "Firmware base DTB" of `docs/facts.md` said the pinned device tree has no `/chosen` and
  no `/reserved-memory`. The file of `d38af811` has both: `/chosen` with `bootargs` and
  `stdout-path`, `/reserved-memory` with the 512 KiB reserved for TF-A and a 64 MiB CMA pool. It
  has no `/memreserve/` entry.
- The loader gave XNU a `virtBase` one page above the page below the kernel image, and the
  packer took a fixed `virt_base` (`0xfffffff006000000`) instead of the kernel's own header
  address. XNU maps its image as `VA = virtBase + (PA - physBase)`, so a real kernel would have
  run 16 KiB off. The test stub now checks that rule: with the old loader it reports
  `xnu layout: WRONG by 0x4000`.
- The kernel is loaded at `0x03000000`, no longer `0x02000000`. XNU maps its image with whole
  32 MiB blocks whose index comes from the virtual address, and its link base
  (`0xfffffff007000000`) is 16 MiB into a block: the physical base has to be too. The loader
  refuses a base that does not line up.
- `make fetch-dtb`: the blob pin was stale. It now fetches from a pinned `raspberrypi/firmware`
  commit and no longer depends on GNU `stat`.
- The loader handed XNU the device tree as a physical address. XNU keeps `boot_args.deviceTreeP`
  as it is given and still reads the tree after the identity map is gone, so the kernel was
  silent. The tree is handed over at its kernel address, `virtBase + (ADT − physBase)`. Found
  with the first real kernel under QEMU; `docs/facts.md` and `docs/boot-flow.md` said the
  opposite and are corrected.

Earlier entries:

### Added

- Initial repository scaffold: docs, ADRs, CI, devcontainer, AI-agent instructions.
- Architecture, hardware and tvOS research notes.
- Apple Device Tree writer and IPSW listing tools.
- M1 bare-metal AArch64 loader: EL3/EL2→EL1, PL011 console, Pi 5 and QEMU targets.
- Update workflow: FAT32 boot files, separate `payload.bin`, incremental root updates, A/B slots.
- Large-image strategy: block-backed root, RAM-disk bring-up path, U-Boot/EDK2 first stage.
- Testing strategy: test pyramid, QEMU-first, fast hardware smoke, UART as fallback.
- Ethernet-first network boot loop, TFTP tree helper, and Pi 5 vs phone comparison.
- Status, canonical facts, open questions, AI handoff, XNU build, IPSW, patch, glossary,
  test-rig, safety and CI docs.
- `qemu-virt` loader target; anchored `.gitignore` so `tools/ipsw` and `tools/rootfs` are tracked.
- Payload format, packer/inspector (`tools/payload`), 6 tests, and loader-side CRC/bounds validation.
- TFTP first-boot EEPROM config, no-payload M1 config, and the detected host/network values.
- QEMU smoke CI for `virt` with a synthetic payload; `raspi4b` local target; dependency/action bumps.
- Host TFTP server (`tftp-hpa`/`tftpd.socket`), publish helper, and UFW rule.

## [0.0.1] - 2026-11-08

### Added

- Project created as a fresh repository rather than a fork of an existing port.
