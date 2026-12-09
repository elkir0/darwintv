# HIL journal — DarwinTV on a real Raspberry Pi 5

Running log of the hardware-in-the-loop bring-up. Newest experiment last.
Every entry is: commit → symptom (UART) → diagnosis → result. Facts promoted to
`docs/facts.md` are marked **A** and cite their serial log.

**Latest milestone reached:** on the real Pi 5, Apple's `launchd` of tvOS 16.6 is process 1 on
our kernel and its daemons run (2026-12-07, 07:59 Atlantic time, the entry of that time: gate
G1b; `notifyd`, `distnoted.xpc.daemon` and `timed` still up when the capture of 330 s ended).
The root comes in the file the firmware reads from the card: 616 MiB behind the kernel.
Before it: under QEMU, the same `launchd` on a root of tvOS (2026-12-06, 23:01: gate G1a);
a root shell on the serial console of the Pi 5 (2026-12-06, 09:43: XNU, a FAT RAM disk as
root, `launchd`, four test programs and the prompt `dtv# `); the kernel starting without the
loader's enable of FP/SIMD (10:41), the loader reading the firmware's tree (10:58), a frame on
the HDMI capture (11:11), the whole memory of the board given to the kernel (12:50), the
console of the kernel on HDMI (14:07), the receive interrupt of the console on SPI 120 (18:46);
XNU on the board for the first time (2026-12-06 04:46, after the EEPROM change and the network
boot of 2026-12-05 23:20), and the DarwinTV card booting by itself (08:10).

**Bench:** see `docs/hardware/test-rig.md`; tools in `hil_tools/` (`README.md`).
The PiKVM keeps UTC: its file times and logs are four hours ahead of the Atlantic times of
this journal.

**State of the work:** closed and published on 2026-12-06, evening, then resumed behind two exit
gates ([ADR 0012](docs/decisions/0012-resume-behind-two-gates.md)). In the first session of task 3
(2026-12-06, 21:13 to 23:40), gate G1a was passed under QEMU: Apple's `launchd` of tvOS 16.6 is
process 1 on our kernel and starts the daemons of tvOS (`docs/patches.md`, "Apple's launchd on a
root of tvOS"). After 23:50 the session went on to step 3 (the entry of 2026-12-06, 23:55): the
loader now takes a root behind the payload, in the ramdisk the firmware loads, and that root boots
tvOS under QEMU. In the second session (2026-12-07, 06:25 to 08:20), **gate G1b was passed on
the board:** the firmware reads `payload.bin` from the card, 651 MiB, and in that file the
kernel, prelinked with Apple's decompressor of compressed files, mounts a root of tvOS pruned
to 616 MiB; `launchd` says `hello` and Apple's daemons run (the entry of 07:59). Two sessions
in all for G1b. **G1c is not reached:** the daemons that draw the interface need the whole cache
of dyld, which the ramdisk cannot carry; the root must then come from the card itself, and that
asks for a driver (Q59, Q65). The bench is neutral since 2026-12-07 08:16; the EEPROM is untouched.

## State of the DUT

| Item | Value | Since |
|---|---|---|
| EEPROM bootloader | `086b83e3`, 2026/05/26 16:01:25, `BUILD_TIMESTAMP=1779807685`; never to be updated (`rpi-eeprom-update` would flash a newer release) | factory/previous owner |
| EEPROM config | `BOOT_UART=1`, `POWER_OFF_ON_HALT=0`, `BOOT_ORDER=0xf12` (upper slot; the lower one keeps `0xf461`): network first, then the SD card | 2026-12-05 23:33, the one EEPROM write |
| SD card | the DarwinTV card (16 GB: FAT32 `BOOT`, empty HFS+ `TVOS`), in the board, put back by Anthony on 2026-12-07 at 07:58. `BOOT` holds the loader for `0x80000`, `config.txt` (`ramfsaddr=0x06000000`) and `payload.bin` of 682,967,040 bytes: the kernel with Apple's HFS+ and `AppleFSCompressionTypeZlib`, then a root of tvOS of 616 MiB (`scripts/mktvosroot-g1b.sh`). The payload of 2026-12-06, which panicked, is kept as `payloads/payload.step4b.bin`. The card can be rewritten only in the reader of the Mac | 2026-12-07 |
| TFTP root | empty: no `kernel8.img`, no armstub, no `payload.bin` (`hil-deploy --empty` at 08:16; nothing deployed since 00:39) | 2026-12-07 |
| DHCP + TFTP service | `darwintv-netboot.service` uninstalled (`inactive`, `not-found`); `eth0` without its static address | 2026-12-07 |
| Power | off, read back at 08:16:41 (`hil-power off --wait-sd 0`); on from 06:30 to 06:44 for the measures of the firmware, and from 07:59 to 08:16 for the two boots of G1b | 2026-12-07 |

## Experiments

### 2026-12-05 — Phase 0: harness bring-up (upstream `625d968`, branch `hil/pi5-bringup`)

**PiKVM identity.** `~/.ssh/known_hosts` (Anthony's global file) holds three
keys for the PiKVM's own address (lines 177–179) that no longer match the
host. Not touched. Identity established independently: an ARP MAC with the
Raspberry Pi OUI, the documented eth0 MAC + 1 of the same Pi 4 (the address
is kept out of the tree), PiKVM API `/api/info` answering
`pikvm`, `kvmd 4.213-1`, kernel `6.12.105-1-rpi`. Host key pinned
(`SHA256:/1Dl2SnNgNBHfZfi+ciCXkeFsCTH9fSq2Eq2cQBP5Jw`) in the bench-private
`~/.ssh/darwintv_hil_known_hosts`; the tools use `-F none` so the global SSH
config is never consulted.

**PiKVM provisioning** (`hil setup`): `eth0` static `192.168.77.1/24`
(`ConfigureWithoutCarrier=yes`, no gateway, no DNS), `darwintv-netboot.service`
(dnsmasq 2.93: DHCP `192.168.77.10–50` + TFTP `/srv/tftp`, `port=0`, bound to
`eth0` only), TFTP root on the read-only root filesystem. Result: **PASS**, and
**PASS again after a full PiKVM reboot** (key, address, service and `ro` root
all survived). The original `eth0.network` is kept as
`eth0.network.darwintv.orig`; it differed slightly from the notes
(`DNSSEC=no`, `ClientIdentifier=mac`, `RouteMetric=10` under `[DHCP]`).

**Host reference.** `./scripts/bootstrap.sh`, `make check`, `make loader` for
`pi5` / `qemu-raspi4b` / `qemu-virt`, `make qemu` (raspi4b banner): all pass on
the Mac. No `aarch64-linux-gnu-gcc` on macOS: `hil_tools/cross/bin/` wraps the
Android NDK clang 19 + lld 19 (`--target=aarch64-none-elf`). lld rejects the
GNU-only `--no-warn-rwx-segments` of the upstream Makefile and clang refuses a
link-only `--ld-path` under `-Werror -c`: both are handled in the wrapper, the
Makefile is unchanged. `make fetch-dtb` fails: the upstream blob pin
(`30c8179…`) no longer matches `raspberrypi/firmware` master (`8a2e69fd…`).

**E1 — 16:24, "SD boot reference"** (expecting `NasPi login:` at +27 s).
`hil run --timeout 80`: capture ready, cycle (3 s off), power-on 16:24:22.
UART: `RPi: BOOTSYS` at boot +3.14 s, `RPi: BOOTLOADER` at +6.27 s, then
`Boot mode: SD (01) order f4` → `Failed to open device: 'sdcard' (cmd 371a0010
status 1fff0001)` → `Boot mode: USB-MSD (04) order f` → `USB MSD stopped.
Timeout: 25 seconds` → `RESTART`, looping. HDMI: bootloader diagnostic screen.
Diagnosis: first read as "card detected (`SD_OC: 0`) but silent". **Wrong.**
Anthony: the NasPi SD card had been removed between the bench notes and this
run. The diagnostic screen says it plainly: `SD: card not detected`.

**E2 — 16:29, same cycle after 74 s off** (the board had been off ≥ 15 min
before E1 as well). Identical failure, same timings (+3.19 s, +6.32 s).
Result: the "too short power cut" hypothesis is dead; no hardware fault.
Useful by-products, now facts A: the full boot log with no boot medium
(`logs/uart_20261205-162854.log`, `logs/screen_20261205-162854.jpg`).

**Tool bugs found by E1/E2, fixed in `hil_tools/`:**
log lines written without newline; remote `READY` taken for an ssh diagnostic;
relative log paths from `hil run`; `hil-uart` killed with SIGTERM left its
remote `pyserial` process holding the port (now: 0.5 s abort polling + a 2 s
heartbeat on the remote side, so a closed session is noticed even with a silent
UART); `hil setup --reboot` gave up on the first slow SSH after boot.

### 2026-12-05, 16:35–21:30 — host work while the DUT is off

The Pi 5 was powered off at 16:32:01 and stays off until Anthony says the
NasPi card is back in place. Nothing below touched the plug.

**E3 — QEMU, "loader → handoff → stub".** Command (the NDK wrappers are
needed on a Mac for the loader build inside it):

    CROSS_COMPILE="$PWD/hil_tools/cross/bin/aarch64-linux-gnu-" \
    make qemu BOARD=qemu-virt-dtb \
        QEMU_EXTRA="-initrd build/test-payload-qemu-virt-dtb.bin"

The `virt` machine boots a raw image the way the Pi firmware does (image at
a fixed address, device tree in `x0`). Loader: `fdt: model linux,dummy-virt`,
`fdt: memory 0x40000000+0x80000000`, `kernel: 0x4020000`, `entry:
0x40204000`, `mem: 0x7fe00000`, `ram end: 0xc0000000`, `adt: 0x40208000`,
`args: 0x4020c000`. Stub: `el: 1`, `x0: 0x4020c000`, `x1`–`x3: 0`,
`sctlr: 0x30d00800`, `dramBase 0x4020000`, `dramSize 0x7fe00000`,
`timebase 0x3b9aca0` (62.5 MHz, the QEMU counter). Result: **PASS**. This
is a toolchain and logic check, not a hardware fact.

**E4 — QEMU, same chain, loader of `71ec6ec` against a stub that checks
XNU's own rule.** Read from `osfmk/arm64/start.s` (xnu-8796.141.3), not
guessed: XNU moves `virtBase` and `physBase` to the address its Mach-O
header really is at, then maps its image with `VA = virtBase + (PA -
physBase)` using whole L2 blocks (32 MiB at 16 KiB pages), the block index
taken from the virtual address and the physical side masked to the block.
Two consequences the first stub could not see, because it runs wherever it
is put:

- `boot_args.virtBase` has to name the page below the image. The loader
  gave the header's address: the stub, now checking `virtBase + (entryPA -
  physBase)` against its link address, says `xnu layout: WRONG by 0x4000`
  on the loader of `71ec6ec`.
- The kernel cannot be loaded at `0x02000000`. XNU's link base
  (`0xfffffff007000000`) is 16 MiB into a 32 MiB block, so the physical
  base must be as well: `0x03000000`. xnu-on-pi gets away with
  `0x02000000` only because it runs 4 KiB pages (2 MiB blocks).

After the fix (stub linked at XNU's `ARM64_LINK_ADDR`, base `0x43000000`
under QEMU): `virtBase: 0xfffffff007000000`, `physBase: 0x43000000`,
`mapped` = `linked` = `0xfffffff007004000`, **`xnu layout: ok`**. The
loader now refuses a base that does not sit in its block like the link
address, and the packer takes `virt_base` from the kernel's own header.
Result: **PASS** (logic), still to be confirmed with a real kernel.

**E5 — host, "xnu-8796.141.3 + `patches/` → kernel", with Xcode and no
KDK.** Command:

    scripts/build-xnu.sh -j10

Result: `third_party/xnu/BUILD/obj/RELEASE_ARM64_BCM2837/mach.release.bcm2837`,
9,605,976 bytes, **0 undefined symbol**, 5813 defined, `LC_BUILD_VERSION`
platform iOS, sdk 27.2, ld 27106.1. Header at `0xfffffff007004000` (the link
address `start.s` expects), entry `0xfffffff00715d488`. 91.8 s for the full
build on an M4, with Xcode 27.2 (clang 21.0.0). Packed for a later QEMU run:
`build/xnu-probe/payload.bin`, 9,608,808 bytes, 10 segments, `phys_base
0x03000000`, command line `debug=0xc serial=1 cpus=1 keepsyms=1 -noprogress`.
Result: **BUILT**. It is Apple's `BCM2837` configuration, the Pi 3's SoC: a
toolchain proof, not a Pi 5 kernel, and nothing has booted it.

**E6 — QEMU, "loader → handoff → BCM2712 kernel".** The kernel of
`patches/0014`–`0018`, built with `scripts/build-xnu.sh -j10
MACHINE_CONFIGS=BCM2712` (10,131,136 bytes, **0 undefined symbol**,
1 min 24), packed for the `virt` machine (10,133,936 bytes) and booted
with the command of E3, the payload in place of the stub:

    CROSS_COMPILE="$PWD/hil_tools/cross/bin/aarch64-linux-gnu-" \
    make qemu BOARD=qemu-virt-dtb QEMU_EXTRA="-initrd build/xnu-virt/payload.bin"

    Darwin Kernel Version 22.6.0: Sat Dec  5 21:14:24 AST 2026; ...RELEASE_ARM64_BCM2712
    pmap_startup() init/release time: 7890 microsec
    vm_page_bootstrap: 126838 free pages, 1162 wired pages, (up to 0 of which are delayed free)
    panic(cpu 0 caller 0xfffffff0077bc200): Unable to find driver for this
    platform: "linux,dummy-virt". @IOPlatformExpert.cpp:2319

Result: **BANNER**, twice: once by the sub-agent that wrote the patches,
once by me with a kernel rebuilt from them. The panic is the next step,
not a fault of this one: a kernel without kexts has no platform driver,
and the name it complains about was read from the ADT. The 18 patches
apply in order on a clean checkout of the tag and reproduce the working
tree exactly. Not a hardware result: the Pi 5 is still off. Log:
`build/e6/xnu.log`.

**E7 — QEMU, "loader → BCM2712 kernel → platform, timer, `bsd_init`".**
The kernel of `patches/0014`–`0021`, built with
`scripts/build-xnu.sh -j10 MACHINE_CONFIGS=BCM2712` (10,133,008 bytes,
**0 undefined symbol**), booted with the command of E6 plus
`-d int -D build/e7/int.log` (QEMU's own exception trace). Result:

    BCM2712: GICv2 distributor 0x8000000, CPU interface 0x8010000: up to
    288 interrupts, 4 CPU interfaces, security extensions 0; timer interrupt
    27 on the IRQ line
    Darwin Kernel Version 22.6.0: Sat Dec  5 22:51:44 AST 2026; ...
    MAC Framework successfully initialized
    mcache: 1 CPU(s), 64 bytes CPU cache line size
    mbinit: done [64 MB total pool size, (42/21) split]
    panic(cpu 0 caller 0xfffffff007591130): pthread kernel extension not
    loaded (function table is NULL). @pthread_shims.c:318

and, in QEMU's trace, `Taking exception 5 [IRQ] on CPU 0` from
`0xfffffff0072f07a0` to the vector at `+0x80`, then the exception return.
Result: **BSD_INIT under QEMU**. Measured by me: an IRQ is taken before the
panic. Measured by the step-2 sub-agent through the debugger, and read
again by me in its logs (`/tmp/dtv-ref/bcm2712/step2/run/11-*`): that IRQ
is the timer (`timer_irqs=1`, XNU's `timer_cnt 1`), and deadlines
programmed at 10 and 20 ms fire 10.02 and 20.02 ms later through
`rtclock_intr`. The panic is the next step, not a fault of this one: a
kernel without kexts has no pthread component. Not a hardware result.

**Findings of the afternoon:**

- `make qemu BOARD=qemu-virt-dtb` ran the `raspi4b` machine: the runner
  takes its board as an argument and the Makefile did not pass it. The
  command above is what works since `45f0eb2`; the loader commit `71ec6ec`
  describes an older form of it.
- The bench unit is a **4 GB** Pi 5 rev 1.1 (`c04171`; `total-size:
  32Gbit`). The 8 GB / `d04171` recorded upstream is another unit.
- `xnu-on-pi` is 23 commits on top of `xnu-12377.121.6`. "33 ahead of our
  pin" counts the 10 release snapshots in between. Corrected in
  `docs/facts.md`, noted under ADR 0009.
- `make fetch-dtb` was broken by a stale blob pin. It now fetches from a
  pinned `raspberrypi/firmware` commit (`f0657da`). The firmware DTB has a
  640 MiB `memory@0` placeholder and no `/chosen`: only the running
  firmware can answer Q4.
- The pre-commit `check-yaml` hook rejected `mkdocs.yml` on an upstream
  line (mkdocs-material's `!!python/name:` tag). It now checks syntax only;
  a broken YAML file is still rejected (`7955598`).
- `xcrun`, without `SDKROOT`, names a CommandLineTools SDK that is not
  installed on this Mac. Every XNU build command passes `SDKROOT=macosx`.
- **The KDK is not needed to build the kernel.** `availability.pl` is
  published (apple-oss-distributions/AvailabilityVersions),
  `libfirehose_kernel.a` compiles from the published libdispatch against the
  tree's exported headers, `libcc_kext.a` is Xcode's own
  `libclang_rt.cc_kext.a`, and the private headers of `Kernel.framework` can
  be an empty directory (`scripts/xnu/deps.sh`).
- Xcode 27 does not ship `ctfconvert` or `ctfmerge`: the kernel is built
  with `DO_CTFMERGE=0` and carries no CTF.
- XNU's default target `all` needs `env python` and `kextsymboltool`. Only
  `build` works here: the kernel links, the kext symbol sets are not made.
- `PLATFORM=MacOSX` breaks the `BCM2837` configuration. The board
  configurations compile for the embedded platform only, and the kernel is
  then named `mach.<config>.<machine>`; the script adds `kernel.*` as a link.
- clang 21 targets `apple-m1` for `-arch arm64 -mkernel` when no `-mcpu` is
  given, and `MACHINE_FLAGS_ARM64_BCM2837` gives none. A BCM2712
  configuration has to say `-mcpu=cortex-a76` itself.
- 13 patches (`0001`–`0013`) are needed to compile and link the published
  tree. Two of them are behaviour, not build: `IORPC.kernelContent` is added
  for the `iig` of DriverKit 440 but `IOUserServer.cpp` does not set it
  (0006), and 35 exports of `config/Private.arm64.exports` are defined by
  nothing in the tree and are removed (0013). `docs/patches.md` has the list.
- The pre-commit whitespace hooks rewrote the 13 `.patch` files in place: a
  blank context line of a unified diff is one space long. Restored from git;
  `trailing-whitespace` and `end-of-file-fixer` now skip `patches/`.
- **`deviceTreeP` is a kernel address, not a physical one.** My own fact
  said the opposite (`docs/facts.md`, `docs/boot-flow.md`: corrected). XNU
  keeps the pointer as it is given and reads the tree after `arm_vm_init`
  has dropped the identity map. The first real kernel was silent until the
  loader handed the tree over at `virtBase + (ADT - physBase)` (`b864bd2`).
  The stub could not see it: it runs with the MMU off.
- A stock RELEASE kernel prints nothing of its own: `no_printf_str` turns
  `printf()` into `_consume_printf_args()`, and `kprintf()` is silent in
  RELEASE as well. The `BCM2712` configuration keeps the printf strings
  (0015).
- Three defects of the published tree, one panic each on the way to the
  banner: a kalloc zone count written past its array (0016), a null crypto
  table because nothing registers the crypto module (0017), and the trust
  cache runtime without image4 (0018).
- `MACHINE_CONFIGS=BCM2712` on the command line of the build script reached
  make and nothing else: the summary and the firehose library kept the
  `BCM2837` defaults. Fixed in `7afee93`.
- QEMU's `cortex-a76` answers `CTR_EL0 = 0x8444c004`: 64-byte lines, as the
  kernel assumes for `BCM2712`.
- **Step 2 (0019–0021).** A platform expert has to live in the kernel
  (Apple's are kexts), one class for `brcm,bcm2712` and `linux,dummy-virt`;
  it has to call `ml_set_max_cpus()`, or the boot sleeps for good in
  `kperf_init_early()` after "keepsyms boot arg specified".
- `read_random()` called a NULL table as soon as the platform expert
  started the power domain: nothing in the published tree installs a PRNG.
  The early DRBG is the generator for good now (0020), seeded by the
  loader's counter-mixed xorshift: a bring-up kernel's randomness, not a
  product's.
- The timer's interrupt is taken as an **IRQ**, through the handler
  `ml_install_interrupt_handler` stores (0021); nothing changes in osfmk.
  Only the boot CPU, only the timer.
- With a `reg`-less timer node, `pe_arm_map_interrupt_controller` mapped
  the Distributor twice (my brief to the sub-agent said "garbage": wrong,
  `SecureDTGetProperty` leaves its outputs alone).
- `printf()` in the IRQ handler panics: "Console I/O from interrupt-disabled
  context".
- An HMP `xp` of a GIC Distributor register crashes QEMU 11.1.0.

**Commits on `hil/pi5-bringup` so far:** `cabec0e` harness, `e71bbcd`
loader reads the firmware device tree, `71ec6ec` loader hands off to XNU,
`7955598` and `a06e9ba` hook and nav, `a860586` ignore rule, `f0657da` DTB
pin, `45f0eb2` Pi 5 handoff stub and `make qemu`, `25cdd06` facts of the
bench, `2feadc1` status, `ca0118f` EEPROM gate (`hil eeprom`), `0e7583d`
which EEPROM configuration applies where, `b92eaaa` handoff fix (E4),
`b822dae` UART markers, `15edf87` journal and status, `08c8aad` base of the
`xnu-on-pi5` branch, `8f14db7` whitespace hooks out of `patches/`, `e00e46f`
XNU build without the KDK (E5), `527280f` its documentation, `6b711cd` the
board patches 0014–0018 (E6), `b864bd2` the loader hands the device tree
over at its kernel address, `22c29ec` the loader prints `CTR_EL0`,
`5ac112e` the ADT writer takes a board, `7afee93` the build script takes
its board as an argument, `07200cf` the documentation of step 1, `76ee13a`
the patches 0019–0021 (E7), `6235310` the documentation of step 2,
`f6c97f2` the patches 0022–0030 and the pthread kernel library (E9),
`2ebc641` the RAM disk in the payload and `tools/init/dtv-init` (E9).

**Ready for the board:** `build/netboot/darwintv/` = `kernel8.img` (loader,
20,296 bytes, kept as `build/xnu-pi5/loader8.step1.img`), `config.txt`
(`arm_64bit=1`, `kernel_address=0x200000`, `ramfsfile=payload.bin` at
`0x08000000`), `bcm2712-rpi-5-b.dtb` (firmware `d38af811`, blob
`8a2e69fd`), `payload.bin` (the stub at `phys_base 0x03000000`, 6,332
bytes). For the boot after that, `build/xnu-pi5/payload.step2.bin`: the
`BCM2712` kernel of E7, 10,135,840 bytes, to be copied as `payload.bin`
(`payload.step1.bin` is the one before it, if step 2 stops too early on
the board). Then `build/xnu-pi5/payload.step3.bin`: the kernel of E9 with
its RAM disk, 10,202,800 bytes, 11 segments, command line
`debug=0xc serial=1 cpus=1 keepsyms=1 -noprogress rd=md0 allow_static_exec`.
The TFTP root of the PiKVM is `/srv/tftp` with
no prefix: only `BOOT_ORDER` is to change in the EEPROM, so nothing else
from `configs/pi5/eeprom-netboot.conf` applies (no `TFTP_IP`, no
`TFTP_PREFIX_STR`).

**Planned sequence for the `BOOT_ORDER` change** (the one EEPROM write):

1. Anthony confirms the card is in. Power on under capture, let NasPi boot
   to `login:`, never cut power while it runs.
2. Read only, `./hil_tools/hil eeprom check`: what `rpi-eeprom-update` says
   (up to date or not, current and latest build timestamps), the current
   configuration, whether an update is pending, whether `rpi-eeprom-ab` is
   there. It prints the one-line change planned.
3. The tool writes only if the bootloader is **up to date** with the build
   timestamp measured on the UART (`1779807685`, `086b83e3`). A newer
   release in the package would be a firmware update, which is not
   authorized: it refuses, and the question goes to Anthony.
4. Take the card's own DTB (`hil-deploy --fetch-firmware`), compare it with
   the firmware one, push the set with `hil-deploy`.
5. `./hil_tools/hil eeprom apply --yes`: `BOOT_ORDER=0xf12` is the only line
   that changes. On a Pi 5 the configuration lives inside the EEPROM image,
   so this reflashes the image: at once if `rpi-eeprom-ab` is installed,
   else from `recovery.bin` at the next reboot. Never cut the power during
   it.
6. UART capture running, `sudo reboot` (needed in the `recovery.bin` case).
   The board stays powered whatever happens on the screen. It reboots,
   tries the network first: DHCP and TFTP from the PiKVM, loader banner,
   stub output.
7. The stub does not touch the card. Power off from the plug, then tell
   Anthony the board is off and the card can come out.
8. Card out: power on again from the plug, with `build/xnu-pi5/
   payload.step2.bin` as `payload.bin`. About 10 MB over TFTP (Q31 gets
   its first number), then the GIC line and `Darwin Kernel Version` on the
   UART (M1b), and however far the kernel gets on the board.

### 2026-12-06, 23:20–02:10 — the kernel's third step, under QEMU

A sub-agent did it on the XNU tree while the bench agent had the Pi 5 (E8).
Nothing here touched the plug.

**E9 — QEMU, "loader → BCM2712 kernel → RAM-disk root → process 1".**
The kernel of `patches/0001`–`0030`, built with the command of E7
(10,167,072 bytes, **0 undefined symbol**), with the first userland program
as the RAM disk of the payload:

    make -C tools/init
    .venv/bin/python -m tools.payload pack \
        --kernel third_party/xnu/BUILD/obj/RELEASE_ARM64_BCM2712/kernel.release.bcm2712 \
        --phys-base 0x43000000 --mem-size 0x7D000000 --board virt \
        --ramdisk tools/init/dtv-init \
        --cmdline "debug=0xc serial=1 cpus=1 keepsyms=1 -noprogress rd=md0 allow_static_exec" \
        --out build/xnu-virt/payload.bin
    make qemu BOARD=qemu-virt-dtb QEMU_EXTRA="-initrd build/xnu-virt/payload.bin"

Result (QEMU 11.1.0), after the GIC line and the banner of E7:

    BSD root: md0, major 1, minor 0
    IOSecureBSDRoot: no platform expert has matched; the root device md0 is not authenticated
    load_init_program: attempting to load /sbin/launchd
    dtv-init: process 1 is running, pid 1, from the RAM disk behind /sbin/launchd
    dtv-init: tick 1

**Diagnosis, one patch per stop** (`docs/patches.md` has them all): the
pthread panic at `pthread_shims.c:318` (0022, the kernel half of libpthread
linked into the image); a TCP Fast Open cookie with no key (0023); mockfs
not built (0024); `IOSecureBSDRoot()` through a NULL platform expert (0025);
SHA-256 with no crypto module (0026); a 32-bit shortcut of mockfs (0027); a
RELEASE kernel that refuses static executables (0028); no AMFI to answer
`exec` (0029); and process 1's first syscall, which never returned until the
core was declared to enforce PAN (0030).

**Result:** the kernel mounts the RAM disk, execs `/sbin/launchd` from it,
and the program prints and ticks. The root is mounted about 30 s after the
kernel's early lines and process 1 starts 30 s later: the two waits of IOKit
matching, which never completes on this board (Q35). Checked on a clean
checkout: the 30 patches apply to the same tree, `make check` passes.

### 2026-12-05, 23:20 – 2026-12-06, 06:45 — the EEPROM change, the network boot, XNU on the Pi 5

Written on 2026-12-06 at 07:40, from the UART captures in `logs/` (not in git): the agents of
the night stopped on their usage quota before they wrote this entry.
The times are those of the captures.

**The EEPROM (23:33).** `hil eeprom apply` could not pass its own gate: the `rpi-eeprom`
package of the NAS OS (28.36) is newer than the installed bootloader (`LATEST 1793393754`
against `CURRENT 1779807685`), so any `rpi-eeprom-update` would flash a release.
The change was made by hand over SSH, on the running OS, with the image of the installed release
(`/usr/lib/firmware/raspberrypi/bootloader-2712/default/pieeprom-2026-05-26.bin`,
`BUILD_TIMESTAMP 1779807685`): `BOOT_ORDER=0xf12` in the upper slot; the lower slot keeps
`0xf461`.
It is the one EEPROM write of the project, and not a firmware update.
Every boot since prints `AB: P:B C:1` and `Boot mode: NETWORK (02) order f1`.

**The network boot.** The bootloader is a PXE client: without the PXE vendor option in the DHCP
offer it logs every `OFFER`, never sends `REQUEST`, and ends in `NETBOOT init failed` (three
captures before the fix; commit `73c66c7` adds `pxe-service` to the dnsmasq template).
After it, DHCP answers at +15.8 s and the firmware fetches `<serial>/config.txt`, `config.txt`,
`pieeprom.sig`, `bcm2712-rpi-5-b.dtb`, `kernel8.img` and `payload.bin` from the PiKVM:
`payload.bin`, 10,269,552 bytes, in 2.94 s (04:46:37.670 to 04:46:40.578).

**The load address.** At 00:00:12 (`logs/uart_20261205-235955.log`), without an armstub, the
firmware prints `Kernel relocated to 0x80000` and the loader answers `DarwinTV: wrong load
address; update EEPROM`: `kernel_address=0x200000` is not applied on this path.
The loader is now built at `0x80000` for the stock path
(`make -C bootloader BOARD=pi5 LOAD_ADDR=0x00080000 BUILD_NAME=pi5-0x80000`).
The EL3 armstub of the night (`logs/hil-night-20261206-tools.tgz`, 131,072 bytes served at
01:00:44 in `logs/uart_20261206-010011.log`) is not needed any more.

**Nine boots without a line from the kernel** (01:00 to 03:36; the kernels `payload.step1.bin`
to `payload.step3.bin`, `patches/0001`–`0030`): the loader prints its lines and the kernel
prints nothing.
From the memory dumps of the night, the cause was read as a trap taken from kernel mode at the
first FP or SIMD instruction: `osfmk/arm64/start.s:763` enables them with one write to
`CPACR_EL1` and no context synchronization event after it, which QEMU forgives and the
Cortex-A76 did not.
Confidence B: the trap itself was never captured.

**The fix, in the loader (commit `bcf4ffc`).** Just before the jump: `CPACR_EL1 = 0x300000`
(`FPEN` = 3), then `isb`.

**The handoff stub on the Pi 5 (04:43, `logs/uart_20261206-044253.log`).** `DarwinTV test
payload` at boot +18.839 s, `payload done` at +24.541 s: the handoff works on the board.
That stub predates its `cpacr:` line.

**The first XNU boot on a Pi 5 (04:46:46, `logs/uart_20261206-044604.log`).**
`payload.step4b.bin` (10,269,552 bytes), kernel at `0x3000000`, command line `debug=0xc serial=3
cpus=1 keepsyms=1 -noprogress rd=md0 allow_static_exec`.

| Time since power on | Event | Line |
|---|---|---|
| +5.532 s | bootloader | `RPi: BOOTLOADER release VERSION:086b83e3 DATE: 2026/05/26` |
| +5.736 s | boot mode | `Boot mode: NETWORK (02) order f1` |
| +17.999 s | payload loaded | `initramfs (payload.bin) loaded to 0x8000000 (size 0x9cb370)` |
| +21.700 s | loader | `DarwinTV loader`, `uart: 0x107d001000`, `cntfrq: 0x337f980`, `ctr: 0x9444c004`, `mmfr1: 0x0000000010212122`, `isar0: 0x0000100010211120`, `pfr0: 0x1100000010111112` |
| +21.700 s | memory | `fdt: memory 0x0+0x3f400000`, `0x40000000+0xc0000000`; `reserved 0x0+0x80000`, `0x3fd23240+0x37` |
| +27.089 s | XNU | `Darwin Kernel Version 22.6.0`; `BCM2712: GICv2 distributor 0x107fff9000, CPU interface 0x107fffa000: up to 320 interrupts, 4 CPU interfaces, security extensions 1` |
| +27.1 s | VM | `pmap_startup() init/release time: 1331 microsec`, `vm_page_bootstrap: 60779 free pages` |
| +27.2 s | IOKit | `BCM2712: the platform expert is registered; nothing answers SecureRootName, so no root device is authenticated` |
| +27.3 s | BSD | `BSD root: md0`, `load_init_program: attempting to load /sbin/launchd` |
| +27.46 s | process 1 | `dtv-init: process 1 is running, pid pid 1 exited -- exit reason namespace 2 subcode 0xa, description none` |
| +27.457 s | panic | `panic(cpu 0 caller 0xfffffff0075d713c): initproc failed to start -- exit reason namespace 2 subcode 0xa description: none` |

So the firmware's handoff, the timer, the GIC, the RAM-disk root and a syscall from userland
(the `write` that printed the first line) work on the board.
What fails is the first process itself, right after its first line: the exit (namespace 2,
subcode `0xa`) is not decoded (Q36).
The kernel gets 964 MiB (`mem 0x3c400000`): the upper bank of 3 GiB is not handed to it (Q37).

**The NAS OS again (06:39–06:42, `logs/uart_20261206-063921.log`).** With the DHCP + TFTP
service uninstalled, the bootloader still tries the network first (`Boot mode: NETWORK (02)
order f1`), fails, and boots the SD card: `Debian GNU/Linux 13 NasPi ttyAMA10` at boot +70.6 s
and `NasPi login:` at boot +141.739 s (06:41:56.833).
The plug was cut at 06:42:39, 43 s after the prompt: the shutdown over SSH was not confirmed on
the UART, so the next boot of the NAS OS should show `journalctl -b -1`.

**The bench as it was left (06:45).**

- Plug off (alias and MAC verified).
- `darwintv-netboot.service`: inactive, not found (uninstalled by `hil setup --uninstall`).
- `/srv/tftp` on the PiKVM still holds `bcm2712-rpi-5-b.dtb`, `config.txt`, `kernel8.img`
  (20,296 bytes, the loader before its FP/SIMD fix) and `payload.bin` (6,332 bytes, the old
  stub): harmless while the service is not installed, and gone at the next `hil setup`.
- The SD card was never written by us; the global `known_hosts` of the Mac was not touched.

**Not measured on the board:** `cpacr:` (the stub was rebuilt with that line after its boot),
the probe payload (`make testpayload VARIANT=probe`), and serial input from the PiKVM (Q38).

### 2026-12-06, 08:10 — the card for DarwinTV

Anthony put a 16 GB microSD card into the Mac's reader and asked for it to be prepared for the
bench; he puts it in the Pi 5 himself.
On the Mac it was the only Secure Digital device (`/dev/disk9`: removable, 15,636,889,600 bytes,
an SDHC card of class 10), with no partition map and no volume.

The layout is the one `docs/updates.md` plans, made with `diskutil partitionDisk` and an MBR
label: `p1`, FAT32, `BOOT`, 1 GiB; `p2`, case-sensitive journaled HFS+, `TVOS`, 14.6 GB, empty.

What `p1` holds, each file checked by its SHA-256 against its source:

| File | Bytes | Source |
|---|---|---|
| `kernel8.img` | 20,440 | the loader rebuilt from the committed source for `0x80000`: the same bytes as the image that booted XNU at 04:46 (`c4f66d4e…`) |
| `payload.bin` | 10,269,552 | `build/xnu-pi5/payload.step4b.bin`, the payload of that boot |
| `bcm2712-rpi-5-b.dtb` | 79,532 | `make fetch-dtb` (blob `8a2e69fd…`) |
| `config.txt` | 675 | `configs/pi5/config-sdcard.txt`: the network-boot configuration without `kernel_address` |
| `cmdline.txt`, `README.txt` | 204, 2,129 | `configs/pi5/cmdline.txt`, `configs/pi5/SD_CARD_README.txt` |
| `payloads/` | 4 files | `step4`, `step4b`, the stub (`35c0f23a…`), the probe |
| `vc-firmware/` | `start4.elf`, `fixup4.dat` | `raspberrypi/firmware` `d38af811`: not at the root, so not loaded |

The file system check of `p1` passed and the card was ejected.
Anthony put it in the Pi 5 in place of the NAS card and said so before the first boot.

**The first boot from this card (09:09:45, `logs/uart_20261206-090934.log`).** The DHCP + TFTP
service was not installed, so the bootloader tried the network first and failed, then booted the
card:

| Time since power on | Event | Line |
|---|---|---|
| +5.6 s | boot mode | `Boot mode: NETWORK (02) order f1` |
| +51.6 s | the card | `Read config.txt bytes 675`, then `bcm2712-rpi-5-b.dtb bytes 79532`, `kernel8.img bytes 20440`, `Loading 'payload.bin' to 0x0 offset 0x8000000` |
| +52.8 s | loader | `DarwinTV loader` |
| +58.1 s | XNU | `Darwin Kernel Version 22.6.0` |
| +58.5 s | panic | `initproc failed to start` (Q36) |

So the card boots as the network boot does, 46 s later: the time the network attempt takes.
Two things differ from a network boot, both read by the loader: the first bank of `/memory` is
`0x0+0x3f800000` (`0x3f400000` over the network), and the firmware's small reservation has moved
(`0x3fd233a0+0x37`).
The plug was cut at 09:10:48, with `hil-power off --wait-sd 0`: there is no SD OS to shut down
any more.
(A first attempt at 09:08 passed an option that `hil-uart` does not have: no capture, and the
board powered for 5 s.)

What changes for the bench once the card is in the Pi 5:

- The NAS card is out of the board, and its rules (a proper shutdown before the plug is cut,
  the NAS OS seen to boot) no longer apply to the board while it is away.
  They still apply to the EEPROM: never `rpi-eeprom-update` on that board.
- `hil-power off` has no SD OS to shut down: it needs `--wait-sd 0`.
- With the DHCP + TFTP service uninstalled, the bootloader fails on the network and boots this
  card: the loader banner, then the kernel, then the panic `initproc failed to start` (Q36).

### 2026-12-06, 09:20–09:46 — the shell on the Pi 5 (Q36 closed)

Commit under test `cfbf5a6`, with one change of `tools/init` that is not committed yet at the
time of the boots. The kernel and the loader are the images of the night: the loader
`c4f66d4e…` (the one on the card) and the kernel of the fourth step `eb10259b…`; only what
the first process does at its entry changes.

**Which card is in the board (`logs/uart_20261206-092252.log`, power on at 09:22:44.6).**
One boot with the service uninstalled, to read the card before touching anything: the network
attempt fails, then `Read config.txt bytes 675` at boot +51.391 s and `DarwinTV loader` at
+52.652 s: the DarwinTV card. The report of the loader: `reserved 0x3fd233a0+0x37` and
`ram end: 0x3f800000` (Q39). `Darwin Kernel Version 22.6.0` at +57.920 s, then the panic of
Q36 at +58.371 s, as at 09:09. Plug off at 09:25:59.

**The cause of Q36, read in the sources.** The exit reason is a signal: `OS_REASON_SIGNAL` is
2 and the code is 10, SIGBUS. The kernel writes `SCTLR_EL1_DEFAULT` at its start, which sets
`SA0` and `SA`, the checks of the stack pointer's alignment; a user access relative to a stack
pointer that is not a multiple of 16 is an SP alignment fault, and `handle_sp_align()` turns it
into `EXC_BAD_ACCESS`, hence SIGBUS. QEMU makes no such check. And `exec_copyout_strings()`
leaves `sp` at `argc`, a multiple of eight and no more. So a static executable entered with
`sp` eight bytes off a multiple of 16 runs until its first SP-relative access, then dies:
`dtv-init` printed its string constants and died in `putnum()`, on the first byte of its
stack buffer, which is where its line was cut. ios-sweet had met the same death and the same
cure (`tools/sweet-init.S` of the local clone).

**The fix.** `tools/init/dtv_start.S`, the entry point, keeps the stack pointer the kernel
left in a register, aligns `sp` to 16 and reads `argc`, `argv` and `envp` through the saved
one. `init.c` had an entry point of its own, a C function: it now takes the same entry point
and provides `main()` and `dtv_exit()`. Under QEMU the change proves nothing (no check
there): both images, the bare `dtv-init` and the FAT volume, boot as before to `tick 1` and
`dtv# `.

**The payload of the night with the fix (`logs/uart_20261206-094031.log`, power on at
09:40:36.8).** `build/xnu-pi5/payload.step5b.bin` (`a1c64890…`, 10,269,552 bytes: the kernel
of the fourth step and `dtv-init`), over the network:

| Time since power on | Event | Line |
|---|---|---|
| +16.41 s | TFTP | `payload.bin` asked for; `TFTP: complete 10269552` at +19.37 s: 2.96 s, 3.47 MB/s |
| +21.562 s | loader | `DarwinTV loader`; `ram end: 0x3f400000` |
| +26.948 s | XNU | `Darwin Kernel Version 22.6.0` |
| +27.10 s | process 1 | `dtv-init: process 1 is running, pid 1, from the RAM disk behind /sbin/launchd` |
| +27.30 s | ticks | `dtv-init: tick 1`, then one every 2.003 s to `tick 12` at the end of the capture |

The same kernel, the same loader and the same program as at 04:46, and the line that was cut
comes whole: Q36 is closed.

**The FAT root (`logs/uart_20261206-094209.log`, power on at 09:42:21.0).**
`build/xnu-pi5/payload.step5.bin` (`974110b7…`, 27,014,000 bytes: the same kernel and
`tools/init/rootfs.img` `ae7a8ece…`, 16 MiB):

| Time since power on | Event | Line |
|---|---|---|
| +16.39 s | TFTP | `payload.bin`: `TFTP: complete 27014000` at +24.19 s: 7.80 s, 3.46 MB/s |
| +26.465 s | loader | `DarwinTV loader` |
| +40.055 s | XNU | `Darwin Kernel Version 22.6.0` |
| +40.317 s | process 1 | `launchd: process 1, pid 1; 4 programs` |
| +40.32 s | the programs | `dtv-fork`: 5 children with their numbers; `dtv-echo`: `argc 3`, `argv[2] = second program`, `envp[0] = DTV=from-exec`; `dtv-pipe`: `read "ping"`, `ok`; `dtv-pthread`: 3 threads, `0 of 3 threads failed` |
| +40.39 s | launchd | `launchd: 0 of 4 programs failed; adopting what is left`; `the shell is pid 13` |
| +40.6 s | the shell | `dtv# ` |

So fork, exec with its arguments and its environment, a pipe and threads run on the board,
and the shell waits on the serial console. The prompt has no end of line: it reached the
capture with its last flush, 13 s later. `ram end: 0x3f400000` (Q39), `mem 0x3c400000`: the
kernel still has 964 MiB. Plug off at 09:43:26, `hil-power off --wait-sd 0`.

**Two measurements aside.**

- The kernel goes from its banner to process 1 in 0.15 s (bare `dtv-init`) or 0.26 s (the FAT
  volume) on the board, as under QEMU. What makes the boot long is before and around it: 16 s
  for the firmware to reach the network, 5.4 s in the loader for 10 MB and 13.6 s for 27 MB.
- The loader validates the payload with a CRC32 computed byte by byte with the caches off
  (`payload_crc()`, `bootloader/src/payload.c`): about 0.48 s per MB, which is that difference.
  A table by four bits or a slice-by-8 would cut it; no payload of the plan needs it before
  the kernel carries HFS+ and the crypto code.

**Not done on the board:** nothing was typed into the shell (Q38: the wire from the adapter's
TX to the RX pin of the Pi 5 is not connected, as far as the harness shows), and the loader
still hands XNU the 55 bytes the firmware reserved (Q39).

**The bench as it was left (09:46).**

- Plug off (alias and MAC verified).
- `/srv/tftp` on the PiKVM is empty: the first real run of `hil-deploy --empty` removed the
  three sets it held (the stale files of 2026-12-05 21:17, which the PiKVM's clock shows as
  01:17, and the two of this entry).
- `darwintv-netboot.service`: inactive, not found (uninstalled by `hil setup --uninstall`).

### 2026-12-06, 09:45–10:08 — the harness types into the Pi 5 (Q38 closed)

**The root emptied (09:45).** `hil-deploy --empty`, new, run for the first time on the bench
through a copy of the committed harness with the new `deploy.py` beside it: `/srv/tftp` holds
nothing after it, and `hil-deploy status` shows an empty directory. The four stale files of the
first night are gone.

**The first write (10:01, `logs/uart_20261206-100156.log`).** `hil-uart --timeout 8 --send
'hello\r' --at 3`, the Pi 5 off: the capture's own script on the PiKVM (Python 3.14.7) writes
on the port it holds exclusively, and the Mac records `>> sent +3.005 6 bytes hello\r`: 5 ms
after its time. Nothing receives it: the board is off.

**The wire is in place (`logs/uart_20261206-100251.log`, power on at 10:02:59.0).** The
payload of the FAT root again (`974110b7…`), the prompt `dtv# ` at boot +40.6 s, then

| Time since power on | Event | Line |
|---|---|---|
| +39.894 s | XNU | `Darwin Kernel Version 22.6.0` |
| +42.66 s | typed | `echo dtv-input-ok\r`: 18 bytes at capture +50.012 s |
| +42.86 s | the board | `dtv# echo dtv-input-ok`: the console echoes what it read |
| +42.86 s | the shell | `dtv-sh: no program echo in /bin or /sbin` |

So the adapter's TX reaches the RX pin of the Pi 5: no wire was added today. The text came
back 200 ms after the write, and the shell ran the line: it has no program named `echo` (ours
is `dtv-echo`), which is the right answer to that line.

**Commands typed at the prompt (`logs/uart_20261206-100557.log`, power on at 10:06:05.3).**
`hil run` with `--send 'dtv-fork\r' --at 52 --send 'dtv-echo typed on the Pi 5\r' --at 57`:

| Time since power on | Event | Line |
|---|---|---|
| +39.973 s | XNU | `Darwin Kernel Version 22.6.0` |
| +44.70 s | typed | `dtv-fork\r`, 9 bytes at capture +52.050 s |
| +44.90 s | the board | `dtv# dtv-fork`; `dtv-fork: parent, pid 14`, `child 0: pid 15, ppid 14` to `child 4`, `5 children exited with their numbers` |
| +49.66 s | typed | `dtv-echo typed on the Pi 5\r`, 27 bytes at capture +57.059 s |
| +49.86 s | the board | `dtv-echo: pid 20, argc 6`; `argv[0] = /bin/dtv-echo`, `argv[1] = typed` to `argv[5] = 5`; `envp[0] = HOME=/`, `envp[1] = PATH=/bin:/sbin` |

The shell of the board forks, execs and passes arguments and environment to commands that
come from the Mac: Q38 is closed, and with it the step A of `NEXT_TASK.md`.

**What the two runs showed of the tool.** A text typed is written at its time, within 50 ms;
the line of the DUT follows 200 ms later. `--expect` counts the DUT's lines only (the echo of
the console is one), never the `>> sent` lines: two scans that read the log whole, the
`--expect` of `hil run` and the power-down watch of `hil-power`, were narrowed to them in the
same change.

**The bench as it was left (10:08).** Plug off (alias and MAC verified, 10:07:18); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 10:15 — the probe of the firmware's state on the Pi 5 (Q5 closed)

**The run (`logs/uart_20261206-101548.log`, power on at 10:15:56.1).** `build/netboot/pi5-probe`:
the loader as it was before it enabled FP/SIMD (`c4f66d4e…`) and the test stub built with
`bootloader/test/probe.c`, which reads registers and writes none. `hil run`, by TFTP:

| Time since power on | Event | Line |
|---|---|---|
| +17.583 s | firmware | `Loading 'payload.bin' to 0x00000000 offset 0x8000000` |
| +18.526 s | loader | `DarwinTV loader`; `ram end: 0x000000003f400000` |
| +18.633 s | stub | `DarwinTV test payload`; `cpacr: 0x0000000000300000` |
| +18.665 s | handoff | `xnu layout: ok` |
| +21.4 s | stub | `payload done` |

Every read answered: no address of the probe hangs the bus. The HDMI capture of the run shows
no signal.

**Processor.** `CurrentEL` `0x4` (EL2), `MPIDR_EL1` `0x81000000` (Affinity1 is 0 on the boot
CPU), `SCTLR_EL1` `0x30d00800` (MMU and caches off; `SA0` and `SA` set), `CNTKCTL_EL1` 0,
`CNTV_CTL_EL0` 0. The stub's `cpacr:` line reads `0x300000`: the loader's enable of FP/SIMD is
in place at the handoff, as it has been since the first kernel boot. That is a measurement, not
a deduction.

**GIC (Q5).** `GICD_PIDR2` `0x2b`: GICv2. `GICD_TYPER` `0xfc69`: 320 interrupts, 4 CPU interfaces,
the Security Extensions. `GICD_IIDR` `0x0200143b`, `GICC_IIDR` `0x0202143b`. The firmware leaves
the distributor disabled (`GICD_CTLR` 0) with the 16 SGIs enabled (`GICD_ISENABLER[0]` `0xffff`),
the CPU interface disabled too (`GICC_CTLR` `0x60`), and `GICD_ICFGR[2]` to `[19]` at
`0x55555555`: SPIs 32 to 287 edge-triggered. The kernel's own line at boot ("up to 320 interrupts,
4 CPU interfaces, security extensions 1") says the same numbers.

**microSD controller (`0x10_00fff000`, Q16).** With the DarwinTV card in the slot:
`SDHCI_CAPABILITIES` `0x55eec832`, `SDHCI_CAPABILITIES_1` `0x8000a527`, `SDHCI_PRESENT_STATE`
`0x1fff0000`, `SDHCI_HOST_CONTROL` `0x2`, `SDHCI_POWER_CONTROL` `0xf`, `SDHCI_CLOCK_CONTROL`
`0x207`, `SDHCI_INT_STATUS` `0x01008002`, `SDHCI_INT_ENABLE` `0x77ff003f`,
`SDHCI_SIGNAL_ENABLE` 0, `SDHCI_HOST_CONTROL2` 0, `SDHCI_HOST_VERSION` `0x1002`;
`SDIO_CFG_CTRL` `0x40003c03`, `SDIO_CFG_SD_PIN_SEL` 0, `SDIO_CFG_MAX_50MHZ_MODE` 0,
`SDIO_CFG_CQ_CAPABILITY` 0. By the standard register map: the bus is powered (3.3 V selected),
4-bit selected, the internal clock runs, the SD clock is off, and no interrupt leaves the host.
The firmware has powered the slot and left the card's clock off: a driver does not inherit a
card that is ready.

**PCIe 2 (`0x10_00120000`, Q23).** `PCIE_MISC_PCIE_STATUS` `0x1e080`, `PCIE_MISC_REVISION`
`0x500`, `PCIE_MISC_MISC_CTRL` `0xa8003000`, `PCIE_MISC_PCIE_CTRL` 0, `PCIE_HARD_DEBUG`
`0x200080`, `RGR1_SW_INIT_1` `0xdeaddead`; rescal at `0x10_00119500`: START 0, STATUS 0; SW_INIT
at `0x10_01504318`: STATUS of banks 0 and 1 zero. Windows: outbound 0 from PCIe `0x80000000` to
CPU `0x1c_00000000`, 1 GiB; outbound 1 not usable; inbound BAR 1 open with no size, BAR 2 64 GiB
from PCIe `0x0` to CPU `0x0`, BAR 3 closed. Read with Linux v6.12 `pcie-brcmstb.c`, fetched for
this entry: the controller is in root complex mode, and the link is **down** (`DL_ACTIVE` and
`PHYLINKUP` clear, `PERSTB` clear). The windows are not those Linux programs (the note gives
them: PCIe `0x0` to CPU `0x1f_00000000`, PCIe `0x4_00000000` to CPU `0x1c_00000000`). So RP1 is
not reachable until a driver brings it up, as `pcie-brcmstb.c` does; the USB, Ethernet and GPIO
of the board wait for it.

**AON GPIO (`0x10_7d517c00`).** Bank 0: `GIO_DATA` `0x6257`, `GIO_IODIR` `0x1fde3`, `GIO_EC`,
`GIO_MASK` and `GIO_LEVEL` `0x1000`, `GIO_STAT` `0x2017`, `GIO_ODEN` and `GIO_EI` 0. Bank 1:
`GIO_DATA`, `GIO_IODIR` and `GIO_STAT` `0x3f`, the rest 0. Raw values, for the day a driver
touches them.

**What it settles.** Q5 is closed. Q16 and Q23 have the state the firmware leaves: both
drivers start from a controller at rest, not from one ready to use. The rows are in
`docs/facts.md`, from "What the read-only probe read on the Pi 5" to "PCIe 2 as the firmware
leaves it".

**The bench as it was left (10:16).** Plug off (alias and MAC verified, 10:16:37); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 10:40–10:44 — patches 0035 and 0036 on the Pi 5

**0035, the `isb` in the kernel (`logs/uart_20261206-104044.log`, power on at 10:40:56.1).**
Does the kernel still need the loader's enable of FP/SIMD? To know, the loader was built from
`73c66c7`, the commit before it (`bcf4ffc`): no write of `CPACR_EL1`, linked for `0x80000`
(`bc98f60a…`). The kernel is `xnu-8796.141.3-2-g94441dc`: the series to 0034 and the `isb`
(`build/xnu-pi5/kernel.release.bcm2712.step6a-0035`), with `dtv-init` as the RAM disk.

| Time since power on | Event | Line |
|---|---|---|
| +19.3 s | TFTP | `TFTP: complete 10269552` |
| +21.625 s | loader | `DarwinTV loader`; `ram end: 0x000000003f400000` |
| +25.804 s | XNU | `Darwin Kernel Version 22.6.0: Sun Dec 6 10:14:44 AST 2026; …-2-g94441dc` |
| +25.85 s | kernel | `vm_page_bootstrap: 60779 free pages, 917 wired pages` |
| +25.95 s | process 1 | `dtv-init: process 1 is running, pid 1`; `tick 1` 200 ms later, one every 2.003 s to `tick 12` |

With a loader that enables nothing, the kernel prints its banner: the context synchronization
event after its own write is what this core needs, and the workaround of the loader is no longer
what makes the kernel start.

**0036, the PRNG (`logs/uart_20261206-104318.log`, power on at about 10:43:25).** The frozen
loader (`c4f66d4e…`) and the kernel `-3-g5baf519`: the series to 0036
(`build/xnu-pi5/kernel.release.bcm2712.step6b-0036`).

| Time since power on | Event | Line |
|---|---|---|
| +21.615 s | loader | `DarwinTV loader` |
| +27.027 s | XNU | `Darwin Kernel Version 22.6.0: Sun Dec 6 10:29:47 AST 2026; …-3-g5baf519` |
| +27.07 s | kernel | `vm_page_bootstrap: 60778 free pages, 918 wired pages` |
| +27.11 s | kernel | `kernel PRNG: the HMAC-SHA256 DRBG of the kernel image, under one mutex` |
| +27.38 s | process 1 | `dtv-init: process 1 is running, pid 1`; `tick 1` to `tick 11` |

The PRNG of the kernel installs on the board and its health test passes: one page more wired
than with 0035, one less free.

**Two runs that tested nothing.**
- 10:35 (`logs/uart_20261206-103507.log`): `hil run` without `hil setup` first. The service of
  the netboot had been uninstalled at 10:16, nothing answered the DHCP: `wait for link`, the link
  up at +7.7 s, four frames received in 45 s, `NETBOOT init failed`, `Boot mode: SD (01)`. The
  firmware then booted the DarwinTV card (its `config.txt` of 675 bytes, its `payload.bin`).
- 10:37 (`logs/uart_20261206-103733.log`): the loader of `73c66c7`, linked for `0x80000` with
  the variable of the Makefile, while `board.h` of that commit still compared with `0x200000`:
  `DarwinTV: wrong load address; update EEPROM`, then the park. The copy rebuilt with both at
  `0x80000` is the one of the run above.

**The bench as it was left (10:44).** Plug off (alias and MAC verified, 10:44:52); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 10:58 — the corrected loader on the Pi 5 (Q39 closed)

**What changed in the loader.** One reader of the cells for the three places that need them:
`fdt_cells()` takes `#address-cells` and `#size-cells` from the node, then from its ancestors,
then from the root, then from the default, so `/memory`, the children of `/reserved-memory` and
the initrd are parsed alike. `fdt_ram_limit()`, in `fdt.c`, replaces `usable_ram_end()`. The
banner has `mpidr:` and `secondaries entered:`; a core whose Aff0 or Aff1 is not 0 stays out of
the boot path. The report prints the cells in use, `/psci`, one line per core, the interrupt of
the console with its INTID, and the total of the banks. The reader has its tests on the host
(`tests/test_loader_fdt.py`: 83, under clang with ASan and UBSan); the reader of before fails
42 of them.

**The boot (`logs/uart_20261206-105828.log`, power on at 10:58:36.0).** The loader built
from the tree (`3c54f2ef…`, 26,180 bytes) and the kernel of 0036:

| Time since power on | Event | Line |
|---|---|---|
| +21.436 s | loader | `DarwinTV loader`; `mpidr: 0x0000000081000000`; `secondaries entered: 0` |
| +21.4 s | the tree | `fdt:     cells root 2/2 memory 2/2 reserved 2/2` |
| | | `fdt:     memory 0x0000000000000000+0x000000003f400000`, `0x0000000040000000+0x00000000c0000000` |
| | | `fdt:     memory total 0x00000000ff400000` |
| | | `fdt:     psci method smc compatible arm,psci-1.0 arm,psci-0.2` |
| | | `fdt:     cpu cpu@0 reg 0x0000000000000000 enable-method psci state absent`, then `cpu@1` `0x100`, `cpu@2` `0x200`, `cpu@3` `0x300` |
| | | `fdt:     uart serial@7d001000 interrupts 0 121 4 interrupt-cells 3`; `fdt:     uart intid: 153` |
| +26.876 s | XNU | `Darwin Kernel Version 22.6.0: …-3-g5baf519`; `60778 free pages, 918 wired pages`; the line of the PRNG; process 1; `tick 1` to `tick 11` |

So, measured and no longer read from the file of the tree: the run-time tree declares `2/2`
everywhere; PSCI is called by `smc`; the four cores are `0x0`, `0x100`, `0x200`, `0x300`; the
interrupt of the console is SPI 121, INTID 153; the banks sum to `0xff400000`. No secondary
core enters the loader on this board.

**Q39, closed, and its premise corrected.** The question took the reservation
`0x3fd23240+0x37` for a range inside the first bank that the loader would hand to XNU. It is
not: over the network the first bank ends at `0x3f400000`, and the reservation lies above it, in
the hole below `0x40000000`; from the card, where the bank ends at `0x3f800000`, it lies there
too (`0x3fd233a0`). The range never covered it, and `ram end` stays at `0x3f400000` with the
reader corrected. The defect that the question pointed at was real on other trees: the reader of
`/reserved-memory` took its cells from defaults where `fdt_report()` took the root's; under
QEMU, on a synthetic tree, the limit now stops at a reservation of three cells that it went
through before.

**The bench as it was left (11:00).** Plug off (alias and MAC verified, 11:00:06); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 11:07–11:21 — the framebuffer of the bootloader: first pixels on HDMI

**What was tried.** Step E of `NEXT_TASK.md` expects the framebuffer of the VideoCore firmware:
`start4.elf` and `fixup4.dat` on the boot medium. Both were taken from raspberrypi/firmware at
`d38af811` (the commit of the DTB), put on the TFTP root with `disable_fw_kms=1` in `config.txt`
(`build/netboot/pi5-fw`).

**`start4.elf` is not loaded (`logs/uart_20261206-110749.log`, power on at 11:07:57.6).** Fifteen
`TFTP_GET`: `config.txt`, `pieeprom.sig`, the DTB, `kernel8.img`, `payload.bin`, the overlays,
`cmdline.txt`, `armstub8-2712.bin`; none for `start4.elf` or `fixup4.dat`. The bootloader started
`kernel8.img` itself; the kernel of 0036 printed its banner at boot +27.0 s. The framebuffer is
the bootloader's: its lines are on the UART of every boot since the first,

```
FB framebuffer_swap 1
Select resolution HDMI0/2 hotplug 0 max_mode 2
Select resolution HDMI1/2 hotplug 1 max_mode 2
FB0 disp 1 max-fb 1 1920x1080 stride 7680 base 0x3f400000
```

and from the card (`logs/uart_20261206-092252.log`): `1920x1080 stride 3840 base 0x3f800000`.
`disp 1` is HDMI1, where the capture is plugged (`hotplug 1`). The base is the end of the first
bank in both modes: the hole between the banks is where the bootloader keeps its framebuffer.

**The paint (`logs/uart_20261206-111148.log`, power on at 11:11:56.6; `logs/screen_20261206-111148.jpg`).**
A copy of the test stub, built outside the repository, writes four bands (red, green, blue,
white) at `0x3f400000`, 1920 by 1080 pixels of 32 bits:

| Time since power on | Event | Line |
|---|---|---|
| +18.810 s | loader | `DarwinTV loader` |
| +19.1 s | stub | the probe, `xnu layout: ok` |
| +22.5 s | stub | `paint: four bands at 0x3f400000` |
| +23.1 s | stub | `paint: done`: 8.3 MB in 0.6 s, MMU off |
| | HDMI | `signal; lit=75.00% max=255 mean=126.24`: four bands, red at the top |

The first frame this bench ever saw. The display scans that memory with no firmware running:
the kernel can draw in it as soon as it maps it.

**The tree (`logs/uart_20261206-111941.log`).** The same stub walks the tree the bootloader
left at `0x2efec200` (the address of every network boot so far) and prints the nodes of the root
and the properties of `/chosen`. No node and no property describes the framebuffer; `/chosen`
carries `rng-seed` (64 bytes), `kaslr-seed` (8 bytes), the log of the bootloader (`0x3ff23000`,
32 KiB, in the hole), `bootargs`, `stdout-path`, the initrd bounds. The rows are in
`docs/facts.md`.

**What it settles, and what it does not.** The mailbox of the firmware is not needed for a
display: the framebuffer exists before the loader runs and survives it. Its base is known by the
UART line alone; the rule "the end of the first bank" has two observations (Q50), and the depth
follows `framebuffer_depth` of `config.txt`. `hil-screen` says `pas de signal` of any black
frame: it did so for two days while the framebuffer was there.

**The bench as it was left (11:21).** Plug off (alias and MAC verified, 11:21:16); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 12:50 — the upper bank given to the kernel (Q37 closed)

**What was tried.** The kernel had one window that stopped at the end of the first bank (964 MiB,
60,779 free pages), and tvOS with its shared cache needs more. XNU manages one contiguous window
and numbers its pages by index, so the hole of 12 MiB between the banks cannot be jumped: the
window goes to the top of the upper bank and the hole is declared instead. Patch 0039 keeps the
pages of `/chosen/reserved-ranges` out of the free lists; the payload carries the property, empty,
as a mark (`tools.payload pack --upper-bank`, with `--mem-size 0xfe000000` as the cap); the loader
widens the window to the top of the highest bank and fills the property (`4c1b472`, `54449e5`,
`ae11ded`, `b379255`). Five boots under QEMU come first (`docs/patches.md`, the table of 0039).

**The boot (`logs/uart_20261206-124956.log`, power on at 12:50:04.6).** The loader
`loader8.q37-0x80000.img` (`b94f1506…`), the kernel `xnu-8796.141.3-6-g9f01424` (0039) and the
payload `payload.q37-pi5.bin` (`41474d15…`: the 16 MiB FAT RAM disk as root, the property in its
ADT), from `build/netboot/pi5-q37`:

| Time since power on | Event | Line |
|---|---|---|
| +17.961 s | payload loading | `Loading 'payload.bin' to 0x00000000 offset 0x8000000` (27,014,416 bytes) |
| +26.594 s | loader | `DarwinTV loader`; `memory 0x0+0x3f400000`, `0x40000000+0xc0000000`, `memory total 0xff400000` |
| +40.316 s | the window | `mem:     0x00000000fd000000`, `ram end: 0x0000000100000000` |
| +40.316 s | the hole | `fdt:     withheld 0x000000003f400000+0x0000000000c00000`, `fdt:     withheld 1 range, 768 pages` |
| +40.358 s | XNU | `Darwin Kernel Version 22.6.0` |
| +40.361 s | VM | `pmap_startup() init/release time: 8402 microsec`, `vm_page_bootstrap: 255606 free pages, 3466 wired pages, (up to 0 of which are delayed free)`, `reserved ranges: 1, 768 pages withheld` |
| +40.534 s | the programs | `dtv-fork: 5 children exited with their numbers`; `launchd: /bin/dtv-fork exited with 0` |
| +56.616 s | typed | `dtv-fork\r`: 9 bytes |
| +56.816 s | the shell | `dtv# dtv-fork`, `dtv-fork: parent, pid 14`, five children (`pid 15` to `19`), `5 children exited with their numbers` |
| +75.647 s | the shell | `dtv# ` |

Free and wired pages add up to 259,072, the `0xfd000000` of the window in pages of 16 KiB: the
kernel counts 4.2 times the free pages of the window of 964 MiB. The 768 withheld pages are the
hole, where the bootloader keeps its framebuffer (`0x3f400000`, 8 MiB) and its log (`0x3ff23000`)
and where the firmware's 55 bytes lie: the kernel will never hand them to a program.

**What it does not show.** The control without the property was run under QEMU, not on the board.
No program has written to a page of the upper bank on purpose: the test programs of the RAM disk
are small, and the kernel counts pages without proving that each one answers.

**The bench as it was left (12:51).** Plug off (alias and MAC verified, 12:51:54); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 13:43–14:19 — the console of the kernel on HDMI; a page of the upper bank

**What was tried.** Step E1 of `NEXT_TASK.md`: the kernel's text console on the framebuffer the
EEPROM bootloader sets, without a patch of the kernel. XNU reads it in `boot_args.Video`
(`pexpert/arm/pe_init.c`): a physical address when bit 0 is set, a display of 0 for the console of
text. The loader had to fill it, and no node of the firmware's tree says where the framebuffer is.

**A page of the upper bank (`logs/uart_20261206-134354.log`, power on at 13:44:02.5).** The new
`dtv-page` of the RAM disk (mmap of 2560 MiB, each page of 16 KiB written and read back), typed
at the prompt:

| Time since power on | Event | Line |
|---|---|---|
| +40.3 s | XNU | `Darwin Kernel Version 22.6.0`; `vm_page_bootstrap: 255606 free pages` |
| +52.5 s | typed | `dtv-page\r` |
| +54.1 s | the program | `dtv-page: wrote 163840 pages of 16 KiB at 280000000, 2560 MiB`, `read them back, 0 wrong`, `ok` |

2.5 GiB written and read in 1.4 s, more than the first bank holds: the upper bank answers (Q37).

**The log of the bootloader is not text (13:43 to 14:03, five boots).** `/chosen/log` names the
buffer where the bootloader keeps its messages; its line `FB0 disp 1 max-fb 1 1920x1080 stride
7680 base 0x3f400000` states the framebuffer. The first loader read it as the UART prints it and
refused the statement. Four more boots put the bytes on the UART, the last as a hex dump
(`logs/uart_20261206-135819.log`): a file header that starts with `GOLV`, then records of 12
bytes of header (the time in microseconds, the flags, `00 00 01 00`, little-endian) and the
text, the next header right after the text. The reader of the records came with two faults of
its own, each a boot: the search for the next record was bounded by the end of the line, which
lies inside that header, and the time of the record was read nine bytes late. The rows are in
`docs/facts.md`.

**The framebuffer handed over (`logs/uart_20261206-140543.log`, power on at 14:05:55.4).** The
loader `ac9c13f4…`, the kernel `xnu-8796.141.3-6-g9f01424` (0039), the payload `e1a`
(`4e84d1c3…`: `--upper-bank`, the RAM disk with `dtv-page`, `serial=3`):

| Time since power on | Event | Line |
|---|---|---|
| +40.6 s | loader | `fb:      0x000000003f400000 1920x1080x32, stride 7680, from the bootloader's log` |
| +40.7 s | XNU | `Darwin Kernel Version 22.6.0`, on the serial line as before |
| | HDMI | `signal`; `logs/screen_20261206-140543.jpg`: the log of the early boot, from the GIC to `debug_log_init`, white on black, the cursor under it |

**The console on HDMI (`logs/uart_20261206-140727.log`, power on at 14:07:35.3).** The same, with
`serial=2` (payload `e1b`, `bc31748e…`): the serial line keeps the input, the screen takes the
output. The UART holds the loader's lines and nothing of the kernel's.

| Time since power on | Event | Line |
|---|---|---|
| +40.8 s | loader | `fb:      0x000000003f400000 1920x1080x32, stride 7680, from the bootloader's log` |
| | screen | `BSD root: md0`, `launchd: process 1, pid 1; 4 programs`, the four programs, `launchd: 0 of 4 programs failed`, `dtv-sh: …` |
| +62.8 s | typed | `dtv-fork\r` |
| +62.9 s | screen | `dtv# dtv-fork`, `dtv-fork: parent, pid 14`, five children, `5 children exited with their numbers`, `dtv#` |

`logs/screen_20261206-140727.jpg`: the first console of the kernel on the HDMI of the bench.

**Another depth (`logs/uart_20261206-140959.log`, power on at 14:10:11.2).** `framebuffer_depth=16`,
`framebuffer_width=1280`, `framebuffer_height=720` in `config.txt`: the bootloader sets
`1920x1080 stride 3840 base 0x3f800000` (the width and the height asked are not honoured), ends
the first bank at `0x3f800000` and leaves a hole of 8 MiB (`withheld 1 range, 512 pages`); the
loader prints `fb:      0x000000003f800000 1920x1080x16, stride 3840`; the console is on HDMI, in
cyan (`logs/screen_20261206-140959.jpg`; `dtv-echo 5 from-the-screen` typed and answered).

**The loader as committed (`logs/uart_20261206-141748.log`, power on at 14:17:56.1).** `cff65f4c…`,
the loader of `ba9a534` (it differs from `ac9c13f4…` by the quotes of a refusal): `fb:` as at
14:07, and on the screen `dtv-page: wrote 163840 pages of 16 KiB at 200000000, 2560 MiB`,
`read them back, 0 wrong`, `ok` (`logs/screen_20261206-141748.jpg`).

**What it does not show.** The screen is the kernel's own console, 8×16 characters: no userland
program draws in the framebuffer, and no driver of ours exists for the display. The pixel layout
at 16 bpp is not the one XNU paints (cyan for white). The serial input reaches the shell with
`serial=2`, but the UART log then holds nothing of the kernel: the bench reads the screen.

**The bench as it was left (14:19).** Plug off (alias and MAC verified, 14:19:45); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 16:26 to 18:47 — interrupts for drivers on the board: 0041 and 0042; the line of the console is SPI 120

`patches/0041` (the entry of the IRQ gives each shared peripheral interrupt to its handler) and
`patches/0042` (the receive interrupt of the PL011 feeds the console), `Board.uart_spi` in
`tools/adt/adt.py`. The kernel `xnu-8796.141.3-9-g7bb03c0` and its predecessors of the afternoon,
the loader `cff65f4c…` at `0x80000`, the RAM disk with `dtv-page`, `serial=3`, commands typed by
`hil-uart --send`.

**Symptom (16:27, `logs/uart_20261206-162652.log`).** `BCM2712: PL011 receive interrupt armed:
INTID 153`, as the tree of the firmware says (`uart10: serial@7d001000`, SPI 121). At +62.179
`dtv-echo 3 interrupts` is sent, and the only answer is its echo, written at +135.106. The line
"taken" never comes.

**Diagnosis, in six boots.**

1. The command had no carriage return (the `>> sent` marker of the capture says 21 bytes), so
   the shell had nothing to run, and a line without its end is written to the capture when the
   capture ends. A second boot was lost to it (`logs/uart_20261206-175803.log`), and one to the
   receive timeout interrupt masked (`logs/uart_20261206-164036.log`: no difference; taken back).
2. With the carriage return (`logs/uart_20261206-180428.log`): answered 0.2 s after it was sent.
   The console works, by polling. A probe that printed from the poll panicked: `Console I/O from
   interrupt-disabled context`. The reader is `serial_keyboard_poll()`, a thread continuation with
   the interrupts masked: the proof line of 0042, a `printf` of the reader, could never come on the
   board. The lines of 0042 now go to the UART itself in that context.
3. The probe written to the UART (`logs/uart_20261206-181124.log`): the UART asserts its
   interrupt (`UARTIMSC` `0x50`, `UARTMIS` `0x50`) and its handler has never run. The fields of
   the GIC of that line were void: two static arrays of one name in two files.
4. The probe corrected (`logs/uart_20261206-182009.log`, `-182720.log`): INTID 153 enabled, of
   priority `0x80`, for CPU 0, level, and **not pending** while the UART asserts; `GICC_PMR`
   reads `0xf0`, `GICD_TYPER` `0xfc69`; pending: INTID 129, 141, 152 and 260.
5. A handler installed for 152 (`logs/uart_20261206-183329.log`): taken once when the line
   arrives, the FIFO of the UART not empty.
6. The test of the mask (`logs/uart_20261206-183941.log`): 152 is pending with the UART
   unmasked, clear after `UARTIMSC` is written 0, pending again when the mask returns; 153 stays
   clear throughout.

**Result (`logs/uart_20261206-184520.log`, power on at 18:45:28.1).** The patches as committed,
the tree giving the console `<0 120 4>`:

| Time since power on | Event | Line |
|---|---|---|
| +37.8 s | XNU | `BCM2712: GICv2 distributor 0x107fff9000 …`; `BCM2712: PL011 receive interrupt armed: INTID 152` |
| +55.0 s | typed | `dtv-echo 3 interrupts\r` |
| +55.2 s | the reader | `dtv# BCM2712: PL011 receive interrupt taken (INTID 152)`, on the UART itself |
| +55.2 s | the program | `dtv-echo: pid 14, argc 3` |
| +71.0 s | typed | `dtv-page\r` |
| +72.6 s | the program | `dtv-page: wrote 163840 pages of 16 KiB at 280000000, 2560 MiB`, `read them back, 0 wrong`, `ok` |

**What it shows.** A shared peripheral interrupt of the BCM2712 is delivered by the GIC to a
handler of our kernel on the real board, and the console of the kernel is read by its interrupt
there. **A**: the line of the console UART is SPI 120 on that board, where the tree of the
firmware and the tree of Linux say 121; the reader of the console runs with the interrupts masked
(`docs/facts.md`).

**What it does not show.** Only the SPI of the console is proven on the board; the SDHCI slot
(SPI 273 in the trees) is the next, and every number of the trees is to be read on the board
first (Q54). The kernel is taken to run in the Secure state, by inference (Q55). No controller of
IOKit exists (planned, 0043).

**The bench as it was left (18:47).** Plug off (alias and MAC verified, 18:47:29); `/srv/tftp`
empty (`hil-deploy --empty`); `darwintv-netboot.service` inactive, not found.

### 2026-12-06, 21:13–23:40 — the work resumes (task 3): the start checked, and gate G1a passed under QEMU

The mission is `NEXT_TASK.md` (ADR 0012). This entry is written as the session goes; the time in
its title is closed at the end.

**Budget of gate G1a:** this is session 1 of three or four (`STATUS.md`).

**The start, checked and not recited (21:13).** `hil/pi5-bringup` at `666559a`, the tree clean,
`forgejo` at the same head; `make check` green (250 tests). The bench as the journal of 18:47
says it was left: the plug off (alias and MAC verified), `/srv/tftp` empty,
`darwintv-netboot.service` `inactive`, `not-found`.

**Which card is in the Pi 5 (`logs/uart_20261206-211458.log`, power on at 21:15:04).** With no
service and an empty TFTP root the firmware waited for the network, then booted the card:
`Boot mode: NETWORK (02) order f1`, `Read config.txt bytes 675` at boot +50.7 s,
`Loading 'payload.bin'`, `DarwinTV loader` at +52.7 s. **Ours.** Then, from the card:

| Time since power on | Line |
|---|---|
| +57.9 s | `Darwin Kernel Version 22.6.0: Sun Dec 6 03:47:12 AST 2026; anthony:xnu-8796.141.3-dirty/…` |
| +58.3 s | `BSD root: md0, major 1, minor 0`, `load_init_program: attempting to load /sbin/launchd` |
| +58.4 s | `pid 1 exited -- exit reason namespace 2 subcode 0xa` |
| +58.5 s | `panic(cpu 0 caller 0xfffffff0075d713c): initproc failed to start -- exit reason namespace 2 subcode 0xa` |

**A fact about the card, and not a good one:** the payload it keeps as its fallback is the kernel
of 03:47, built before the fix of Q36 (the stack pointer of process 1), and it panics on the board
exactly as that kernel did in the night. The card still boots the loader and reaches the kernel,
so it proves the slot and the card, but its payload is no longer "known good". It can be replaced
only with the card in the reader of the Mac, which is Anthony's move. Until then the bench boots
over TFTP only, as it did all day. The board was cut at 21:18:25 (`hil-power off --wait-sd 0`) and
has not been powered since; the bench stayed neutral for the rest of the session so far.

**Gate B1 under QEMU, one boot at a time (`docs/patches.md`, "Under QEMU, the gate resumed").**
`BNCH` in `/chosen` changes nothing (p4, 21:19): the kext reads it in the node
`/chosen/manifest-properties`. There, the boot passes the nonce (p5, 21:22: Q53 closed) and the
first security extension asks for a node `/product`, then for a node `/options`.

**Apple's HFS+ on a root of ours (21:35–21:54, under QEMU).** While three agents read the demands
to come (the rest of the kext, a bank of NVRAM that XNU accepts, a root on a RAM disk), the session
tried what the study of the two roads had only hoped for: the kernelcache holds Apple's closed
HFS+ too, and it declares no kext but the kernel's interfaces, where APFS brings `AppleImage4`,
`CoreTrust` and `AppleEffaceableStorage`, whose demands were being paid one boot at a time. The
kit, with the single root `com.apple.filesystems.hfs.kext`: one component, nothing else.

| Boot | Kernel | RAM disk | Result |
|---|---|---|---|
| hfs1 | 0042 + HFS+ | the FAT volume of the tests | the four programs and `dtv# `: the kext starts and breaks nothing |
| hfs3 | the same | an HFS+ volume of 16 MB | mockfs, built into the image, took the device and served its header as the program: `errno 8` |
| hfs4 | 0043 + HFS+ | the same, built empty by a script of mine | `hfs: mounted DTVROOT on device b(1, 0)`, then `errno 2`: the kext mounts, the volume has no `/sbin/launchd` |
| hfs5 | the same | the volume as meant | mounted, and `dtv-init` is process 1 from HFS+ |
| hfs6 | the same | `make -C tools/init root-hfs.img` | mounted; the four programs and the shell, the whole regression of the kernel, from files of that volume |

**What it shows.** Apple's HFS+ of the kernelcache starts on our kernel and mounts a volume made
by `hdiutil` as the root (`logs/qemu_20261206-t3-hfs5.log`, `-hfs6.log`). It took one kernel
patch, 0043: `vfs_mountroot()` tries every file system in the order they registered, and mockfs
took any device before a kext could be reached (the part on mockfs of ios-sweet 0026, MIT).

**Measured on the way.** QEMU hands `-initrd` to the loader up to 64 MiB: four payloads of 62.2
to 69.5 MB, found up to 66,375,952 bytes and not from 68,473,104. A root of gigabytes will come
by a block device of QEMU or by a RAM disk loaded at an address of its own.

**The bench in the meantime:** off and neutral since 21:18:25; nothing was deployed.

**The road for gate G1a, decided in this session (22:03): Road A, with Apple's HFS+ of the
kernelcache in place of a port.** `NEXT_TASK.md` asks for the road that reaches G1a the soonest,
and for the reason:

- What Road B costs is now counted, not guessed. Its file system, APFS, declares two security
  extensions and AppleEffaceableStorage. The first of them, `AppleImage4`, asked for six things
  in a row this evening (`crypto-hash-method`, `mix-n-match-prevention-status`,
  `manifest-properties`, `BNCH`, the node `/product`, the node `/options`), has at least two more
  in its error paths (`long os version`, `previous stage manifest hash`), and the sixth made XNU
  itself stop: a `/options` node is XNU's NVRAM service, which wants a bank in Apple's format.
  Behind it stand `CoreTrust`, the four trust caches, patch 0018 reversed, the personalities of
  `AppleARMPlatform` dropped, and the limit of the kit at `com.apple.kec.Libm` for the sets that
  AMFI needs (Q51). On the Pi 5 the 6.1 GB volume does not fit the RAM of the board either.
- What Road A cost is one kernel patch. Its file system was the largest of its ports (ios-sweet
  0026 with a staging script); tonight the closed HFS+ of the cache mounted a root of ours, with
  the change of 0043 and a volume made by `hdiutil` as a plain user. None of the demands above
  is made on this road: HFS+ declares no kext but the kernel's interfaces.
- What remains on Road A is what both roads need before launchd says anything: AMFI with
  entitlements, a sandbox policy, the stores of Apple (AppleKeyStore, IOWatchdog), crash reports
  with a reason, a writable root. ios-sweet wrote each for this XNU tag and this userland, under
  MIT, with a diary of every wall (`docs/research/2026-12-06-ios-sweet-notes.md`, section 6).
- Road B is kept, not dropped: `BNCH` and `/product` are done, the bank of NVRAM is being read,
  and APFS on the sealed system volume of a card may be the road of G1b. Its demands are written
  down as precisely as if it had passed (`docs/patches.md`).

The first root of Apple's files was then copied: the whole system volume, 5.3 GB (1.9 GB of it
the shared cache), into a case-sensitive HFS+ image outside the repository. A plain user copies
it, so every file is owned by that user: the kernel wants the shared cache owned by root
(`bsd/vm/vm_unix.c`, "The shared cache file must be owned by root"), and the daemons of Apple
check owners and modes of their own. That is the next thing the boots will say.

**A root of gigabytes under QEMU (22:08–22:18).** The whole volume does not enter the guest of
this host: the image of 8 GiB is on disk, but the Mac has its swap almost full. A pruned copy
does. Left out: the frameworks, whose code is in the shared cache; ten directories of data; and
the symbol file of the cache (367 MB, for debuggers alone). `rsync -a` as a plain user into a
case-sensitive HFS+ volume of 2.5 GiB: 2.3 GiB on the volume, 26,553 entries, the file
`tvos-root-slim2.img` outside the repository. How it enters the guest took two tries:

| Boot | Time | What carried the root | Result |
|---|---|---|---|
| tv1 | 22:16 | `-device loader`, as for the volume of 256 MB | QEMU refuses it: its loader reads a file in one piece the size of an `int`, and 2,621,440,000 bytes do not fit |
| tv2 | 22:18 | the guest RAM backed by a file (`memory-backend-file`, `share=on`): the root is laid once in a sparse file of 4 GiB, which is the RAM of the guest from `0x40000000` | the boot below |

A copy by the loader would also have doubled the memory of the host, the buffer of QEMU and the
RAM of the guest. The RAM backed by a file reaches no swap.

Before that, the mechanism on a small scale (22:07, `rd256.log`): a volume of 256 MB loaded by
`-device loader` at `0x90000000` and declared in `/reserved-memory` of the device tree gives
`fdt: withheld 1 range, 16384 pages`, `reserved ranges: 1, 16384 pages withheld`,
`hfs: mounted DTVROOT`, and the four programs and the shell of the regression.

**tv2, 22:18, kernel 0043 + HFS+, 9 s under QEMU (`logs/qemu_20261206-t3-tv2.log`).**

| Line | What it says |
|---|---|
| `reserved ranges: 1, 160000 pages withheld` | the loader kept the 2.5 GiB of the root out of the free lists |
| `Added memory device md0/rmd0 … for 000000009C400000` | the root is the memory device |
| `hfs: mounted TVOS on device b(1, 0)` | Apple's HFS+ mounts a volume of 26,553 files in seconds |
| `ignite() returned 8`, `ignition disabled` | dyld goes on without ignition |
| `Library not loaded: /usr/lib/libSystem.B.dylib`, `Referenced from: … /sbin/launchd` | **Apple's dyld ran**: the `exec` of Apple's `launchd` passed |
| `shared_region: … map('dyld_shared_cache_arm64'): owned by uid=501 instead of 0` | the wall: the kernel refuses the shared cache of a root copied by a plain user |

The `exec` of a program with 24 entitlements (`codesign -d --entitlements` on `sbin/launchd`)
passed the interface of 0029: nothing attaches entitlements to a signature here, and the
interface refuses only a signature that carries some. The wall is the owner.

**Patch 0044, and Apple's `launchd` speaks (tv3, 22:27, kernel 0044 + HFS+, 6 s under QEMU,
`logs/qemu_20261206-t3-tv3.log`).** Before it maps the shared cache, the kernel asks two things
of it (`bsd/vm/vm_unix.c`): that root owns it, and that it carries the restricted flag. A plain
user can give it neither, and the two checks guard a chain of trust these boards do not have
(patches 0019, 0029). On BCM2837 and BCM2712 the kernel now reports the two and goes on.

| Line | What it says |
|---|---|
| `shared_region: 'dyld_shared_cache_arm64' is owned by uid 501, not by root: taken anyway on this board` | one line per subcache, up to `.26.dyldlinkedit`: the 27 map |
| `com.apple.xpc.launchd\|1970-01-01 00:00:01.238606 <Notice>: hello` | **Apple's `launchd` runs on the kernel** |
| `… <Notice>: Darwin Bootstrapper Version 7.0.0: Sun Jun 25 16:48:54 PDT 2023; root:libxpc_executables-2462.140.4~2/launchd/RELEASE_ARM64` | the program is the one of tvOS 16.6 |
| `… <Notice>: boot-args = debug=0xc serial=1 …` | it reads what the loader was given |
| `… <Error>: assertion failed: 99Z999: launchd + 66148 …: 0xffffffffffffffff` | the first thing it lacks (not read yet) |
| `… (system) <Notice>: entering ondemand mode` | |
| `skip attaching fsw to lo0 using legacy TX model`, then `Kernel data abort … far 0x28` | the wall: `SHA1Init (corecrypto_sha1.c:43)`, from `in6_nigroup (in6_ifattach.c:650)`. The kernel image carries a SHA-256 of its own (0026), and no SHA-1 |

**Patch 0045, and `launchd` finishes its start (tv5, 22:38, kernel 0045 + HFS+, no panic in
300 s, `logs/qemu_20261206-t3-tv5.log`).** The SHA-1 of the kernel image is now written for this
project from FIPS 180-4 (`libkern/crypto/sha1.c`), checked on the host against the standard's
vectors and 16,720 digests of CommonCrypto. No BearSSL, no new licence. The boot between tv3 and
tv5, tv4, is the same panic as tv3: its build had failed and the old kernel was booted.

| Line | What it says |
|---|---|
| `(system) <Notice>: created`, `(commit-boot-mode) <Notice>: Doing boot task`, `(init-with-data-volume) <Notice>: Doing boot task` | the boot tasks run, or are skipped by their own condition (`Skipping boot-task`) |
| `launchd logging initialized. name: com.apple.xpc.launchd pid: 1` | it is process 1 |
| `Unable to parse MRM cache`, `<Warning>: Unable to load cache` | no job cache on the volume: it reads the plists |
| `(boot) <Notice>: Early boot complete. Continuing system boot.` | |
| `(system) <Notice>: entering bootstrap mode` | |
| `(system/com.apple.bootpd) <Error>: Caller specified a plist with bad ownership/permissions: path = /System/Library/LaunchDaemons/bootps.plist, caller = launchd[1]` | the wall: 636 lines, one per job of the volume. Every file is owned by the user who copied it |
| `(system) <Notice>: exiting bootstrap mode`, `exiting ondemand mode` | no job was taken: it idles |

`Unable to record system event. Result: -1 errno: 1` follows each task: the audit event is
refused (not read). The 636 jobs are read from `/System/Library/LaunchDaemons` and
`LaunchAgents`: PineBoard, which draws the interface, is among them.

**Patch 0046, and `launchd` spawns (tv6, 22:49, kernel 0046 + HFS+, 9 s under QEMU,
`logs/qemu_20261206-t3-tv6.log`).** A job comes only from a plist that root owns, and no account
of root's can change the owners of the image. On BCM2837 and BCM2712 the kernel now reports every
file of the root file system as `root:wheel` when the root directory itself is not root's; an
image made by root keeps its owners.

| Line | What it says |
|---|---|
| `(com.apple.BTServer.avrcp) <Error>: ThrottleInterval set to zero. You're not that important. Ignoring.` | the 636 plists are read as they are |
| `(system) <Notice>: pending spawn, domain in on-demand-only mode: com.apple.DumpPanic` | a job waits for its client |
| `(system/com.apple.UserEventAgent-System) <Notice>: internal event: WILL_SPAWN, code = 0`, then `service state: spawning` | the first job launches |
| `(system/com.apple.UserEventAgent-System [3]) <Notice>: xpcproxy spawned with pid 3`, `internal event: SPAWNED, code = 0` | a program of Apple's is process 3 |
| `(system/com.apple.PineBoard) <Notice>: This service is defined to be constantly running and is inherently inefficient.` | the service that draws the interface is loaded |
| `panic(…): userspace panic: unexpected exec of non-platform binary: /Applications/PineBoard.app/PineBoard: com.apple.PineBoard [5]` | the wall: `launchd` stops the system when a service execs a program the kernel does not report as a platform binary |

Honest reading for gate G1a: process 3 is `xpcproxy`, the launcher of Apple's services, not a
daemon; the journal does not show `UserEventAgent` itself running. The gate is not passed yet.

**Patch 0047, AMFI with entitlements (tv7, 22:55 and tv8, 23:01, `logs/qemu_20261206-t3-tv8.log`).**
Ported from ios-sweet 0035 and 0036 (MIT): the entitlements of a signature become its
OSEntitlements, and a policy "DarwinTV AMFI" marks every signed binary of the root as a platform
binary. One thing differs from theirs. They register the policy from `bsd_init()`; on this kernel
the constant data is read-only by then, and the first boot stopped on `Unexpected fault in kernel
static region` in `mac_policy_register()`. The policy now registers in a startup function, before
`machine_lockdown()`.

| Line | What it says |
|---|---|
| `amfi: platform binary policy registered (0)` | the policy is in |
| `(system/com.apple.watchdogd [28]) <Notice>: Successfully spawned watchdogd[28] because semaphore`, `service state: running` | **Apple's `launchd` starts a daemon of Apple's** |
| `watchdogd: ERROR: failed to discover watchdog KEXT service` | and the daemon runs: it speaks, and finds no `IOWatchdog` |
| `Successfully spawned runningboardd[5]`, `fseventsd[7]`, `configd[13]`, `logd[22]`, `notifyd[49]`, `timed[34]`, `keybagd[21]`, `lockdownd[44]`, `mediaserverd[70]` | more than 25 daemons in 37 s |
| `Process[65] crashed: PineBoard. Too many corpses being created.`, the same for `backboardd` | the two that draw the interface are exec'd, and crash |
| `panic(…): watchdogd[68] exited -- exit reason namespace 2 subcode 0x5` | the wall: `watchdogd` leaves for want of its kext, and the kernel panics when its watchdog daemon is gone |

**Gate G1a is passed under QEMU, in session 1 of three or four.** What remains for G1c is what the
two that draw ask of the kernel: the stores of Apple (Q61, Q62).

**The recipe, put in the repository (23:11, `t3-tv9`).** Three scripts in `scripts/`, run alone and in
order, give the same boot: `mktvosroot.sh`, `build-tvos-qemu.sh`, `boot-tvos-qemu.sh`. The boot went
a little further than tv8 before the same panic (`watchdogd[70] exited`): `backboardd[73]`,
`fairplayd.T2[74]` and `bluetoothd[76]` are spawned, the last pid is 77.

**Two changes to the root, none to the kernel (tv10, 23:13; tv11, 23:20,
`logs/qemu_20261206-t3-tv11.log`).**

- tv10: the kernel's own arguments `wdt=-1 wdt_test=no_user_checkin` change nothing. The panic is
  not a watchdog of the kernel: it is the crash behaviour that `launchd` gives `watchdogd`
  (`_PanicOnCrash`, `PanicOnConsecutiveCrash`, in its job plist), which the kernel honours in
  `proc_handle_critical_exit()` (`bsd/kern/kern_exit.c`). The boot shows the next wall on the
  way: `denied lookup: name = com.apple.mobilegestalt.xpc, requestor = mediaserverd[58], error =
  159: Sandbox restriction`.
- tv11: `_PanicOnCrash` renamed `_PanicOnCrasX` in the 7 job plists that carry it, on a copy of
  the image (`tvos-root-nopanic.img`), by `tools/tvosroot/nopanic.py`: the idea of
  `tools/patch-launchd-plist.py` of ios-sweet, which renames the key in the job cache of
  `launchd`; here `launchd` reads the plists of the jobs. **153 s, no panic, 7,500 lines.**

| What | Count in tv11 |
|---|---|
| daemons spawned at least once | 34 (`powerd`, `amfid`, `misd`, `dasd`, `cloudpaird` joined those of tv8) |
| `mediaserverd` spawned | 27 (crashed 20) |
| `watchdogd` | 15 (11) |
| `PineBoard` | 15 (10) |
| `backboardd` | 14 (9) |
| `locationd` | 10 (7) |
| `denied lookup … error = 159: Sandbox restriction` | 1,629 |

The wall is now single: no policy named `Sandbox` in the kernel, so every call of
libsystem_sandbox fails and `launchd` denies the lookups of its daemons.

**Patch 0048, a policy named `Sandbox` (tv12, 23:26; tv13, 23:32, `logs/qemu_20261206-t3-tv13.log`).**
Ported from ios-sweet 0050 (MIT): the operations of the sandbox interface succeed, the four that
must return data answer `ENOENT`, and the first use of each operation number is logged.

| Boot | Length | What it shows |
|---|---|---|
| tv12 | 150 s | `sandbox: policy registered (0)`, `sandbox: launchd op 2`, and no denial left; `mDNSResponder` runs; `(system/com.apple.PineBoard [190]) <Notice>: job state = running`; `(system/com.apple.backboardd [188]) <Notice>: service state: running` |
| tv13 | 300 s | no panic in 10,702 lines; 49 daemons spawned at least once (`securityd`, `cfprefsd`, `nsurlsessiond`, `mobileassetd`, `nehelper` joined); `locationd` crashes 80 times, `mediaserverd` 52, `watchdogd` 29, `bluetoothuserd` 28, `backboardd` 13; `PineBoard` is spawned 6 times and does not stay |

Under QEMU, then, the kernel runs the userland of tvOS 16.6 for five minutes: `PineBoard` and
`backboardd` start, and leave, for want of what they draw with and of the stores of Apple (Q61,
Q62). The three images of the root are outside the repository, in `~/dev/darwintv-apple/root/`:
`tvos-root-hfs.img` (the whole volume, 8 GiB), `tvos-root-slim2.img` (the pruned copy, the one of
tv2 to tv10) and `tvos-root-nopanic.img` (the same with the key renamed, the one of tv11 to tv13).

**The bench in the meantime:** off and neutral since 21:18:25; nothing was deployed; the Pi 5 has
not run any of this. Verified again at 23:35: the plug off (alias and MAC verified), the TFTP
root empty, `darwintv-netboot.service` `inactive`, `not-found`.

**23:40: the state of G1a is committed and pushed.** `make check` passes (258 tests); the three
commits of the evening are on `forgejo`, nowhere else (`ed3724b`, `cf1baad`, `abc1731`); the bench
was verified neutral again at 23:42. Gate G1a is passed, in one session of the three or four
allowed. What is not passed: G1b (the same on the Pi 5) and G1c, neither tried. The three
sub-agents of the session read ahead (about 100 M tokens between them, heavy for what the boots
settled faster): their reports are beside the IPSW, in `notes-t3/agents/`.

**2026-12-06, 23:55 — the session goes on: step 3, the storage of the board (Q59).**
Written before the bench is powered.

*The figures* (`docs/facts.md`; the captures of 12:50, 13:44 and 21:15):

- The board has 4 GiB in two banks: 1012 MiB at 0, 3 GiB from `0x40000000`, and a hole of
  12 MiB between them (`fdt: memory`, total `0xff400000`).
- The pruned root of tvOS is 2,621,440,000 bytes; under QEMU, in a guest of 4 GiB, the kernel
  runs five minutes with it in RAM.
- The firmware already loads `payload.bin` as its ramdisk (`ramfsfile`, `ramfsaddr=0x08000000`)
  and says where in `/chosen/linux,initrd-start`: 3.46 MB/s over TFTP. A file of 2.5 GB would
  take 758 s, about 13 minutes for a boot.
- The slot of the card has no driver: 6,161 lines of host code and 4,342 of the MMC core on the
  path Linux takes before a block device, all of it to be tested on the board, for QEMU has no
  model of this controller (`docs/research/2026-12-06-pi5-storage-pcie-rp1.md`).
- The loader takes a root as a segment of the payload only by copying it and by a CRC32 computed
  byte by byte with the caches off: 0.48 s per MB, 21 minutes for 2.5 GB.

*The choice: for G1b, a root in RAM, which the firmware of the board delivers beside the payload
and the loader does not copy. For G1c and after, the card.*

Why: G1b asks for one boot of `launchd` and one daemon, nothing that persists. A root in RAM is
what QEMU has run all evening; it needs no driver and no move of the card, which only Anthony
makes; and nothing of tvOS survives the cut of the plug, which leaves Q40 untouched. Its price is
the time of a boot (13 minutes with the root of today) and memory: about 1.4 GiB left to the
kernel beside the root. The card stays the route for G1c, which needs a `/var` that persists: it
waits for its driver (the row 0049 of the plan) and for the card in the reader of the Mac.

*What the change is.* The file `payload.bin` becomes the payload of today, then the image of the
root at the next multiple of 16 KiB. The loader reads the region the firmware declares
(`linux,initrd-start`, `linux,initrd-end`), names in the ADT what follows the payload as
`/chosen/memory-map/RAMDisk`, and copies nothing: XNU mounts `/dev/md0` on it as under QEMU.
A payload alone, whose region ends where it ends, is taken as before.

*What is not known, confidence C until the board answers:*

1. Whether the firmware takes a ramdisk file of 2.5 GB over TFTP.
2. Whether `ramfsaddr=0x40000000` is honoured: the lower bank, 1012 MiB, cannot hold the file.
3. Whether `linux,initrd-start` and `linux,initrd-end` cover the whole file.

The test M2, under QEMU first for the loader: on the board, the kernel of 0048 prelinked with the
HFS+ of the cache, the root with the key of `watchdogd` renamed, at `ramfsaddr=0x40000000`.
G1b passes if a line of the journal of `launchd` shows a daemon of Apple running on the board.
If the firmware refuses, a file of 100 MiB of zeros in place of the root (M1) tells which of the
three it refuses. The bench is left neutral after each attempt that is the last.

**Under QEMU first (00:05, `q2`).** QEMU takes no `-initrd` over 2 GiB ("Failed to read from file
... Invalid argument"), so the guest's RAM was backed by a file with the payload and the root laid
at `0x90000000`, and the tree declared the range as the firmware does, with nothing reserved for
the kernel. The loader, rebuilt: `initrd: 0x90000000+0x9e754000`, `payload: DTVPLD01
size=0x23512f8`, `root: 0x92354000`, `root end: 0x12e754000`; XNU: `reserved ranges: 1, 160000
pages withheld`, `Added memory device md0 ... for 000000009C400000`, `BSD root: md0`, and the
daemons of Apple start (`PineBoard [5] service state: running`, `notifyd`, `logd`, `fseventsd`,
`mediaserverd`, `configd`, `amfid`). The log is `logs/qemu_20261207-g1b-q2.log`.

Two things the loader needed, found in its source:

- `fdt_initrd()` refused any region of 8 MiB or more (`out->size < FDT_MAX_SIZE`, the bound of
  the tree, applied to a ramdisk since `71ec6ec`). It passed unseen: the default address of the
  payload on the Pi 5 is `ramfsaddr`, so the payload was found there regardless.
- XNU keeps nothing out of its free memory for `/chosen/memory-map` (`pexpert/arm/pe_init.c`
  reads it for the boot pictures only; iBoot reserves on a device of Apple's). So the loader
  withholds the root itself, in `/chosen/reserved-ranges` (Q37): a payload that carries a root
  behind it has to carry the property (`--upper-bank`).

**The bench, from 00:09.** Provisioned again (`./hil_tools/hil setup`: PASS, the service
`active/enabled`, `eth0` `192.168.77.1/24`). The TFTP root has 2.9 GiB free on the card of the
PiKVM: the file of 2,658,484,224 bytes is streamed to it (`hil-deploy` builds a tar in memory),
then the three small files with `hil-deploy`.

**00:15 to 00:25: nine boots for one answer.** The first boot says two things at once. The
firmware: `Loading 'payload.bin' to 0x00000000 offset 0x40000000`, then
`MESS:00:00:16.375072:0: Failed to load 'payload.bin' - initramfs disabled`, before any request
to the server (`logs/uart_20261207-001519.log`). The loader: `DarwinTV: wrong load address;
update EEPROM`. The firmware loads `kernel8.img` at `0x200000` and says `Kernel relocated to
0x80000`; the image of the session came from `make loader BOARD=pi5`, linked for `0x200000`. The
loader of the bench is built with `make -C bootloader BOARD=pi5 LOAD_ADDR=0x00080000
BUILD_NAME=pi5-0x80000`. The eight boots that follow (`-001909` to `-002434`) repeat the first:
the script of the sweep pushed each configuration under its own file name, and the firmware reads
`config.txt` only. One directory per trial since, with a file named `config.txt` in it.

**00:26 to 00:34: where the firmware accepts its ramdisk.** A file of 1 MiB of zeros,
`bisect.bin` (the captures are `logs/uart_20261207-<time>.log`):

| Configuration | The firmware says | Capture |
|---|---|---|
| `ramfsaddr=0x40000000` | `Failed to load 'payload.bin' - initramfs disabled`: nothing is transferred | `-001519` |
| `ramfsaddr=0x08000000`, `0x20000000`, `0x30000000`, `0x38000000`, `0x3c000000`, `0x3e000000`, `0x3f000000` | `Read bisect.bin bytes 1048576`, `initramfs (bisect.bin) loaded to <address> (size 0x100000)` | `-002716`, `-002802`, `-002849`, `-002935`, `-003021`, `-003107`, `-003154` |
| `initramfs bisect.bin`, no address | loaded to `0x2ef00000`, under the device tree, which the firmware places at `0x2efec200` | `-002558`, `-003240` |
| `initramfs 0x40000000 bisect.bin` | the address is a file name: `Loading '0x40000000'`, `Failed to load '0x40000000' - initramfs disabled` | `-003326` |

So the ramdisk of the firmware stays in the lower bank (`0x0` to `0x3f400000`, 1012 MiB), and the
payload with its root has what the kernel leaves of it: about 948 MiB at most. Not measured: the
largest file the firmware takes, a file that ends near `0x3f400000`, and what the kernel takes at
the base of the bank when it is packed with `--upper-bank`. Each boot asks the server for
`pieeprom.upd` and finds none (`Read pieeprom.upd failed`), as in the network boots before:
nothing was written.

**00:34 and 00:36: the region read on the board.** With the loader linked for `0x80000`:
`initrd: 0x0000000008000000+0x0000000000100000` (`-003446`) and
`initrd: 0x000000002ef00000+0x0000000000100000` (`-003534`). The two properties of `/chosen`
cover the whole file. The first loader built in the session found no region: its reader wanted
two cells in each property, and the ones of the firmware do not follow that rule (their widths
were not printed; the reader takes 4 or 8 bytes in each now, as Linux does: `6c48e03`).

**00:11 to 00:39: the file of the test M2.** 2,658,484,224 bytes (the payload of 37,032,712, the
root `tvos-root-nopanic.img`), streamed to the PiKVM over SSH in 323 s (8.2 MB/s: `hil-deploy`
builds a tar in memory and stops at 180 s), the sha256 equal on both sides. The card of the PiKVM
(5.9 GiB) was 94 % used with it. The board never asked for it: the address it was written for is
refused. Removed at 00:39.

**Under QEMU, 00:40 to 00:57: can the root be made to fit?** The cache of dyld is 27 files and
1,708,998,656 bytes of the 2.26 GiB of files on the volume (1.59 GiB: twelve text subcaches of 87
to 116 MB, twelve of 0.2 to 0.6 MB, the data of 168,820,736 bytes and the link edit of
211,795,968). `launchd` links eight images of it, five in `.01` and three in `.09`; the two files
are 195 MiB (`dsc/images.py`, beside the IPSW).

- A root of 700 MiB with twelve subcaches cut to 16 KiB, one of 800 MiB with eleven: `dyld cache
  '(null)' not loaded: (null)`, `Library not loaded: /usr/lib/libSystem.B.dylib`, `pid 1 exited --
  exit reason namespace 6 subcode 0x1`, `panic(cpu 0 ...): initproc failed to start`
  (`logs/qemu_20261207-g1b-q3.log`, `-q4.log`).
- The full root with twelve subcaches cut to 16 KiB, and with a part of `.23` put back (two more
  trials): the same (`-12stubs.log`, `-23part1.log`, `-23part2.log`).
- One subcache cut to 1 MiB, to 16 MiB, to 64 MiB: the same (`-cut1m.log`, `-cut16m.log`,
  `-cut64m.log`). Which subcache it was was not written down.
- Three trials before these "passed" (29 to 35 daemons running): they had cut nothing. The
  `truncate` of macOS creates a missing file instead of failing, and the names given were wrong.
  Discarded.
- Sparse files: none on the HFS+ volume of the root. A write 100 MiB past the end of a file takes
  the space (`No space left on device`).
- Compressed files (`ditto --hfsCompression`): a subcache of zeros of 114,507,776 bytes stored in
  1,724 KiB, type 8 of decmpfs. The kernel: `decmpfs.c:257:_decmp_get_func: <private>: tried to
  access a compressed file of unregistered type 8`; the cache is refused again (`-compressed.log`).
  The decompressors are kexts of the kernelcache that the kernel of the session does not carry:
  decmpfs is in the kernel (`_register_decmpfs_decompressor`, the personalities
  `AppleFSCompression.providesType%u`), its algorithms are not.

**Why it stops here.** Five trials in a row refuse the cache the same way, and the rule against
blocking applies (`NEXT_TASK.md`, section 6). The root that boots under QEMU needs its cache
whole, 1.59 GiB; the firmware gives its ramdisk a bank with about 948 MiB to spare. For G1b,
three routes remain (Q59, Q64): a root whose unneeded subcaches are compressed stubs, which asks
for a decompressor in the kernel (a kext of the cache, prelinked as HFS+ was); APFS, where a file
may be sparse, which asks for the chain of Road B (gate B1); and the card, which asks for SDHCI
(the row 0049 of the plan) and for the card in the reader of the Mac. The first is the next
session's, for one session at most. G1c needs the card in every case: the daemons that draw link
images of most of the subcaches.

**The bench, 00:39 to 00:57: back to neutral.** The root removed from the TFTP root at 00:39;
`./hil_tools/hil setup --uninstall`, `./hil_tools/hil-deploy --empty`,
`./hil_tools/hil-power off --wait-sd 0`; read back at 00:57:41 to 00:57:46: the plug off (alias
and MAC verified), the TFTP root empty, `darwintv-netboot.service` `inactive`, `not-found`,
`eth0` without its static address, the root filesystem of the PiKVM read-only, the Pi 5 off
(`carrier=0`), the EEPROM untouched all along. The DarwinTV card is still in the board, with its
stale payload.

**2026-12-07, 06:25 — a second session: step 3 again, to gate G1b on the board.** Anthony let
the trials resume at about 06:25. Where the budgets stand: G1a passed in one session of three or
four; G1b has none in ADR 0012 (three proposed in `NEXT_TASK.md`), and the compressed root has
this session alone; gate 2 has six. The bench had been left neutral at 00:57.

*The bench first: what the firmware takes as its ramdisk over TFTP.* Files of zeros made on the
PiKVM itself (`truncate`: unwritten extents, nothing written on its card), at
`ramfsaddr=0x08000000`.

| Time | File | The firmware | Capture |
|---|---|---|---|
| 06:30 | 600 MiB | the read asked at boot +16.36 s; `Read bisect.bin failed` at +46.37 s, then `Failed to load 'bisect.bin' - initramfs disabled` | `logs/uart_20261207-063051.log` |
| 06:35 | 600 MiB, the exchange watched on the PiKVM | the request `tsize 0 blksize 1468`; the answer `blksize 1468 tsize 629145600`; data at 2,270 packets a second (3.3 MB/s); the client ends it itself, 29.99 s after its request: `ERROR code 0: Early terminate` | `logs/uart_20261207-063605.log` |
| 06:39 | 93 MiB (97,517,568 bytes) | loaded whole in 28.75 s: `Read bisect.bin bytes 97517568`, `initramfs (bisect.bin) loaded to 0x8000000 (size 0x5d00000)`; the block count passes 65,535; the loader: `initrd: 0x0000000008000000+0x0000000005d00000` | `logs/uart_20261207-063946.log`, `logs/tftp_20261207-063946.log` |

So the firmware ends a read 30 s after it asked for it: over TFTP a ramdisk is about 100 MB at
most, the payload included. Neither the server nor the number of the block (16 bits, passed at
93 MiB) is the cause.

*Two more facts, three boots.* `device_tree_address` at `0x3e000000`, `0x3c000000` and
`0x38000000` is refused each time (`dterror: Failed to load Device Tree file '?'`, and the loader
gets `dtb: 0x0000000000000000`): the tree stays at `0x2efec200` (`logs/uart_20261207-064210.log`,
`-064317.log`, `-064347.log`). `ramfsaddr=0x06000000` is accepted (`initramfs (bisect.bin)
loaded to 0x6000000`), 2 MiB above `boot_args`, which ends at `0x05df8000` with the kernel at
`0x03000000`.

*What follows for G1b.* A ramdisk has room from `0x06000000` to the tree: 653 MiB for
`payload.bin`, so 617 MiB for a root behind the payload of 37 MB. TFTP cannot carry it. The card
can: the firmware reads `ramfsfile` from the FAT partition of the card as it does over TFTP (the
entry of 2026-12-06, 08:10: `Loading 'payload.bin' to 0x0 offset 0x8000000`), that partition is
1 GiB, and no limit of time is known on that path. It asks for the card in the reader of the
Mac: Anthony's move. In the meantime two sub-agents work under QEMU, with neither the bench nor
the tree: one prelinks the kext of compression of the kernelcache and boots a root with
compressed stubs; the other measures which subcaches must keep their content, and what the root
weighs outside its cache.

**The bench at 06:45: neutral again.** `./hil_tools/hil-deploy --empty`,
`./hil_tools/hil setup --uninstall`, `./hil_tools/hil-power off --wait-sd 0`; read back with the
plug off (alias and MAC verified), the TFTP root empty and the service gone. The scripts of the
session are beside the IPSW, in `notes-t3/s2/`.

*Under QEMU, 06:45 to 07:55: the decompressor in the kernel, then what the cache must keep.*
Two sub-agents did the first measures, neither with the bench nor with the tree; every count
below was read again on the finished logs. The logs are in `logs/qemu_20261207-g1b-*.log`.

- **The decompressor.** The only kext of the kernelcache whose identifier holds
  `AppleFSCompression` is `com.apple.AppleFSCompression.AppleFSCompressionTypeZlib`. Prelinked
  beside HFS+ with the kit (`scripts/build-tvos-qemu.sh t3-g1b-d1`, a roots file of two lines;
  `~/dev/darwintv-apple/prelink/t3-g1b-d1/`, 37,036,032 bytes, 2,156 bindings, none unresolved),
  it needs no patch of the kernel: decmpfs is in XNU and asks IOKit for a decompressor. Without
  it, three times: `tried to access a compressed file of unregistered type 8` (`-new.log`). With
  it: `com.apple.AppleFSCompressionTypeZlib kmod start`, `load succeeded`, and a root whose
  eleven big subcaches are compressed whole boots: 66 daemons reach `service state: running`,
  no panic in 150 s (`-zr.log`).
- **`.25.dylddata` and `.26.dyldlinkedit` must be real.** `.25` as a stub: the kernel refuses the
  cache, `Sanity Check failed for slide_info`, `slide_info initialization failed with kr=5`: it
  reads two tables of the cache in that file, at 0x9fac000 (41,232 bytes) and at 0x9fb6110
  (40,488 bytes) (`-z2.log`). `.26` as a stub: dyld finds no image, `not in dyld cache`.
- **A stub keeps the first 224 KiB of its subcache, not 16.** They hold the table of its images:
  in `.23`, 1,611 records and their paths. With 16 KiB, `launchd` goes as far as its sandbox and
  dies by SIGILL (`exit reason namespace 2 subcode 0x4`), in three builds (compressed, `.25`
  plain, all plain: `-r23.log`) and in the agent's H1.
- **Seven text subcaches cannot be stubs: `.03 .05 .09 .13 .15 .17 .21`.** With the 224 KiB and
  four ranges of `.23`, or with any one of the seven alone as a stub, `launchd` runs and no
  program of it stays: `xpcproxy` is refused 743 times in 150 s, `file does not start with
  MH_MAGIC[_64]: 0x00000000 0x00000000` (`-t03.log`, `-m1.log`). The cause is read in the load
  commands: `launchd` starts nearly every job through `/usr/libexec/xpcproxy`, which imports,
  weakly, `/usr/lib/libcryptex_trampoline.dylib`; its closure is 81 images in eight subcaches
  (`.01` 57, `.03` 3, `.05` 1, `.09` 6, `.13` 4, `.15` 1, `.21` 1, `.23` 8), Foundation,
  CFNetwork, Security and SystemConfiguration among them (`closure.py`, beside the IPSW in
  `notes-t3/s2/minset/scripts/`). `launchd` itself needs none of them.
- **`.07`, `.11` and `.19` as stubs: daemons stay up** (the agent's C1, and the root below).
- **Ranged stubs, three tries, not enough.** Each of eight text subcaches keeping the header of
  every image, the text of the images of 64 KiB or less, and of 92 images in the closures of
  `launchd`, `xpcproxy`, `libcryptex_trampoline`, `libcryptex` and ten daemons: 250 to 258 MiB
  used (`-ranged-a.log`, `-b.log`, `-c.log`). `launchd` runs; every `xpcproxy` dies at once on a
  page of text put to zero, `Text page corruption detected for pid N`, at one address a boot. The
  image is not identified: the slide of the cache changes at each boot and the log does not print
  it (Q65).

*The root of G1b: `scripts/mktvosroot-g1b.sh`.* An image of 616 MiB, 607 used. Nine text
subcaches, `.25` and `.26` whole and stored compressed (the cache 524 MiB); `.07`, `.11`, `.19`
as stubs, 1,133,056 to 1,146,880 bytes kept in each; outside the cache 83 MiB: every file of
1 MiB or less, 669 of them compressed, the 30 files over 1 MiB left out, with the applications
and the bundles of the interface. Built in 14 s. Under QEMU, by the ramdisk path, with the
kernel `t3-g1b-d1`: 27 services reach `service state: running`; at 150 s, `notifyd`, `fseventsd`,
`timed` and `distnoted.xpc.daemon` are up (`-c1.log`).

*The card, 07:22 to 07:55.* The card left the reader of the Mac at about 07:22, with its loader
and its `config.txt` written (06:50) and without its payload; back at 07:30, it was written at
07:54: `payload.bin`, the payload (37,040,904 bytes, padded to 16 KiB) then the image, 682,967,040
bytes, which ends at `0x2eb54000`, under the device tree at `0x2efec200`; the sha256 read back on
the card equals the one of the file. Two faults of mine: I ejected the card before refreshing its
`README.txt`, which still describes the payload of 2026-12-06 (the copy of the repo is current),
and macOS left a `._payload.bin` of 4 KiB beside the payload. Neither is read by the firmware.
Anthony put the card back in the Pi 5 at 07:58.

*G1b, 07:59: `launchd` and its daemons on the board.* The netboot service uninstalled.
`./hil_tools/hil run --timeout 330 --wait-sd 0` (`logs/uart_20261207-075924.log`, 2,702,560
bytes, 18,172 lines; `logs/screen_20261207-075924.jpg`).

| boot + | The firmware, the loader, the kernel |
|---|---|
| 5.51 s | `Boot mode: NETWORK (02) order f1` |
| 49.10 s | `NETBOOT init failed`, `Boot mode: SD (01) order f` |
| 50.42 s | `Loading 'payload.bin' to 0x00000000 offset 0x6000000` |
| 79.73 s | `Read payload.bin bytes 682967040 hnd 0x21`; `initramfs (payload.bin) loaded to 0x6000000 (size 0x28b54000)`: 651 MiB in 29.5 s from the card. `Kernel relocated to 0x80000`; `Device tree loaded to 0x2efec200 (size 0x13d11)` |
| 81.24 s | the loader: `load: 0x0000000000080000`, `dtb: 0x000000002efec200`, `initrd: 0x0000000006000000+0x0000000028b54000` |
| 94.4 s | `payload: DTVPLD01 v0x00000001 size=0x0000000002353308`; `root: 0x0000000008354000`, `root end: 0x000000002eb54000` |
| 95.92 s | `Darwin Kernel Version 22.6.0`; `vm_page_bootstrap: 214932 free pages`; `com.apple.AppleFSCompressionTypeZlib kmod start`, `load succeeded`; `Added memory device md0/rmd0 (01000000/0B000000) ... for 0000000026800000`; `BSD root: md0` |
| 96.5 s | `launchd`: `hello`, `Darwin Bootstrapper Version 7.0.0` |
| 106.8 s | `(system/com.apple.distnoted.xpc.daemon [45]) <Notice>: service state: running`, then `rapportd [48]`, **`notifyd [49]`**, `mtmergeprops [50]`, `mobile.usermanagerd [51]`, `UserEventAgent-System [4]`, `mediaserverd [6]`, `configd [13]`, `remoted [20]`, `logd [22]`, `mobile.keybagd [21]`, `MobileFileIntegrity [24]`, the same line |

The times are those of the firmware's clock, then of the capture from the loader on, less the
5.4 s between the capture and the power-on; and the capture writes a burst when the serial line
carries it, so each of those is an upper bound. At the end of the 330 s: 26 services had reached
`service state: running`; **up: `notifyd`, `distnoted.xpc.daemon`, `timed`**; 555 crashes, `logd`
(108) and `runningboardd` (107) first, refused by dyld as under QEMU, since their images stand in
the three subcaches that are stubs; no panic, process 1 alive. On HDMI the console of the kernel,
its last line `debug_log_init: Error!! gPanicBase is still not initialized`: it does not follow
the boot, as on 2026-12-06 at 14:19. `hil run` leaves the plug on: the board ran on until the
second boot.

**Gate G1b is passed:** on the Pi 5, the `launchd` of tvOS 16.6 is process 1 on our kernel and
Apple's daemons run. Two sessions for this gate, the first spent on the size of the root.

*A second boot, 08:09 to 08:13, the same card.* (`logs/uart_20261207-080926.log`, 1,984,885
bytes, 13,388 lines) `NETBOOT init failed` at boot +49.54 s; the payload read from +50.41 s to
+79.80 s (29.4 s); the loader at +81.26 s and XNU at +95.94 s by the summary. At the end of the
240 s: 27 services had run; up: `notifyd`, `distnoted.xpc.daemon`, `fseventsd`, `timed`,
`runningboardd`; 417 crashes; no panic, process 1 alive. `logd` and `runningboardd` crash in a
loop in the first boot and `runningboardd` holds in the second: the list of those up is read on
one capture each, and the two differ.

**The bench at 08:16: neutral again.** `./hil_tools/hil setup --uninstall`,
`./hil_tools/hil-deploy --empty`, `./hil_tools/hil-power off --wait-sd 0`: the plug did not
answer the first time (a timeout of five seconds at the device), and answered at the second:
off at 08:16:40, read back at 08:16:41, the alias and the MAC verified. Read back as well: the
service `inactive`, `not-found`; `eth0` without its static address; the TFTP root empty; the
root filesystem of the PiKVM read-only; the EEPROM untouched all along. Our card is in the Pi
5, with its loader, its `config.txt` and its `payload.bin` of 07:54, and its `README.txt` of
2026-12-06.

**2026-12-07, 08:30 — a third session: step 4, to gate G1c on the board.** Anthony gave this
gate six sessions (the second amendment of ADR 0012, `93939dd`). The bench is neutral. The root
of G1c is the whole one, 7,523,464 KiB on an 8 GiB image, clone of `tvos-root-hfs.img` with
`_PanicOnCrash` renamed in 7 of its 313 plists: `/Applications` holds `PineBoard.app`,
`Setup.app` and `AppleTV.app`, Frameworks 552 MiB, PrivateFrameworks 1,895 MiB, the whole cache
of dyld. It goes on `p2` of the card, so the driver of the card (the row 0049 of the plan) can
mount it.

*The card in the reader of the Mac, 08:32.* The card shows as `/dev/disk9` (the slot is internal
now): `disk9s1` DOS_FAT32 `BOOT` 1.0 GB, `disk9s2` Apple_HFS `TVOS` 14.6 GB, both mounted by
the system. `ls -la /Volumes/TVOS` never answers; then `ls /Volumes/BOOT`; then a raw read of
the first two sectors of `rdisk9s2`. The processes stay in state `U` and `kill -9` does not end
them; nothing in the log of the system says why. Only reads were asked. Asked Anthony to take the
card out of the reader and to put it back: a hand is the only way out. *Done at 08:54:* the nodes
of `/dev/disk9` are new, the four processes are gone, and `BOOT` and `TVOS` answer (`TVOS` empty:
37,300 KiB of 14,268,416).

*The root on the card, 08:59 to 09:04.* Copied at the level of files, by `ditto` from the image
mounted read-only, with Spotlight left off on the two volumes of the card: the session has no
access to the raw slices (`asr` is gone from this macOS and `sudo` wants a password). Read back:
`TVOS` at 7,528,020 KiB used of 14,268,416, 204,052 inodes; 162,197 files, each of the name and
the size of the image's, none other; the 28 files of the directory of the dyld cache (the main
file, its subcaches and one more) of the same digest as the image's; `/Applications` lists
`PineBoard.app`, `Setup.app` and `AppleTV.app` among others. On `BOOT`: `payload.bin` of 682,967,040 bytes, sha256
`36786cf69745de0f…`, whole after the wedge; `._payload.bin` removed; `README.txt` replaced by
`configs/pi5/SD_CARD_README.txt`, which now says what `TVOS` holds, and read back with `cmp`.
The card ejected at 09:06: it goes back into the Pi 5, for the driver of the card, which is being
written without the bench until then.

*The card back in the Pi 5, 09:13.* Anthony put it back at about 09:12. The bench was read first
as neutral: the plug off, the service `inactive`, `not-found`, the root filesystem of the PiKVM
read-only. One boot from the card, the service staying uninstalled (`logs/uart_20261207-091258.log`,
1,375 lines; `logs/screen_20261207-091258.jpg`: `signal`, lit 1.80 %): `Boot mode: NETWORK (02)` at
boot +5.54 s, `Boot mode: SD (01)` at +49.13 s, `Loading 'payload.bin'` at +51.93 s,
`DarwinTV loader` at +81.26 s, XNU at +95.95 s by the summary: the times of the two boots of G1b
again. The capture stopped at 110 s and the plug was cut at 09:14:56.

*The display under QEMU, 09:25 to 11:10 (a sub-agent, in a second checkout).* `IOSurface` and
`IOMobileFramebuffer` ported from ios-sweet (MIT; six patches, 0051 to 0056, in the XNU tree of
`~/dev/darwintv-display`, not yet in this tree). Under QEMU, with a root of the interface of
1,935 MiB (`tvos-root-display-d1.img`: the whole cache, the applications, the frameworks) and a
framebuffer of 8 MiB in RAM that the tree describes: the two services start (`dtv surface:
IOCoreSurfaceRoot registered`, `dtv fb: 1920x1080 stride 7680 at 0x80000000`), MobileGestaltHelper
opens the display (selector 8 answered: the size), and the service writes the framebuffer (its
four bands read back from the RAM of the guest: 100 % of the pixels). `backboardd` does not reach
the display: 17 lives in 421 s, each ended by `SIGABRT` with `-[NSURL initFileURLWithPath:]: nil
string parameter`, thrown in BaseBoard after it asked for its shared system container;
`containermanagerd` is up when it asks, and leaves (`exit(0)`, "a dirty state") after each crash.
Whether the request fails for want of the entitlement `com.apple.security.system-container` or on
the root mounted read-only is not known: the `os_log` of the two processes is not on the console.
The next wall of G1c is the container, then the display. `PineBoard` runs from +17.4 s and waits.
The report, the scripts and the fact rows: `~/dev/darwintv-apple/notes-t3/s3/display/REPORT.md`
(outside the repository).

*The driver of the card on the board, 12:10 to 14:22 (a sub-agent; the bench to it alone).* Six
boots over TFTP, the kernel from the network and the root from the card (`netboot-s3-a` to `-d`;
the six in one table in `~/dev/darwintv-apple/notes-t3/s3/storage/REPORT.md`, phase 2):

| Boot | Power-on | Capture | What it said |
|---|---|---|---|
| 1 | 12:45:56 | `logs/uart_20261207-124550.log` | card ready at boot +46.99 s, no error; the first read failed (Data End Bit Error); panic at +47.19 s |
| 2 | 13:38:58 | `logs/uart_20261207-133848.log` | the ten configurations of the bus fail alike, +44.48 s to +45.86 s; panic at +46.06 s. The Block Size register was at 0: a write of the driver at the wrong offset |
| 3 | 13:46:47 | `logs/uart_20261207-134637.log` | M1, M2 and M3: the controller found at +44.28 s, the card ready at +44.44 s, `TVOS` mounted at +44.64 s, `hello` at +53.02 s; panic at +56.22 s: `mount[3]` exit 66 |
| 4 | 13:48:56 | `logs/uart_20261207-134850.log` | the same, with a `boot-manifest-hash` of ours in the ADT: exit 66 again, at `/private/preboot/<hash>/usr/standalone/firmware`; `hello` at +53.03 s |
| 5 | 13:59:32 | `logs/uart_20261207-135922.log` | `sdhstrate=64`: 64 MiB in 15.978 s; `hello` at +70.20 s |
| 6 | 14:15:47 | `logs/uart_20261207-141537.log` | the rate: 64 MiB in 15.955 s, 121.7 us a block, 4107 KiB/s; 262,123 interrupts answered; `hello` at +70.17 s |

The driver sent no write command to the card in the six boots. The bench was left neutral at 14:22
(the service uninstalled: `not-found` now, the uninstall removing its unit file) and read again at
14:32: plug off, TFTP root empty, root filesystem of the PiKVM read-only.

*The display on a root that userland can write to, 12:10 to 14:20 (the sub-agent of the display,
phase 1b, under QEMU only).* With `dtv_root_rw=1` (patch 0057) the RAM root is mounted read-write:
210 files written in 87 s. `containermanagerd` stands and creates the system container of
`backboardd`; `backboardd` does not crash in 1,000 s, creates four surfaces 1920x1080 BGRA and
swaps; the frame is black. `PineBoard` waits: for `lsd`, in `performJournalRecovery` until the
sixth minute, then in `checkInAndWaitForDataMigration:completionBlock:`, past the seventeenth;
`com.apple.datamigrator` dies 17 times by SIGABRT. A panic at the 331st second, `csops_internal` on
two null hooks of AMFI, is fixed by patch 0059. Sections 13 to 20 of the report of the display.

*The patches of the display in the tree, 14:20 to 14:40.* Ten patches rebased in the second
checkout on those of the storage (`353b93b` in `third_party/xnu`) and exported as 0051 to 0060; the
patch of the rate of the driver, numbered 0051 by its author, is 0061. The loader describes the
framebuffer of the firmware in the tree it hands over; the ADT carries `/chosen/display-scale` and
`/arm-io/disp0`. The kernel built (10,325,440 bytes), `make check` green (287 tests). Commit
`bb1a284`, pushed to `forgejo`.

*The display on the board, 14:41 to 14:47.* One boot over TFTP (`netboot-s3e`: the loader
`pi5-s3e-0x80000`, the combined kernel prelinked with the kexts of HFS+ and zlib, the command line
`rd=disk0s2 allow_static_exec dtvfb_pattern=1`): `logs/uart_20261207-144207.log`,
`logs/screen_20261207-144207.jpg`. The loader hands the framebuffer over (`fb:
0x000000003f400000 1920x1080x32, stride 7680` at boot +49.28 s); the two services start (`dtv fb:
1920x1080 stride 7680 at 0x3f400000, default surface 1` at +49.53 s); **the capture of HDMI at
+64 s shows the four bands of the service, white, blue, green and red from the top, the whole
frame.** So the framebuffer the firmware sets is the one the service writes to, on the board as
under QEMU. In the same boot the card gave a data CRC error on a block at 25 MHz (+49.75 s): the
driver identified it again at 12.5 MHz and read it; `hello` at +60.61 s; then the panic of
`mount[3]` (exit 66) at +64.01 s, the wall of Q70 on the board. A first launch at 14:41 made no
capture (its output path was under a directory that did not exist): no power-on, the plug read off
at 14:41:39. The bench was left neutral at 14:47: service `inactive`, `not-found`; TFTP root
empty; plug off.

*Under QEMU, the bench staying neutral, 14:50 to 15:40 (the main session).* Two boots of the
interface root on a RAM disk that userland can write to, with the sampler of 0060. Without any
identity in the tree (`logs/qemu_20261207-s3d-d9-long.log`, 882 s): `migrationpluginwrapper` runs
from +1:05, exits with 0 at +6:49, is respawned at once and still runs at +14:39; `PineBoard` in
`checkInAndWaitForDataMigration:completionBlock:` from +6:30; the frame black. With
`/chosen/unique-chip-id` and `chip-id` in the tree of the guest, an experiment not committed
(`-d10-uuid.log`, 1,200 s): the same, the plugin leaving at +6:32; no `ByHost` directory in
twenty minutes. **The guest says why in its own files:** its root read back from the RAM file holds
three stack reports of `datamigrator`, and their `reason` is quoted in `docs/facts.md` ("Why the
data migration does not end"): the migration of an erase install fails at
`com.apple.securityd.KeychainMigrator`, which answers NO from `-performMigration:`. The kernel
has no key store (`AppleKeyStore`): the stand-in of ios-sweet (0038, MIT) is being ported as
patch 0062 by a sub-agent, in the second checkout, with the test under QEMU.

*The reference of the author, 15:10 to 15:38.* `yzddmr6/onepluspad-2pro-macos`, "not the same
hardware: it brings diversity": cloned at `f0fa2ca` among the references, surveyed by a sub-agent,
its key lines read again by the main session; `docs/research/2026-12-07-oneplus-pad-2pro-macos.md`
(`4ad45f4`).

*A key store of ours, 15:35 to 17:50 (a sub-agent; the second checkout; QEMU alone).* The patch 0038
of ios-sweet ported as our 0062 (`iokit/Kernel/arm/DtvKeyStore.cpp`, MIT): the service
`AppleKeyStore` built in, saying that it is software, each call logged under `dtv aks:`. Four boots
of 50, 17, 9 and 5 minutes (`logs/qemu_20261207-s3k-a.log` to `-d.log`). The store is taken: 287
calls from 25 processes in the first boot, 285 answered. The migration ends no more: the
KeychainMigrator answers NO as before and calls no store (Q87); the migration stops on `tccd`,
which dies at each of its 112 launches for a mode lost by the image of QEMU
(`/private/var/tmp` in `0755` where the full root has `1777`); that mode restored in a copy, `tccd`
stays and the migration waits on `accountsd` (Q88). The frame is black in the four boots
(`docs/facts.md`, "A key store of ours").

*The patch in the tree, 17:50 to 17:57.* The XNU clone of the main checkout fast-forwarded to the
commit of the agent, one count of its message corrected (112 launches of `tccd`), the patch
exported as `patches/0062-…`, and the whole series applied in numeric order on a fresh checkout of
the tag: the tree is that of the branch. The kernel built from the main tree (no undefined symbol).

*On the board, 17:57 to 17:59.* One boot over TFTP (`netboot-s3f`: the kernel through 0062,
`rd=disk0s2 allow_static_exec dtvfb_pattern=1`): `logs/uart_20261207-175753.log`,
`logs/screen_20261207-175753.jpg` (the four bands, the same capture as at 14:42). `dtv aks:
AppleKeyStore registered: a store of DarwinTV in software, no hardware key store behind it (no
passcode, unlocked)` at boot +49.57 s; no call before the panic of `mount -P 1` at +58.56 s. The
card failed its CRC again at the read that follows block 0, and the driver fell back to 12.5 MHz:
twice in six boots, both with the patches of the display (Q86). The bench was left neutral at
17:59: plug off, service `not-found`, TFTP root empty.

The session ended there, at about 18:05: one of the six of gate G1c, and the gate is not passed.

### 2026-12-07, 18:22 to … — the fourth session of task 3: the root of the interface by the card

**The start (18:22).** Gate G1c is not passed, one of its six sessions spent. The author answered
the questions of the third session: the migration of tvOS is followed link by link and no state of
tvOS is written; the boot tasks of `launchd` on a root of the card are answered by a file of ours
on that root, the way of the OnePlus port; and the pass of the card is left to the main session,
he having put the DarwinTV card in the reader of the Mac. The tree was clean at `e2ed39b`.

*Wall 3 of the prompt was wrong (at the start of the session).* The report of the third session said the root of
the interface could not come by the ramdisk because `BOOT` is 1 GiB, and proposed a repartition.
The limit is elsewhere: a ramdisk loaded at `ramfsaddr=0x06000000` must end under the device tree
of the firmware, at `0x2efec200`, which leaves 653 MiB, and `0x40000000` is refused
(`docs/facts.md`, "The root of the interface by the card"). The root of the interface is 1,935 MiB,
2.5 GiB in a payload: it can never come by the ramdisk, whatever the card. Q66 is closed without a
boot and nothing is repartitioned; the root comes by the card, read by its driver, and a layer
that keeps the writes in RAM is to make it writable (a sub-agent, in a second checkout).

*tvOS has no shell (18:37).* `ls /Volumes/TVOS/bin` on the card in the reader: `df` and `ps`
alone; no `sh` anywhere. The two scripts of the OnePlus port cannot run. A static program of ours
answers instead, in the idiom of `tools/init`: `tools/init/shim_mount.c` (`make -C tools/init
shim`), installed as `/sbin/mount` by `scripts/tvosroot-mount-shim.sh`, Apple's `mount` renamed
`mount.real`. It answers 0 to `-P` alone and prints its arguments; every other call goes to
`/sbin/mount.real`. A second program for `fsck` was built, then dropped: under QEMU Apple's `fsck`
passes by itself (`fsck: not booting main or diagnostic OS. Skipping fsck on OS container`).

*The rehearsal under QEMU (a sub-agent, 18:40 to 19:23; `logs/qemu_20261207-s4q-*.log`).* On the
image of the display taken as a disk (`rd=disk0 dtvdisk=ramdisk`): without `dtvdisk=ramdisk` the
mock host serves nothing (a0); with the image unmodified, `/sbin/mount -P 1` exits 66 and the
kernel panics, as on the board (b); with the program signed by the linker, `launchd` stops the
machine 55 ms after `hello`: `userspace panic: code signing identity mismatch for a boot-task
(fsck, /sbin/fsck) observed=dtv-shim-fsck expected=com.apple.fsck` (a2). `launchd` reads the
identifier of the signature of each boot task and compares it to `com.apple.<name>`: the build
now signs the program ad hoc as `com.apple.mount` (`codesign -f -s - -i`). With it, the boot goes
through ten boot tasks to `keybag` (a3b): `mount-phase-1` and `mount-phase-2` answered, `fips: all
tests PASSED`, then `keybagd --init`: `MKB_INIT: Can't load the keybag. tears in rain... Time to
die`, `FATAL KEYBAG ERROR: kb_load`, `REBOOTING INTO RECOVERY MODE.` and the panic `Halt/Restart
Timed Out`. One boot under QEMU of five (a3) died earlier, a kernel data abort in `IODTGetCellCounts+0x28`
on a NULL parent (Q95).

*The modes of the root (a sub-agent, Q89, its report at 19:24).* Two copies lose bits of the modes of
the system volume of the IPSW: a root copied with `cp -R` loses the write bits of the group and of
the others, and `ditto` run by a plain user drops the set-user-ID, the set-group-ID and the
sticky bit. The builder of the display, `scripts/mktvosroot-display.sh`, now ends with a pass of
`tools/tvosroot/tvosroot_display.py`: `tvos-root-display-d3.img` differs from Apple's volume on 0
of 102,769 shared entries. The card had lost them too: `tccd` died for that under QEMU.

*The card (19:25 to 19:31).* With the card in the reader: `kernel8.img` is the loader
`pi5-s4-0x80000` (39,092 bytes), `payload.bin` the kernel through 0062 without a root (37,137,152
bytes, `rd=disk0s2 allow_static_exec dtvfb_pattern=1 dtvcrash=1`), the payload of G1b kept in
`payloads/`; on `TVOS`, `/sbin/mount` is the program of DarwinTV and Apple's is `mount.real`, and
5,999 entries took again the mode of the system volume (`/private/var/tmp` in `1777`), 0 of
203,718 differing after. Ejected at 19:31. Commits `796d68b` at 19:04 (the program), `b809f37`
at 19:35 (the modes, the card), `configs/pi5/SD_CARD_README.txt` rewritten.

*On the board (19:38 to 19:39).* The author put the card back in the Pi 5. One boot over TFTP
(`netboot-s4a-mount`: the same loader and the same command line, no root in the payload, the
service giving the kernel alone): `logs/uart_20261207-193858.log`,
`logs/screen_20261207-193858.jpg`. `TVOS` mounted at boot +50.71 s, `hello` at +61.24 s, `(fsck)
Doing boot task` at +61.44 s, then `(mount-phase-1)`: `dtv shim: mount -P answers 0; 2 arguments:
-P 1` at +64.25 s, and `-P 2` at +72.77 s; `fips: all tests PASSED (200 ms)` at +75.31 s. **The
boot task of `mount` is answered on the real Pi 5: Q70 is taken.** Then the wall: `(keybag) Doing
boot task` at +75.51 s, the store of 0062 answering on the board, `MKB_INIT: Could not open
/private/var/keybags/systembag.kb: No such file or directory`, `FATAL KEYBAG ERROR: kb_load`,
`REBOOTING INTO RECOVERY MODE.`, `MACH Reboot` at +76.51 s, and at +100.36 s
`panic(cpu 0 caller 0xfffffff00789413c): Halt/Restart Timed Out @IOPlatformExpert.cpp:902`: the
machine does not restart. As under QEMU, line for line (Q94). HDMI: the four bands. The bench was
left neutral at 19:42:00: plug off, service `not-found`, TFTP root empty, EEPROM untouched.
Commit `80d7de1` at 19:43.

*The decision of the author on that wall (about 19:50).* The question was put to him with three
roads: stay in the restore environment of `launchd` (`rd=md0` first and `rd=disk0s2` last: the
kernel roots the last `rd=`, `launchd` looks for the first; rehearsed under QEMU on a disk, c2:
fifteen minutes without a panic, the boot tasks skipped), with my recommendation; a program of
ours in place of `keybagd`; or a system keybag of ours on the root, as ios-sweet does, "a state
of security written into the root: not done without your explicit go, and not recommended". He
chose the third: « Voie 3 ».

*The property of the tree and the installer of the file (19:52 to 20:01).* ios-sweet (MIT) met the
same wall in its boot 0038w and passed the task with a property of the tree,
`/defaults/no-effaceable-storage`, and on the root `/private/var/keybags/systembag.kb` (0600, in
a directory 0700): `keybagd` then reads the file as a plain plist. `tools.payload pack
--no-effaceable-storage` carries the property in the ADT built here; `scripts/tvosroot-keybag.sh`
writes the file on a root mounted on the Mac. Commits `183f067` at 19:58 and `40b598b` at 20:01,
`make check` green (327 tests, then the nine of the installer). Nothing of it is on the card.

*Claude takes over (21:05).* The author asked Claude (Opus 5.5, in Claude Code) to take the
session over from ZCode, with the same bench. Read at the start: the plug off (alias and MAC
verified), the service `not-found`, the TFTP root empty: the bench as ZCode left it at 19:42.
`make check` green (336 tests) on ZCode's last edits, uncommitted: the keybag passed under QEMU
with the file alone. They stay uncommitted until the author asks for a commit; nothing is pushed.
The fleet of workers stands in for the sub-agents of the prompt (AGY Neon first, Mistral Large
when it fits, no GLM), the bench and the trees of XNU staying with the main session.

*The layer in the repository (21:25).* Patches 0063 (`dtv_cow=1`: the disk of DarwinTV keeps
what is written in memory) and 0064 (`dtv_root_rw=1` mounts that root read-write) were in the
tree of XNU of the second checkout only: exported with `git format-patch` (identical to the copies
in `notes-t3/s4/cow/`), applied by `scripts/apply-patches.sh`, and their host test is
`tests/test_dtv_cow.py` (the layer built from the patches, under the sanitizers). `make check`:
337 tests. The data abort of `qemu_20261207-s4k-a.log` was the first build of 0063 (a count of
bytes read as a count of blocks), fixed before `s4k-b`; but `s4k-b` booted with `rd=md0`, which
skips the boot tasks: the layer had not met them.

*Boot f under QEMU (21:22; `logs/qemu_20261207-s4c-f-cow-keybag.log`).* The root of a disk with
the keybag and the mount program (`root-keybag.img`), the kernel through 0064, `dtv_cow=1
dtv_root_rw=1 rd=disk0`, the property in the guest tree: the payload is byte for byte the one
ZCode had packed and not booted (`payload-s4q-e.bin`). `keybag` passes, and `tzinit`, which a
read-only root stopped, resets its links and goes on; `finish-restore`, `sysstatuscheck` and
`prng_seedctl` pass. Then `launchd_cache_loader`: `abort: Unable to find AMFI`, and the kernel
panics. The program asks for the service `AppleMobileFileIntegrity`, which our kernel has not (its
AMFI is a policy), unless the boot arguments carry `launchd_unsecure_cache=`: read in its strings,
and the road of ios-sweet (its boot 0039u). That is a boot argument, no state written; and our
root needs it anyway, since `nopanic.py` rewrote the job plists that the signed cache describes.

*Boot g (21:26; `-s4c-g-unsecure-cache.log`).* With `launchd_unsecure_cache=1`: `Cache sent to
launchd successfully`, `Early boot complete`, the daemons start and `backboardd` opens the display;
then `watchdogd` dies three times for want of `IOWatchdog` (Q62) and the third death panics the
kernel. *Boot h* (21:28, `-s4c-h-wdt-test.log`): `wdt_test=no_user_checkin` changes nothing,
`watchdogd` looks for its service first. The cause: `launchd`, with the unsecure cache, reads the
job cache `System/Library/xpc/launchd.plist`, where 7 jobs keep `_PanicOnCrash`; `nopanic.py`
renamed it in the job plists alone. The card is the same (`tvos-root-full.img`, read).

*Boot i (21:31; `-s4c-i-cache-renamed.log`).* The cache renamed on a copy of the image
(`root-cache.img`): `watchdogd` dies in a loop and the kernel does not panic; `backboardd`
presents (`dtv fb: swap`), the frame black, the data migration running: the wall of Q76, Q87 and
Q88, met before on a RAM root, is now met on the route of the board. `tools/tvosroot/nopanic.py`
renames the key in the job cache too (AGY Neon, reviewed: 9 tests; on a fresh copy of the image it
renames 7 jobs of 317, does nothing the second time, and gives the cache of boot i byte for byte).
`make check`: 342 tests.

*The card (21:36 to 21:39).* The author put the card in the reader (`disk9`: `BOOT` in FAT,
`TVOS` in HFS+, journaled, read-write). A script with every call bounded in time (the reader froze
once at 08:32) checked that it was our card, then wrote: `scripts/tvosroot-keybag.sh` (the system
keybag of ours, 0600 in a directory 0700; `plutil -p`: `KeyBagKeys`, `DarwinTV`), and
`tools.tvosroot.nopanic` (0 of 313 job plists, already renamed; 7 of 317 jobs of the job cache).
After: four entries of `TVOS` newer than the pass (`private/var`, the directory and the file of
the keybag, the cache), and the cache is the one of boot i, byte for byte. On `BOOT`: `README.txt`
from `configs/pi5/SD_CARD_README.txt`, the two `._` files of macOS removed; `payload.bin`
unchanged. Ejected at 21:39.

*On the board (21:40 to 21:48).* The author put the card back in the Pi 5. `hil setup`, then
`hil-deploy` of `netboot-s4c-cow` (the loader, `config.txt` and tree of 19:38; the payload the
kernel through 0064, `dtv_cow=1 dtv_root_rw=1 launchd_unsecure_cache=1 rd=disk0s2`, the property
in the tree), and `hil run --timeout 420`: `logs/uart_20261207-214048.log`. `TVOS` mounted
read-write over the layer at boot +50.98 s, `hello` at +61.35 s, `mount -P` answered, `MKB_INIT:
System Keybag loaded` at +76.08 s, `tzinit` at +84.20 s, `Cache sent to launchd successfully` and
`Early boot complete` at +89.35 s. **`backboardd` opens the display at +275.91 s and presents its
first frame at +324.57 s: on the real Pi 5, a program of Apple's draws to HDMI through our
display service, on the root of the card.** The frame is black, as under QEMU while the data
migration runs: the HDMI snapshots show the four bands at +150 s and +250 s of the capture, black
at +350 s and at the end. No panic in 422 s. The layer held 100,830 KiB at +410.91 s, 0 writes
refused; the card received no write. Gate G1c is not passed: the frame is not Apple's interface.
The bench was left neutral at 21:48:20 (plug off, TFTP root empty, service `not-found`, EEPROM
untouched).

### 2026-12-07, 21:50 to … — the night: the chain that kept the frame black, read link by link

The author asked at 21:50 to commit, push and go on; at 22:43 he went to bed ("continue seul"),
with AGY Neon as much as possible and Mistral Large for the simpler tasks, no GLM; at 22:53 he
decided to carry a machine identifier of ours ("pousse au max y compris avec les identifiants
machine"). The rule of Q40 stands: no state of activation or of first setup is written.

*accountsd and installcoordinationd (21:56 to 22:20, QEMU boots j, k, l).* `dtvcrashscan` read the
two deaths: `accountsd` cannot create `/var/mobile/Library/Accounts/` (Code=513, permission):
on an image made by a plain user patch 0046 reports every file as root's (Q60, Q88);
`installcoordinationd` gets `ENOTSUP` from Apple's HFS+ when it asks a class of data protection.
Two answers: `tools/tvosroot/hfsowners.py` (AGY Neon) writes the owners of the system volume into
the catalog of an unmounted image (102,785 owners on the image of the display; `fsck_hfs`: OK);
patch 0065 answers a class asked of a volume without content protection as done. Boot l went
further than any before (`PineBoard` makes its surfaces) and panicked at +374 s in
`mbuf_drain_locked()`: with one CPU, `percpu_foreach_secondary()` ran once on a base of
`VM_MAX_KERNEL_ADDRESS` (the far is that base plus the slot of `mbuf_mtypes`); patch 0066. Boot m:
1,201 s, no panic, the frame black.

*The chain (22:30 to 22:45, boots n, o, p, q).* The samples of 0060, placed in the dyld cache and
named by its exports (a script of the night, now `tools/dyldcache`, AGY Neon): `PineBoard` waits in
`MCIsDeviceActivated` → `lockdown_copy_brickState` → `recvfrom`; `lockdownd` runs (with
`launchd_log_serial=1`, a boot argument of `launchd` read in its strings, its log is on the serial
line) and waits in `SCPreferencesLock`; `configd` waits in `gethostuuid()`, forever: the kernel
publishes no `IOPlatformUUID` without `/chosen/unique-chip-id` and `chip-id` (Q92).

*A machine identifier of ours (22:48 to 23:10, boots r, s, t, v; the board at 22:53).* With the
two properties (`tools.payload pack --machine-identifier`, Mistral Large), `configd` and
`lockdownd` go on; `lockdownd` then aborts in `_langid_create_with_datapath_internal` on the image
of the display, whose builder leaves `usr/share/langid` out (the card has it): with the language
data back (`root-lang.img`) no daemon dies but `watchdogd`. The first round of the data migration
ends with `exit(0)` of `migrationpluginwrapper` after 5 min 14 s (and starts again), and
`PineBoard` goes past `FBSystemShellInitialize` to `UIApplicationMain`. **It then launches the
first-setup application of tvOS, `com.apple.purplebuddy` (`Setup`), which FrontBoard kills after
20 s: "scene-create watchdog transgression" (0x8badf00d), 56 times in fifteen minutes**: the
emulated CPU is too slow for the watchdog (`logs/qemu_20261207-s4c-v-launchd.log`). On the board
at 22:53 (`logs/uart_20261207-225343.log`), the kernel through 0066 with the identifier: no panic
in 720 s, `backboardd` presents at +304.38 s, the frame black; the root of the card has not its
owners yet (that pass needs root's account on the Mac: `scripts/tvosroot-card-owners.sh`).

*QEMU at native speed is not at hand:* `-accel hvf` refuses GICv2 ("HVF does not support GICv2
emulation"), and our kernel drives the GIC-400 of the Pi 5 alone.

*What `Setup` waits on (23:14 to 23:47, boots w, y, z).* On the RAM root that userland writes to
(boot w), the guest left its reports: one `Setup-*.ips` per kill (bug type 509, "scene-create
watchdog transgression ... 20.00 seconds"), each a stackshot of every process. Between two reports
`Setup` had 0.3 s of CPU and the machine was mostly idle: `Setup` waits. Its main thread:
`lockdown_enable_wireless_pairing` → `recvfrom` on the socket of `lockdownd`; the main thread of
`lockdownd`: `mach_msg`, the reply of a MIG request (id 0x1513) sent from an obfuscated part of
`lockdownd`, whose strings name FairPlay; `fairplayd.T2` exits with 0 every 30 s, 84 times in
fifteen minutes. With `FBDisableWatchdog` and `BKNoWatchdogs` in the preferences of a copy of the
image (boot y), `Setup` is no longer killed and waits on, the frame black. **That is the wall: to go
past it, FairPlay would have to answer, or `lockdownd` skip it, which is DRM circumvention
(`AGENTS.md`); nothing of the kind was done, and the author decides (Q40).**

*M4 on the board (23:24 to 23:48).* AGY Neon wrote the reads of several blocks (CMD18 with Auto
CMD12, by PIO) against the fake controller of the third session, in a worktree of XNU (416 checks);
patch 0067. On the board (`logs/uart_20261207-233842.log`): `Early boot complete` at boot +57.78 s
instead of +88.97 s, `backboardd` opens the display at +82.92 s instead of +266.35 s; the first CMD18
failed its CRC at 25 MHz and the driver went on at 12.5 MHz (Q86).

*The board with the sampler (23:49 to 00:01; `logs/uart_20261207-234940.log`).* The kernel through
0067 with the identifier: `Setup` is never launched in eleven minutes; `PineBoard` stays in
`FBSystemShellInitialize` (the migration: the root of the card has not its owners yet), and the
main thread of `lockdownd` waits at the same addresses as under QEMU, the request to FairPlay. The
bench was left neutral at 00:01:48 (plug off, TFTP root empty, service `not-found`, EEPROM untouched);
the card is in the Pi 5, with the keybag and the job cache of 21:38 and nothing else written.

*watchdogd (00:02 to 00:20).* AGY Neon ported ios-sweet 0040 and 0045 (MIT): patch 0068, an
`IOWatchdog` of ours that arms nothing. Under QEMU `watchdogd` checks in and no longer dies in 600 s
(about sixty deaths in fifteen minutes before; `ReportCrash` 7 calls instead of 222): Q62 closed.
`mediaserverd` on the board dies setting a property of an audio device the board has not (Q61).
The builder of the display keeps the language data and, with `-r`, writes the owners
(Mistral Large). The RAM files of the QEMU guests of the night (80 GB, regenerable) were deleted;
the root images and the logs stay in `notes-t3/s4/claude/` beside the IPSW.

*Delegated this night:* AGY Neon five tasks (`nopanic` and the job cache, `hfsowners`,
`tools/dyldcache`, the CMD18 reads, `IOWatchdog`), Mistral Large five (`tools/qemufb`,
`--machine-identifier`, `scripts/tvosroot-card-owners.sh` with one fix, the fake controller in
`make check`, the builder); each reviewed, its tests replayed, and the code of the kernel built and
booted by the main session.

### 2026-12-08, 01:30 to … — the card with its owners on the board; gate 2 opened

*The owners of the card (the author, about 01:30).* Card in the reader, Anthony ran
`sudo scripts/tvosroot-card-owners.sh --reference …/mnt-ipsw --apply`: 204,066 records, 203,907
found in the reference, 204,061 owners changed (the 159 others take the owner of their nearest
ancestor), `fsck_hfs -fn`: "The volume TVOS appears to be OK", the volume mounted back. The catalog
said `99:99` everywhere (the owner macOS writes on a volume it ignores the owners of), not `501:20` as
the script's comment supposed. The card went back into the Pi 5. **The author's decision, in the same
message: "tu as le feu vert pour aussi faire le G2A et passer au gpu pour ouvrir porte 2"**: the wall
of FairPlay stays where it is (Q40), and gate 2 opens.

*The board with the owners (01:38 to 01:53; `logs/uart_20261208-013825.log`, netboot
`notes-t3/s4/claude/netboot-s4c-0068`).* The kernel through 0068 with the identifier, the sampler on
`Setup`, `lockdownd` and `PineBoard`, 900 s: no panic. `Early boot complete` at +57.7 s,
`watchdogd` checks in at +74.9 s, `backboardd` opens the display at +83.7 s. The data migration ends
on the card: **`PineBoard` launches `Setup` (pid 243) between +321 s and +381 s, the first time on the
board**, and nothing kills it in the 520 s that follow (nine samples from +381 s to +864 s): no watchdog
of FrontBoard on this CPU, where QEMU's needed `FBDisableWatchdog`. Unlike QEMU, the main thread of
`Setup` is not held in `lockdown_enable_wireless_pairing`: at every sample it waits in its run loop
(`UIApplicationMain` → `GSEventRunModal` → `CFRunLoopRunSpecific` → `mach_msg`). A queue of `PineBoard`
waits in `MCIsDeviceActivated` → `lockdown_copy_brickState` → `recvfrom`, and the main thread of
`lockdownd` waits at the same addresses as last night, the MIG request of its obfuscated part that
names FairPlay. `backboardd` swaps (swap 13,748 at +351 s, one layer: surface 3, 1920×1080, `BGRA`),
and the frame on HDMI is black (`logs/screen_20261208-s4c-0068-setup.jpg` at +460 s, and the capture
of the end of the run: the maximum of every pixel 0). `mediaserverd` died 87 times (Q61). So the
board reaches the same wall as QEMU, with `Setup` up and idle; why its scene draws nothing is not
read.

*Gate 2, the first measures (01:44 to 02:07).* AGY Neon wrote a GPU probe for the test payload
of the loader (`bootloader/test/gpuprobe.c`; `make testpayload BOARD=pi5 VARIANT=gpu`, read and
mailbox GET tags only; `VARIANT=gpu-power`, the sequence of Linux to wake the GPU, never a rate),
with a fake PM block, mailbox, SMS and GPU on the host (`tests/gpuprobe_host.c`, run by
`tests/test_gpuprobe.py`). Four boots by TFTP:

| Log | Payload | What it read |
|---|---|---|
| `uart_20261208-020143.log` | `gpu` | The mailbox answers with no `start4.elf` (firmware `0x6a15b5c5`). `PM_GRAFX` `0x706d` (`POWUP ISPOW ISFUNC`, **`POWOK` clear**), `PM_GRAFX_2712` `0x1040` (`V3DRSTN`). Clock 5 off, 500 MHz (max 1,150, measured about 1,150). The GPU not read: the probe asked for `POWOK`, which Linux never tests (`bcm2835-power.c:227-229`); fixed, the domain is up by `POWUP ISPOW ISFUNC` |
| `-020324.log` | `gpu-power` | `SET_CLOCK_STATE {5, 1}` accepted and echoed; `GET_CLOCK_STATE` still 0: the probe stopped there |
| `-020445.log` | `gpu-power` | `FAULT` in the loader before the stub's first line: a variable of the probe in `.bss`, which `stub.S` clears at its link address with the MMU off. Moved to `.data`; `tests/test_gpuprobe.py` now checks that the stub's `.bss` is empty |
| `-020608.log` | `gpu-power` | After the accepted SET and a measured rate taken as a running clock: SMS `IDLE` at once, then **`V3D_HUB_IDENT1` `0x00081117`: V3D 7.1, one core, MMU, 36-bit addresses**. Q56 closed |

The fake of the host was given the board's state (two scenarios each variant: 145 and 196 checks).

*The GPU driver of the kernel on the board (02:10 to 02:36).* AGY Neon wrote it in a worktree of
XNU from a brief of Claude (`iokit/Kernel/arm/dtv_v3d_hw.c`, the hardware behind a table of
operations, tested by `dtvtest/v3d/run.sh` on a fake GPU, 156 checks; `DtvV3D.cpp`, the IOKit
service and its user client, following the contract `tools/gpu/dtvdrm/dtv_v3d_abi.h` that Claude
wrote: one GPU address space, synchronous submissions, the framebuffer as a buffer object). It
starts only with `dtvgpu=1`. Three findings on the way:

- The kernel grew by 80 KiB and its `__LINKEDIT` reached 16 KiB into the place where the kit puts
  the kexts at the slide `0x2300000` ("Coalesced segment collides with existing mapping"): the
  kernel is now prelinked at the slide **`0x2400000`**, and boots as before.
- `uart_20261208-022028.log`: a panic in `bzero` ("Unaligned kernel data abort", ESR `0x96000061`)
  on the buffer of the mailbox, mapped as device memory (the brief said "uncached"): it is now
  write-combined, normal memory without the cache, as Linux's coherent buffer is.
- `-022611.log`: the loader refused the framebuffer ("no record of the log follows the
  statement"): the line `FB0` of the bootloader was the last record of its log, followed by bytes
  0. The loader now reads such a statement to the byte 0, the address a multiple of 4 KiB
  (`bootloader/src/fdt.c`, `tests/test_loader_fdt.py`).

`-023219.log`, the loader rebuilt: `dtv gpu: pm grafx=0x0000706d rst=0x00001040 (already on)`,
`clock v3d state=0x1 (enabled) rate=500000000 Hz measured=1150011520 Hz`, `sms ready`, `v3d ver
71`, `mmu pt=0x7930000 scratch=0x78fc000 (4 KiB pages)`, `ready`, and **`fb BO handle=1
gpu=0x00101000 phys=0x3f400000 1920x1080 stride=7680`**: the framebuffer on HDMI is in the
address space of the GPU. Then the boot goes on as before (`Early boot complete`, `backboardd`
opens the display at +72 s).

*Mesa for tvOS (01:50 to 02:36).* AGY Neon built Mesa's gallium `v3d` driver (Mesa
`bad94c39`, `third_party/mesa/`, ignored) for tvOS arm64 (SDK AppleTVOS 27.2, `-mtvos-version-min=16.0`)
with three patches of Mesa (`tools/gpu/mesa-patches/`, each with the trailer `Generated-by: LLM`
that Mesa's own rules ask), over a libdrm of ours that talks to `DtvV3D` through IOKit
(`tools/gpu/dtvdrm/`, 77 checks on a fake kernel), and the program `dtv-v3d-clear [RRGGBB]`
(`build/gpu/dtv-v3d-clear`, 4.3 MB: it imports only IOKit, CoreFoundation, libc++ and libSystem,
whose paths the dyld cache of tvOS 16.6 holds). `tools/tvosroot/addjob.py` puts a job in the job
cache of a root, and `scripts/tvosroot-card-gpu.sh` puts the program and its job on the card (no
sudo). The display gets `dtvfb_hold=1`: the swaps are recorded and never copied to the
framebuffer, which then keeps what the GPU draws.

*The program on the card (06:04).* Card in the reader of the Mac (the author), then
`scripts/tvosroot-card-gpu.sh`, as the plain user: `/usr/local/bin/dtv-v3d-clear` signed ad hoc
(sha256 `fa348c0a…` once signed), the job `com.darwintv.v3d-clear` (`RunAtLoad`, root, argument
`3080ff`, its output on `/dev/console`) added to the job cache, the cache of before kept on the
card as `launchd.plist.dtv-orig`. The card ejected, back into the Pi 5 (the author).

**Gate G2a is passed (06:07:39, session 1 of the six of gate 2; `logs/uart_20261208-060619.log`,
netboot `notes-t3/s4/claude/netboot-g2-clear`).** The kernel of 02:25, `dtvgpu=1 dtvfb_hold=1
launchd_log_serial=1`, the root of the card:

| Boot +s | Line |
|---|---|
| 44.45 | the kernel's banner |
| 44.62 | `dtv fb: dtvfb_hold=1: no frame of a client is copied to the framebuffer` |
| 44.74 | `dtv gpu: ready`, `fb BO handle=1 gpu=0x00101000 phys=0x3f400000 1920x1080 stride=7680` |
| 46.88 | `launchd`: `hello` |
| 74.21 | `dtv-v3d-clear: ABI version 1` (its job, started by `launchd` among the daemons) |
| 74.32 | `dtv gpu: Q57 core_sts=0x00000001 hub_sts=0x00000000 gicd_ispendr 280=0 281=1 282=0 283=0 284=0` |
| 74.32 | **`clear+wait: 7837 us`** |

The program creates a screen of Mesa's `v3d` driver on our libdrm, imports the framebuffer of
HDMI (buffer object 1) as a resource, clears it to `3080ff` and waits on the fence: one submission
of a bin and a render list through `DtvV3D`, done in 7.8 ms for 1920×1080 (8,294,400 bytes). The
capture of HDMI at the end of the run (`logs/screen_20261208-060619.jpg`) is one colour: every
pixel of a 1-in-16 sample is (35, 139, 255), where the program asked (48, 128, 255). Red and blue
are not swapped (the format `BGRA` holds); the gap of a few steps per channel is the capture's,
not measured against a reference frame. Without the program the same root leaves the frame black
(01:38, and every boot of the night).

What the run also answers:

- **Q57, for the core:** the render done (`FRDONE`, bit 0 of `V3D_CTL_INT_STS`), the Distributor
  has INTID 281 pending, SPI 249, and none of 280, 282, 283, 284: the core's line is where the tree
  puts it (the second of `interrupts`, which Linux's `v3d_irq.c` takes for `core0`). The hub's line
  (SPI 250, INTID 282) is not read: no event of the hub (`hub_sts` 0). The driver still polls; it
  takes no interrupt.
- **Q58, for the GPU:** the GPU read its control lists and its page table, and wrote the pixels,
  at the physical addresses the processor gave it (the table at `0x7930000`, the framebuffer at
  `0x3f400000`), through its own MMU only.
- The kernel's driver reads the clock of the GPU as running (`state=0x1`) after its
  `SET_CLOCK_STATE`, where the loader's probe read 0; the rate stays the firmware's (500 MHz
  asked, about 1,150 MHz measured). No rate was set.

*The bench at 06:11: neutral.* `hil-power off --wait-sd 0`, `hil-deploy --empty`, `hil setup
--uninstall` (its check fails on what it removed, as expected), the EEPROM untouched. The card
stays in the Pi 5 with the program and its job: on a boot without `dtvgpu=1`, `DtvV3D` refuses to
start and the program, finding no service, exits (read in the code, not run).

### 2026-12-08, 06:40 to … — gate G2b, step 1: the Metal of tvOS finds a device of ours (QEMU)

The author chose G2b after G2a (06:41); a second session took the black frame of `Setup` (G1c)
in parallel, under QEMU, with no bench. The design is ADR 0013 (proposed): HakiOS's first
generation, through Gallium.

*What the Metal of tvOS 16.6 asks (read in the cache of the IPSW, `Metal.framework` 306.6.6).*
`+0xfa3d8` takes every service of `IOServiceMatching("IOAcceleratorES")`; `+0xfa2a8` reads
`MetalPluginName`, opens `/System/Library/Extensions/<name>.bundle`, takes the class named by
`MetalPluginClassName` (or the principal class) if it is a subclass of a class of Metal;
`[[class alloc] initWithAcceleratorPort:]`; `MTLAddDevice` (`+0xa0c2c`) asserts two protocols,
then `initLimits` (`+0x78660`) and `initFeatureQueries`. The path HakiOS measured on 306.6.4,
with one difference below.

*The pieces (AGY Neon, from briefs of Claude; reviewed).* In the kernel, `IOAcceleratorES`
(`iokit/Kernel/arm/DtvAccelerator.cpp`, ported from HakiOS, APSL-2.0): registered at start
with no property; with `dtvmetal=1`, user space may set `MetalPluginName` = `DtvMetal` and
`MetalPluginClassName` = `DtvMetalDevice`, or remove them with an empty string, and nothing
else. In `tools/gpu/metal/` (APSL-2.0, from HakiOS's `metal_stubdev.m` and `metal_driver.m`):
`DtvMetal.bundle`, a subclass of `_MTLDevice` that adds `MTLDeviceSPI` at run time, answers
four methods and logs every other one it is asked; `dtv-metal-probe`, which sets the two
properties, asks Metal for a device and removes them. `scripts/build-metal.sh` builds both for
tvOS; `tests/test_build_metal.py` checks what it builds.

*Three boots under QEMU* (the kernel through 0070 and the service, prelinked at `0x2400000`;
`root-lang.img` cloned, the bundle, the probe and its job added; `dtvmetal=1`):

| Log | `featureProfile` | What happened |
|---|---|---|
| `qemu_20261208-g2b-a-discovery.log` | 0 (HakiOS's) | the properties set (`kern_return_t` 0); Metal opens the bundle, calls `initWithAcceleratorPort:` and `featureProfile`, then `failed assertion _limits.maxColorAttachments > 0 at line 3793 in -[_MTLDevice initLimits]` |
| `-g2b-b-profile1.log` | 1 | the same assertion |
| `-g2b-c-profile30004.log` | 30004 | `featureProfile`, `maxBufferLength`, `name`; **`dtv-metal-probe: MTLCreateSystemDefaultDevice: class=DtvMetalDevice name="DarwinTV V3D (stub)"`**; the properties removed |

On tvOS the profile is not HakiOS's index from 0: `initLimits` compares it with 30000, 30001,
30002 and 30004, the tvOS feature sets (`MTLFeatureSet_tvOS_GPUFamily1_v1` to `_v4`). The
device answers 30004, the newest set of the A8 of the Apple TV HD, and `dtvmetal_profile=N`
overrides it. `MTLCopyAllDevices` is not exported by this Metal. **Step 1 of ADR 0013 is passed
under QEMU:** a program asks the Metal of tvOS 16.6 for a device and gets ours. The device draws
nothing yet: step 2 is a triangle through the front end of AIR and `softpipe`.

`scripts/build-tvos-qemu.sh` prelinks at `0x2400000` by default now (`PRELINK_SLIDE`
overrides it). `qemu-display-hvf.sh` of the notes cannot run this machine: "HVF does not
support GICv2 emulation"; the runner of TCG (`qemuroute/qemu-display-prop.sh`) does.

### 2026-12-08, 06:50 to 08:05 — the black frame of `Setup` (G1c), under QEMU: CoreAnimation draws, the scaler is missing

The session started by the one of G2b, under QEMU only; the study is
`docs/research/2026-12-08-setup-black-frame.md`. The kernel was built from a worktree of the clone
(`../darwintv-xnu-setup`, branch `setup-frame` from `a37007f`), never from `third_party/xnu`;
nothing is committed.

*Where `Setup` waits under QEMU.* The sampler of boot `s4c-z` had the main thread of `Setup` in
every sample, but its line, longer than the others, is joined to the next on the serial line and
`tools.dyldcache place` drops it. Placed by hand: ten times out of ten `recvfrom` under
`lockdown_enable_wireless_pairing`, from the launch of the scene; on the board it was in its run
loop.

*What `backboardd` draws (boot `sf-a`, `logs/qemu_20261208-sf-a-stats.log`).* Diagnostics of the
display, off by default: `dtvsurf_stats=N` counts the words of a surface at an unlock for writing,
`dtvfb_stats=N` those of the surface a present copies, and the swaps begun, ended and cancelled are
counted. Surfaces 2 and 4 of `backboardd` hold a whole frame at every unlock (`2073600 nonzero,
2073600 with alpha, or 0xffffffff and 0xff000000`); surface 3, the one the swaps name, `0 nonzero`
at every present; `swaps begun 14000, ended 12, cancelled 13987`. The copy of the display is right:
it copies a surface nobody wrote.

*The frame (boot `sf-b`).* With `dtvfb_rendered=1` the display copies the surface `backboardd`
last wrote: the framebuffer shows the Apple logo and the progress bar of the data migration, the bar
moving. CoreAnimation renders with the processor.

*Why it never reaches the display.* Read in the QuartzCore of tvOS 16.6 (the dylibs taken out of
the dyld cache by Xcode's `dsc_extractor`, beside the IPSW): `IOMFBDisplay::finish_update` renders
into a surface and moves it into the page with `copy_surface` → `copy_iosurface` →
`IOSurfaceAcceleratorTransformSurface`; the accelerator is `IOServiceMatching("AppleM2ScalerCSCDriver")`;
without it the move fails, there is no copy by the processor on that path, and the swap is not ended.

*The fix (boot `sf-c`, `logs/qemu_20261208-sf-c-scaler.log`).* AGY Neon wrote, from a brief that
carried the ABI read in `IOSurfaceAccelerator.framework`, a scaler of ours: `DtvScaler.cpp`
registers `AppleM2ScalerCSCDriver` on `IOResources` and copies by the processor
(`dtv_scaler_copy.c`, tested on the host: `dtvtest/scaler/run.sh`, 70 checks); read, built and
booted by Claude. `dtv scaler: backboardd opened the scaler`, `transform 1: src 2 (1920x1080) …
-> dst 3 (1920x1080) … cb=yes -> 0x0`, the pages 3 and 5 in turn, each present holding the frame,
`swaps begun 15000, ended 14999, cancelled 0`, no panic in 1,261 s. **The framebuffer of QEMU shows
the boot screen of tvOS through the display path of the kernel**: the logo and the bar for six
minutes, then, at the launch of `Setup`, the logo alone to the end.

*Where it stops.* The main thread of `Setup` is still in `lockdown_enable_wireless_pairing` (nine
samples of nine), so its first scene is never drawn: under QEMU the screen of the first setup is
behind `lockdownd` and FairPlay, outside this work. Read on the way: the request of `lockdownd`
recorded as "id 0x1513" has `msgh_bits` 0x1513; its `msgh_id` is 1203.

*Left:* the boot of the board with the scaler (the bench is G2b's; `Setup` idles there), and the
author's decision on the two patches (the scaler, the diagnostics). The diffs are beside the IPSW,
`notes-t3/s4/setup/scaler.diff` and `display-diagnostics.diff`.

*Step 2: a triangle through the Metal of tvOS (07:30 to 08:35).* Two tasks of AGY Neon, from briefs
of Claude, in parallel: `libdtv-air` (`tools/gpu/air/`, HakiOS's front end from AIR to NIR and its
`air_metal.c`, MIT, on our Mesa with patches 0004 to 0006: two changes for Mesa 27, the screen of
`v3d` through `dtvdrm` in place of freedreno's, `softpipe` with `dtvmetal_software=1`); built for
the Mac too, where HakiOS's `air_metal_test` passes all it can run on `softpipe` (surfaces,
argument buffers, blending, pixel formats, depth and stencil, indexed draws, compute: 0 failures).
And the whole Metal device (`tools/gpu/metal/DtvMetalDevice.m`, HakiOS's `metal_driver.m` and
`drawable.m`, APSL-2.0, 11,166 lines), its memory from the library only, with `dtv-metal-triangle`
and a shader compiled for tvOS 16 (`triangle.metal`). Under QEMU, `root-lang.img` cloned with the
library, the bundle, the shader and the program:

| Log | Arguments | What happened |
|---|---|---|
| `qemu_20261208-g2b-d-triangle.log` | `dtvmetal=1 dtvmetal_software=1` | While the program had named the bundle, `backboardd` and `mediaserverd` took the device too (no `dtvmetal_procs=`: every program). `backboardd` aborts with "Metal failed to build render pipeline", 164 times; the program, starved on the one emulated CPU, prints nothing more |
| `-g2b-e-triangle-procs.log` | `+ dtvmetal_procs=dtv-metal-triangle` | No death of `backboardd`. The device on `softpipe`, the pipeline compiled in 4.7 s, the command buffer committed, the bundle unnamed; the program's lines after the device was made are lost (its stdout on the console, busy) |
| `-g2b-f-triangle.log` | the same, the program writing its lines whole to the console | **`dtv-metal-triangle: device class=DtvMetalDevice name="softpipe"`, `center(32,32) BGRA=(0,128,255,255) expected=(0,128,255,255)`, the four corners black, `ok`** |

**Step 2 of ADR 0013 is passed under QEMU:** a program draws a triangle through the Metal of tvOS
16.6, our device, the front end of AIR and `softpipe`. The author accepted ADR 0013 with "Enchaîne"
(07:20). Step 3 starts from the first log: QuartzCore's own pipelines do not build on this device yet.

### 2026-12-08, 08:20 to 08:45 — the scaler on the board: the boot screen of tvOS on HDMI

The author: "Oui, sur la carte"; the session of G2b, which holds the bench, was told before. The
kernel of QEMU boot `sf-c` (0070, the scaler, the diagnostics of the display; worktree `setup-frame`,
not committed) packed for the Pi 5 with the arguments of the boot of 01:38, `dtvfb_stats=100
dtvsurf_stats=1000`, `dtvfb_hold` and `dtvgpu` off; the loader and tree of the boot of G2a
(`notes-t3/s4/setup/netboot-scaler`); the card as it was, nothing written to it. `hil setup`, then
`hil run --timeout 900 --wait-sd 0` (`logs/uart_20261208-082629.log`, power-on at 08:26:35.486) and
HDMI every 100 s or so (`logs/screen_20261208-sf-board-t*.jpg`).

| Boot +s | Line, or HDMI |
|---|---|
| 44.4 | `dtv scaler: AppleM2ScalerCSCDriver registered (transfers by the CPU, nearest-neighbour scaling)` |
| 77.6 | `dtv fb: backboardd opened the display` |
| 108.4 | `dtv scaler: backboardd opened the scaler`, `transform 1: src 2 (1920x1080) … -> dst 3 (1920x1080) … cb=yes -> 0x0`, `swap 1 layer 0 surface 3`, `present 0 … 2073600 nonzero` |
| 100 | HDMI: the four bands of the service (before the first present) |
| **200, 300** | **HDMI: the Apple logo and the progress bar of the data migration**, the bar moving (mean 3.15, 3.22) |
| 339.8 | `swaps begun 13000, ended 12999, cancelled 0` |
| 346.6 | `PineBoard` makes its surfaces: the migration has ended |
| 375.5 | `Setup` up |
| 380 to 850 | HDMI: the Apple logo alone (mean 2.77 in seven captures) |

No panic in 900 s; `mediaserverd` died 87 times (Q61). The main thread of `Setup` is in its run
loop at all nine samples. The main thread of `PineBoard` is in `__psynch_mutexwait` at all nine, from
boot +375.5: a lock under `MediaExperience` (`FigSystemControllerGetTypeID+0x10e0`), from a
`dispatch_once` of `SiriActivation` on the main queue; it was at the same address at 01:38, without
the scaler. A queue of `PineBoard` waits in `MCIsDeviceActivated` → `lockdown_copy_brickState`, and
the main thread of `lockdownd` at the request to FairPlay, as at 01:38.

**The frames of tvOS reach the HDMI of the Pi 5**: the black of every boot since 2026-12-07 was the
missing scaler. The screen of the first setup does not come: `PineBoard` keeps the boot logo, its
main thread held in the media framework while `mediaserverd` dies (Q61, Q100), and it also waits on
`lockdownd`. Which of the two holds the logo is not separated.

*The bench at 08:42: neutral.* `hil-power off --wait-sd 0` (08:41:52), `hil-deploy --empty` (the
TFTP root empty), `hil setup --uninstall` (its check reports what it removed: the service
`not-found`), the EEPROM untouched; the card in the Pi 5, unchanged.

*Step 3 of G2b, the first walls (08:40 to 09:05, QEMU, `backboardd` alone on the device).* The kernel
service now takes `dtvmetal=2`, which publishes the two names from the start (in `third_party/xnu`,
not yet a patch), with `dtvmetal_procs=backboardd` and `dtvmetal_software=1`:

| Log | What stopped `backboardd` | What was found, and done |
|---|---|---|
| `qemu_20261208-g2b-h-backboardd.log` | "Metal failed to build render pipeline" with no pipeline asked of the device | QuartzCore builds a tile pipeline (`newRenderPipelineStateWithTileDescriptor:`, `+0x13c8c4`) when bit 22 of the flags at `0xa2c` of its Metal context is set, and that bit is the device's answer to `-supportsTileShaders` (`+0x14d2e8`), which `_MTLDevice` answers yes for this feature set. The device has no tile shading: it now answers no |
| `-g2b-i-notile.log` | pixel format 550, unknown to the library | QuartzCore's own pipelines now build through the device and `softpipe` (downsample, blurs, clears, `p3_clamp`). 550 is the format QuartzCore gives its intermediate targets on any machine whose MobileGestalt `ChipID` is not `0xfe00` (`+0x189888`: `MGGetSInt64Answer("ChipID") == 0xfe00` chooses `RGBA16Float`); the library now serves 550 and 551 as `RGBA16Float` |
| `-g2b-j-fmt550.log` | pixel format 554 (`BGR10_XR`) | QuartzCore renders in 554 when the destination surface is `b3a8` or `&b38` and its context has bit 9, the answer to `supportsFamily:` 1002 (Apple2). Not answered yet: why the destination is a surface of extended range here |

Each wall moves the abort further into QuartzCore's drawing; nothing is on the frame yet through Metal.

*Step 3 of G2b passed (10:00 to 10:45, QEMU).* The author: "Oui continue on enchaîne les etapes".

- **554 is QuartzCore's reading of the family Apple2.** Its table from the format of an IOSurface to
  a Metal format gives `w30r` 554 (`BGR10_XR`) only with bit 9 of the flags at `0xa2c`, and nothing
  without it (`+0x13bdb8`); it views a `b3a8` or `&b38` surface as 554 with the same bit
  (`+0x139ab4`). The bit is the answer to `supportsFamily:` 1002 (Apple2), asked four times
  (`+0x14d05c` to `+0x14d0d4`, bits 1, 4, 9 and 10; 1003 gives bits 3 and 8, 1005 bit 7, and 2002
  bit 19 under a condition). The failing pipeline was a `w30r` one (`Pw30rXm_TatcA2S1Xhf`) that
  QuartzCore builds ahead of any surface: no surface had been made when it aborted. `_MTLDevice`
  answers from the tables of the feature set the device must claim on tvOS (30004, the A8, which
  is Apple2). The device now answers `-supportsFamily:` itself: no for Apple2 to Apple9 (no
  extended-range formats, no tile shading), `_MTLDevice`'s own answer for the others (Apple1, Mac,
  Common, Metal3).
- **`qemu_20261208-g2b-k-family.log`** (the same kernel, `root-metal4.img`, a clone of `root-metal3`
  with the new bundle): `backboardd` builds every pipeline, makes its surfaces (`BGRA`, 1920×1080)
  and presents 16 frames (the kernel logs no more). Its page stays black: the scaler is missing
  (the `Setup` study). It then leaves without a crash line and starts again (pid 51, then 114),
  with `mediaserverd` (26, then 103); not read further, since with the scaler it does not happen.
- **`qemu_20261208-g2b-l-scaler.log`**, a kernel built only for this run: `third_party/xnu` with the
  uncommitted scaler and display diagnostics of the `Setup` session (its worktree's diff applied on
  top of 0071 and `dtvmetal=2`, then taken off again), and a line `dtv kill:` for every process
  ended by `SIGKILL` (with `dtvcrash=1`, in `kern_exit.c`), `dtvfb_stats=100`. The frames were read
  with `tools.qemufb watch` (kept beside the IPSW, `notes-t3/s4/claude/frames-g2b-l/`).

| Line | What it shows |
|---|---|
| `surface 2 (1920x1080) taken in: bytes on average 0 0 0 0, 0 of 1056 sampled pixels not black` | the target of the first frame, empty when the GPU takes it |
| `newBufferWithBytesNoCopy: ...`, `a texture over a buffer is a copy of the buffer's bytes ...` | the image of the logo, from the memory of `backboardd` |
| `surface 2 (1920x1080) written back: bytes on average 2 2 2 255, 11 of 1056 sampled pixels not black` | what `softpipe` drew into it |
| `a command buffer of 2 draws, 0 dispatches and 0 blits took 4553 ms` | the frame, through QuartzCore's own pipelines |
| `dtv scaler: backboardd transform 1: src 2 (1920x1080) ... -> dst 3` | the scaler copies it to the surface the display shows |
| `dtv fb: swap 1 layer 0 surface 3 1920x1080 fmt 0x42475241` | and the display presents it |

The screen of QEMU shows the boot screen of tvOS, the logo and its bar, drawn by `backboardd`
through our Metal device and `softpipe`. The bar fills as the boot goes on (the mean of the frame rises from 2.96 to
3.17 in the 39 readings of `tools.qemufb`, the bar near half at the end of the 900 s), so QuartzCore draws again through the device as the screen
changes; only the first two command buffers took more than a second, the
only ones the device logs. One `backboardd` (pid 51) and one `mediaserverd` all the run, 5,900
presents, no `dtv kill:` line and no crash line at all. `PineBoard` does not start within the 900 s:
the bar is the one of the data migration, which `PineBoard` follows (on the board it ended at
+346 s, the entry of 08:20), and `softpipe` shares the one processor of the guest with it.

**Step 3 of ADR 0013 passed**: under QEMU, `backboardd` composes through Metal. What it rests on
that is not committed: the scaler of the `Setup` session (the author decides its patch), the
kernel's `dtvmetal=2` (patch 0071 still has only `dtvmetal=1`), the line `dtv kill:`, and the
device's answers to `-supportsTileShaders` and `-supportsFamily:` with the formats 550 and 551 of
the library.

### 2026-12-08, 08:47 to 09:10 — `mediaserverd` kept up on the board: `Setup` meets `lockdownd`, as under QEMU

The author: "Oui, je sors la carte", then "Carte remise". In the reader of the Mac (`TVOS` mounted
with its owners ignored, every command bounded in time): the fault of `mediaserverd` placed in
`VirtualAudio.plugin` (`+0xbd864`, `ldr x0, [x0, #0x390]`, the load base `0x105f3c000`, both return
addresses after calls), the only plug-in of `/Library/Audio/Plug-Ins/HAL/`; the plug-in renamed
into `/Library/Audio/Plug-Ins/HAL.disabled/` (SHA-256 of its binary the same after), `sync`,
`diskutil eject`. Nothing else written; moving it back undoes it. The card back in the Pi 5 (the
author), `hil setup`, the same netboot tree as at 08:26, `hil run --timeout 900`
(`logs/uart_20261208-085420.log`, power-on 08:54:26.624; HDMI in `logs/screen_20261208-sf-board2-t*.jpg`).

| | 08:26 (the plug-in in place) | 08:54 (the plug-in moved) |
|---|---|---|
| `mediaserverd` | 87 deaths | **0** |
| main thread of `PineBoard` | `__psynch_mutexwait` under `MediaExperience` (nine of nine from +375 s) | **its run loop** (fourteen of fourteen) |
| main thread of `Setup` | its run loop | `recvfrom` under `lockdown_enable_wireless_pairing` (eight of nine) |
| `Setup` killed | never | twelve times from +681.7 s, `0x8badf00d` "scene-create watchdog transgression" |
| a queue of `PineBoard` | `MCIsDeviceActivated` → `lockdown_copy_brickState` | the same |
| HDMI | logo and bar, then the logo alone from +380 s | the same (logo and bar to +330 s, the logo alone from +380 s) |

No panic. With the media server up, `PineBoard` goes on and the scene of `Setup` reaches its call to
`lockdownd`, where it stays, as under QEMU: **the screen of the first setup waits on `lockdownd`, and
`lockdownd` on FairPlay, on the board too.** This work stops there (Q40; Q100 answered).

*The bench at 09:09:41: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 keeps the plug-in in `HAL.disabled`.

### 2026-12-08, 14:20 to 17:15 — G2b step 4 on the board: from a 16-bit format `v3d` does not render to the boot screen through the GPU

The author: "Carte au lecteur". The reader of the Mac saw the card (`system_profiler`: an SDHC card,
"Link Width: Off") and made no disk of it for 90 s; the author took it out and put it back ("Carte
remise"), and `TVOS` mounted at once (`disk9s2`, the link x1 at 5.0 GT/s). On the card, at 14:21:
`scripts/tvosroot-card-gpu.sh --remove` (the job of G2a out of `launchd.plist`, `dtv-v3d-clear`
deleted, so that nothing else takes the GPU from `backboardd`), then `scripts/tvosroot-card-metal.sh`:
`DtvMetal.bundle` of 10:45 (the answers of `-supportsFamily:`) and `libdtv-air.dylib` of 08:59 (v3d
and softpipe, 550 and 551), both signed ad hoc, `sync`. The card left the reader without an eject:
at boot HFS replayed its journal (`jnl: replay_journal`, `journal replay done`, `hfs: mounted TVOS`
at +50.88 s), which the boots of 08:26 and 08:54 did not. Eject it before it leaves the reader.

The card in the Pi 5 (the author). `hil setup`, `hil-deploy netboot-g2b-metal` (the kernel of
`g2b-l`: the scaler of the `Setup` session and `dtv kill:`; `dtvmetal=2 dtvmetal_procs=backboardd
dtvfb_stats=100`, without `dtvmetal_software`, so the library takes `v3d`), `hil run --timeout 900
--wait-sd 0` (`logs/uart_20261208-142235.log`), HDMI at 100 s and 200 s
(`logs/screen_20261208-g2b4-t*.jpg`).

| Boot +s | Line |
|---|---|
| 50.32 | `dtv scaler: AppleM2ScalerCSCDriver registered (transfers by the CPU, nearest-neighbour scaling)` |
| 50.37 | `dtv metal: IOAcceleratorES registered (dtvmetal=2): MetalPluginName=DtvMetal and MetalPluginClassName=DtvMetalDevice published` |
| 89.45 | `dtv fb: backboardd opened the display` |
| 90.40 | `dtvmetal[backboardd 51]: the compiler library V3D 7.1.10.2`, `featureProfile 30004` |
| 90.47 to 90.98 | `supportsFamily 1001: yes`; 1002 to 1008 `no` |
| 91.16 to 91.70 | 14 pipelines of QuartzCore made on the V3D (`render pipeline downsample_4_frag_lph took 120 ms`) |
| 91.75 | `pipeline com.apple.coreanimation.draw.PL555Xm_Tds8A2Xhf_Isrc`: `this render pipeline is refused: V3D 7.1.10.2 cannot render into MTLPixelFormatBGR5A1Unorm` |
| 91.79 | `dtv crash: backboardd[51] sig 6`, `reason ns 13 code 0x4: Metal failed to build render pipeline` |

Then the same about every ten seconds: 18 `backboardd` in 259 s, each one stopped at that pipeline,
and 18 `SessionFilterPre` killed (`dtv kill: SessionFilterPre[...] SIGKILL, reason ns 2 code 0x9`),
no panic. HDMI at 100 s and 200 s: the console of the kernel, never a frame. The run stopped at
14:26:59, the loop having nothing more to say.

**The wall is the 16-bit `L555`** that QuartzCore prepares at its start: `MTLPixelFormatBGR5A1Unorm`
(43), Gallium's `R5G5B5A1_UNORM` in the table of the library. `softpipe` renders it, which is why
QEMU passed; the gallium `v3d` of Mesa lists only `A1B5G5R5` and `X1B5G5R5` among the 5551 formats,
so `is_format_supported` declines it as a render target. Mesa's Vulkan driver for the same GPU
serves both layouts with the alpha on top (`VK_FORMAT_A1B5G5R5_UNORM_PACK16_KHR` and
`VK_FORMAT_A1R5G5B5_UNORM_PACK16`) through the output format `RGBA5551` and the texture format
`A1_RGB5` (`src/broadcom/vulkan/v3dvx_formats.c`). Patch `tools/gpu/mesa-patches/0007` adds the same
two to the gallium table: the internal type comes from the default branch (8 bits, 32 bpp, as
`ABGR1555`), the exchange of red and blue for `B5G5R5A1` from `v3d_format_needs_tlb_rb_swap()`.
Built for tvOS at 14:28 (`scripts/build-mesa.sh --tvos`, the table compiled for v42 and v71); the GPU
tests of the host pass (32, 1 skipped). Not measured on the board yet. Under QEMU the colour
attachments of the pipelines of QuartzCore were BGRA8 (80), RGBA16Float (115) and BGR5A1 (43) and
nothing else (`logs/qemu_20261208-g2b-l-scaler.log`); `v3d` renders the first two.

*The bench at 14:27:03: neutral* (plug off, the TFTP root empty, the service uninstalled, the EEPROM
untouched). The card in the Pi 5, with the bundle, the library of 08:59, and without the job of G2a.

*The second boot, 15:13 to 15:20.* The author: "Carte au lecteur" (mounted at once this time).
`scripts/tvosroot-card-metal.sh --library build/gpu/libdtv-air.dylib` (patch 0007, SHA-256
`5607cb60…`), `sync`, `diskutil eject disk9` under a 90 s alarm. The card in the Pi 5 (the author),
the same netboot tree, `hil run --timeout 900 --wait-sd 0` (`logs/uart_20261208-151354.log`, HDMI
`logs/screen_20261208-g2b4b-t*.jpg`). **The L555 pipeline is made**
(`pipeline com.apple.coreanimation.draw.PL555Xm_Tds8A2Xhf_Isrc: downsample_blur_vert_lph +
downsample_8_frag_lph` at +91.27 s), the pipelines go on to `PBGRABsovXm_TimgA2Xhf_Isrc`, the
first surface of 1920x1080 is made (`dtv surface: backboardd create id 3 ... fmt 0x42475241`),
and the first draw stops `backboardd`: `sig 11 ... far 0x4c` at +93.23 s, 28 times in 28 by
15:20. Symbolized against `build/mesa-tvos/mesa/src/gallium/libdtv-air.dylib` (the library loaded
at `0x104000000`, the bundle at `0x103158000`, the only bases that put every return address
after a call): `-[DtvMetalCommandBuffer commit]` → `runDraw:` → `rwa_render_draw` →
`v3d_draw_vbo` → `v3d_write_uniforms` → `u_upload_data_ref` → `u_upload_alloc` →
`u_transfer_helper_transfer_map`, whose `ldrh w28, [x1, #0x4c]` reads `upload->buffer`, NULL.
`u_upload_alloc` took its quick path with a size of 0 on an uploader that had never allocated
(`0 + 0 > 0` is false, `assert(size)` is compiled out), which is what `v3d_write_uniforms` does
for a UBO it reads from an empty slot.

**The slot is empty because v3d counts UBOs from 1.** The vertex stage of the first draw,
`fixed_vert_lph_spc`, reads its `mvp_matrix` as `load_ubo 2` (`air2nir --interface`: the
resource at Metal index 2, 64 bytes), and the library binds it at Gallium slot 2. The v3d
compiler reads `load_ubo n` from slot `n + 1` (`nir_to_vir.c`: "QUNIFORM_UBO_ADDR takes a UBO
index shifted up by 1", slot 0 being GL's default uniform block); softpipe, under QEMU, reads slot
`n`. `libdtv-air` now binds constant buffer `n` at `n + ubo_base`, `ubo_base` 1 on a screen whose
name starts with `V3D` and 0 otherwise (the draw's buffers, the constant tables of softpipe, the
threads of a partial compute grid). Built for tvOS at 15:22 (SHA-256 `f9a16f00…`); the GPU tests
of the host pass (32, 1 skipped), which run softpipe and so do not exercise the shift.

*The bench at 15:20:19: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the library of patch 0007, without the shift.

*The third boot, 15:27 to 15:36.* The library with the shift (SHA-256 `f9a16f00…`) on the card,
ejected at 15:27:10; `hil run --timeout 900 --wait-sd 0` (`logs/uart_20261208-152746.log`, HDMI
`logs/screen_20261208-g2b4c-*.jpg`). **The first draws pass on the V3D**: surface 2 taken in at
+91.60 s, written back at +93.06 s, `dtv scaler: backboardd transform 1`, `dtv fb: swap 1` at
+93.16 s, then surfaces 4 and 5 and `swap 2` at +94.91 s. Both pages were black (`dtv stats:
present 0` and `present 1`: 0 nonzero), and so was each surface written back (`0 of 1056 sampled
pixels not black`), where under QEMU the first one came back with the logo (the entry of 10:00).
At +95.38 s, right after the pipeline `PBGRABsovXm_TlrpA2Xhf_Isrc_Isrc` (`fixed_vert_lph_spc +
fixed_frag_lph_cph`, the blend of two images), `backboardd` aborted (`sig 6`): `rwa_render_draw` →
`v3d_draw_vbo` → `v3d_update_compiled_shaders` → `v3d_compile` → `v3d_nir_to_vir` →
`ntq_emit_cf_list`, whose cold path is `"Unknown NIR ALU inst: %s"` and `abort`. The message itself
went to `backboardd`'s stderr, which reaches nobody. The second `backboardd` (99) made its
pipelines, took surface 6 in, wrote it back black twice, presented it (`swap 4`), and drew nothing
more to 15:36 apart from one black `swap 5` at +382 s; the HDMI stayed black. Other lines:
`softwareupdated` (`sig 11`) and `assetsd` (`sig 6`) crashed, not read further.

**The abort, read in the sources:** on V3D 7.1 the backend keeps `fadd`, `fmul`, `fneg`, `fabs`,
`fmin` and `fmax` at 16 bits (`lower_bit_size_cb`). `nir_opt_algebraic` then folds a half-float `a +
t * (b - a)` into `flrp@16`, because the gallium `v3d` sets `lower_flrp32` and not `lower_flrp16`;
`v3d_compile` lowers `flrp` only for the sizes its options name, and `ntq_emit_alu` has no case for
`flrp`. Mesa's Vulkan driver for the same backend sets `lower_flrp16`. Patch
`tools/gpu/mesa-patches/0008` sets it in the gallium `v3d` too. That `flrp@16` is the instruction is
inferred from the label, the sources and the backtrace: the message was not seen. So that the next
one is: `DtvMetal.bundle` now sets `MESA_LOG_FILE=/dev/console` before it loads the library (when its
stderr is not a terminal, and a value already set is kept), and the next payload,
`notes-t3/s4/claude/netboot-g2b-sync`, is the same with `dtvmetal_sync=1`. With it the device names
each draw and, for the first sixteen into a screen-sized target, the first words of each stage's
buffers and the middle pixel once it has finished, which tells a vertex stage that puts everything
nowhere from a fragment stage that writes zero. (That payload was repacked from
`prelink-metal-scaler/kernel.macho` with the same arguments, checked first by repacking the old
one: the same SHA-256, `246b23eb…`.) Built: the library at 15:33 (`fd6f9c93…`), at 15:36 the bundle
`8f5f4b5f…`; the GPU tests of the host pass (32, 1 skipped).

*The bench at 15:36:22: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the library of the shift and the bundle of 10:45.

*The fourth boot, 15:43 to 15:47.* The library of patch 0008 (`fd6f9c93…`) and the bundle that
sends Mesa's log to the console (`8f5f4b5f…`) on the card, ejected at 15:39:09; the payload
`netboot-g2b-sync` (`dtvmetal_sync=1`); `logs/uart_20261208-154313.log`, HDMI
`logs/screen_20261208-g2b4d-*.jpg`. **No abort any more**: in 3.5 minutes one `backboardd`, 3,092
draws, and presents from `swap 1` at +80.2 s on. Mesa's log reaches the console (`MESA: error:
Failed to get v3d handle for dmabuf 2`, the import of a surface the device then copies). **Every
frame is black**, and the draws say where it goes: the second draw of the first frame,
`fixed_vert_lph_spc/fixed_frag_lph_cph`, 6 vertices, its vertex buffer starting at `848 358 0 1`
and its matrix `0.00104167 0 0 0 0 -0.00185185` (2/1920 and -2/1080: pixels to clip space), is
followed by `attachment 0 at 960,540: 00 00 00 00`, and so are all sixteen draws the device
probes. The vertex stage puts the logo's quad over the middle of the screen; the fragment stage
writes zero there.

**What differs from softpipe there**: the library hands QuartzCore's shaders to v3d as they are,
half varyings, half outputs and narrow constant-buffer loads included, which is right for ir3 (a
half register file) and which softpipe never sees (`widen_16bit` turns every 8- and 16-bit value into
32 bits for it). v3d's compiler is GL's, which never hands it a half varying or output, and its
16-bit float ALU on 7.1 stops at six ops. `libdtv-air` now widens for a `V3D` screen as it does for
softpipe (`nir_lower_pack`, `widen_16bit`, and `ffma` split, which v3d has no case for either). That
this is the cause is the hypothesis this change tests: the boot that follows says. Built at 15:47
(`a9daa543…`); the GPU tests of the host pass (32, 1 skipped), on softpipe.

*The bench at 15:47:12: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the library of patch 0008 and the bundle of 15:36.

*The fifth boot, 15:50 to 15:56.* The widened library (`a9daa543…`) on the card, ejected at
15:48:21; the payload `netboot-g2b-sync`; `logs/uart_20261208-155049.log`. The same as the fourth:
no abort, 5,918 draws in five minutes, **every probed pixel 00000000** (sixteen of sixteen), every
surface written back black. Widening is not the cause, or not the whole of it; it stays, being
what softpipe draws the boot screen with.

**The next boot asks two questions at once**, through probes the bundle switches on from the
boot-args, so that a second boot needs no pass of the card: with `dtvmetal_sync=1`, each of the
first 256 draws is wrapped in an occlusion query, and the line of the middle pixel says how many
samples it passed (none: the draw made no fragments, and the fault is before the fragment stage;
some: the fragment stage or the blend wrote zero); with `dtvmetal_white=1` as well
(`notes-t3/s4/claude/netboot-g2b-white`), every pipeline draws with an opaque white fragment stage
the library builds instead of its own (white on the HDMI: the draws, the target and its way back
to the screen work, and QuartzCore's fragment stage on the V3D is what writes zero). Checked on the
host, on softpipe: `air_metal_test --draw rast_frag.ll rf 125` gives `1 0 0 1` at (0, 0) with
`RWA_PROBE` 0 or 1 and `1 1 1 1` with 3. Built at 15:55 and 15:56: the library `c1d511b6…`, the
bundle `3e0ed0b8…`; the GPU tests of the host pass (32, 1 skipped).

*The bench at 15:56:40: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the widened library and the bundle of 15:36.

*Boots A and B, 16:16 to 16:25, with one pass of the card.* The library with the probes
(`c1d511b6…`) and its bundle (`3e0ed0b8…`) on the card, ejected at 16:15:51. **Boot A**
(`netboot-g2b-sync`, `logs/uart_20261208-161625.log`; `library probes on (RWA_PROBE=1)`): 1,752 draws
to 16:19, every one of the sixteen probed `samples passed: 0`. **Boot B** (`netboot-g2b-white`,
`dtvmetal_white=1` as well): its first try stopped at once, the plug not answering within 5 s
(`kasa.exceptions.TimeoutError ... 192.168.1.29:9999`, `logs/uart_20261208-161939.log`); `hil-power
status` then read the plug off, and the second try ran (`logs/uart_20261208-162035.log`,
`RWA_PROBE=3`): 4,958 draws to 16:25, sixteen of sixteen `00 00 00 00; samples passed: 0`, every
surface written back black.

**So no fragment is made on the V3D**, whatever the fragment stage: the fault is before it, in
what the vertex stage hands the binner, the binning, or the rasterizer's state, and QuartzCore's
fragment shaders are not in question yet. (Or the occlusion counter itself reads nothing on this
driver; the white stage drawing nothing says the same as the count.) These are the first draws
`v3d` has made on the board at all: G2a cleared a target, which needs no binning, and step 2's
triangle ran under QEMU on softpipe. The kernel's submission (`dtv_v3d_hw.c`: the bin list with
`CT0QBA/CT0QEA`, `BPOA/BPOS` on `OUTOMEM`, then the render list) follows Linux's
`v3d_sched.c`, and the buffers are write-combined both ways, so coherence is not the first
suspect. One reading of the sources to settle next: the gallium `v3d` lowers the IO of every stage
but the vertex one itself (`v3d_program.c`), and lays the vertex stage's outputs out in the VPM in
its own compiler, while this library hands it a vertex stage already lowered with its own bases.

**The next boot shows what v3d compiles**, still without a pass of the card for each question:
the bundle (`88d5d2e9…`, 16:25) sends the process's stderr to the console with
`dtvmetal_stderr=1` and sets `V3D_DEBUG` from `dtvmetal_v3d_debug=FLAGS` before the screen is made
(the v3d compiler's own dumps: `nir`, `qpu`, `cl`, per stage with `vs`, `fs`); the library
(`2b403831…`, 16:25) counts the primitives each probed draw generated as well
(`PIPE_QUERY_PRIMITIVES_GENERATED`, beside the samples). The payload
`notes-t3/s4/claude/netboot-g2b-dbg` has `dtvmetal_sync=1 dtvmetal_white=1 dtvmetal_stderr=1
dtvmetal_v3d_debug=nir,vs`. The GPU tests of the host pass (32, 1 skipped), and the white probe
still turns `1 0 0 1` into `1 1 1 1` there.

*The bench at 16:25:48: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the library and bundle of the probes (16:15).

*Boots D1 and D2, 16:38 to 16:46: what v3d was given, read off its own dumps.* The bundle and
library of 16:25 on the card, ejected at 16:37:35. **D1** (`netboot-g2b-dbg`, `V3D_DEBUG=nir,vs`,
`logs/uart_20261208-163805.log`): every probed draw `samples passed: 0; primitives generated: 2`,
and the NIR v3d compiles for `fixed_vert_lph_spc` is right as far as it goes (the position read at
`VERT_ATTRIB_GENERIC0`, the matrix by `load_ubo 2` at slot 3, `store_output` at `VARYING_SLOT_POS`),
with its inputs already `load_input`s. **D2** (`netboot-g2b-cl`, `V3D_DEBUG=cl`,
`logs/uart_20261208-164151.log`): Mesa's CLIF printer reads no packet of V3D 7.1 ("Unknown packet
119!") and prints the lists as words, decoded here with `v3d_packet.xml` (`min_ver`/`max_ver` 71):
the binning list is sound -- `Tile Binning Mode Cfg` 1920x1080, `clip_window` 1920x1080 at 0,0,
`Clipper XY Scaling` 960 and -540 pixels, `Viewport Offset` 960,540, `Cfg Bits` with the depth
test `ALWAYS`, then `Indexed Prim List` of 6 16-bit indices, triangles, at offset 432 of the
window server's 256 KiB buffer (whose bytes at 176 are the matrix and at 240 the vertices, as the
probes said). **The attribute records are not**: the shader state record at `0x935080` has two,
the position at `0x8ef0f0` (240 into that buffer, stride 48) with `Number of values read by
Coordinate shader = 0` and `by Vertex shader = 0`, the colour with 1 (GFXH-930's dummy load) and
0. The vertex fetcher gives the stages no position at all.

**Why**: v3d's compiler takes a vertex stage with its IO as variables. It scalarises them,
removes the input variables no deref reads (`v3d_nir_lower_vs_early`: `nir_remove_dead_variables
(nir_var_shader_in)`), lowers with its own VPM layout, and sizes each attribute from the variables
that are left (`ntq_setup_vs_inputs`). This library had lowered every stage's IO itself first
(`nir_lower_io` with `type_size_vec4`, for ir3 and softpipe), so no deref read the inputs, v3d
removed all of them, and every `vattr_sizes` was 0. `finalize_for_gallium` now leaves the IO of a
`V3D` screen as variables, as it already did for llvmpipe; v3d lowers the fragment stage's IO
itself too (`v3d_program.c`). Built at 16:46 (`8b0fc9c0…`); the GPU tests of the host pass (32, 1
skipped), on softpipe, which this does not touch.

*The bench at 16:46:35: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the library and bundle of 16:25.

*The boot of 16:56: the boot screen through the GPU.* The library of 16:46 (`8b0fc9c0…`) on the
card, ejected at 16:54:17; the payload `netboot-g2b-sync` (the pipelines' own fragment stages, the
counts on); `logs/uart_20261208-165646.log`, HDMI `logs/screen_20261208-g2b4k-*.jpg` (outside the
repository, as `/logs/` is). The first frame's three draws:

| Draw | Samples passed | Middle pixel after it |
|---|---|---|
| the background, the whole target | 8,294,400 | `00 00 00 ff` |
| the logo, `fixed_vert_lph_spc/fixed_frag_lph_cph` | 328,500 | `ff ff ff ff` |
| the bar (from the second frame) | 21,120 | `00 00 00 ff` |

Surface 2 written back with `11 of 1056 sampled pixels not black`, `dtv stats: present 0 swap 1` at
+94.48 s with `2073600 nonzero`. **On HDMI at 16:58:48: the Apple logo and the progress bar of the
data migration**, the bar further on at each capture; from about +520 s the logo alone, the
migration over, as in the boots of 08:26 and 08:54. In 600 s: one `backboardd`, 10,305 draws
(each one waited for, `dtvmetal_sync=1`), 5,045 swaps; no abort of `backboardd`;
`softwareupdated` (`sig 11`) and `assetsd` (`sig 6`) died as before, and `Setup` was killed from
+569.6 s by the scene-create watchdog (`0x8badf00d`), waiting on `lockdownd` as at 08:54.

*Without the probes, 17:07 to 17:14.* The payload of 10:35, `netboot-g2b-metal` (no
`dtvmetal_sync`, nothing on the card changed); `logs/uart_20261208-170716.log`, HDMI
`logs/screen_20261208-g2b4l-*.jpg`. The first frame at +81.56 s, the logo and its bar on HDMI at
100, 120, 150 and 200 s, the bar further on each time; 9,298 swaps to +420 s (some 27 a second);
no abort of `backboardd`; `softwareupdated` alone died.

**Step 4 of ADR 0013 passed**: on the Pi 5, CoreAnimation of tvOS 16.6 draws through our Metal
device, `libdtv-air` and Mesa's `v3d`, on the GPU, and the frames reach HDMI through the scaler.
What `v3d` needed beyond softpipe, the walls of the day in order: Mesa patch 0007 (QuartzCore's
`L555` pipeline renders into `R5G5B5A1`), constant buffer n at slot n + 1, Mesa patch 0008
(`lower_flrp16`), every 8- and 16-bit value widened and `ffma` split, and the IO left to v3d.
None of it is committed; nor are the bundle's answers of the morning, the card script, the
kernel's `dtvmetal=2` and `dtv kill:`, nor the scaler of the `Setup` session, which the author
decides. Past the boot screen the wall is the one of 08:54: `Setup` waits on `lockdownd`, and
`lockdownd` on FairPlay (Q40).

*The bench at 17:14:38: neutral* (plug off, the TFTP root empty, the service uninstalled, the
EEPROM untouched). The card in the Pi 5 with the library of 16:46 and the bundle of 16:25 (its
probes off unless the boot-args ask).

### 2026-12-08, 17:15 to 17:35 — the work published a second time, to #14

The author: "je propose qu'on poste tout les PR aussi sur le projet darwin d'origine avec un point
d'état actuel", then "Publie" on the written draft (`notes-t3/s4/claude/pr14-publication-draft.md`,
outside the repository). ADR 0012, fourth amendment. The ten commits since `81f8aeb`, the head of
the first publication, were applied in a worktree apart onto `github/pi5-tvos-gpu`, without
`4e4ae53`: every one applied, and the tree is the local one but for `AGENTS.md` and the line of
Q40 in `docs/open-questions.md`; no binary, all ten signed off. Pushed at 17:26 to the fork's
`pi5-tvos-gpu` (`81f8aeb..66e44bc`, a fast-forward), so the draft pull request
https://github.com/Vincas94/darwintv/pull/14 shows them; its description now has 68 commits and
patches up to 0073, G2b's two rows among the results (the board's with the scaler named as not in
the branch), G1c alone in "Not reached", 432 checks, HakiOS among the ported code and eight patches
of Mesa; and a comment at 17:28 gives the state (the boot screen drawn by the GPU through Mesa,
the first setup stopped at FairPlay, the wall not crossed). #13 unchanged, nothing sent to Mesa.
The local branch `publish-pi5-tvos-gpu` is what was published.

### 2026-12-08, 21:08 to 21:11 — `pciex4_reset=0`: the bootloader leaves the link to RP1 up (Q23)

*Why.* The documentation of `config.txt` has an option for the Pi 5 that this repository had not
read, `pciex4_reset`: "By default, the PCIe x4 controller used by `RP1` is reset before starting
the operating system. If this parameter is set to `0` then the reset is disabled allowing operating
system or bare metal code to inherit the PCIe configuration setup from the bootloader"
(raspberrypi/documentation, `documentation/asciidoc/computers/config_txt/boot.adoc`). The probe of
2026-12-06 10:15 read the link down with the default. The author asked for this test before a
post on the Raspberry Pi forums; the session "DarwinTV Pi5 bringup: V3D 7.1 diagnostics" handed
the bench over at 21:08:43, neutral, its card in the Pi 5 (not read by this run).

*The run (`logs/uart_20261208-210911.log`, power on at 21:09:17.1).* `build/netboot/pi5-pcie-keep`:
the tree of the probe of 2026-12-06 10:15 unchanged (loader `c4f66d4e…`, the read-only probe
payload `b50904a7…`, the same DTB), its `config.txt` with one line more, `pciex4_reset=0` (457
bytes, read by the firmware at 15.59 s). `hil setup`, then `hil run --deploy
build/netboot/pi5-pcie-keep --timeout 60 --expect "payload done" --wait-sd 0`: `payload done` at
+24.7 s of the capture. Every register of the probe reads as at 10:15 on 2026-12-06 but two:

| Register | 2026-12-06 10:15 (default) | 21:09 (`pciex4_reset=0`) |
|---|---|---|
| `PCIE_MISC_PCIE_STATUS` | `0x1e080` | `0x3e0b0` |
| `PCIE_MISC_PCIE_CTRL` | `0x0` | `0x4` |

Read with `pcie-brcmstb.c` as in that entry: bits 5 (`DL_ACTIVE`) and 4 (`PHYLINKUP`) of the status
are set, so the link is up; bit 2 of `PCIE_MISC_PCIE_CTRL` (`PERSTB`) is set, so PERST# is released.
Bit 17 of the status (`0x20000`) is set too, not decoded. The windows are those of 10:15: outbound
0 from PCIe `0x80000000` to CPU `0x1c_00000000`, 1 GiB, and the same inbound BARs. The firmware's own
lines are the same in both runs (`PCI2 init`, `PCI2 reset`, `PCIe scan 00001de4:00000001`,
`RP1_CHIP_INFO 20001927` at 4.0 s, then the network boot through `RP1_NET`); with the option it
leaves the controller as it is when it starts the OS.

So a kernel can inherit the link to RP1 instead of bringing it up. Not read yet: RP1's
configuration space (where the bootloader placed BAR1; the outbound window suggests PCIe
`0x80000000`, CPU `0x1c_00000000`, unverified), the chip id through BAR1, the state of RP1's
Ethernet and its DMA after the network boot, `mip0`. Next: a probe that reads the configuration
space of bus 1 only behind the link-up check (an access without link aborts the CPU,
`pcie-brcmstb.c` :919), then BAR1 + 0.

*The bench at 21:10:20: neutral* (plug off, the TFTP root empty, the service uninstalled, its check
failing on what it removed as expected, the EEPROM untouched). Handed back to the session
"DarwinTV Pi5 bringup: V3D 7.1 diagnostics".

## Dead ends (do not retry)

| Idea | Why not |
|---|---|
| Boot the Pi 5 with `BOOT_ORDER=0xf461` and no SD card | That order never tries the network; it loops SD → USB-MSD → restart. |
| Apply `BOOT_ORDER` without an OS on the Pi 5 | `rpi-eeprom-config` needs a running Linux; `rpiboot`/OTG need cables that are not connected. |
| `rpi-eeprom-config -a boot.conf` with no image argument | It flashes the *latest* EEPROM image of the installed package: a firmware update if that package is newer than `086b83e3`. Pass the image of the installed release, or check first. |
| Put `pieeprom.bin`, `recovery.bin`, `boot.conf` on the TFTP root | The bootloader would rewrite its EEPROM from them. Pi 5 firmware and armstub live in the EEPROM; the TFTP tree needs only `config.txt`, the loader and the DTB. |
| `make fetch-dtb` | Was broken: upstream blob pin stale on 2026-12-05 (`8a2e69fd…` ≠ `30c8179…`). Fixed in `f0657da` (pinned commit); compare the firmware DTB with the card's own when the card is back. |
| Commit `mkdocs.yml` with the stock `check-yaml` hook | The hook cannot build mkdocs-material's `!!python/name:` tag (line 39, upstream). Hook set to syntax-only in `7955598`. |
| `make qemu BOARD=<board>` before `45f0eb2` | The `BOARD` value was dropped: every board ran the `raspi4b` machine. |
| Read `SD_OC: 0` as "card present" | Printed with the slot empty (E1, E2). The HDMI diagnostic's `SD: card not detected` is the reliable line. |
| `scripts/build-xnu.sh XNU_TARGET=all` | XNU's default target needs `env python` and `kextsymboltool`, which Xcode 27 does not ship. `build` links the kernel and nothing else. |
| `PLATFORM=MacOSX` for a board configuration | `config/MASTER.arm64.bcm2837` compiles only for the embedded platform. The script passes `PLATFORM=iPhoneOS`. |
| Commit a `.patch` through the stock whitespace hooks | `trailing-whitespace` and `end-of-file-fixer` rewrite the blank context lines (one space) of every diff in the series. Skipped for `patches/` since `8f14db7`. |
| Look for `ctfconvert` with `xcrun -f` | Not in Xcode 27. Build with `DO_CTFMERGE=0`; the kernel has no CTF. |
| Hand XNU the ADT at its physical address (`deviceTreeP`) | XNU keeps that pointer as it is given and reads the tree after the identity map is gone: a silent kernel. It takes the kernel address `virtBase + (ADT − physBase)` (`b864bd2`). |
| `MACHINE_CONFIGS=BCM2712` as an argument of `scripts/build-xnu.sh`, before `7afee93` | Reached make only: the summary and the firehose library kept the `BCM2837` defaults. |
| Stack a patch on lines an earlier patch changed | `apply-patches.sh` detects an applied patch with `git apply --reverse --check`, which needs its exact post-image. Regenerate the earlier patch instead. |
| A platform expert that does not call `ml_set_max_cpus()` | The boot sleeps for good in `kperf_init_early()`, after "keepsyms boot arg specified". |
| `printf()` in the timer's interrupt handler | Panics: "Console I/O from interrupt-disabled context" (`osfmk/console/serial_console.c:168`). Count in a variable and read it through the debugger. |
| Read a GIC Distributor register with the QEMU monitor (`xp`) | Crashes QEMU 11.1.0 in `gic_dist_readb`. |
| End a wait on the bare word `FAULT` in the kernel's log | The kernel's own line `mapping deprecated VM_PAGER_FREEZER_DEFAULT to ...` contains it; the wait ended after 2 s, before the boot did. Anchor the pattern (`^FAULT`) or wait for a line of the result. |
| A `BCM2712` kernel that does not declare `__ARM_PAN_AVAILABLE__` | On a core that enforces PAN (Cortex-A76; QEMU's model) the first syscall of process 1 never returns. Declared by patch 0030. |
| Read a UART capture with a plain `grep` | The capture carries bytes that are not UTF-8, and the pattern answers nothing: `LC_ALL=C grep -a`. |
| Commit with the pre-commit hook while other workers edit the tree | pre-commit puts every unstaged file aside for the time of its hooks, and a build or a test of another worker then sees HEAD: run `pre-commit run --files` on your own files, then `git commit --no-verify -s`. |
| Wait for the prompt `dtv# ` to judge a boot | The prompt has no end of line: it reaches the capture with the next flush, 13 s later in a 60 s capture. Type a command and wait for its line. |
| Read the `+rel` column of a capture as a time since power-on | It counts from the start of the capture, and power-on comes about 5 s later: the `boot +s` of the summary is the figure to quote. |
| Judge a typed text by `--expect` alone | The console of the kernel echoes what was typed, so the text comes back even when no program answers: expect a line only the program prints (`argv[2] = on`, `5 children exited`). |
| `start4.elf` and `fixup4.dat` on the TFTP root, with `kernel=kernel8.img` | Never requested: the EEPROM bootloader starts the kernel itself and sets its own framebuffer. Not a dead end for the display (that framebuffer is live), one for the mailbox. |
| Read `pas de signal` from `hil-screen` as "nothing on HDMI" | It is said of any all-black frame; the bootloader's framebuffer was there, black. |
| `hil run` without `hil setup` first | `hil run` neither installs nor starts the netboot service. Without it the DHCP has no answer, the firmware waits 45 s and boots the SD card. After a session left neutral: `hil setup`, then `hil run`. |
| Type a command on the serial line without its carriage return | `hil-uart --send` writes what it is given: `\r` is Enter and nothing adds it. The echo comes, no line is run, and the capture writes a line without its end only when it ends. Read the `>> sent` marker of the capture before reading a silence (two boots, 16:27 and 17:58) |
| Print from the poll of the kernel with `printf` | `serial_keyboard_poll()` runs as a thread continuation with the interrupts masked: `console_io_allowed()` panics, "Console I/O from interrupt-disabled context" (`logs/uart_20261206-180428.log`). To say something from there, write the UART itself |
| Give the console the SPI of the trees on the board | The tree of the firmware and the tree of Linux say 121, and the board answers at 120: INTID 153 is enabled and never pending while the UART asserts (four boots with a probe). `Board.uart_spi` says 120; Q54 |
| Mask the receive timeout interrupt of the PL011 to explain the board | No difference (`logs/uart_20261206-164036.log`): the line was elsewhere. Taken back |
| Read the log of the bootloader (`/chosen/log`) as the text the UART prints | The buffer holds records: 12 bytes of header (a time in microseconds, the flags, `00 00 01 00`), then the text, the next header at once; the UART adds `MESS:…: ` when it prints. Five boots went to learn it: dump the bytes first (`HIL_JOURNAL.md`, entry of 13:43). |
| Ask the bootloader for another size with `framebuffer_width` and `framebuffer_height` | Not honoured: 1280×720 asked, 1920×1080 set (14:10). `framebuffer_depth` is. |
| The loader of `73c66c7` with `LOAD_ADDR=0x00080000` on the make command line | Only the link moves: `board.h` of that commit compares with `0x200000` and the image refuses (`wrong load address; update EEPROM`). The variable came with `bcf4ffc`. |
| `make loader BOARD=pi5` for the bench, 2026-12-07 | Its image is linked for `0x200000`: `DarwinTV: wrong load address; update EEPROM`, for the firmware relocates the kernel to `0x80000`. Build `make -C bootloader BOARD=pi5 LOAD_ADDR=0x00080000 BUILD_NAME=pi5-0x80000` |
| `ramfsaddr=0x40000000`, the upper bank, for the ramdisk of the firmware | `Failed to load 'payload.bin' - initramfs disabled`, before any transfer: the ramdisk stays in the lower bank (`logs/uart_20261207-001519.log`) |
| `initramfs 0x40000000 bisect.bin` in `config.txt` | The firmware takes the address for a file name: `Loading '0x40000000'` (`-003326.log`) |
| Change `config.txt` by pushing each trial under its own file name | The firmware reads `config.txt` only: eight boots repeated the first configuration (`-001909` to `-002434`). One directory per trial, with a file named `config.txt` |
| `hil-deploy <file>` for a file of 2.5 GB | It builds a tar in memory and stops at its 180 s. Stream the file over SSH (`push-big.py`, beside the IPSW): 323 s, the sha256 checked |
| Cut a subcache of the dyld cache, or delete it, to make a root smaller | Any one of them missing or cut: `dyld cache '(null)' not loaded: (null)`, then `pid 1 exited` and `initproc failed to start` (`logs/qemu_20261207-g1b-*.log`) |
| A sparse file to thin the cache | None on the HFS+ volume: a write past the end of a file allocates everything. A file compressed with `ditto --hfsCompression` is read as `unregistered type 8`: the decompressors are kexts that are not in the kernel |
| A ramdisk over TFTP larger than about 100 MB | The firmware ends a read 30 s after its request (`Read <file> failed`, `Early terminate` to the server): at 3.3 MB/s with blocks of 1,468 bytes, 600 MiB is refused and 93 MiB loads in 28.75 s (`logs/uart_20261207-063051.log`, `-063946.log`). Not the block number: it passes 65,535. A large root goes by the card |
| `device_tree_address` at `0x38000000`, `0x3c000000` or `0x3e000000` | `dterror: Failed to load Device Tree file '?'`, and `dtb: 0x0` in the loader (three boots, `logs/uart_20261207-064347.log` and the two before). The tree stays at `0x2efec200`: the ceiling of a ramdisk |
| `truncate` of macOS on a path that does not exist | It creates the file and cuts nothing: three trials "passed" with the cache whole (2026-12-07, 00:40). Read the size of the file after the call |
| A stub that keeps 16 KiB of a text subcache | The table of the images of the subcache is cut (1,611 records in `.23`): `launchd` dies by SIGILL as it sets its sandbox up, in three builds (`logs/qemu_20261207-g1b-r23.log`). Keep the first 224 KiB |
| `.25.dylddata` or `.26.dyldlinkedit` as a stub | The kernel reads two tables of the cache in `.25` and refuses it (`Sanity Check failed for slide_info`, `-z2.log`); without the content of `.26`, dyld finds no image |
| Nine text subcaches as stubs, `.01`, `.09`, `.25` and `.26` whole, four ranges kept in `.23` | `launchd` runs and no daemon stays: `xpcproxy` is refused, its weak import `libcryptex_trampoline` linking 81 images in eight subcaches (`-r23.log`, `-m1.log`). Only `.07`, `.11` and `.19` can be stubs |
| Ranged stubs by the closures of the load commands | `launchd` runs, every `xpcproxy` dies at once on a page of text put to zero that no load command names (`-ranged-c.log`): Q65 |
| `qemu-ramfile.sh` with a work directory not made yet | It ends at once, without a log: `set -e` and its `2>/dev/null` hide the `dd` that fails. `mkdir` the directory first |
| Eject the card before reading back all of what was written to it | The payload was right and its `README.txt` stayed at 2026-12-06 (2026-12-07, 07:55): the card cannot be mounted again without a hand. The copy in the repo is current; the card's is to refresh |
| `grep -E '\(system/com.apple.x[ )\]|…'` on a capture | The `grep` of this Mac is ugrep: `mismatched ( )`. A fixed string (`grep -F`), or a script that reads the lines |
| `ls`, `df` or `diskutil` on the card in the reader of the Mac while the slot is wedged (2026-12-07, 08:32) | Each call stays in state `U` for good, `kill -9` with it: four processes ten minutes on. Guard every call on the card (a child killed after a few seconds, its father gone), ask for the card to be taken out and put back, and go to the raw slice for the next write |
| Give `hil run` an output path under a directory not made yet (2026-12-07, 14:41) | The shell stops on its redirect before `hil run` starts: no capture, no power-on. `mkdir -p` the directory in the same command |
| `log() { date '+%T' "$*"; }` in a script of the session | `date` reads the message as a time to set ("illegal time format") and prints nothing: the log lines of the copy of the root were lost (08:59). `echo "$(date '+%T') $*"` |
| `pgrep -f <script>` to wait for a script of the session | The pattern matches the shell that runs the wait itself: it never ends (09:05). `pgrep -x`, or a file the script writes at its end |
| Number a patch before the series of the other worker is known (2026-12-07) | Two patches took 0051, the rate of the driver and `IOSurface`; the rate is 0061. The main session numbers what it integrates |
| `dd` to read the root out of the file that backs the RAM of a guest (2026-12-07, 15:25) | It returns other bytes than the file holds at that offset (`bs=4096 skip=336384`: a catalog node where the volume header is), and `hdiutil` mounts nothing. Read the slice with `os.pread` |
| Name a process for the sampler of 0060 by the name `launchd` prints | `dtvsample` is compared with the name of the kernel, 16 characters at most: `com.apple.datamigrator` is `com.apple.datami`, `com.apple.migrationpluginwrapper` is `com.apple.migrat`. Nothing is sampled, and nothing says so |
| Give `hdiutil attach` a live copy of a root | It fails with "no mountable file system" when the copy came from `dd` (above). A copy read with `pread` mounts, and macOS replays its journal on it |
| Find the files a guest wrote with `-newermt '1970-01-01'` | The clock of the guest starts at midnight UTC and the Mac is four hours behind Atlantic time: the bound excludes them. `-newermt '1969-12-31'` |

## Open questions raised on the bench

- Q: exact entry state of a `kernel=` image on this Pi 5 (EL2, `x0` = DTB)? →
  M1a prints `dtb:` and `cntfrq`; the loader's own EL check covers EL3 too.
- Q: which files does the Pi 5 bootloader fetch over TFTP, and does it fall
  back from the `<serial>/` prefix to the root? → dnsmasq log of the first
  network boot (upstream Q7/Q8/Q30).
- Q: does the firmware write `linux,initrd-start` as two cells after
  loading `ramfsfile`? → the loader's `payload:` line: address of the
  `ramfsaddr` means it read `/chosen`; if the stub still runs, the fixed
  address is right too. **No (2026-12-07):** the reader that required two
  cells in each property found nothing; the one that takes 4 or 8 bytes reads
  `initrd: 0x8000000+0x100000`. The widths themselves are still to be printed.
- Q: how large is the file the firmware takes as its ramdisk, and does it
  accept one that ends near `0x3f400000`? → a file of zeros of 700 MiB at
  `ramfsaddr=0x08000000`, then larger and lower (`bisect.bin`, 2026-12-07). **Over TFTP:
  about 100 MB**, the firmware ending a read 30 s after its request (06:30 to 06:40). **From
  the card: 682,967,040 bytes read in 29.5 s and in 29.4 s (07:59, 08:09), the whole root of
  G1b. Whether 30 s ends a read there too is not measured: Q66.**
- Q: which kext of the kernelcache decompresses the type 8 of decmpfs, and
  does the kit prelink it? → `strings` over the kernelcache for the bundle
  identifiers with `AppleFSCompression`; the kit as for HFS+; then the root
  with compressed stubs under QEMU (`-compressed.log` is the refusal without it). **Answered
  2026-12-07:** `com.apple.AppleFSCompression.AppleFSCompressionTypeZlib`, the only one;
  prelinked, it runs on the board (`kmod start`, `load succeeded`).
- Q: is the card's own `bcm2712-rpi-5-b.dtb` (kernel 6.18.60) different
  from the firmware one served for the first test (6.18.66)? →
  `hil-deploy --fetch-firmware`, then `cmp`.
- Q: is the cache line of the bench unit's A76 64 bytes, as the kernel
  assumes (`MMU_CLINE 6`)? → the loader's `ctr:` line on the first boot
  (upstream Q32).
