# XNU patch plan

The repository does not fork XNU. `scripts/fetch-xnu.sh` checks out `xnu-8796.141.3`, and
`scripts/apply-patches.sh` applies `patches/*.patch` in order. Each patch is one logical change.

## Applied series: build (0001–0013)

What it takes to compile and link the published `xnu-8796.141.3` with Xcode 27.2 and no KDK, in
Apple's in-tree `BCM2837` configuration. None of it is Pi 5 work. `scripts/build-xnu.sh` applies
the series and builds; the result is `RELEASE_ARM64_BCM2837`, 9.6 MB, no undefined symbol
(`docs/building-xnu.md`).

| # | Patch | What it does |
|---|---|---|
| 0001 | drop a clang flag Xcode 27 no longer has | `-enable-trivial-auto-var-init-zero-…` out of the kernel's C flags |
| 0002 | disable the warnings clang 21 adds to | `-Wno-*` for the diagnostics this compiler raises on the published code |
| 0003 | ignore `-Wformat` where a printf format reaches `os_log` | `-Wno-format` on those translation units |
| 0004 | declare uio stack buffers with `UIO_STACKBUF` | 12 files of `bsd/` and `security/mac_vfs_subr.c`: the macro the current headers expect |
| 0005 | give the two `reserved10` placeholders separate names | `struct pmap` of `arm64`: the second field shadowed the first |
| 0006 | add the `kernelContent` field of `IORPC` | at the end of the struct, in both copies of the header: the `iig` of DriverKit 440 writes it in the 17 kernel halves it generates. `IOUserServer.cpp` does not (see below) |
| 0007 | ignore `-Wnontrivial-memcall` for `OSDictionary` | `libkern/conf/Makefile.template`: clang 21 checks a `bcopy` as it does `memmove` |
| 0008 | select the arm64 sources the published tree has | `config/MASTER.arm64.bcm2837`: `nos_arm_asm` and `nos_arm_pmap`, not the `ARM_EXTRAS_BASE` objects |
| 0009 | build without Apple's SART, UAT and AMCC | stand-in headers, the AMCC lines removed |
| 0010 | stand in for the unpublished per-SoC tunables | an empty `APPLY_TUNABLES` |
| 0011 | a performance controller with no counters | `kpc.c` built without the counter accessors |
| 0012 | what a SoC does for the kernel, for a core that has none | `osfmk/arm64/kernelsupport.c`: `ml_enable_monitor` is a no-op, the PoC cleanup is a no-op, `pmap_cs_configuration` is 0, no I/O filter write |
| 0013 | export only what the published kernel defines | 35 symbols out of `config/Private.arm64.exports`: nothing in the tree defines them |

Two of these change behaviour and are written down so that they are not forgotten:

- **0006.** `IORPC.kernelContent` is added for `iig`, but `IOUserServer.cpp` still does not set it,
  so a DriverKit call would read a null pointer. No DriverKit driver is in the plan for the Pi 5;
  do not add one without finishing the DriverKit 440 backport.
- **0013.** A kext that needs one of the 35 removed symbols will not link against this kernel.
  The list is in the patch.

## Applied series: board (0014–0034)

The BCM2712 port as it stands, in four steps. The first (0014–0018) goes from a kernel that builds
to one that prints its banner; the second (0019–0021) goes from the banner to `bsd_init`, with
the timer's interrupt delivered by the GIC; the third (0022–0030) goes from there to a first
userland process, started from a RAM disk; the fourth (0031–0034) completes IOKit matching and
gives the RAM disk a file system with many files. Each patch from 0016 on answered a panic, a hang
or a wait, measured under QEMU.

| # | Patch | What it does |
|---|---|---|
| 0014 | a polled PL011 console that takes its address from the device tree | `pexpert/arm/pe_serial.c` and a new `pexpert/pexpert/arm/pl011.h`, compiled when a board defines `PL011_UART`: the console is the first node whose `compatible` is `arm,pl011`, its `reg` an offset into the SoC; 8N1 with the FIFOs, the baud divisor inherited from the firmware; polled, no interrupt |
| 0015 | the BCM2712 machine configuration | `makedefs/MakeInc.def` (`-mcpu=cortex-a76`), `osfmk/arm64/proc_reg.h` (64-byte cache lines), a new `pexpert/pexpert/arm64/BCM2712.h` (`__ARM_16K_PG__`, `PL011_UART`, `NO_MONITOR`), `board_config.h` (`MAX_CPUS 4`), and a new `config/MASTER.arm64.bcm2712`: the options of `MASTER.arm64.bcm2837` without `no_printf_str` |
| 0016 | keep the zones of a size class within the array | `osfmk/kern/kalloc.c`: a size class gets at most 31 zones; the published code asserts it and writes past the array otherwise |
| 0017 | corecrypto random without a crypto module | `libkern/crypto/corecrypto_rand.c`: the four random entry points fall back to `read_frandom()` when no table is registered |
| 0018 | skip the trust cache runtime and the RTC wait | the two `BCM2837` guards of `osfmk/kern/startup.c` and `iokit/Kernel/IOStartIOKit.cpp` take `BCM2712` too |
| 0019 | a platform expert in the kernel | `iokit/Kernel/arm/BCM2712PlatformExpert.cpp`, an `IODTPlatformExpert`, with its entry in `iokit/KernelConfigTables.cpp`: matched by the root `compatible`, `brcm,bcm2712` and `linux,dummy-virt`. Its `start()` announces the CPU count with `ml_set_max_cpus()` |
| 0020 | the early DRBG stays the generator | `osfmk/prng/prng_random.c`: `read_random()` and `write_random()` use it when no PRNG was installed, with interrupts masked around it |
| 0021 | GICv2 brings the timer's interrupt to `rtclock_intr()` | `pexpert/arm/pe_gicv2.c`, called from `pe_arm_init_interrupts()`: the controller and the interrupt come from the device tree; one handler for every IRQ of the boot CPU |
| 0022 | the kernel half of libpthread in the kernel image | `bsd/pthread/pthread_static.c` calls `pthread_start()` at start-up for the boards without kexts; `scripts/xnu/deps.sh` builds it from Apple's published libpthread, at `libpthread-514.100.2` |
| 0023 | no TCP Fast Open without the crypto module | `bsd/netinet/tcp_subr.c`: without the module there is no key, so Fast Open stays off |
| 0024 | mockfs builds for the boards without kexts | `config/MASTER` (`MOCKFS` under `nos_arm_pmap`) and three build fixes |
| 0025 | a RAM-disk root when no platform expert has matched | `iokit/bsddev/IOKitBSDInit.cpp`: `IOSecureBSDRoot()` no longer dereferences a NULL platform expert; the memory device `rd=` names is mounted, logged as not authenticated until 0032; any other root is a panic |
| 0026 | SHA-256 from the kernel's own corecrypto | `libkern/crypto/corecrypto_sha2.c`: the three `SHA256_*` functions use `ccsha256_di()` when no table is registered |
| 0027 | no memory-backed shortcut on a 64-bit kernel | `bsd/miscfs/mockfs/mockfs_vfsops.c`: the shortcut was written for a 32-bit kernel with 4 KiB pages |
| 0028 | a static executable under `allow_static_exec` | `bsd/kern/mach_loader.c`: a RELEASE kernel refuses static executables; that boot-arg lets one through |
| 0029 | an AMFI interface for the boards without its kext | `bsd/kern/amfi_static.c`: no entitlement, ever; a program that carries any is refused at exec |
| 0030 | the core of BCM2712 enforces PAN | `pexpert/pexpert/arm64/board_config.h` declares `__ARM_PAN_AVAILABLE__`, so `copyio()` clears PAN around its copies |
| 0031 | the keys a resource root has matched, without the kexts | `iokit/Kernel/IOService.cpp`: `doServiceMatch()` takes the property keys of IOResources when no personality matches, so a wait on `IOResourceMatched` is answered |
| 0032 | the expert of BCM2712 registers itself | `iokit/Kernel/IOPlatformExpert.cpp`: on BCM2712, `start()` calls `registerService()` |
| 0033 | the kernel's own MD5 without the crypto module | `libkern/crypto/md5.c` (new), `corecrypto_md5.c`, `crypto_internal.h`: `MD5Init`, `MD5Update` and `MD5Final` work when no table is registered |
| 0034 | the MS-DOS file system in the kernel image | Apple's msdosfs.kext sources (`msdosfs-529.80.4`) in `bsd/msdosfs/`, wrappers in `bsd/miscfs/msdosfs/`, tried before mockfs at root |

What these change, beyond making the kernel boot:

- **0015.** The RELEASE kernel keeps the strings of `printf()` (about 45 KB). A stock RELEASE
  kernel prints nothing of its own; `kprintf()` stays silent either way.
- **0015.** The cache line size, the CPU count and the cluster count are hard-coded for the SoC
  (`MMU_CLINE 6`, `MAX_CPUS 4`, `MAX_CPU_CLUSTERS 1`); only the addresses come from the device
  tree.
- **0016.** The types of a size class beyond its 31 zones get no zone of their own: one hardening
  of kalloc types is weaker on this kernel than its policy asks.
- **0017, 0020.** The kernel's random numbers come from the corecrypto HMAC DRBG behind
  `early_random()`, never from the crypto module's generator, and `cc_rand_generate()` answers
  "no crypto". Its seed is what the loader puts in `/chosen/random-seed`, and the loader
  builds those bytes from the counter and an xorshift. Until 0035 that DRBG was the generator
  for the whole life of the kernel, with interrupt masking as its only lock, which holds for one
  CPU, and nothing fed it the entropy the kernel collects except callers of `write_random()`.
  0036 gives the kernel a PRNG of its own (the note under 0036, below).
- **0018.** No trust cache, so nothing is trusted by signature; no wait for an RTC, so the
  calendar starts without one.
- **0019.** One class for two machines, the Pi 5 and QEMU `virt`: nothing it does differs, the
  addresses being in the tree. It announces as many CPUs as the tree has, so it is right only
  with `cpus=1`.
- **0021.** Only the boot CPU's interface is brought up and only the timer is enabled; every
  interrupt a firmware left enabled is disabled, and its pending and active state cleared. The
  timer is taken as an IRQ, not a FIQ (note of 2026-12-05 under ADR 0009). An interrupt the
  handler does not expect is acknowledged and counted, not disabled.

- **0022.** The pthread function table is linked into the kernel image, from a libpthread chosen
  by date and by what compiles against this tree (`libpthread-514.100.2`); whether it is the
  pthread of iOS 16.6 is not established.
- **0023.** `net.inet.tcp.fastopen` stays a plain integer: set by root on a kernel without the
  crypto module, the next Fast Open cookie panics.
- **0025.** The RAM disk of `rd=md0` is never authenticated: it is what the loader copied, checked
  by a CRC32.
- **0026.** SHA-384 and SHA-512 still need the crypto module.
- **0028.** Under `allow_static_exec` the kernel runs any well-formed arm64 static executable.
- **0029.** The largest relaxation of the series. A program without entitlements runs whatever
  signed it: no MAC policy is registered for the signature, so no trust is looked up. Before the
  patch the kernel crashed at the same place; nothing validated signatures then either. A program
  with any entitlement is refused; the trust-cache and CoreEntitlements entry points stay NULL, so
  a path that needs one panics.
- **0030.** PAN stays enforced; the kernel reaches a process's memory only from `copyio()`. The
  Cortex-A76 has it, and QEMU's model enforces it; the Pi 5's own `ID_AA64MMFR1_EL1.PAN` has not
  been read.
- **0031.** Not guarded by a board: the code is in every kernel built from the tree, and runs
  when the catalogue has no personality for a resource root, which is every pass of it in a
  kernel that boots without the kexts.
- **0032.** Since it the root is mounted unauthenticated without the line that said so at the
  mount: the expert says it once, when it registers. Nothing checks the root device.
- **0033.** MD5 is not a signature here: the digest gives an MS-DOS volume its UUID
  (`msdosfs_generate_volume_uuid()`) and feeds the transforms of `ah_core.c`. SHA-1, SHA-384 and
  SHA-512 still need the crypto module.
- **0034.** A FAT volume keeps no permissions, so every file of it has mode 0755 and owner 99:99
  (`msdosfs_getattr()`): any file is executable, by anyone. The root is read-only, as every root
  is (`vfs_rootmountalloc_internal()`), and nothing of the volume is verified. The image needs a
  `/dev` directory, where devfs mounts: without it nothing opens `/dev/console`.

Left alone on purpose: the `start.s` block that routes the Pi 3's timer. It is Pi 3 hardware
init, and the BCM2712 takes its timer as a GIC interrupt.

Not left alone on the bench either: the same file enables FP/SIMD with one write to `CPACR_EL1`
and no context synchronization event after it (`osfmk/arm64/start.s:763`), and on the Pi 5 the
kernel of `patches/0001`–`0030` printed nothing in nine boots. The loader enables FP/SIMD before
the jump since `bcf4ffc`. Since 0035 the kernel makes the event itself; QEMU boots with it or
without it. The bench validated it on 2026-12-06: with a loader built from `73c66c7`, which
makes no write to `CPACR_EL1`, the kernel of 0035 printed its banner and ran process 1
(`logs/uart_20261206-104044.log`; `docs/facts.md`, "FP/SIMD at the kernel's entry").

Result under QEMU (`docs/building-xnu.md`), QEMU 11.1.0, the `virt` machine with `-cpu cortex-a76`:

```text
BCM2712: the platform expert is registered; nothing answers SecureRootName, so no root device is authenticated
BSD root: md0, major 1, minor 0
load_init_program: attempting to load /sbin/launchd
launchd: 0 of 4 programs failed; adopting what is left
dtv-sh: the programs of the image, one to a line; a word without a slash
dtv#
```

The RAM disk is `tools/init/rootfs.img`, a FAT volume made by `tools/init/mkrootfs.sh`. The
`/sbin/launchd` of the image runs four test programs (`fork`, `exec` of a second program, a pipe,
three threads) and then starts `/bin/dtv-sh`, the shell of the serial console. Process 1 starts at
0.48 s, and the prompt is up at 0.55 s; before 0031 and 0032 process 1 came at 60.3 s. A RAM disk
that holds the bare executable `tools/init/dtv-init` still boots, through mockfs, with process 1
at 0.41 s. Console input is no longer a patch: it is the boot argument `serial=3`.

## Applied series: ported from the ecosystem (0035–0038)

From 0035 on, each kernel change is first looked for in the series of `ios-sweet` and of
`Inokinoki/xnu-bcm2711-hackintosh`, and ported when it is there
([ADR 0010](decisions/0010-port-from-the-ecosystem.md)). A port names its upstream patch in its
commit message and in the provenance table of `patches/README.md`, and keeps its notice.
0037 and 0038 come from a third source, the kit XnuPrelink of UniXNU, for the road of
[ADR 0011](decisions/0011-the-root-for-tvos-two-roads.md).

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0035 | a context synchronization event after the FP/SIMD enable | `osfmk/arm64/start.s`: an `isb sy` right after the write to `CPACR_EL1` in `common_start`, on the path of the boot CPU and of every CPU that `start_cpu` brings up. QEMU boots with it or without it; the bench validated it on 2026-12-06, with a loader that leaves FP/SIMD disabled | — (ours). xnu-on-pi enables FP/SIMD in its own loader too (`loader/start.S`) and has no fix on the kernel's side |
| 0036 | a PRNG of the kernel's own | `osfmk/prng/prng_random.c` and `entropy.c`, for `BCM2837` and `BCM2712`: at `EARLY_BOOT`, first rank, the built-in HMAC-SHA256 DRBG is registered as the kernel PRNG through `register_and_init_prng()`, with `entropy_provide()` as its entropy callback and one mutex for every CPU; `entropy_provide()` no longer waits for the crypto module | ios-sweet 0014, `sweet-kernel-hmac-prng` (MIT) |
| 0037 | a sparse index of the headers of a native prelink | `osfmk/kern/kalloc.c` and `config/Private.exports`: `kalloc_type_view_parse()` walks a sparse `__PRELINK_TEXT` through a section `__macho_list` that lists the headers of the kexts, instead of kext after kext, and panics on a malformed one. `kalloc_sparse_prelink_index_version` is the mark the kit looks for among the kernel's exports. A kernel without the section takes the old walk | XnuPrelink `xnu-10063.141.1-sparse-index.patch` (BSD-2-Clause-Patent) |
| 0038 | an early security initializer for a native prelink | `libkern/c++/OSKext.cpp` and `config/Private.exports`: `OSKext::start()` calls, after the module start function, the address that a prelinked security extension declares as `_NativePrelinkEarlySecurityInit`; five conditions are checked first and a breach is a panic. `native_prelink_security_init_version` is the kit's mark for that. No kext carries the property unless the kit is asked for one | XnuPrelink `xnu-10063.141.1-security-init.patch` (BSD-2-Clause-Patent) |

What these change:

- **0035.** The kernel enables FP/SIMD itself, the way the loader has since `bcf4ffc`: the write,
  then the event. Under QEMU nothing else changes, since QEMU takes the write without the event.
  On the Pi 5 the cause of the nine silent boots was read from memory dumps, never captured
  (`docs/facts.md`, "FP/SIMD at the kernel's entry", confidence B). The bench gave the proof on
  2026-12-06: with the loader built from `73c66c7`, which predates its own write and makes
  none, the kernel of this patch printed its banner at boot +25.8 s and ran process 1
  (`logs/uart_20261206-104044.log`). A secondary CPU takes the same path (`start_cpu`
  branches to `common_start`) with the `CPACR_EL1` of its own, where the workaround of the
  loader does not reach: this is why 0042 lists 0035 among its dependencies.
- **0036.** What changes for random numbers on this kernel:
  - A PRNG is installed from `EARLY_BOOT` on. `random_cpu_init()` no longer panics on a
    secondary CPU, and `read_random()` takes a mutex instead of masking interrupts for the whole
    call.
  - The generator is still the HMAC-SHA256 DRBG of the kernel image, and its seed is still the
    SHA-256 of the 64 bytes the loader puts in `/chosen/random-seed`, which the loader builds
    from the counter and an xorshift. No entropy source was added.
  - Two things reseed it: `write_random()`, and the entropy the kernel collects itself, which the
    early DRBG never saw. `entropy_collect()` takes a timebase sample at the end of every IRQ
    (`sleh_irq()`), and the refresh that `read_random()` does before each generation offers the
    samples to the DRBG, once 1024 of them have passed the filter and the health tests of the
    collector and 256 more have come. Nothing measures how much entropy a timer sample holds on
    this board: the source of the board is 0046.
  - The two entry points of 0017 that draw, `crypto_random_uniform()` and
    `crypto_random_generate()`, go to the kernel PRNG now, through `read_frandom()`. Their one
    caller in the tree is the slot pick of kmem (`kmem_get_next_slot()`), which runs with the
    kernel map locked; `kmem_get_new_chunk()`, in the same path, already takes the mutex
    `kmem_meta_lock()` under that lock.
  - One mutex for every CPU, and the generator may block. That is the contract the tree states
    for `early_random()` once the kernel PRNG is installed ("this function acquires a
    per-processor mutex"); the generator of the module has a mutex per generator, so that CPUs
    draw at the same time (`cckprng.h`), where this one has a single one. The boot under QEMU
    passes with one CPU; with secondary CPUs (0042) the callers of `early_random()` and
    `read_frandom()` that hold a spin lock are to be traced.
  - A failed entropy health test is a panic, as in the upstream patch.
  - `g_crypto_funcs` stays NULL: `cc_rand_generate()` still answers "no crypto", and SHA-1,
    SHA-384 and SHA-512 still need the module (0043).
- **0020** is superseded by 0036: from the registration on, the fallbacks of 0020 in
  `read_random()` and `write_random()` are dead code. 0020 stays in the series; it is removed in
  its own commit, with the boot that proves the replacement, as ADR 0010 asks.
- **0037, 0038.** The two kernel patches of XnuPrelink, the kit of UniXNU that prelinks the kexts
  of a kernelcache into a kernel built from source
  ([ADR 0011](decisions/0011-the-root-for-tvos-two-roads.md), gate B0). The code is theirs as it
  is; what each patch adds is one line in `config/Private.exports`. A RELEASE kernel of this tree
  links with an export list, `all-kpi.exp`, built from the `config/*.exports` files
  (`makedefs/MakeInc.def`); a DEVELOPMENT kernel has none, and UniXNU builds its own in
  DEVELOPMENT (`docs/guide/build-kernel.md` of its repository). The kit looks for the two
  constants among the exports of the kernel and refuses one that lacks them. Built without the
  line, the kernel of 0037 kept the constant private in `mach.release.bcm2712.unstripped` and had
  no such symbol in `kernel.release.bcm2712`.
  - 0037 lets `kalloc_type_view_parse()` read the kexts of a sparse `__PRELINK_TEXT`. The kit
    keeps only the kexts a root set needs, each at its offset inside the original coalesced
    segment, so the old walk stops at the first gap and the kexts behind it lose their kalloc
    types. A kernel without `__macho_list` takes the old walk.
  - 0038 gives a security extension of the prelink a call it can ask for before `mac_late` is
    set. Nothing in the series asks for one: the address UniXNU names in its profile belongs to
    the kernelcache of iPadOS 17.7.11.
  - Neither changes a kernel that boots without kexts: the image gains 48 bytes of link edit
    with 0037 and 56 more with 0038.

Both boots under QEMU end as the board series does; 0036 adds one line to the console:

```text
kernel PRNG: the HMAC-SHA256 DRBG of the kernel image, under one mutex
```

The kernels of 0037 and 0038 were booted the same way on 2026-12-06 (QEMU 11.1.0, `virt`,
`cortex-a76`), with the FAT image of the run of 0036 and with the bare `dtv-init`. Their logs
differ from those of 0036 by the banner, the size of the payload and of the link edit, one timing
line, the holes the VM bootstrap reports and the numbers of the threads: 106 serial lines with
the FAT image, 79 with `dtv-init`, and in both the line of the PRNG and of process 1, the prompt
of the shell with the first and the ticks with the second. The kernel is 10,234,000 bytes with
0037 and 10,234,056 with 0038, against 10,233,952 with 0036.

### The kit on the host (gate B0)

Run on 2026-12-06 with XnuPrelink at `34c8064`, on `kernel.release.bcm2712` of 0038 and the
decoded kernelcache of tvOS 16.6, by the plain path and with the slide `-0x1000000`. The prelinked
images stay outside the repository, as the IPSW does. No image was booted: the kit calls each one
"experimental candidate, runtime unqualified".

| Roots | Result |
|---|---|
| APFS | emitted: 8 kexts and the 7 kernel interfaces, 12,110 pointer sites, none unresolved |
| APFS, corecrypto, the zlib compressor, IOStorageFamily | emitted: 9 kexts, 7 interfaces, 12,856 sites (5,693 inside the kexts, 7,163 into 1,022 addresses of the kernel), none unresolved; 37,101,568 bytes |
| the four and AMFI, sandbox, IOHIDFamily, IOSurface | emitted: 17 kexts, 7 interfaces, 34,707 sites, none unresolved; 37,244,928 bytes |
| the six and AppleSEPKeyStore, IOMobileGraphicsFamily, AppleARMPlatform, IOStorageFamily | stops: "External PC-relative encoding at 0xfffffff0065511cc", in `com.apple.kec.Libm`: a table of 16-byte constants in `__TEXT_EXEC`, whose first word repeats four times at a stride of 16 bytes and reads as an `ADRP` |
| the 31 roots of the profile of UniXNU | stops: "Missing declared dependency com.apple.iokit.IOGPUFamily": the cache has no such kext |
| the same 31 without it | stops where the ten do |
| every entry of the cache | stops: "Codeless component must contain personalities and no executable fields", on `com.apple.driver.usb.AppleUSBHostPlatformProperties` |

The gate passes on the second row. With the slide `-0x1000000` the four kext segments lie below
the Mach-O header; asked for `0x2300000`, the kit emits the same two APFS sets with every kext
segment above the kernel, where the header is in the lowest segment again.

The second image is the one to boot. Read in the source, and in the boots of gate B1 for its first
part: the kernel takes its Mach-O header as the base of its region when bit 31 of the header's
flags is clear, and takes what lies below the header out of the memory size (`osfmk/arm64/start.s`,
the comment "to account for physical memory preceeding xnu Mach-O header"); the kernel ran with
its header at `0xfffffff007004000` as that base, and nothing went below it, where
`ml_static_vtophys()` panics. `__PRELINK_TEXT` is read from the load commands
(`osfmk/arm64/arm_vm_init.c`). The images of the kit have the bit clear. The loader's own
`payload_validate()`, run on the host on a payload of each slide, accepts both; by its code as
read, the rest of the loader needs no change for the image of the positive slide, and no change of
it can give the kernel the other.

### On the bench

Two runs of the coordinator on 2026-12-06, one per kernel, quoted from their logs (`logs/` is
not in git). The loaders are those named by the notes of the runs.

| Patch | Log | Kernel | Loader |
|---|---|---|---|
| 0035 | `logs/uart_20261206-104044.log` | `xnu-8796.141.3-2-g94441dc` | built from `73c66c7`, before its own write to `CPACR_EL1` (`bcf4ffc`) and linked for `0x80000` |
| 0036 | `logs/uart_20261206-104318.log` | `xnu-8796.141.3-3-g5baf519` | the frozen loader `c4f66d4e` |

```text
0035, banner at boot + 25.804 s
Darwin Kernel Version 22.6.0: Sun Dec  6 10:14:44 AST 2026; anthony:xnu-8796.141.3-2-g94441dc/BUILD/obj/RELEASE_ARM64_BCM2712
vm_page_bootstrap: 60779 free pages, 917 wired pages, (up to 0 of which are delayed free)
dtv-init: process 1 is running, pid 1, from the RAM disk behind /sbin/launchd
dtv-init: tick 12

0036, banner at boot + 27.027 s
Darwin Kernel Version 22.6.0: Sun Dec  6 10:29:47 AST 2026; anthony:xnu-8796.141.3-3-g5baf519/BUILD/obj/RELEASE_ARM64_BCM2712
vm_page_bootstrap: 60778 free pages, 918 wired pages, (up to 0 of which are delayed free)
kernel PRNG: the HMAC-SHA256 DRBG of the kernel image, under one mutex
dtv-init: process 1 is running, pid 1, from the RAM disk behind /sbin/launchd
dtv-init: tick 11
```

Neither log has a panic. The kernel of 0035 ran process 1 at boot + 26.0 s and reached its
twelfth tick at + 48.0 s. The kernel of 0036 printed the line of the PRNG at boot + 27.1 s, ran
process 1 at + 27.4 s and reached its eleventh tick at + 47.2 s. It wires one page more than
the kernel of 0035, the page its `__DATA` gained. The first ticks of the log of 0036, the
sixtieth to the sixty-second, are the kernel of 0035, still running before the power cycle of
that run.

## Applied series: the upper bank (0039)

Ours: no port of the ecosystem has it. The design is the one [Q37](open-questions.md) records, of
2026-12-06: this XNU manages one range without a hole, so the loader widens the window of a board
whose RAM is not one range to the top of its highest bank, and the kernel withholds what the
window holds that it must not use. The contract is the property `/chosen/reserved-ranges` of the
ADT: at most eight pairs of little-endian u64 (`start`, `length`), sorted, on 16 KiB pages, the
pairs in use first and the others zero. `tools.payload pack --upper-bank` writes it empty: the
mark of a payload whose kernel withholds. A payload without the property keeps the window of
before, so no older kernel is ever given the hole between two banks.

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0039 | the RAM the loader withholds is never released to the free lists | `osfmk/arm/pmap/pmap.c`: `pmap_reserved_ranges_init()` reads the property once, from `initialize_ram_ranges()`, with `SecureDTLookupEntry()` and `SecureDTGetProperty()`, the reader `arm_init.c` uses for `/chosen/dram-base`; `pmap_is_bad_ram()`, false for every page until now, answers for the pages of those ranges. `osfmk/vm/vm_resident.c`: in `pmap_startup()` such a page keeps its `vm_page`, marked `vmp_error` as a retired page is, is not written by `fill=` and is released by neither loop, so it stays wired; `pmap_steal_memory()` panics on one; `vm_page_bootstrap` prints `reserved ranges: N, P pages withheld` when there is one | — (ours) |

What it changes:

- The number of a page is its index in `vm_pages[]` plus `vm_first_phys_ppnum` on this arm64
  (`VM_PAGE_GET_PHYS_PAGE`), and `struct vm_page` carries none: a page cannot be skipped, only
  kept out of the free lists. `vm_himemory_mode` is TRUE, so the pages are released in the first
  loop of `pmap_startup()`, not in the do-while one might take for the release loop: the first is
  guarded by the predicate and the second by the mark.
- The loader refuses a withheld range that starts within 64 MiB above the end of `boot_args`
  (`FDT_WITHHELD_CLEARANCE`): the page-indexed tables of `pmap_data.c` and the early steals come
  up from there in one piece, and would not step around a hole. Under QEMU, with a window of
  0xfd000000, 1,011 pages (15.8 MiB) are taken above the image and its RAM disk before the free
  lists exist, 505 with the window of 2 GiB.
- Without the property, or with it all zero, nothing changes: the predicate answers false for
  every page, as it did, and no line is printed. On another architecture `VM_PAGE_WITHHELD` is
  FALSE, so the shared file gains no symbol.

The loader prints the ranges next to `mem:` and `ram end:` (`bootloader/src/fdt.c`,
`fdt_withheld()`): one `fdt:     withheld 0xstart+0xsize` line per range, then
`fdt:     withheld N ranges, P pages`; or the line of a refusal,
`fdt:     withheld refused 0xstart+0xsize: within 0x4000000 of the image`.

The boots under QEMU (QEMU 11.1.0, `virt`, `cortex-a76`, 2026-12-06), with the FAT image of
`tools/init/rootfs.img`, the kernel of 0039 and the loader built from the tree of this change. All
five reach `dtv# `. T2 and T3 were run again with a payload packed by `tools.payload pack
--upper-bank` itself, and the 2 GiB guest without the property with a payload packed by the changed
tool without the option: the same lines and the same counts.

| Run | Guest | Payload | Window | Withheld | `vm_page_bootstrap` |
|---|---|---|---|---|---|
| T1 | 2 GiB | without the property | 0x7d000000 | none | 125808 free pages, 2192 wired pages |
| T1 | 4 GiB | without the property | 0x7d000000 | none | 125808 free pages, 2192 wired pages |
| T2 | 4 GiB | with the property, `--mem-size 0xfe000000` | 0xfd000000 | none | 256374 free pages, 2698 wired pages |
| T2 | 2 GiB | the same | 0x7d000000 | none | 125808 free pages, 2192 wired pages |
| T3 | 4 GiB | the same, a synthetic tree | 0xfd000000 | 4 ranges, 259 pages | 256115 free pages, 2957 wired pages |

T1 is what the kernel of 0038 prints with the loader before this change and the same payload,
125808 free pages and 2192 wired pages, the 0x7d000000 of the window: the three upper gigabytes
of the guest change nothing without the property. In T2 the free and the wired pages are 259,072
in all, the 0xfd000000 of the window. The tree of T3 has a `/reserved-memory` child aligned
(`0x70000000+0x1234`), one unaligned (`0x70008001+0x37`), one below the base, one of length 0, a
reservation in the reservation block (`0x90001000+0x1000`) and a region of 4 MiB at `0x80000000`
with 55 bytes of the firmware inside it. The loader prints `0x70000000+0x4000`,
`0x70008000+0x4000`, `0x80000000+0x400000` and `0x90000000+0x4000`, then `4 ranges, 259 pages`,
and the kernel prints `reserved ranges: 4, 259 pages withheld`: 259 fewer free pages and 259 more
wired pages than T2, exactly the pages of the ranges.

QEMU cannot be given two banks: `arm_load_dtb()` (`hw/arm/boot.c` of QEMU 11.1.0) nop's every node
named `memory` or `memory@...` of a `-dtb` tree and adds `/memory@<RAM base>` with the cells of
the root. The hole of the bench is a reserved region in T3; the gap between two banks is that of
the host tests of the reader (`tests/test_loader_fdt.py`, the two boot modes of the bench and a
model that 300 random trees are checked against).

The kernel's end of the contract also runs on the host (`tests/kernel_ranges_host.c`,
`tests/test_loader_fdt.py`): the reader and the predicate are copied out of the patch as they stand
and built with the loader's walker of the ADT (`bootloader/src/adt.c`), which writes in the tree the
packer builds the ranges the loader named, on the bench, on the regions of T3, on a gap above 4 GiB
and on one random tree in ten. A first version of the reader compared the 128 bytes of the property
with the 64 bytes of its table and withheld nothing: T3 showed it under QEMU, and that test fails on
it.

### On the bench (2026-12-06, 12:50)

`build/netboot/pi5-q37` over the network (`logs/uart_20261206-124956.log`, power on at 12:50:04.6):
the loader prints `mem:     0x00000000fd000000`, `ram end: 0x0000000100000000`,
`fdt:     withheld 0x000000003f400000+0x0000000000c00000` and `fdt:     withheld 1 range, 768 pages`;
the kernel (`xnu-8796.141.3-6-g9f01424`) prints `vm_page_bootstrap: 255606 free pages, 3466 wired
pages` and `reserved ranges: 1, 768 pages withheld`, then `launchd`, the four programs and the
shell, where `dtv-fork`, typed from the Mac, ran. Free and wired sum to 259,072, the whole window:
4.2 times the 60,778 free pages of the window of 964 MiB.

## Applied series: the native prelink (0040)

Ours: no port of the ecosystem has it, and [ADR 0011](decisions/0011-the-root-for-tvos-two-roads.md)
needs it for gate B1. The image that the kit XnuPrelink emits with a positive slide keeps the four
coalesced segments above the kernel, and `__PRELINK_INFO` just above the segments of the kernel,
so below them. The kernel took the end of `__PRELINK_INFO` as the top of its slid window, and
`ml_static_slide()` answers 0, not the address, outside that window
(`osfmk/arm64/machine_routines.c`); `OSKext::slidePrelinkedExecutable()` gives it the address of
every segment and section of each prelinked kext's header (`libkern/c++/OSKext.cpp`). The
addresses became 0, and `OSKext::validateKextMapping()`, which looks for the segment of the kext
that holds `kmod_info->start`, refused every kext.

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0040 | the slid window reaches the kexts a prelink keeps above `__PRELINK_INFO` | `osfmk/arm64/arm_vm_init.c`, `arm_vm_prot_init()`: `vm_kernel_slid_top` is the highest end among `__PRELINK_INFO` and the four coalesced segments that have a size, where it was the end of `__PRELINK_INFO`. `vm_kernel_slid_base` is not touched | — (ours) |

What it changes:

- Nothing in a kernel without kexts: the four segments are empty there and are not counted.
- Nothing in a kernelcache of Apple's layout, where `__PRELINK_INFO` is the highest of the five:
  the window of the kernelcache of tvOS 16.6 is `[0xfffffff005798000, 0xfffffff007cf8000)` with
  either rule, and holds every prelink segment.
- In the image of the kit slid by `0x2300000`, the window was `[0xfffffff007004000,
  0xfffffff007a6f000)` and is `[0xfffffff007004000, 0xfffffff009df0000)`: `__PRELINK_TEXT` begins
  at `0xfffffff007a98000` and `__PRELINK_DATA` ends at `0xfffffff009df0000`.

### Under QEMU (gate B1)

Two boots on 2026-12-06 under QEMU 11.1.0 (`virt`, `gic-version=2`, `cortex-a76`, `-smp 4`,
2 GiB, `cpus=1` on the command line), with the image of the second row of the table of gate B0 at
the slide `0x2300000` (9 kexts, 7 interfaces, 12,856 sites, 37,101,568 bytes), packed with
`tools.payload pack` on the bases of the runs of 0036 (phys `0x43000000`, mem `0x7D000000`, the
RAM disk `dtv-init` as root, `rd=md0`) and booted by the loader of the coordinator's script. The
two payloads differ by their kernel only: packed again from the image of the first boot, the
command gives its payload byte for byte.

| Kernel | What the serial line shows |
|---|---|
| 0038, `xnu-8796.141.3-5-g1101aca` | every kext refused before its module start: "Kext com.apple.kec.corecrypto module start pointer is outside of kext range (start 0xfffffff00812746c - kext starts at 0xfffffff007abadc0)", and the same line for CoreAnalyticsFamily, AppleFSCompressionTypeZlib and AppleEffaceableStorage |
| 0039 and 0040, `xnu-8796.141.3-7-g854cbeb` | no line of that kind. `com.apple.security.AppleImage4` ran its module start, which prints "Darwin Image4 Validator Version 5.0.0", then `panic(cpu 0 caller 0xfffffff00814022c): failed to get crypto algorithm: 2` |

The two numbers of the first line were right: the start lies in the `__TEXT_EXEC` of corecrypto,
`0xfffffff0080df000+0x4867c`, and each is the address of the kernelcache of tvOS 16.6 plus the
slide. The pointers were right and the window was wrong.

The panic is not a drift between `xnu-8796.143.1` and `xnu-8796.141.3`. The caller is in the
`__TEXT_EXEC` of AppleImage4, `0xd22c` into the segment, on the path of the module start function of
the kext (`0xfffffff00814039c` in the image). The function at `0xfffffff00813ffd0` reads `/chosen`:
with no `use-ddi-secure-boot` set there, it must find `crypto-hash-method`, a string that names a
digest, `sha1` or `sha2-384`; the property reader of the kext answers 2 when the node has no such
property, and the function calls `panic()` with that number. The ADT of the packer has no
`crypto-hash-method`. The device tree of the IPSW (`DeviceTree.j42dap`) has it in `/chosen`, with
the value `sha1`, and has neither `use-ddi-secure-boot` nor `allow-ecid-mismatch`.

So a prelinked kext had run its module start, which the first boot never reached. On that panic
the decision of the coordinator: the tree of the IPSW explains it, not the drift of
`xnu-8796.143.1`, so the gate continues, and only with what the tree of the IPSW carries.

Three more boots, with the kernel of 0040 and the same image. Each payload packs an ADT whose
`/chosen` carries more (`tools/adt/adt.py`, `CHOSEN_OF_APPLE_KEXTS` and
`MANIFEST_PROPERTY_SLOTS`); each addition is what AppleImage4 demanded in the boot before:

| Payload | What `/chosen` of the ADT carries more | What the serial line shows |
|---|---|---|
| p1 | `crypto-hash-method`, the string `sha1` | past the first panic: "AppleImage4: failed to get digest: UDID: 2", then `panic(cpu 0 caller 0xfffffff008138f60): failed to get mix-n-match policy: 2` |
| p2 | and `mix-n-match-prevention-status`, four zero bytes | past the second: `panic(cpu 0 caller 0xfffffff0081486c4): failed to get manifest properties` |
| p3 | and the node `manifest-properties`, 50 properties named `Unused…Property…`, zero | past the third: `panic(cpu 0 caller 0xfffffff008138f8c): failed to read boot nonce hash: secure boot level = 0: 2` |

The three sources, each in `DeviceTree.j42dap`: `/chosen/crypto-hash-method` is `sha1`;
`/chosen/mix-n-match-prevention-status` is four zero bytes; `/chosen/manifest-properties` is a
node of 50 properties, `UnusedIntegerProperty0` to `19` of 8 zero bytes, `UnusedBooleanProperty0`
to `19` of 4 and `UnusedStringProperty0` to `9` of 64. `AAPL,phandle` (3 there) is left out: no
node of our trees carries one.

The three panics are called from the init function of the runtime "pmap cs" of the kext
(`0xfffffff0081388cc` in the image, the `img4_runtime_t` at `0xfffffff0090a23f0`): directly for
the first and the third, through a wrapper for the second. The function reads `/chosen` through the
IORegistry and `/chosen/manifest-properties` through `SecureDTLookupEntry()`: in `xnu-8796.141.3`
the secure tree is the tree (`pexpert/gen/device_tree.c`). The last stop asks for `BNCH`, the boot
nonce hash, 48 bytes. The kext does without it only when the security level of the chip it took is
not 0; with no `use-ddi-secure-boot` and no node `/chosen/asmb`, it takes `sha1 arm ap`, of level
0, from `crypto-hash-method`. (`lp-smb0` and `lp-smb1` of `/chosen/asmb` select `permissive arm
ap` or `reduced-security arm ap`.) The tree of the IPSW has neither `BNCH` nor `/chosen/asmb`:
neither has a source in the IPSW, and nothing was written for them.

So the gate was not passed, and it stopped there: three property fixes, and a fourth demand that
no device tree fact of the IPSW answers. The boot stopped in the first security extension, before
APFS, IOStorageFamily, AppleEffaceableStorage and the zlib compressor report what they find.

### Under QEMU, the gate resumed (2026-12-06, evening)

The author accepted a `BNCH` of our own
([ADR 0012](decisions/0012-resume-behind-two-gates.md), point 4), so the gate continued. The kit,
the four roots, the slide `0x2300000` and the bases of the payload are those of the boots above
(`tools.payload pack`, phys `0x43000000`, mem `0x7D000000`, the RAM disk `dtv-init`, `rd=md0`), on
the kernel of 0041 and 0042: the binary that booted on the board at 18:46, whose banner says
`xnu-8796.141.3-9-gac0e8ca-dirty` (the tree is at `7bb03c0`). The ADT is the one of `tools/adt`
after each change. QEMU 11.1.0 (`virt`, `gic-version=2`, `cortex-a76`, `-smp 4`, 2 GiB, `cpus=1`).

| Payload | Time | What the ADT carries more | What the serial line shows |
|---|---|---|---|
| p4 | 21:19 | `BNCH`, 48 bytes, a property of `/chosen` | the same panic as p3: `failed to read boot nonce hash: secure boot level = 0: 2` |
| p5 | 21:22 | `BNCH` in the node `/chosen/manifest-properties` instead, and gone from `/chosen` | past it: `panic(cpu 0 caller 0xfffffff00814088c): failed to get ephemeral data mode property: 19` |
| p6 | 21:24 | an empty node `/product` | past it: `panic(cpu 0 caller 0xfffffff0081408dc): unexpected nvram read return: 19` |

p4 changed nothing because the kext does not read the nonce in `/chosen`. It looks the node
`/chosen/manifest-properties` up by its path, the lookup p2 and p3 had already passed, then reads
`BNCH` in the handle it gets, with a length of 48 in and out (`0xfffffff008138a08` to
`0xfffffff008138a40` in the slid image); the other names of the manifest of the boot are strings
of the kext (`CHIP`, `CPRO`, `CSEC`, `ECID`, `EPRO`, `ESEC`). A read that fails in any way but
"not found" is the panic of p3, and "not found" is tolerated only at a security level other than 0.

p5 is the first boot past the nonce: Q53 is closed. The next demand is a node, not a property:
the kext looks `/product` up by its path (`0xfffffff0081406ec`) and stops with `ENODEV` (19) when
it does not exist, before it reads `ephemeral-data-mode` in it, which may be missing.

p6 passes that one with a node that carries nothing but its name. The demand after it is a second
node, `/options`: the kext reads its NVRAM variables there as properties of the node
(`oblit-inprogress` first) through a helper whose own error is `no options node: %d`
(`0xfffffff00813f70c`), and a variable it does not find is tolerated.

## Applied series: interrupts for drivers (0041, 0042)

Ours. [ADR 0009](decisions/0009-bcm2712-backport.md) kept the pexpert GICv2 path for the timer
and deferred an IOKit controller until a driver needs a shared peripheral interrupt (SPI). The
slot of the SD card is the first that will. The entry of the IRQ now gives every SPI to the
handler installed for its ID, and the first client is the receive interrupt of the console: XNU
read the PL011 by polling only, every 16 ms (`serial_keyboard_poll()`,
`osfmk/console/serial_general.c`), against sixteen characters of FIFO and no flow control.

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0041 | GICv2 gives each shared peripheral interrupt to its handler | `pexpert/arm/pe_gicv2.c`: the IRQ entry of 0021 keeps the timer's path and gives every other SPI to a record kept by interrupt ID, with the five values `ml_install_interrupt_handler()` stores for a CPU (on arm64 that function fills one record per CPU, and `sleh_irq()` calls it for every IRQ: there is no array by source to reuse); an SPI with no handler is counted and disabled at the Distributor, since a level-sensitive one would be acknowledged again at once. `pexpert/pexpert/arm/gicv2.h` (new): `pe_gicv2_configure()` (priority, target CPU, edge or level, pending cleared, all from the three `interrupts` cells of a device tree node), `pe_gicv2_install()`, `pe_gicv2_enable()`, `pe_gicv2_disable()`, `pe_gicv2_clear_pending()`. `pexpert/pexpert/arm/Makefile`: the header is exported | — (ours). ARM IHI 0048B.b. Inokinoki 0040 (`BCM2711GIC.cpp`) read, not taken: it writes `GICD_IGROUPR` |
| 0042 | the receive interrupt of the PL011 feeds the console's input | `pexpert/arm/pe_serial.c`: `pe_serial_take_receive_interrupt()` takes the first `interrupts` of the console's node through 0041 and unmasks RXIM and RTIM; the handler drains the FIFO into a buffer of 1024 bytes and masks at the UART only when it is full; the poll reads the buffer first and the FIFO next, interrupts masked for the take; `uartirq=0` keeps the console polled. The proof lines are the reader's. `pexpert/arm/pe_gicv2.c`: one call at the end of `pe_gicv2_init()`. `pexpert/pexpert/arm/protos.h`: the prototype. `tools/adt/adt.py`: `Board.uart_spi`, the `interrupt-parent` and `interrupts` of `uart0` | — (ours). ARM DDI 0183; Linux `amba-pl011.c` for the mask written with the UART enabled |

What it changes:

- The timer keeps its path; the software-generated interrupts (none is sent), the private
  interrupts other than the timer and every CPU but the boot one are left alone. `GICD_IGROUPR`
  is never written for an SPI.
- How a driver takes one: `pe_gicv2_configure(node, 0, priority, &intid)` reads the first triple
  of `interrupts` of the node (a shared interrupt, its number, the trigger), writes the priority,
  the CPU and the trigger and clears what is pending; `pe_gicv2_install()` puts the handler;
  `pe_gicv2_enable()` fails when the Set-Enable bit does not read back.
- What a handler must respect: it runs with the interrupts masked, on the boot CPU, before the
  end of interrupt is written; it may not write the console; a level-sensitive interrupt must be
  deasserted by its device before the handler returns, or disabled with `pe_gicv2_disable()`
  until the driver can serve it.
- The console: with `interrupt-parent` and `interrupts` on `uart0` (`Board.uart_spi` in
  `tools/adt/adt.py`) and without `uartirq=0`, what arrives is read by the interrupt.
- The lines that prove it are the reader's: through the console where it may be written, to the
  UART itself where it may not. On the board the reader is the poll, a thread continuation with
  the interrupts masked.

Under QEMU (QEMU 11.1.0, `-M virt,gic-version=2`), with the tree of `tools/adt` (the console
`interrupts = <0 1 4>`): `BCM2712: PL011 receive interrupt armed: INTID 33`, and at the first
line typed `BCM2712: PL011 receive interrupt taken (INTID 33)`, once; the command is answered and
`dtv-page` ends `ok`; with `uartirq=0` the console is polled. 117 characters typed at once arrive
whole; 1023 are taken; 1500 fill the buffer, which the tty of XNU could not have held anyway
(`MAX_INPUT` is 1024, as on the kernel without these patches).

### On the bench (2026-12-06, 16:26 to 18:47)

Ten boots, the kernel `xnu-8796.141.3-9-g7bb03c0` and its predecessors of the afternoon, the
loader `cff65f4c…`, `serial=3`, two commands typed on the serial line.

| Capture | What it showed |
|---|---|
| `logs/uart_20261206-162652.log`, `-175803.log` | with the console on SPI 121, as the trees say: `armed: INTID 153`. The line typed had nothing but its echo: the commands of these two boots were sent without their carriage return (the `>> sent` marker of the capture says it), and the proof line of the reader never came |
| `logs/uart_20261206-164036.log` | the same with the receive timeout interrupt masked: no difference. The mask was taken back |
| `logs/uart_20261206-180428.log` | the line typed with its carriage return: answered 0.2 s after it was sent. A probe that printed from the poll panicked: `Console I/O from interrupt-disabled context` |
| `logs/uart_20261206-181124.log` | the probe written to the UART itself: the UART asserts its interrupt (`UARTIMSC` `0x50`, `UARTMIS` `0x50`) and its handler has never run. The fields of the GIC of that line were void: the probe printed an array of its own |
| `logs/uart_20261206-182009.log`, `-182720.log` | the probe corrected: INTID 153 enabled, of priority `0x80`, for CPU 0, level, **not pending** while the UART asserts; `GICC_PMR` reads `0xf0`; INTID 152 is pending, with 129, 141 and 260 |
| `logs/uart_20261206-183329.log` | a handler installed for 152 runs once when the line arrives, the FIFO of the UART not empty |
| `logs/uart_20261206-183941.log` | 152 loses its pending state when `UARTIMSC` is written 0 and takes it back when the mask returns; 153 stays clear throughout |
| `logs/uart_20261206-184520.log` | the patches as committed, the tree giving `<0 120 4>`: `armed: INTID 152`; `dtv-echo 3 interrupts` sent at +62.155, `receive interrupt taken (INTID 152)` at +62.356, the command answered; `dtv-page` at `read them back, 0 wrong`, `ok` |

The line of the console is SPI 120 on that board, where the tree of the firmware and the tree of
Linux say 121 (`docs/facts.md`, the row of the bench unit, and Q54). The kernel is taken to run
in the Secure state there (Q55).

Dead ends of these boots: reading the absence of the proof line as a hang (the commands had no
carriage return, and a capture writes a line without its end only when it ends); masking the
receive timeout interrupt; a probe that prints from the poll; two static arrays of one name in
two files.

## Applied series: a root of ours on Apple's HFS+ (0043)

Ours in its mechanism, taken from ios-sweet: see the row of the provenance table. The study of the
two roads foresaw it ("if B1 shows that a prelinked file system starts on our kernel, the HFS+ root
of Road A can be mounted by it"): the evening of 2026-12-06 showed it under QEMU.

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0043 | mockfs claims only a device that holds a Mach-O | `bsd/miscfs/mockfs/mockfs_vfsops.c`: `mockfs_mountroot()` reads the first block of the root device through `buf_meta_bread()` and answers `EINVAL` unless it begins with the magic of a Mach-O, thin or fat; the block is invalidated before it is released. `vfs_mountroot()` then goes to the next file system of `vfsconf` | ios-sweet 0026, `sweet-builtin-hfs` (MIT): the function `mockfs_check_macho()` and its call |

What it changes:

- `vfs_mountroot()` (`bsd/vfs/vfs_subr.c`) calls the mountroot routine of every file system of
  `vfsconf`, in the order they registered, and keeps the first that answers 0. The ones built into
  the kernel image come first; a file system that arrives as a kext, prelinked or loaded, comes
  after. mockfs served the whole device as one executable and took any device, so nothing behind
  it could ever mount the root.
- A memory device that holds a Mach-O is mockfs's, as before: the RAM disks of the tests of the
  kernel boot the same way.

### The HFS+ of the cache on a root of ours (2026-12-06, evening)

The kit, the plain path, with the single root `com.apple.filesystems.hfs.kext`: one component, no
codeless entry, 761 pointer sites into the kernel and 649 into the kext, none unresolved;
37,011,456 bytes at the slide `0x2300000`. Apple's closed HFS+ (627.100.6) declares no kext but the
interfaces of the kernel: where APFS brings two security extensions and AppleEffaceableStorage,
HFS+ brings nothing, so none of the demands of `/chosen`, `/product` and `/options` is made on this
road.

| Payload | Kernel | Root | What the serial line shows |
|---|---|---|---|
| hfs1 | 0042, prelinked with HFS+ | the FAT RAM disk of the tests | the four programs and `dtv# `, as without the kext |
| hfs3 | the same | a RAM disk holding an HFS+ volume of 16 MB (`sbin/launchd` is `dtv-init`) | mockfs took the device and served its volume header as the program: `Process 1 exec of /sbin/launchd failed, errno 8` |
| hfs4 | 0043 (`xnu-8796.141.3-10-g2234296`), prelinked with HFS+ | the same volume, built empty by mistake | `hfs: mounted DTVROOT on device b(1, 0)`, then `errno 2`: there was no `/sbin/launchd` |
| hfs5 | the same | the volume as built, three directories and two programs | `hfs: mounted DTVROOT on device b(1, 0)`, `load_init_program`, and the ticks of `dtv-init` as process 1 |

So Apple's HFS+ starts on our kernel and mounts a volume of ours as the root, with no port of the
open-source HFS+. The volume is made on the Mac as a plain user: `hdiutil create -fs "Case-sensitive
Journaled HFS+"`, the files copied into the mount, the image copied out raw (`tools/init/mkhfsroot.sh`).

Limits of the proof, all under QEMU 11.1.0 and in five seconds of boot:

- Nothing of Apple's userland ran from such a root yet: only our static program. What launchd needs
  from the kernel is the series planned below (AMFI, the sandbox policy, the stores of Apple).
- The root is read-only, as every root is: a writable one is a planned patch.
- The volume was written by macOS and read by the kext of tvOS 16.6; the hard links, the compressed
  files and the owners of the system volume of tvOS are not in it.
- The loader takes a payload up to 64 MiB (`PAYLOAD_MAX_SIZE`, `bootloader/include/payload.h`; a
  payload of 66,375,952 bytes is taken, one of 68,473,104 is not): a root of gigabytes comes in
  another way, a RAM disk that QEMU loads at an address of its own ("Apple's launchd on a root of
  tvOS", below).
- Not tried on the Pi 5.

## Applied series: Apple's launchd on a root of tvOS (0044–0048)

The road of gate G1a is Road A with Apple's HFS+ of the kernelcache (`HIL_JOURNAL.md`, 2026-12-06
22:03). Each patch of the series lifts what the kernel asks of that root, in the order the boots
showed it. Every boot is under QEMU 11.1.0 (`virt`, GICv2, one CPU, 4 GiB), with the kernel
prelinked with HFS+ alone.

**The root.** The system volume of the IPSW copied by a plain user into a case-sensitive HFS+
volume of 2.5 GiB, outside the repository: 2.3 GiB on the volume, 26,553 entries. Left out: the
frameworks and the private frameworks (their code is in the shared cache), ten directories of data
(spelling and speech models, fonts, linguistic data, preinstalled assets, audio, photos, the
assistant, the screen reader, onboarding bundles, notifications), and the symbol file of the cache
(367 MB, for debuggers alone). The shared cache of tvOS 16.6 is in 27 subcaches.

**How it enters the guest.** Not by `-initrd` (64 MiB at most, the ceiling of the loader), and not
by `-device loader` (QEMU reads a file in one piece the size of an `int`: 2,621,440,000 bytes are
refused). The RAM of the guest is backed by a file: `-object memory-backend-file,size=4G,
mem-path=…,share=on` and `-machine memory-backend=…`. The root is laid once in a sparse file of
4 GiB at `0x50000000`, which is `0x90000000` for the guest; the device tree carries
`/reserved-memory/ramdisk@90000000` for the loader (patch 0039); the packer names the RAM disk
(`--upper-bank --ramdisk-base 0x90000000 --ramdisk-size 0x9c400000 --mem-size 0xfd000000`).
Nothing of it reaches the swap of the host. The file is written again before each boot: the guest
writes its RAM into it.

A second image, the one of tv11 to tv13, has the key `_PanicOnCrash` of its 7 jobs renamed by
`tools/tvosroot/nopanic.py`: `launchd` gives the jobs that carry it a crash behaviour that the
kernel honours with a panic (`proc_handle_critical_exit()`, `bsd/kern/kern_exit.c`), and
`watchdogd`, which finds no `IOWatchdog`, took the system down at 37 s. The three images of the
root live outside the repository, in `~/dev/darwintv-apple/root/`.

Three scripts carry the recipe, and `t3-tv9` (23:11) was booted with them alone:
`scripts/mktvosroot.sh` makes the image, `scripts/build-tvos-qemu.sh` prelinks the kernel of the
tree with HFS+ and packs the payload, `scripts/boot-tvos-qemu.sh` lays the image in the RAM file,
writes the device tree and runs QEMU.

For the Pi 5, the same kit prelinks a second kext of the kernelcache, Apple's decompressor of
compressed files (`com.apple.AppleFSCompression.AppleFSCompressionTypeZlib`):
`scripts/build-tvos-qemu.sh t3-g1b-d1`, with a roots file of two lines. No patch of the kernel:
decmpfs is in XNU and asks IOKit for the decompressor. With it, the root of G1b
(`scripts/mktvosroot-g1b.sh`) stores compressed the nine text subcaches of the dyld cache that
must stay, and `.25` and `.26`, and the firmware reads the 651 MiB of kernel and root from the
SD card: gate G1b on the board (`HIL_JOURNAL.md`, the entry of 2026-12-07, 07:59). What the cache
must keep, and why the other three subcaches can be stubs, is in `docs/facts.md`, "The root of
tvOS from the card".

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0044 | The shared cache of a root made by a plain user maps | `bsd/vm/vm_unix.c`: on BCM2837 and BCM2712 the two checks of `_shared_region_map_and_slide()` (root owns the cache; it carries the restricted flag) report and go on | Ours |
| 0045 | The kernel's own SHA-1 | `libkern/crypto/sha1.c`, from FIPS 180-4; `SHA1Init()`, `SHA1Update()` and `SHA1Final()` use it when no crypto module has registered | Ours |
| 0046 | The files of such a root are reported as root's | `vnode_getattr()` (`bsd/vfs/kpi_vfs.c`): every file of the root file system as `root:wheel` when the root directory is not root's | Ours |
| 0047 | AMFI with entitlements, and the binaries of the root as platform binaries | `bsd/kern/amfi_static.c` and `iokit/Kernel/arm/DtvEntitlements.cpp`: the XML entitlements of a signature become its OSEntitlements; the policy "DarwinTV AMFI" marks the signature `CS_SIGNED` and every signed binary of the root `CS_PLATFORM_BINARY`; it registers before `machine_lockdown()` | ios-sweet 0035 and 0036 (MIT) |
| 0048 | A policy named "Sandbox", which runs without one | `bsd/kern/amfi_static.c`: the policy takes the syscall of the sandbox interface, lets the operations succeed, answers `ENOENT` to the four that must return data, and registers as 0047 does | ios-sweet 0050 (MIT) |

| Boot | Time | Kernel | What the serial line shows |
|---|---|---|---|
| tv2 | 22:18 | 0043 | `hfs: mounted TVOS on device b(1, 0)`; Apple's dyld runs; `shared_region: … map('dyld_shared_cache_arm64'): owned by uid=501 instead of 0` |
| tv3 | 22:27 | 0044 | the 27 subcaches map; `com.apple.xpc.launchd … <Notice>: hello`, `Darwin Bootstrapper Version 7.0.0`; `SHA1Init (corecrypto_sha1.c:43)`, from `in6_nigroup` |
| tv5 | 22:38 | 0045 | `Early boot complete. Continuing system boot.`; 636 times `Caller specified a plist with bad ownership/permissions`; no panic in 300 s |
| tv6 | 22:49 | 0046 | the 636 jobs are imported; `xpcproxy spawned with pid 3`; `userspace panic: unexpected exec of non-platform binary: /Applications/PineBoard.app/PineBoard` |
| tv7 | 22:55 | 0047, the policy registered from `bsd_init()` | `Unexpected fault in kernel static region`: `mac_policy_register (mac_base.c:718)`. The constant data of the kernel is read-only by then |
| tv8 | 23:01 | 0047 | `amfi: platform binary policy registered (0)`; the daemons of tvOS start; `watchdogd[68] exited` at 37 s |
| tv10 | 23:13 | 0047, with `wdt=-1 wdt_test=no_user_checkin` | the same panic: it is not the watchdog of the kernel, it is the key `_PanicOnCrash` of the job. And 1,629 `denied lookup: … error = 159: Sandbox restriction` |
| tv11 | 23:20 | 0047, the root with the key renamed | 153 s, no panic: 34 daemons, and the denials of the sandbox |
| tv12 | 23:26 | 0048 | `sandbox: policy registered (0)`; no denial left; `PineBoard` and `backboardd` reach `job state = running` |
| tv13 | 23:32 | 0048 | 300 s, no panic, 10,702 lines: 49 daemons spawned; `PineBoard` and `backboardd` start and leave |

tv4 is the panic of tv3: its build had failed, and the old kernel was booted.

**Gate G1a is passed on tv8:**

```
(system/com.apple.watchdogd [28]) <Notice>: service state: running
(system/com.apple.watchdogd [28]) <Notice>: Successfully spawned watchdogd[28] because semaphore
watchdogd: ERROR: failed to discover watchdog KEXT service
```

`runningboardd`, `fseventsd`, `configd`, `logd`, `notifyd`, `timed`, `keybagd`, `lockdownd`,
`mediaserverd`, `fairplayd`, `bluetoothd` and others are spawned in the first 37 seconds. `PineBoard`
and `backboardd` are exec'd, and crash: "Too many corpses being created". The boot ends when
`watchdogd`, which finds no kext `IOWatchdog`, has exited for the third time.

What the series says of itself:

- The root is made by a plain user, and the kernel bends to that (0044, 0046). The clean answer is
  a root made with root's account (Q60); the two patches then do nothing.
- With 0047, a program of the root runs whatever signed it, and carries every entitlement its
  signature declares. Nothing looks a trust cache up. It is the largest limit of the kernel.
- With the policy of 0048 and the key of the jobs renamed, the boot runs for five minutes:
  `PineBoard` and `backboardd` start and leave, `locationd`, `mediaserverd`, `watchdogd` and
  `bluetoothuserd` crash in loops. The stores of Apple (AppleKeyStore, IOWatchdog), crash reports
  with a reason, and what the two that draw need (IOSurface, the framebuffer) remain: the rows
  0047 and 0052 to 0056 of the plan, and Q61.
- These boards have no sandbox (0048): a daemon of tvOS is allowed everything it asks of the
  kernel through the interface of the sandbox.
- A MAC policy registers before `machine_lockdown()`, in a startup function of `EARLY_BOOT`: from
  `bsd_init()` the lists of the framework are read-only (`SECURITY_READ_ONLY_LATE`, in
  `__DATA_CONST`).
- Nothing of this ran on the Pi 5.

### On the board: the root does not fit (2026-12-07, after midnight)

The loader takes a root behind the payload, in the ramdisk the firmware loads (`5a7efb8`,
`6c48e03`): it names what follows the payload as `/chosen/memory-map/RAMDisk`, withholds it,
and copies nothing. Under QEMU, with the RAM of the guest backed by a file, that root boots
tvOS (`logs/qemu_20261207-g1b-q2.log`). On the board the loader reads the region the firmware
declares (`initrd: 0x0000000008000000+0x0000000000100000`), but the firmware keeps its ramdisk
in the lower bank, where about 948 MiB are free, and the cache of dyld of the root is 1.59 GiB
that dyld refuses to open with any subcache missing or cut. So G1b is not passed. What was
measured, and the three routes left, are in `docs/facts.md` ("The root of tvOS on the board")
and in `docs/open-questions.md` (Q59, Q64).

## Applied series: the GPU through Mesa, and the scaler of the display (0069 to 0074)

Ours, for gate G2a ([ADR 0012](decisions/0012-resume-behind-two-gates.md)): a program of ours
clears the screen of the Pi 5 through Mesa, with a driver of the GPU in our kernel. The facts it
rests on were read on the board first, from the loader (`docs/facts.md`, "The GPU of the bench as
the firmware leaves it"); the registers are named from Mesa's headers and Raspberry Pi's Linux
(read, never copied), the addresses from the tree of the firmware.

| # | Patch | What it does | Ported from |
|---|---|---|---|
| 0069 | a driver of the V3D 7.1 GPU of the Pi 5, `DtvV3D`, for Mesa's `v3d` driver | `iokit/Kernel/arm/DtvV3D.cpp` (the service on `IOResources` and its user client) over `dtv_v3d_hw.c` (the hardware behind a table of operations, built on the host against a fake GPU). With `dtvgpu=1`: the power domain as the firmware leaves it, the firmware's clock switched on by the mailbox and never given a rate, the SMS woken, the GPU identified (version 71); one GPU address space of 4 GiB in 4 KiB pages; buffer objects of contiguous memory, mapped write-combined into the client; the submission of a bin and a render list, polled to its end, with the binner's overflow memory given on `OUTOMEM`; the HDMI framebuffer as buffer object 1. The selectors and structures are those of Mesa's `v3d_drm.h`, by the contract `dtv_v3d_abi.h`, whose copy is `tools/gpu/dtvdrm/dtv_v3d_abi.h` | none found; `dtv_v3d_drm.h` is Mesa's `include/drm-uapi/v3d_drm.h` (MIT, Broadcom) |
| 0070 | `dtvfb_hold=1`: the display records the swaps and leaves the framebuffer to the GPU | `DtvFramebuffer.cpp` (0052): with the argument, the swaps of the clients are still recorded and answered and the vsync still sent, but no frame is copied to the framebuffer | none found |
| 0071 | `IOAcceleratorES`, so that the Metal of tvOS can find a device of ours | `iokit/Kernel/arm/DtvAccelerator.cpp`: registered on `IOResources` with no property; with `dtvmetal=1`, user space may set `MetalPluginName` = `DtvMetal` and `MetalPluginClassName` = `DtvMetalDevice`, which the Metal of tvOS 16.6 reads to open `/System/Library/Extensions/DtvMetal.bundle` (`tools/gpu/metal/`), or remove them; anything else is refused. Under QEMU, `MTLCreateSystemDefaultDevice()` returns our device (ADR 0013, step 1; `logs/qemu_20261208-g2b-c-profile30004.log`) | HakiOS, `MiniIOMobileFramebuffer.cpp` (`IOAcceleratorES`), APSL-2.0 |
| 0072 | `dtvmetal=2` publishes the names of our Metal device at start | `DtvAccelerator.cpp` (0071): with `dtvmetal=2`, `MetalPluginName` and `MetalPluginClassName` are set when the service starts, before `launchd`, so that `backboardd` takes our device at its first launch; user space may still change them as with 1. Meant with the device's `dtvmetal_procs=`. Under QEMU and on the Pi 5, `backboardd` composes the boot screen through it (ADR 0013, steps 3 and 4; `HIL_JOURNAL.md`, the entries of 06:40 and 14:20) | Ours |
| 0073 | with `dtvcrash=1`, a `SIGKILL` says whom it killed and why | `bsd/kern/kern_exit.c`: in `proc_prepareexit`, one line `dtv kill:` with the process, its pid and its exit reason (namespace, code, description), beside the `dtv crash:` lines of 0056. On the Pi 5 it names the scene-create watchdog that kills `Setup` (`0x8badf00d`) | Ours |
| 0074 | `AppleM2ScalerCSCDriver`, a scaler of ours that copies by the CPU | `iokit/Kernel/arm/DtvScaler.cpp` and `dtv_scaler_copy.c`: the service CoreAnimation of tvOS 16.6 moves each rendered frame through (`IOMFBDisplay::finish_update` → `copy_iosurface` → `IOSurfaceAcceleratorTransformSurface`, matched by name), registered on `IOResources` with the capability dictionary `IOSurfaceAccelerator.framework` reads; the transform of selector 1 (requests of `0x170` bytes) is a copy by the CPU with nearest-neighbour scaling, completed through the client's notification port; `dtvscaler=0` leaves it out. Without it every swap was cancelled and the frame stayed black. Under QEMU and on the Pi 5, the boot screen of tvOS reaches the display through it (`HIL_JOURNAL.md`, the entries of 06:50 and 08:20); the copy is tested on the host (`tests/test_dtv_scaler.py`) | Ours, from the ABI read in `IOSurfaceAccelerator` and QuartzCore of tvOS 16.6 (written by AGY Neon from a brief of Claude) |

On the board (2026-12-08, 06:07; `HIL_JOURNAL.md`, the entry of 01:30), from the root of the
card: `dtv gpu: ready` at boot +44.74 s, then `launchd` starts `dtv-v3d-clear`
(`tools/gpu/clear/`), which clears the 1920×1080 frame to `3080ff` through Mesa's gallium `v3d`
driver and our libdrm (`tools/gpu/dtvdrm/`): 7.8 ms with the wait on its fence, and the capture
of HDMI is that colour on every pixel sampled. The driver polls; it takes no interrupt yet, and
the core's line was read pending at SPI 249 (Q57). What remains for gate G2b is a Metal device
over Mesa that the Metal of tvOS 16.6 accepts (`NEXT_TASK.md`, step 5).

## Planned series (the numbers are those of the plan)

A row takes the next free number of the applied series on the day it lands: 0043 was this row's
number and landed as the mockfs patch above. The numbers below are names for the rows, used by
`NEXT_TASK.md`, `STATUS.md` and `docs/ai-handoff.md`; they are read as "the row 00NN of the plan".

| Plan | Patch | Depends on | Purpose | Ported from |
| 0043 | An `IOInterruptController` over the GIC | 0041, 0042 | a driver of IOKit owns an `IOInterruptEventSource`: the controller registers under the name `IODTMapOneInterrupt()` looks up (`IOInterruptController%08X`, the `AAPL,phandle` of `gic`: `iokit/Kernel/IODeviceTreeSupport.cpp`), reads the three cells itself (the base class takes its vector number from the first, the type), and masks at the GIC while a work loop defers; every device node of the ADT carries `interrupt-parent` and `interrupts`. A driver built into the kernel needs none of it today: `pe_gicv2_configure()`, `pe_gicv2_install()`, `pe_gicv2_enable()` | Inokinoki 0040 (`BCM2711GIC.cpp`), read: it registers under a fixed name that the tree mapping never looks up and writes `GICD_IGROUPR` |
| 0044 | Secondary CPUs | 0035, 0036, 0041 | An `IOCPU` for BCM2712 (the kernel links the generic ones of `IOCPU.cpp`), PSCI `CPU_ON`, IPIs; `cpus=` above 1 | ios-sweet 0018, 0065, 0078; Inokinoki 0023 (the boot CPU as an `IOCPU`); xnu-on-pi, read: PSCI `CPU_ON` through a trampoline of the loader, the boot CPU registered first |
| 0045 | SHA-1 and SHA-384/512 without the crypto module | 0026, 0033 | `corecrypto_sha1.c` and `corecrypto_sha2.c` still read the table the module never registers. **Landed in part on 2026-12-06, as patch 0045:** the SHA-1, ours from FIPS 180-4. SHA-384 and SHA-512 remain: written and checked on the host the same night (41,670 digests against CommonCrypto), not in the tree, for no boot has asked for them; the file and its test are beside the IPSW, in `notes-t3/sha512/` of `~/dev/darwintv-apple/` | ios-sweet 0032, 0033 (BearSSL); Inokinoki 0028, 0029  |
| 0046 | Apple's user-side libpthread | 0022 | Threads were exercised through the kernel's ABI alone; Apple's libpthread needs headers the public SDK lacks | ios-sweet 0019  |
| 0047 | a writable root | 0034 | The RAM-disk root is read-only and FAT gives every file one mode. **Landed in part on 2026-12-07 as patches 0057 and 0058**, for a root on a RAM disk only (`dtv_root_rw=1`): under QEMU `containermanagerd` answers `backboardd`, which then stays up and presents. On a root of a disk `launchd` stops the boot before (Q70), and on a root nobody can write to `backboardd` still aborts on its shared system container (Q71). **0063 and 0064 on 2026-12-07, for the root of the card:** with `dtv_cow=1` the disk of 0049 keeps what is written in memory and never writes the card, and with `dtv_root_rw=1` the kernel mounts that root read-write. Under QEMU, on the root of a disk that holds the system keybag of Q94 and the mount program of Q70, `launchd` runs its boot tasks past `keybag` and `tzinit`, which a read-only root stopped (`docs/facts.md`, "The root of the card writable in memory") | ios-sweet 0029 (unsealed root), 0031 (`rootrw=1`), 0052 (atomic renames) |
| 0048 | entropy from the board | 0036 | A PRNG fed by the board, in place of the seed the loader builds | xnu-on-pi `b80a4ff`, read: the RNG200 protocol, an `entropy-source` node and the kernel reader |
| 0049 | SDHCI | 0041 | microSD block device; no QEMU model, hardware only. Since 2026-12-07 the route of G1c: the daemons that draw link the whole cache of dyld (1.59 GiB), more than the ramdisk of the firmware carries. G1b was passed without it, by a root of 616 MiB that the firmware reads from the card (`docs/facts.md`, "The root of tvOS from the card"). **Landed on 2026-12-07 as patches 0049, 0050 and 0061**: under QEMU the card is `disk0` with its MBR slices and `rd=disk0s2` mounts the second partition, behind a fake host; on the board (13:46), the card is identified at boot +44.44 s, `TVOS` is the root at +44.64 s and `launchd` says `hello` at +53.02 s; the driver reads at 4.01 MiB/s, one block by CMD17. **M4 begun on 2026-12-07 with 0067:** runs of up to 128 blocks by CMD18 with Auto CMD12, still by PIO: on the board `backboardd` opens the display at boot +82.92 s instead of +266.35 s; DMA and the high speed remain (`docs/facts.md`, "The disk of DarwinTV and its driver"). What follows `hello` is the boot task `mount -P 1` of `launchd` on a root that is not a restore environment: Q70 | Inokinoki 0038 (`bcm2837_sd.c`: the controller of the Pi 3 and 4, not the Pi 5's)  |
| 0050 | HFS+ | 0049 | tvOS root mount; `bsd/hfs` is not in the published tree. **Landed otherwise on 2026-12-06:** Apple's HFS+ of the kernelcache, prelinked by the kit with no kext but the kernel interfaces, mounts a volume of ours as the root under QEMU, and 0043 lets `vfs_mountroot()` reach it ("The HFS+ of the cache on a root of ours"). What remains of the row is a block device and a root of tvOS for the board; a pruned copy of the system volume is the root under QEMU ("Apple's launchd on a root of tvOS") | ios-sweet 0026; Inokinoki 0035 (both read; neither ported) |
| 0051 | launchd and the shared cache | 0034, 0036, 0050, 0054, 0055 | Apple's userland from a tvOS IPSW, on the HFS+ root of 0047, with the entitlements of 0051 and the policy of 0052 first. **Landed on 2026-12-06 as patches 0044 to 0047:** Apple's `launchd` is process 1 under QEMU and starts the daemons of tvOS (gate G1a). What remains is what the daemons ask of the kernel: 0054 to 0056 below | ios-sweet 0029, 0031, 0052 for the root; 0059 and 0061 for the identity and the display size |
| 0052 | Display | 0051 | `MiniIOSurface`, `MiniIOMobileFramebuffer` (adapted). **Landed on 2026-12-07 as patches 0051 to 0055**: under QEMU, on a RAM root that userland can write to (0057), the two services start, are found and opened, and `backboardd` swaps and presents; the frame is black while `PineBoard` waits on the data migration (Q76, Q77). On the board (14:42), with the loader that describes the framebuffer of the firmware: the two services start and the four bands of the service are on the capture of HDMI; userland does not reach the display there, the root of the card ending the boot before (Q70) | ios-sweet 0046, 0056; Inokinoki 0047 to 0049  |
| 0053 | HID | 0052 | `IOHIDFamily` + UART-injected events | ios-sweet 0058  |
| 0054 | AMFI with entitlements, and AppleKeyStore | 0029 | ios-sweet 0035, 0036 and 0038 replace our 0029, which refuses every entitlement: Apple's launchd needs some. **Landed in part on 2026-12-06, as patch 0047:** AMFI with entitlements and the platform binaries. **0059 on 2026-12-07:** the table answers `csops` with the XML entitlements and refuses the DER ones: two hooks were null, and a `csops` on an entitled process jumped to address 0 at 331 s. **0062 on 2026-12-07:** AppleKeyStore, a store of ours in software (ios-sweet 0038, MIT, with the part of 0043 and of 0055): it says on the console that it is software, and `dtv aks:` names each call; under QEMU 285 calls of 287 are answered, from 25 processes, and the data migration ends no more than without it: it stops on `tccd` (the root image of QEMU), then on `accountsd` (Q76, Q87, Q88). **0068 on 2026-12-08:** an `IOWatchdog` of ours, which arms nothing (ios-sweet 0040, 0045, MIT): `watchdogd` no longer dies (Q62) | ios-sweet 0038, 0040, 0045 (AppleKeyStore and watchdog stand-ins) |
| 0055 | a sandbox policy | 0054 | Apple's userland expects one where our kernel has none. **Landed on 2026-12-06 as patch 0048.** `PRIV_WORK_INTERVAL` (0064) remains | ios-sweet 0050, 0064 (the permissive policy and `PRIV_WORK_INTERVAL`) |
| 0056 | crash reports with a reason | 0051 | Apple's daemons die with a reason that the serial line must show: the bench has no other channel. **Landed on 2026-12-07 as patch 0056:** `dtvcrash=1` prints on the console a crash with its backtrace and the strings of the heap of a process (`dtvcrashscan=`), off by default; the sampler of 0060 (`dtvsample=<names>`) says where a process waits | ios-sweet 0043, 0044, 0066 |
| 0057 | AES without the crypto module | — | `g_crypto_funcs` is still NULL on ours; their kernel died in `tcp_init` and on `lo0` without it | ios-sweet 0020 |
| 0058 | a clean restart | 0019 | `PSCI_SYSTEM_RESET` in the `haltRestart` of our expert: the only restart path the reference has for BCM2712, and a clean reboot for the bench | xnu-on-pi, read |
| 0059 | what Apple's daemons ask of a root without a key store | 0054 | **Landed on 2026-12-07 as patches 0065 and 0066:** a class of data protection asked of a volume without content protection is answered as done (0065: `installcoordinationd` died of `ENOTSUP`), and with one CPU the walks of the secondary per-CPU slots are empty (0066: the first drain of the mbufs read an address of nothing, at boot +374 s under QEMU, once the daemons of the interface ran). With them and a root whose owners are those of the system volume (`tools/tvosroot/hfsowners.py`), the data migration no longer stops `PineBoard` (`docs/facts.md`, "The root of the card writable in memory") | — |

The column "Ported from" names the patch of `ios-sweet` (MIT) or of `Inokinoki/xnu-bcm2711-hackintosh"`
(Apache-2.0, on our tag) that answers the row, or what is read in `xnu-on-pi` and written again
([ADR 0010](decisions/0010-port-from-the-ecosystem.md)); `—` means that none was found.
The notes of 2026-12-06 under `docs/research/` describe each one.

Console input is not in the table: the boot argument `serial=3` starts the kernel's own reader of
the UART (`docs/facts.md`, "Console input on BCM2712").

This plan changes with what each boot shows; the dependency order is the part to keep. What a
boot shows about the core itself (no PPL on this core, for instance) is fixed as it appears.

The microSD slot is on the SoC, not behind RP1: `sdio1` at `0x10_00fff000` on SPI 273, bound in
Linux by `sdhci-brcmstb.c`. So 0047 needs driver interrupts (0041) and nothing from PCIe. RP1
(USB, Ethernet, the 40-pin header) is a device of the third PCIe root complex and is not in the
table; its map is [the research note of 2026-12-06](research/2026-12-06-pi5-storage-pcie-rp1.md).

## Backport reference

The newer `tansanrao/xnu` branch **`xnu-on-pi`** (head `0c7ff382`) has a BCM2712 port. Its 23
port commits sit on `xnu-12377.121.6`, one kernel generation past our pin (the "merge base
`xnu-8796.101.5`, 33 ahead / 2 behind" of GitHub's compare view counts the 10 release snapshots
in between), it uses **4 KiB** pages, and it uses an **IOKit** GIC driver. Treat it as a reference
for files and hardware sequencing, not as a cherry-pick source. See
[ADR 0009](decisions/0009-bcm2712-backport.md).

## Interrupt path

The pexpert **GICv2** path exists: patch 0021 brings the interrupt of the timer, and 0041 gives
the entry of the IRQ every shared peripheral interrupt, with the console as the first client
(0042). A driver built into the kernel takes its own through `pe_gicv2_configure()`,
`pe_gicv2_install()` and `pe_gicv2_enable()` (`pexpert/pexpert/arm/gicv2.h`): its handler runs
with the interrupts masked, on the boot CPU, before the end of interrupt, and may not write the
console. The IOKit controller that a kext would need is planned (0043 in the table); the choice
of [ADR 0009](decisions/0009-bcm2712-backport.md) stays open until the SDHCI or the display
lands.

## Rules

- One logical change per patch; no mixed refactors.
- Export with `git -C third_party/xnu format-patch -1 --stdout > patches/NNNN-name.patch`.
- Name `NNNN-short-description.patch`.
- `scripts/apply-patches.sh` must apply the whole series to a fresh checkout.
- Patches derived from XNU are APSL-2.0; keep Apple's notices.
- Do not add a 175 MB XNU tree to git.
- Keep a `.patch` byte-exact. A unified diff has blank context lines made of one space, and no
  editor or hook may strip them: `.pre-commit-config.yaml` keeps `trailing-whitespace` and
  `end-of-file-fixer` out of `patches/`. Export, never retype.
- If a patch changes a documented fact, update `docs/facts.md`.

## Validation

```sh
scripts/fetch-xnu.sh
scripts/apply-patches.sh
scripts/build-xnu.sh            # macOS and Xcode only: the series has to compile too
```

CI's `XNU patches` workflow applies the series on Linux. Nothing compiles it there: a build is a
macOS job, which does not exist yet (`docs/building-xnu.md`).
