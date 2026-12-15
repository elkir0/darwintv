# Walls: what fell, what stands

DarwinTV ports Apple's open-source XNU kernel (`xnu-8796.141.3`, built from source) to the
Raspberry Pi 5 (Broadcom BCM2712, four Cortex-A76 cores) and boots the tvOS 16.6 (`20M73`,
`AppleTV5,3`) userland from a user-supplied IPSW.
This page is a snapshot as of **2026-12-08**: every technical wall the project has hit since
bring-up began, which ones fell and how, and which ones still stand.
Every date, timing, patch number, and question ID below traces directly to a file in this
repository.
The repository publishes no Apple binaries and carries no circumvention of activation, FairPlay,
or any DRM.

## Where the boot stands today

Six Apple-specific terms appear throughout this page:

- **ADT (Apple Device Tree):** Apple's binary hardware description tree read by XNU, separate from
  the Raspberry Pi firmware's Linux FDT/DTB.
- **kernelcache:** Apple's compressed, prelinked kernel-and-kext binary image shipped inside an
  IPSW (`kernelcache.release.j42d` for `AppleTV5,3`).
- **dyld shared cache:** Apple's prelinked multi-file archive of system dynamic libraries
  (`/System/Library/Caches/com.apple.dyld`, 27 subcaches, 1.59 GiB without `.symbols`) mapped into
  every userland process.
- **`backboardd`:** Apple's low-level display compositor and input server, which owns
  `IOMobileFramebuffer` and submits frames to the screen.
- **`PineBoard`:** tvOS's home-screen and window-management shell (the Apple TV counterpart to
  iOS's SpringBoard).
- **the scaler (`AppleM2ScalerCSCDriver`):** Apple's memory-to-memory surface copy and scaling
  service; CoreAnimation calls it through `IOSurfaceAccelerator.framework` to copy each rendered
  frame into the display page.

Progress is tracked behind the exit gates of
[ROADMAP.md](https://github.com/elkir0/darwintv/blob/main/ROADMAP.md) and
[ADR 0012](decisions/0012-resume-behind-two-gates.md): **G1a** (Apple's `launchd` starting daemons
under QEMU — passed), **G1b** (the same on the Pi 5 — passed), **G1c** (a CPU-drawn frame of
Apple's setup or home interface on HDMI — unpassed because `Setup` stops at FairPlay), **G2a**
(Mesa `v3d` clearing HDMI on the Pi 5 — passed), and **G2b** (CoreAnimation drawing through our
Metal device over Mesa on the Pi 5 — passed for the tvOS boot screen).

On the real Pi 5 (4 GB rev 1.1 `c04171`, EEPROM `086b83e3`), a single boot now walks through nine
stages from cold power-on to a GPU-drawn tvOS boot screen on HDMI:

1. **Pi 5 EEPROM bootloader (`BOOT_ORDER=0xf12`):** prints `RPi: BOOTSYS` at +3.1 s and
   `RPi: BOOTLOADER` at +6.3 s, acquires DHCP at +15.8 s (with the PXE vendor option), fetches
   `config.txt`, `bcm2712-rpi-5-b.dtb`, our loader `kernel8.img`, and the packed kernel
   `payload.bin` over TFTP (or falls back to the microSD FAT32 `BOOT` partition after +49.1 s), and
   sets up a 1920×1080×32 HDMI framebuffer at `0x3f400000`.
2. **DarwinTV freestanding loader (`kernel8.img`, linked at `0x80000`):** parses the firmware DTB
   and `/chosen/log` (`GOLV` records) to find the framebuffer, checks the payload CRC32, copies XNU
   segments to `0x03000000` (+16 KiB), patches the ADT, withholds the 12 MiB hole between the two
   RAM banks, enables FP/SIMD, and jumps to XNU at EL1 with `boot_args` in `x0`.
3. **XNU early boot (`xnu-8796.141.3` + `patches/0001`–`0073` + scaler, prelinked at slide
   `0x2400000` with Apple's closed HFS+ and zlib-decompressor kexts from the user's kernelcache):**
   prints its banner around +44.4 s, brings up the GIC-400 timer and SPIs, software PRNG,
   `BCM2712PlatformExpert`, software `IOSurface` and `IOMobileFramebuffer`, software
   `AppleKeyStore`, stub `IOWatchdog`, `DtvV3D` (VideoCore VII GPU driver, ready at +44.74 s),
   `IOAcceleratorES` (`dtvmetal=2`), and the CPU scaler (`AppleM2ScalerCSCDriver`).
4. **microSD block storage (`sdio1`, `disk0s2`):** the PIO SDHCI driver identifies the card and
   mounts the full 7.2 GiB case-sensitive HFS+ `TVOS` root read-write in RAM via copy-on-write
   (`dtv_cow=1 dtv_root_rw=1`, writing nothing to the card) at +44.64 s with single-block CMD17 or
   +50.49 s with multi-block CMD18 after a 12.5 MHz CRC fallback.
5. **Apple's `launchd` (PID 1) and boot tasks:** maps the dyld shared cache, prints `hello` at
   +53.02 s (CMD17) or +46.88 s to +52.31 s (CMD18), runs Apple's `fsck`, our ad-hoc-signed
   `/sbin/mount` shim (`-P 1` and `-P 2`), `fips`, `keybag` (a step outside this repository),
   `tzinit`, and `launchd_cache_loader` (`launchd_unsecure_cache=1`), printing `Early boot complete`
   at +57.78 s (CMD18).
6. **Display composition on the Pi 5 GPU (gate G2b):** `backboardd` opens `IOMobileFramebuffer`
   (+82.92 s with CMD18) and loads `DtvMetal.bundle` and `libdtv-air` over Mesa's gallium `v3d`
   driver on V3D 7.1.
7. **tvOS boot screen on HDMI:** CoreAnimation compiles its Metal pipelines on V3D 7.1, renders the
   Apple logo and data-migration progress bar on the GPU, copies each frame into the display page
   through the CPU scaler, and presents on HDMI — first frame at +81.56 s without probes (9,298
   swaps to +420 s, roughly 27 swaps/s; +94.48 s with per-draw sync probes).
8. **Data migration finishes (~+347 s to +520 s):** the progress bar disappears, leaving the Apple
   logo on HDMI, and `PineBoard` launches `Setup` (`com.apple.purplebuddy`).
9. **Where the boot stops:** `Setup` blocks waiting on `lockdownd`, which blocks on FairPlay.
   DarwinTV stops there and leaves that wall standing.

## Walls that fell

Every row below was closed across four days of QEMU-first and hardware-in-the-loop bring-up
(2026-12-05 to 2026-12-08).
The table stays in chronological order; raw UART and QEMU captures live outside git in `logs/` and
are cited as inline code.

| Date | Wall | How it fell | Evidence |
|---|---|---|---|
| 2026-12-05 | Building XNU 8796 without Apple's KDK | 13 build patches drop removed clang 21 flags, fix warnings, stub unpublished SoC files (SART, UAT, AMCC, tunables, counters), and trim 35 missing exports; `scripts/xnu/deps.sh` supplies `availability.pl`, `libfirehose_kernel.a`, and `libcc_kext.a`. | [patches](patches.md) (`0001`–`0013`); [facts](facts.md) ("XNU build without the KDK") |
| 2026-12-05 | Loader handoff and early XNU silence under QEMU | `boot_args.deviceTreeP` must be a kernel virtual address (`virtBase + (ADT - physBase)`), not physical, because XNU reads the ADT after dropping the identity map; `physBase` must sit 16 MiB into a 32 MiB L2 block (`0x03000000`); PL011 console and `BCM2712` config added. | [patches](patches.md) (`0014`–`0018`); [facts](facts.md) ("`boot_args.deviceTreeP`", "Bootstrap image map") |
| 2026-12-05 | GICv2 timer interrupt | A minimal pexpert GICv2 driver (`pe_gicv2.c`) routes the ARM virtual timer (PPI 11, INTID 27) as an IRQ to `rtclock_intr()`, reaching `bsd_init` under QEMU. | [patches](patches.md) (`0019`–`0021`); [open questions](open-questions.md) (`Q12`); [facts](facts.md) ("Timer interrupt path of this port") |
| 2026-12-05 | First userland process under QEMU (pthread, PAN, FAT root) | Linked Apple's open-source `libpthread-514.100.2` kernel half, declared `__ARM_PAN_AVAILABLE__` so `copyio()` clears PAN on Cortex-A76, completed IOKit platform registration, and built `msdosfs` into the kernel to reach a static shell (`dtv# `) at +0.55 s. | [patches](patches.md) (`0022`–`0034`); [open questions](open-questions.md) (`Q34`); [CHANGELOG.md](https://github.com/elkir0/darwintv/blob/main/CHANGELOG.md) |
| 2026-12-05 | Pi 5 network boot and EEPROM `BOOT_ORDER` | Set `BOOT_ORDER=0xf12` in the upper EEPROM slot using the installed release image (no firmware upgrade), added the PXE vendor option to dnsmasq so the bootloader sends `REQUEST` (10 MB over TFTP in 2.94 s), and linked `kernel8.img` at `0x80000` where stock firmware relocates it. | [HIL_JOURNAL.md](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md) (2026-12-05 23:20); [facts](facts.md) ("Network boot", "Kernel load address"); `Q30`, `Q31`; `logs/uart_20261205-235955.log` |
| 2026-12-06 | Nine silent XNU boots on Pi 5 (FP/SIMD trap) | `osfmk/arm64/start.s:763` writes `CPACR_EL1` with no `isb`, which QEMU forgives and Cortex-A76 traps on. Enabling `CPACR_EL1 = 0x300000` + `isb` in the loader booted XNU on hardware (04:46); patch `0035` adds the `isb` in XNU itself, validated at 10:41 with a loader that enables nothing. | [patches](patches.md) (`0035`); [facts](facts.md) ("FP/SIMD at the kernel's entry"); `logs/uart_20261206-044604.log`, `logs/uart_20261206-104044.log` |
| 2026-12-06 | Process 1 `SIGBUS` on Pi 5 (stack alignment) | XNU leaves user `sp` 8-byte aligned at `argc` while enforcing `SA0` (16-byte alignment, unchecked by QEMU). Aligning `sp` in [`tools/init/dtv_start.S`](https://github.com/elkir0/darwintv/blob/main/tools/init/dtv_start.S) reached a root shell (`dtv# `) at +40.6 s on hardware, with serial input verified over the bench UART. | [open questions](open-questions.md) (`Q36`, `Q38`); [facts](facts.md) ("Stack alignment check", "A shell on the Pi 5"); `logs/uart_20261206-094209.log` |
| 2026-12-06 | Kernel PRNG without Apple's crypto module | Ported `ios-sweet` 0014 (`patches/0036`): registers XNU's built-in HMAC-SHA256 DRBG at `EARLY_BOOT` under one mutex, reseeded by IRQ timebase samples; verified on the Pi 5 at 10:43. | [patches](patches.md) (`0036`); [facts](facts.md) ("Kernel PRNG without the crypto module"); `logs/uart_20261206-104318.log` |
| 2026-12-06 | Firmware DTB cell inheritance and 55-byte reservation | Fixed `bootloader/src/fdt.c` to inherit `#address-cells`/`#size-cells` from parent nodes (83 host tests) and measured that the 55-byte reservation sits in the hole above the first bank (`0x3fd23240+0x37`), not inside XNU's window. | [open questions](open-questions.md) (`Q39`); [facts](facts.md) ("The firmware's 55-byte reservation"); `logs/uart_20261206-105828.log` |
| 2026-12-06 | Unlocking the upper 3 GiB RAM bank (memory hole withheld) | XNU manages one contiguous page-indexed window; `tools.payload pack --upper-bank` marks `/chosen/reserved-ranges`, the loader widens the window to `0x100000000` and lists the 12 MiB hole (`0x3f400000+0xc00000`), and patch `0039` withholds those 768 pages (`255606 free pages`, 2.5 GiB verified by `dtv-page`). | [patches](patches.md) (`0039`); [open questions](open-questions.md) (`Q37`); [facts](facts.md) ("The hole between the banks is withheld"); `logs/uart_20261206-124956.log`, `logs/uart_20261206-134354.log` |
| 2026-12-06 | Kernel console on HDMI with no framebuffer node in DTB | The Pi 5 firmware omits the framebuffer from the DTB; the loader parses `/chosen/log` (`GOLV` records) for `FB0 ... base 0x3f400000` and populates `boot_args.Video`, giving a 240-column 1080p console on HDMI with `serial=2` and zero kernel patches. | [open questions](open-questions.md) (`Q50`); [facts](facts.md) ("The log of the bootloader", "The console of the kernel on HDMI"); `logs/screen_20261206-140727.jpg` |
| 2026-12-06 | Console receive interrupt (SPI 120 vs 121) | Added pexpert SPI dispatch (`0041`) and PL011 RX IRQ buffering (`0042`). Probing the Distributor proved the board routes UART10 to SPI 120 (INTID 152), not SPI 121 as the firmware and Linux trees claim; updating `Board.uart_spi` delivered RX interrupts on hardware at 18:46. | [patches](patches.md) (`0041`, `0042`); [open questions](open-questions.md) (`Q54`); [facts](facts.md) ("The interrupt of the console UART on the board"); `logs/uart_20261206-184520.log` |
| 2026-12-06 | Prelinking Apple kexts onto our kernel (`XnuPrelink`) | Exported XnuPrelink's sparse-index and security-init hooks (`0037`, `0038`) and widened `vm_kernel_slid_top` above `__PRELINK_INFO` (`0040`) so positively slid kexts (slide `0x2300000`, later `0x2400000`) pass `validateKextMapping()` and run their module starts under QEMU. | [patches](patches.md) (`0037`, `0038`, `0040`); [open questions](open-questions.md) (`Q52`, `Q53`); [facts](facts.md) ("XnuPrelink on our kernel") |
| 2026-12-06 | Apple's closed HFS+ kext mounting our root | Built-in `mockfs` grabbed every root device before kext filesystems were tried. Patch `0043` makes `mockfs` reject non-Mach-O block 0; `com.apple.filesystems.hfs.kext` prelinked alone (1,410 bindings, no APFS security closure) mounted a case-sensitive HFS+ volume as root under QEMU (21:50). | [patches](patches.md) (`0043`); [facts](facts.md) ("Apple's HFS+ of the cache, prelinked alone", "The order of the root mount"); `logs/qemu_20261206-t3-hfs5.log` |
| 2026-12-06 | Shared cache mapping, kernel SHA-1, and root ownership | Plain-user root images failed `_shared_region_map_and_slide()`, `in6_nigroup()` panicked for lack of SHA-1, and `launchd` rejected 636 job plists not owned by root. Patches `0044`–`0046` lifted the shared-cache owner/SIP checks, added FIPS 180-4 SHA-1, and reported files as `root:wheel`. | [patches](patches.md) (`0044`–`0046`); [facts](facts.md) ("What the boots under QEMU showed on a root of tvOS"); `logs/qemu_20261206-t3-tv5.log` |
| 2026-12-06 | AMFI platform binaries and the Sandbox MAC policy | `launchd` panicked executing non-platform binaries, MAC registration faulted after `machine_lockdown()` made `__DATA_CONST` read-only, and missing `Sandbox` caused 1,629 lookup denials. Patches `0047` and `0048` register XML-entitlement platform-binary AMFI and a permissive `Sandbox` policy at `EARLY_BOOT`. | [patches](patches.md) (`0047`, `0048`); [facts](facts.md) ("What the boots under QEMU showed on a root of tvOS"); `logs/qemu_20261206-t3-tv8.log`, `logs/qemu_20261206-t3-tv12.log` |
| 2026-12-06 | Apple's `launchd` as PID 1 under QEMU (**gate G1a**) | Backed 4 GiB guest RAM with a sparse file holding a pruned 2.5 GiB HFS+ tvOS root and renamed `_PanicOnCrash` via [`tools/tvosroot/nopanic.py`](https://github.com/elkir0/darwintv/blob/main/tools/tvosroot/nopanic.py); `launchd` spawned 49 tvOS daemons and ran 5 minutes with no panic (passed in session 1 of 3–4). | [STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md); [patches](patches.md) ("Apple's launchd on a root of tvOS"); [ADR 0012](decisions/0012-resume-behind-two-gates.md); `logs/qemu_20261206-t3-tv13.log` |
| 2026-12-07 | The 616 MiB root, 653 MiB ramdisk ceiling, and ~30 s TFTP limit | TFTP aborts at 30.0 s (~93 MiB max), firmware refuses `ramfsaddr=0x40000000`, and its DTB caps the lower-bank ramdisk at `0x2efec200` (653 MiB). Prelinking `AppleFSCompressionTypeZlib`, HFS-compressing 9 text subcaches + `.25`/`.26`, and stubbing `.07`/`.11`/`.19` (keeping their 224 KiB headers + signatures) shrank the root to 616 MiB ([`scripts/mktvosroot-g1b.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/mktvosroot-g1b.sh), [`tools/tvosroot/dyldstub.py`](https://github.com/elkir0/darwintv/blob/main/tools/tvosroot/dyldstub.py)). | [open questions](open-questions.md) (`Q59`, `Q64`, `Q66`); [facts](facts.md) ("The root of tvOS from the card"); `logs/uart_20261207-063946.log` |
| 2026-12-07 | Apple's `launchd` as PID 1 on the Pi 5 (**gate G1b**) | Loader exposes the root appended behind `payload.bin` as `RAMDisk` without copying. Firmware read the 651 MiB file from SD in 29.5 s; `launchd` printed `hello` at +96.5 s and brought up 26 services (`notifyd`, `configd`, `logd`, `distnoted`, `timed`, `runningboardd`) with no panic (passed in session 2). | [STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md); [facts](facts.md) ("Apple's `launchd` and its daemons on the Pi 5"); `logs/uart_20261207-075924.log`, `logs/uart_20261207-080926.log` |
| 2026-12-07 | microSD card driver (`sdio1`) on hardware — CMD17 | Wrote a BCM2712 SDHCI PIO driver (`0049`, `0050`, `0061`) on SPI 273 (INTID 305, 262,123 interrupts answered, 0 foreign) after fixing a zeroed Block Size register that caused Data End Bit Errors: mounted the full 7.2 GiB `TVOS` volume at +44.64 s (`launchd` `hello` at +53.02 s, 4.01 MiB/s by CMD17). | [patches](patches.md) (`0049`, `0050`, `0061`); [open questions](open-questions.md) (`Q67`, `Q69`); [facts](facts.md) ("The card read by its driver on the board"); `logs/uart_20261207-134637.log`, `logs/uart_20261207-141537.log` |
| 2026-12-07 | Software display services, writable RAM root, and `csops` XML | Ported `IOSurface`, `IOMobileFramebuffer`, crash diagnostics, thread sampler, `dtv_root_rw=1`, and AMFI `csops` XML handlers (`0051`–`0060`) and set `/chosen/display-scale` = 1. On the Pi 5, `dtvfb_pattern=1` painted four test bands on HDMI (14:42); under QEMU, `containermanagerd` and `backboardd` stayed up and swapped. | [patches](patches.md) (`0051`–`0060`); [open questions](open-questions.md) (`Q71`, `Q72`, `Q74`); [facts](facts.md) ("The display under QEMU", "The display on the board"); `logs/screen_20261207-144207.jpg` |
| 2026-12-07 | Key store in software (`AppleKeyStore`) | Ported `ios-sweet` 0038 as patch `0062` (after re-verifying `libaks` selectors on tvOS 16.6): answered 285 of 287 calls from 25 processes under QEMU and registered on the Pi 5 at +49.57 s. | [patches](patches.md) (`0062`); [facts](facts.md) ("A key store of ours, and what the data migration does with it"); `logs/qemu_20261207-s3k-a.log`, `logs/uart_20261207-175753.log` |
| 2026-12-07 | Lost file modes of the system volume | macOS `umask` and plain-user `ditto` stripped group/other write bits, setuid (`/bin/ps`), and sticky bits (`/private/var/tmp` dropped from `1777` to `0755`), crashing `tccd`, `dmd`, and `assistantd`. [`tools/tvosroot/tvosroot_display.py`](https://github.com/elkir0/darwintv/blob/main/tools/tvosroot/tvosroot_display.py) restored 5,999 modes on the card (0 of 203,718 differing from Apple's volume). | [open questions](open-questions.md) (`Q89`); [facts](facts.md) ("Where the modes are lost", "The root of the card had lost the modes too"); `logs/qemu_20261207-s3k-b.log` |
| 2026-12-07 | `launchd` boot task `mount -P 1` on a block-device root | On `rd=disk0s2`, `launchd` runs `/sbin/mount -P 1` and panics on non-zero exit; tvOS has no `/bin/sh` and `launchd` checks each boot task's code-signing ID via `csops`. Built a static C shim ([`tools/init/shim_mount.c`](https://github.com/elkir0/darwintv/blob/main/tools/init/shim_mount.c)) ad-hoc signed `com.apple.mount` that answers 0 to `-P` and forwards other calls to `mount.real` (verified on board at 19:39). | [open questions](open-questions.md) (`Q70`); [facts](facts.md) ("The program of DarwinTV is taken for Apple's `mount`", "The boot tasks on the board"); `logs/uart_20261207-193858.log` |
| 2026-12-07 | System keybag, CoW writable card root, `tzinit`, and job cache | The boot tasks of a root of a disk: `keybagd --init` stopped the boot for want of its keybag (a step outside this repository), `tzinit` failed on a read-only root, and `launchd_cache_loader` demanded an AMFI service. An in-RAM 4 KiB CoW block layer (`0063`, `0064`), `launchd_unsecure_cache=1`, and renaming `_PanicOnCrash` in `launchd.plist` passed every boot task on the Pi 5 (21:42) and let `backboardd` present. | [patches](patches.md) (`0063`, `0064`); [open questions](open-questions.md) (`Q94`); [facts](facts.md) ("The root of the card writable in memory"); `logs/uart_20261207-214048.log` |
| 2026-12-07 | System volume owners, data migration, `accountsd`, and single-CPU `mbuf_drain` | `accountsd` could not write `/var/mobile/Library/Accounts/` under patch `0046`; `installcoordinationd` got `ENOTSUP` setting a data-protection class on HFS+; and `mbuf_drain_locked()` panicked at +374 s walking secondary per-CPU slots on 1 CPU. [`tools/tvosroot/hfsowners.py`](https://github.com/elkir0/darwintv/blob/main/tools/tvosroot/hfsowners.py) ([`scripts/tvosroot-card-owners.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/tvosroot-card-owners.sh) on the card: 204,061 owners) plus patches `0065` and `0066` let migration complete. | [patches](patches.md) (`0065`, `0066`); [open questions](open-questions.md) (`Q60`, `Q76`, `Q88`); [facts](facts.md) ("The owners of the system volume written into an image by a plain user"); `logs/qemu_20261207-s4c-m-percpu.log`, `logs/uart_20261208-013825.log` |
| 2026-12-07 | Machine identifier and `configd` stuck in `gethostuuid()` | Thread samples (`0060`) traced the stall: `PineBoard` waited on `lockdownd`, `lockdownd` on `configd`, and `configd` forever in `gethostuuid()` because XNU publishes no `IOPlatformUUID` without `/chosen/unique-chip-id` and `chip-id`. Adding `tools.payload pack --machine-identifier` and restoring `usr/share/langid` unblocked `PineBoard`. | [open questions](open-questions.md) (`Q92`); [facts](facts.md) ("Why nothing is drawn without a machine identifier", "With a machine identifier of ours"); `logs/qemu_20261207-s4c-v-launchd.log` |
| 2026-12-07 | Multi-block SD reads (CMD18 + Auto CMD12) | Patch `0067` reads runs of up to 128 blocks (64 KiB) per command by PIO; on the Pi 5 (23:38), `Early boot complete` dropped from +88.97 s to +57.78 s and `backboardd` opened the display at +82.92 s instead of +266.35 s. | [patches](patches.md) (`0067`); [facts](facts.md) ("The card read by CMD18"); `logs/uart_20261207-233842.log` |
| 2026-12-08 | `watchdogd` crash loop | Ported `ios-sweet` 0040/0045 as patch `0068`: a software `IOWatchdog` that accepts check-ins and never fires; `watchdogd` stopped crashing (0 deaths in 600 s vs 64 in 900 s before). | [patches](patches.md) (`0068`); [open questions](open-questions.md) (`Q62`); [facts](facts.md) ("`watchdogd` with an `IOWatchdog` of ours"); `logs/qemu_20261208-s4c-aa-iowatchdog.log` |
| 2026-12-08 | Waking VideoCore VII (V3D 7.1) without `start4.elf` | Probed from the loader ([`bootloader/test/gpuprobe.c`](https://github.com/elkir0/darwintv/blob/main/bootloader/test/gpuprobe.c)): the EEPROM mailbox answers without `start4.elf` and leaves `PM_GRAFX` powered (`POWUP ISPOW ISFUNC`, `V3DRSTN` set). Sending `SET_CLOCK_STATE {5, 1}` and waking SMS exposed V3D 7.1 (1 core, 36-bit MMU addressing physical RAM directly, no SoC IOMMU blocking it). | [open questions](open-questions.md) (`Q56`, `Q58`); [facts](facts.md) ("The GPU of the bench as the firmware leaves it"); `logs/uart_20261208-020608.log` |
| 2026-12-08 | Mesa `v3d` clears 1080p HDMI in 7.8 ms (**gate G2a**) | Wrote `DtvV3D` (`0069`: 4 GiB GPU VA space, contiguous write-combined BOs, synchronous bin/render submission, HDMI framebuffer as BO 1) and `dtvfb_hold=1` (`0070`), plus an IOKit-backed `libdrm` and Mesa `v3d` for tvOS arm64. On the Pi 5 at 06:07, `dtv-v3d-clear` cleared 1920×1080 BGRA in 7,837 µs and confirmed core IRQ SPI 249 (INTID 281). | [patches](patches.md) (`0069`, `0070`); [open questions](open-questions.md) (`Q57`, `Q58`); [HIL_JOURNAL.md](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md) (2026-12-08 01:30); `logs/uart_20261208-060619.log`, `logs/screen_20261208-060619.jpg` |
| 2026-12-08 | Black frame diagnosed: missing scaler (`AppleM2ScalerCSCDriver`) | Surface stats proved `backboardd` rendered opaque frames into surfaces 2 and 4, then cancelled 13,987 of 14,000 swaps because QuartzCore had no `AppleM2ScalerCSCDriver` to copy them into display surfaces 3 and 5. A CPU scaler (`DtvScaler.cpp`) showed the Apple logo and migration bar on QEMU and Pi 5 HDMI (08:26). | [open questions](open-questions.md) (`Q77`, `Q96`); `logs/qemu_20261208-sf-c-scaler.log`, `logs/uart_20261208-082629.log` |
| 2026-12-08 | `mediaserverd` crash loop deadlocking `PineBoard` (`VirtualAudio.plugin`) | `mediaserverd` died 87 times on the board faulting at `0x390` (`VirtualAudio+0xbd864`), holding `PineBoard`'s main thread in a `MediaExperience` mutex. Moving `/Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin` into `HAL.disabled/` on the card dropped crashes to 0 and freed `PineBoard`'s run loop (08:54). | [open questions](open-questions.md) (`Q61`, `Q100`); `logs/uart_20261208-085420.log` |
| 2026-12-08 | Metal device discovery on tvOS 16.6 (**G2b step 1**) | Added `IOAcceleratorES` (`0071`, `dtvmetal=1`) publishing `MetalPluginName=DtvMetal` and `MetalPluginClassName=DtvMetalDevice`. Reading `Metal.framework` 306.6.6 showed `-featureProfile` must return a tvOS feature set (`30004`, not HakiOS's `0`): `MTLCreateSystemDefaultDevice()` then returned our device under QEMU. | [patches](patches.md) (`0071`); [ADR 0013](decisions/0013-g2b-metal-through-gallium.md); [facts](facts.md) ("How the Metal of tvOS 16.6 finds a device"); `logs/qemu_20261208-g2b-c-profile30004.log` |
| 2026-12-08 | Metal triangle through `libdtv-air` and `softpipe` (**G2b step 2**) | Ported HakiOS's first-generation Metal device (APSL-2.0, `tools/gpu/metal/`) and AIR-to-NIR front end (`libdtv-air`, MIT, `tools/gpu/air/`) on our Mesa, gated by `dtvmetal_procs=` so early daemon pipeline failures do not crash-loop; a 64×64 `BGRA8Unorm` triangle rendered under QEMU. | [ADR 0013](decisions/0013-g2b-metal-through-gallium.md); [facts](facts.md) ("A triangle through the Metal of tvOS 16.6"); `logs/qemu_20261208-g2b-f-triangle.log` |
| 2026-12-08 | `backboardd` composing through Metal on `softpipe` (**G2b step 3**) | Patch `0072` (`dtvmetal=2`) publishes our device before `launchd`; answering no to tile shaders and Apple2–9, and serving Apple's private pixel formats 550/551 as `RGBA16Float`, let `backboardd` compose the tvOS boot screen through `libdtv-air` and `softpipe` under QEMU (10:45). | [patches](patches.md) (`0072`); [ADR 0013](decisions/0013-g2b-metal-through-gallium.md); [facts](facts.md) ("`backboardd` composes through our Metal device"); `logs/qemu_20261208-g2b-l-scaler.log` |
| 2026-12-08 | CoreAnimation boot screen on the Pi 5 GPU (**G2b step 4**) | Cleared five V3D-specific walls in one afternoon: Mesa patch `0007` (`R5G5B5A1`/`B5G5R5A1` render targets for QuartzCore's `L555` pipeline), binding UBO `n` at slot `n + 1` for `v3d`, Mesa patch `0008` (`lower_flrp16`), widening 8/16-bit values + splitting `ffma`, and leaving shader IO as variables so `v3d` does not prune vertex attributes. At 16:58 and 17:07, V3D 7.1 drew the Apple logo and progress bar onto HDMI (~27 swaps/s, 0 `backboardd` aborts). | [patches](patches.md) (`0072`, `0073`); [ADR 0013](decisions/0013-g2b-metal-through-gallium.md); [HIL_JOURNAL.md](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md) (2026-12-08 14:20); [CHANGELOG.md](https://github.com/elkir0/darwintv/blob/main/CHANGELOG.md); `logs/uart_20261208-165646.log`, `logs/uart_20261208-170716.log` |
| 2026-12-08 | The link to RP1 reset by the bootloader before handoff | The official `config.txt` option `pciex4_reset=0` keeps the bootloader's PCIe x4 setup: the same read-only probe as on 2026-12-06 reads `PCIE_MISC_PCIE_STATUS` `0x3e0b0` instead of `0x1e080` (`DL_ACTIVE`, `PHYLINKUP` set) and `PCIE_MISC_PCIE_CTRL` `0x4` (PERST# released); every other register is unchanged. | [help wanted](help-wanted.md) (track 1); [HIL_JOURNAL.md](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md) (2026-12-08 21:08); `Q23`; `logs/uart_20261208-210911.log` |

## Walls that stand

These are the open technical barriers — and one deliberate legal boundary — separating today's
GPU-rendered boot screen from a usable system.

| Wall | What is known | What passing it needs | Q |
|---|---|---|---|
| FairPlay / `lockdownd` / `Setup` | After data migration finishes, `PineBoard` launches `Setup` (`com.apple.purplebuddy`), whose main thread blocks in `lockdown_enable_wireless_pairing` waiting on `lockdownd`; `lockdownd` waits on a MIG reply (message ID 1203) to FairPlay while `fairplayd.T2` exits every 30 s. HDMI stays on the Apple logo on both QEMU and the Pi 5. | Out of scope for this repository: DarwinTV carries no circumvention of FairPlay, activation, or DRM, and accepts none. The wall stays standing. | `Q40` |
| Single CPU only (SMP) | The kernel boots with `cpus=1`. Firmware exposes `/psci` (`smc`) and four cores (`0x0`–`0x300`), and `secondaries entered: 0`. Patch `0035` puts `isb` on `start_cpu`, while `0036` uses one PRNG mutex and `0066` empties secondary per-CPU walks. | An `IOCPU` subclass for BCM2712, PSCI `CPU_ON` bring-up, GIC SGIs/IPIs, and auditing single-CPU locks (`0036`, `0066`). | `Q13`, `Q26` |
| Interrupts through IOKit (and GPU IRQ) | `pe_gicv2.c` (`0041`) dispatches SPIs inside pexpert for built-in drivers (console SPI 120, SDHCI SPI 273); `DtvV3D` still polls completion even though core IRQ SPI 249 was observed pending (`Q57`), and hub IRQ SPI 250 is unverified. No `IOInterruptController` exists for IOKit drivers, and Secure vs Non-secure GIC state is inferred only. | Implement an `IOInterruptController` registered as `IOInterruptController%08X`, confirm Secure state (`GICD_CTLR.EnableGrp1`), wire `DtvV3D` to SPI 249/250, and finish IOKit matching diagnosis. | `Q11`, `Q35`, `Q55`, `Q57` |
| microSD driver remaining work (DMA, high speed, writes, CRC) | `0049`/`0050`/`0067` read by PIO (CMD18 up to 64 KiB) and fall back from 25 MHz to 12.5 MHz after an unexplained CRC error whenever display patches are present. Writes go to an in-RAM CoW layer (`0063`) and never touch the card. | Add SDMA or ADMA2 transfers, CMD6 high-speed mode, root-cause the 25 MHz CRC error with display patches, and implement real block writes when desired. | `Q85`, `Q86` |
| PCIe and RP1 not driven yet (no USB, Ethernet, GPIO) | With the default `config.txt`, the bootloader resets `pcie2` (`0x10_00120000`) before handing over: `DL_ACTIVE`, `PHYLINKUP` and `PERSTB` clear. With `pciex4_reset=0` it leaves the link up and PERST# released (2026-12-08), with its own outbound window (PCIe `0x80000000` to CPU `0x1c_00000000`) and no MSI-X window. RP1 (`1de4:0001`) hosts USB0/USB1, Gigabit Ethernet, and 40-pin GPIO behind `pcie2` and `mip0` MSI-X (SPIs 128–191). | Find RP1's BAR1 behind the inherited link (or bring the link up as Linux does: RESCAL/SW_INIT resets, link training, windows), the `mip0` MSI-X window and controller, an RP1 MFD driver, then xHCI and Ethernet drivers. | `Q23` |
| Wi-Fi and Bluetooth | Firmware DTB places Wi-Fi on `sdio2` (`0x10_01100000`, SPI 274) and Bluetooth on `uarta` (`0x10_7d50c000`, SPI 276), with no drivers in XNU. | SDIO/UART transport drivers, Broadcom/Cypress firmware loading, and Apple wireless/BT interface shims. | [facts](facts.md) |
| No HID input (no remote, no keyboard) | No `IOHIDFamily` transport or input injection exists; serial input reaches only the kernel console (`serial=3`), and USB HID waits on PCIe/RP1. | A built-in HID event source (for example UART-injected events along the lines of `ios-sweet` 0058, or USB HID after RP1) so `backboardd` and `PineBoard` receive input. | `Q21` |
| CPU scaler copying 8 MiB per frame | QuartzCore renders into surfaces 2 and 4 and invokes `AppleM2ScalerCSCDriver` to copy 1920×1080 BGRA (8 MiB) on the CPU into display surfaces 3 and 5 every frame; `framebuffer_needs_intermediate` returns false for equal sizes, so why tvOS uses an intermediate surface is unknown, and non-zero transform rectangles have not been tested. | Either find which IOMFB property lets `backboardd` render straight into the display page, or move the blit/scale onto V3D; verify non-zero source/destination rectangles. | `Q98`, `Q99` |
| Daemons crashing in loops | `locationd`, `triald`, `contextstored`, `assistantd`, `cloudd`, `profiled`, `dmd`, `softwareupdated`, `assetsd`, `mobileactivationd`, and (unless `VirtualAudio.plugin` is moved aside) `mediaserverd` crash repeatedly, burning CPU and exhausting corpse limits. | Triage each crash with `dtvcrashscan`, supply minimal kernel/system stubs where appropriate, or cleanly disable daemons for hardware the Pi 5 lacks. | `Q22`, `Q61`, `Q79`, `Q81`, `Q91` |
| Boot time | On the Pi 5 over TFTP with the card root, `launchd` prints `hello` at +47–53 s, `Early boot complete` at +57.8 s, first HDMI frame at +81.6 s (at 12.5 MHz PIO), and data migration runs 4–5 minutes (`lsd` journal recovery takes minutes under QEMU; loader CRC32 costs ~0.48 s/MB with caches off). | SDHCI DMA + high speed, turning caches on during loader CRC32, persistent `ByHost` migration state, and stopping crash-looping daemons. | `Q75`, `Q85`, `Q93` |
| APFS root (Road B, gate B1 stopped at `/options`) | XnuPrelink emits the 9-kext APFS closure on the host (gate B0, 12,856 bindings). Under QEMU, `AppleImage4` passes `crypto-hash-method`, `mix-n-match-prevention-status`, `manifest-properties`, local `BNCH`, and `/product`, then stops at `/options`, where XNU's `IODTNVRAM` panics without an Apple-format NVRAM bank (`IONVRAMCHRPHandler creation failed`). | Supply a valid V3 NVRAM bank in `/chosen` (`nvram-proxy-data`) and call `publishNVRAM()` in `BCM2712PlatformExpert`, then test APFS mount and trust caches. | `Q41`–`Q45`, `Q51` |
| Reproducibility gaps | The kernel that drew the G2b boot screen on the board was built from a working tree that carried the CPU scaler before it became patch `0074`. The series `0001`–`0074` now applies to a clean `xnu-8796.141.3` and gives that tree, and a host test checks the scaler's copy (`tests/test_dtv_scaler.py`), but the board boot has not yet been repeated with a kernel built from the series alone. `VirtualAudio.plugin` was moved aside by hand on the card, CI has no macOS XNU build job, and booting tvOS needs a user-supplied IPSW and manual image preparation. | Repeat the G2b boot on the Pi 5 with a kernel built from the series alone ([proofs](proofs.md)), script the HAL plug-in step, and add a macOS XNU build check in CI. | `Q96`, `Q100` |

For contributors looking for a place to help, the standing technical walls divide cleanly into two
independent tracks:

- **Pi 5 kernel and hardware drivers:** SMP bring-up (`IOCPU` + PSCI), an IOKit
  `IOInterruptController` + GPU interrupts (`SPI 249`), SDHCI DMA/high-speed/CRC debugging, and
  BCM2712 PCIe + `mip0` + RP1 (which unlocks USB, Ethernet, and HID).
- **Graphics and system polish:** removing the 8 MiB/frame CPU copy in the display path, silencing
  crash-looping daemons, cutting boot time, and closing the reproducibility gaps (clean rebuild of
  the full patch series and macOS CI).

## Dead ends

The bench journal maintains a full "Dead ends (do not retry)" table in
[HIL_JOURNAL.md](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md).
The ten entries below save a newcomer the most hardware time:

| Dead end | Why not to retry it |
|---|---|
| Putting `pieeprom.bin`, `recovery.bin`, or `boot.conf` on TFTP (or running `rpi-eeprom-config -a` without an image) | The Pi 5 bootloader rewrites its EEPROM from TFTP recovery files, and `-a` without an image flashes a newer package release; TFTP needs only `config.txt`, loader, DTB, and payload. |
| Linking the Pi 5 loader at `0x200000` (`make loader BOARD=pi5`) | Stock Pi 5 firmware relocates `kernel8.img` to `0x80000` and triggers `wrong load address`; build with `LOAD_ADDR=0x00080000 BUILD_NAME=pi5-0x80000`. |
| Passing a physical address in `boot_args.deviceTreeP` | XNU reads the ADT after dropping the identity map and stays completely silent; pass `virtBase + (ADT - physBase)`. |
| Serving `start4.elf` / `fixup4.dat`, setting `ramfsaddr=0x40000000`, or moving `device_tree_address` above `0x2efec200` | The Pi 5 EEPROM never fetches `start4.elf`, refuses an initramfs in the upper bank (`initramfs disabled`), and refuses a higher DTB address. |
| Serving a ramdisk larger than ~100 MB over TFTP | The EEPROM bootloader terminates any TFTP transfer at 30.0 s (~93 MiB max at 3.3 MB/s); large roots must come from the SD card. |
| Cutting, deleting, or sparsifying dyld shared cache subcaches (or stubbing down to 16 KiB) | `dyld` rejects the whole cache if any subcache is missing or truncated; HFS+ has no sparse files; stubs must preserve the first 224 KiB + signature, and `.25`/`.26` plus 9 text subcaches must stay whole. |
| Calling `printf()` from an IRQ handler or `serial_keyboard_poll()`, or trusting DTS SPI 121 for the console | `printf()` panics with `Console I/O from interrupt-disabled context`; the bench Pi 5 routes UART10 to SPI 120 (INTID 152), not 121. |
| Reading `SD_OC: 0` as "card present" or `hil-screen`'s `pas de signal` as "no HDMI framebuffer" | The bootloader prints `SD_OC: 0` with an empty slot (trust `SD: card not detected` on HDMI), and `hil-screen` reports `pas de signal` for any all-black frame. |
| Using `dd` to slice a root image out of a QEMU file-backed RAM file | `dd` returns wrong offsets on the 4 GiB sparse file so `hdiutil` cannot mount it; read the slice with `os.pread`. |
| Passing a full `launchd` job label to `dtvsample=` | The sampler compares against the kernel's 16-character `p_comm` (`com.apple.datamigrator` is `com.apple.datami`); longer names silently match nothing. |

## How to read the evidence

Every technical claim in [facts](facts.md) and [open questions](open-questions.md) carries a
confidence level defined in [STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md):
**A** means primary source (datasheet, DTS line, XNU source, direct file inspection, or hardware
measurement); **B** means a strong secondary source or well-supported inference from an A fact;
**C** means an unverified assumption that must be tested before being relied on.
Kernel changes live in [patches](patches.md) and
[`patches/README.md`](https://github.com/elkir0/darwintv/blob/main/patches/README.md), architectural
decisions in [decisions](decisions/README.md), and the run-by-run bench record in
[`HIL_JOURNAL.md`](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md).
Raw UART logs, QEMU transcripts, and HDMI captures (`logs/`) are kept by the author outside git,
which is why their filenames appear as inline code rather than links. The logs and captures of each
milestone are published, with their hashes, as described in [proofs](proofs.md).
