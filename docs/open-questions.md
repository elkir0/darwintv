# Open questions and research backlog

Each item has a priority, a reason, and a concrete way to answer it. When it is answered, move the
fact to `docs/facts.md` with a confidence level and close the item here.

## P0 — before the first hardware boot

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q1 | What is the actual debug UART clock and maximum reliable baud? | The DTS says 9.216 MHz; the real firmware clock and signal integrity may differ | Loopback at 115200/460800/576000; measure with a scope if possible; update `facts.md` |
| Q2 | Does the Raspberry Pi Debug Probe support 460800/576000? | Determines the recovery/kernel transfer speed | Loopback test on `/dev/ttyACM0`; `stty -F /dev/ttyACM0 460800`; update `facts.md` |
| Q4 | What are the firmware `/memory` and `/reserved-memory` ranges? | The loader must not hand reserved regions to XNU | Dump the DTB from the firmware or a Pi 5 Linux boot; parse with `dtc`; update `facts.md` **2026-12-06, from the loader on the Pi 5: `/memory` is `0x0+0x3f400000` and `0x40000000+0xc0000000`; reserved `0x0+0x80000` and `0x3fd23240+0x37` (`docs/facts.md`, "Memory as the firmware describes it"). The kernel is given the first bank alone: Q37.** |
| Q7 | Does the Pi 5 EEPROM TFTP boot fetch `config.txt`, `kernel8.img`, the DTB and `ramfsfile`? | The network-boot loop depends on it | `tcpdump -i <interface> port 67 or 69` during a network boot; update `docs/network-boot.md` |
| Q8 | Does the Pi 5 firmware honor `TFTP_PREFIX` for `config.txt`? | Determines the TFTP directory layout | Try `TFTP_PREFIX=1` with `darwintv/`; if not, root layout |
| Q9 | Does XNU accept the ADT and boot args of this loader? | The first real XNU milestone | **Under QEMU `virt`, yes: banner, then the platform panic (2026-12-05).** On the Pi 5: first network boot; serial banner |
| Q10 | Does the A76 accept the 16K XNU build and non-PAC code? | The Pi 5 is ARMv8.2, not Apple silicon | **Under QEMU's `cortex-a76`, to `bsd_init` (2026-12-05).** On the Pi 5: check for PAC/illegal-instruction faults |
| Q32 | What is `CTR_EL0` on the bench Pi 5? | The kernel hard-codes 64-byte cache lines for `BCM2712` (`MMU_CLINE 6`, patch 0015); QEMU's model answers `0x8444c004` | The loader prints `ctr:` on the first boot; if bits [19:16] or [3:0] are not 4, fix the board header **Answered 2026-12-06: `ctr: 0x9444c004`, 64-byte lines, as the kernel assumes (`docs/facts.md`, "Cache line and ID registers").** |
| Q33 | Does the kernel run Secure or Non-secure on the Pi 5, and does the timer's interrupt reach it? | The GICv2 driver (patch 0021) writes the same registers for both views, by the book; only the board can say which view it gets | First boot with `build/xnu-pi5/payload.step2.bin`: the kernel's GIC line, then whether the boot passes the points that wait on the timer. A timer taken as a FIQ would end in `sleh_fiq` |
| Q34 | Does the Pi 5's core report PAN (`ID_AA64MMFR1_EL1.PAN`)? | The kernel now declares it for `BCM2712` (patch 0030), from the Cortex-A76 manual and QEMU's model; if the core did not have it, every copy to or from a process would be wrong | The loader prints `mmfr1:` on the first boot: `ID_AA64MMFR1_EL1`, whose PAN field is bits [23:20] (0: not implemented, 1: PAN, 2: PAN with S1E1R and S1E1W); or boot `payload.step3.bin`: without PAN the first syscall of process 1 would hang as it did under QEMU before the patch **Answered 2026-12-06: `mmfr1: 0x0000000010212122`, PAN = 1 on the bench unit (same row).** |
| Q35 | Why does IOKit matching never complete on BCM2712? | Two 30 s waits per boot come back empty although the platform expert exists; no driver will match while this lasts | Breakpoints on `IOService::waitForMatchingService` and on the expert's `start`/`registerService` under QEMU; check what the matching dictionary asks for |

## P1 — first XNU bring-up

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q11 | Should the first interrupt path be `pe_gicv2.c` or the IOKit `BCM2712InterruptController`? | GIC/timer is the hardest early driver; the prior-art branch chose IOKit | Start with `pe_gicv2.c` for timer/console (ADR 0009), then evaluate the IOKit driver for SPI/userland. **The pexpert path is in (patch 0021: the timer, as an IRQ, under QEMU); the IOKit controller remains to be done for the SPIs** |
| Q12 | Is GIC INTID 27 (DT PPI 11) the virtual timer on the Pi 5? | XNU's rtclock needs it | Read `GICD_ISENABLER`/timer; test timer ticks; verify `CNTFRQ_EL0`. **Under QEMU, yes: deadlines of 10 and 20 ms are served on time (2026-12-05). On the Pi 5: see Q33** |
| Q13 | Does PSCI `CPU_ON` work through the Pi 5 TF-A? **Closed 2026-12-08: yes.** With `cpus=4` the kernel's `DtvCPU` (step 1e) starts the cores at MPIDR `0x100`, `0x200` and `0x300` by `smc` (`0xC4000003`), each call answering 0 (`logs/uart_20261208-221402.log`, `-222653.log`; `docs/facts.md`, "PSCI CPU_ON on the board"). | SMP is deferred, but needed later | `smc` call test from the loader; start secondary cores **2026-12-06:** xnu-on-pi starts the secondary CPUs of the Pi 5 through PSCI, from a trampoline its loader installs (the same notes, the commits `2699f75` to `f41618e`). A fact of their board: a lead for ours until the bench shows it. |
| Q14 | Does the PL011 console work on the Pi 5 with the firmware's divisor? | The console is the primary debug channel | **Under QEMU `virt`, yes (patch 0014, 2026-12-05).** On the Pi 5: serial banner; test RX |
| Q15 | What is the correct `arm-io/ranges` and `soc` base for the ADT? | The serial/GIC nodes are offsets from it | **The rule is settled (2026-12-05): XNU adds the parent address of `/arm-io` (second word of `ranges`) to every `reg`; `docs/facts.md`, "SoC base".** On the Pi 5: `0x107c000000` from the DTS, confirmed by the banner on the UART |
| Q16 | Which of the two Linux SD behaviours does the Pi 5 SD slot need? **Partly answered 2026-12-06:** `cfg` is the second `reg` region of `sdio1`, `0x10_00fff400` (0x200); `busisol` and `lcpll` were `reg-names` of the `rpi-6.6.y` node and are gone from the branch that built the firmware DTB (`lcpll` survives only in the SD Express path, which the Pi 5 tree cannot reach); the driver is `sdhci-brcmstb.c`, not `sdhci-of-dwcmshc.c`; it writes four `cfg` registers (`docs/research/2026-12-06-pi5-storage-pcie-rp1.md`, sections 6.2 and 6.6) | The microSD root depends on it | On hardware, with the SDHCI patches (0049 and 0050: the row 0049 of `docs/patches.md`): read the capabilities register at `0x10_00fff040`, apply the four `cfg` writes of section 6.2, and compare with mainline v7.3 on a Pi 5, which runs the slot without the clock callback and the command-queue write. **Read on the board on 2026-12-06 at 10:16, with the DarwinTV card in the slot (`logs/uart_20261206-101548.log`):** `SDHCI_CAPABILITIES` `0x55eec832`, `SDHCI_PRESENT_STATE` `0x1fff0000`, `SDHCI_HOST_CONTROL` `0x2`, `SDHCI_POWER_CONTROL` `0xf`, `SDHCI_CLOCK_CONTROL` `0x207`, `SDHCI_INT_ENABLE` `0x77ff003f`, `SDHCI_SIGNAL_ENABLE` 0, `SDHCI_HOST_VERSION` `0x1002`, `SDIO_CFG_CTRL` `0x40003c03` and the three other `cfg` registers zero (`docs/facts.md`, "microSD controller as the firmware leaves it"); nothing is signalled, and the SD clock runs at 12.5 MHz (`CLOCK_CONTROL` `0x207`: **corrected on 2026-12-07**, the bits had been numbered from 1, which read the clock as disabled); the driver sets its own clock (Q67, Q68) |
| Q17 | Does the firmware framebuffer mailbox path work under XNU? | The tvOS UI needs a framebuffer | Mailbox `FB_ALLOCATE`/`FB_GET_INFO`; test a solid color |
| Q18 | What is the exact `/product` identity of `AppleTV5,3`? | `MobileGestalt`/`PineBoard` need it | Extract `DeviceTree.j42dap.im4p`, decompress the ADT, read `/product` **2026-12-06: the records of `DeviceTree.j42dap.im4p` are decoded (`docs/ipsw.md`): `target-type` `J42d`, `target-sub-type` `J42dAP`, `compatible` `J42dAP`, `AppleTV5,3`, `AppleARM`, `model` `AppleTV5,3`; `board-id` and `chip-id` are empty in the file (`0x34` and `0x7000` per `Restore.plist`). `/product` is not in the file: it is built at boot.** |
| Q40 | Does tvOS 16.6 reach its home screen on a Pi 5? | The goal of the tvOS route | **Answered 2026-12-14: the home screen is reached on the board** ([proofs](proofs.md)). What answers the activation question is outside this repository ([ADR 0010](decisions/0010-downstream-hil-lab.md)), which carries none of it |
| Q49 | What entropy can the Pi 5 give the kernel's PRNG? | The seed is worth what `/chosen/random-seed` and the timer samples are worth; nothing measures them on this board. **Read 2026-12-06 11:20: the firmware's tree carries `/chosen/rng-seed` (64 bytes) and `kaslr-seed` (8 bytes)** | Measure the jitter of `CNTVCT_EL0` samples from the loader; find the hardware RNG of the SoC in the firmware device tree before citing any address |

## P2 — tvOS and long tail

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q19 | Is the tvOS 16.6 userland arm64 or arm64e? | PAC would fault on A76 | Inspect the dyld shared cache and a few binaries with `otool`/`lief`/`ipsw` |
| Q20 | What are the APFS volumes inside `096-56462-077.dmg`? | The HFS+ root build needs the system/data layout | Decompress the UDIF; `apfs-fuse`; list volumes |
| Q21 | What does the shell require from IOKit (display, HID)? | The UI will crash-loop without them | `launchd` logs, `dyld` traces, `ios-sweet`/HakiOS analogues |
| Q22 | Which daemons must be disabled for the Pi 5? | Avoid crash loops and slow boot | Compare `ios-sweet` `sweet-root-tweaks.py`; test |
| Q23 | What is the RP1/PCIe topology for USB/Ethernet/GPIO? **Partly answered 2026-12-06:** RP1 is PCI device `1de4:0001` on `pcie2` (`0x10_00120000`); its peripherals are at CPU `0x1f_00000000` plus their RP1 offset (USB0 `+0x200000`, USB1 `+0x300000`, Ethernet `+0x100000`, GPIO `+0xd0000`); its 61 interrupts are MSI-X writes to `mip0` (`0x10_00130000`), which raises GIC SPIs 128 to 191 (`docs/research/2026-12-06-pi5-storage-pcie-rp1.md`) **2026-12-08:** with `pciex4_reset=0` in `config.txt` the bootloader leaves the link to RP1 up and PERST# released at the handoff (`docs/facts.md`, "PCIe 2 with `pciex4_reset=0`"), so a kernel can inherit the link instead of training it; RP1's configuration space, BAR1 and `mip0` are not read yet (ADR 0014). | M6 input/network | On a Linux Pi 5: `sudo lspci -vv` for the bus and device numbers, the BAR sizes and the MSI-X table, `dmesg` for "link up", and `/proc/interrupts` for the SPI of each RP1 interrupt. From the loader on hardware: read `0x10_00124068` to learn whether the firmware leaves the link up. **Read on the board on 2026-12-06 at 10:16:** `PCIE_MISC_PCIE_STATUS` `0x1e080`: root complex mode, `DL_ACTIVE` and `PHYLINKUP` clear, so the link is down and `PERSTB` is clear; the windows the firmware left are not those Linux programs (`docs/facts.md`, "PCIe 2 as the firmware leaves it"). Our driver does the whole setup |
| Q24 | Is V3D/VideoCore VII feasible under XNU? | GPU acceleration | Mesa V3D driver, Linux DRM; long-term |
| Q25 | What is the legal boundary for the tvOS userland? | Avoid distributing Apple files | `NOTICE`, `THIRD_PARTY_LICENSES.md`, `docs/tvos.md`; not legal advice |
| Q26 | Can PSCI `CPU_ON` start cores that the loader parked in `wfe`? **Closed 2026-12-08:** the question does not arise: the secondaries never enter the loader (`secondaries entered: 0`); the firmware's TF-A holds them, and `CPU_ON` starts them at the kernel's entry (`docs/facts.md`, "PSCI CPU_ON on the board"). | SMP is deferred, but the parked-core model may block it | Test on QEMU/Pi 5; compare with TF-A held state; update `docs/boot-flow.md` **Read on the board 2026-12-06 10:58:** `/psci` says `smc` (`arm,psci-1.0 arm,psci-0.2`), the cores are `0x0`, `0x100`, `0x200`, `0x300`, and no secondary enters the loader (`secondaries entered: 0`). |
| Q27 | Which closed kexts/services are required by tvOS (AMFI, Sandbox, AppleKeyStore, etc.)? | The plan stubs security, but the exact dependency set is unverified | Read `launchd`/`dyld` failures, `ios-sweet`/HakiOS stubs; add to `docs/open-questions.md` and patches |
| Q28 | Should the BCM2712 port be backported to `xnu-8796.141.3` or repin to `xnu-on-pi`? | The prior branch diverges (merge base .101.5), uses 4K and IOKit GIC. Correction 2026-12-05: `xnu-on-pi` is 23 commits on top of `xnu-12377.121.6` (the "33 ahead" counts 10 release snapshots), so a backport carries every hunk across one kernel generation | ADR 0009 chose backport; revisit only if backport cost is prohibitive |
| Q29 | What is the ARM generic timer frequency (`CNTFRQ_EL0`)? | The DTS has no timer frequency; the ADT currently assumes 54 MHz | The loader prints it as `cntfrq:` (commit e71bbcd) and patches `timebase-frequency` from it (commit 71ec6ec); run it on the board, then update `facts.md` and the ADT/payload **Answered 2026-12-06: `cntfrq: 0x337f980`, 54 MHz (`docs/facts.md`, "Timer frequency").** |
| Q30 | Does Pi 5 TFTP firmware load `bcm2712-rpi-5-b.dtb` from the TFTP tree? | The loader needs the firmware DTB for `/memory` | Add the DTB to the TFTP tree; `tcpdump`; serial `dtb:` pointer **2026-12-06: yes. With the PXE vendor option in the DHCP offer, the firmware fetched `bcm2712-rpi-5-b.dtb`, `config.txt`, `pieeprom.sig`, `kernel8.img` and `payload.bin` from the PiKVM (`HIL_JOURNAL.md`, entry of 2026-12-05 23:20).** |
| Q31 | What is the measured TFTP time for a 15 MB payload? | Stop-and-wait TFTP is not line-rate; current docs have no measurement | Measure after the first network boot; update `docs/network-boot.md` and `docs/facts.md` **2026-12-06: `payload.bin` of 10,269,552 bytes took 2.94 s over the direct Ethernet link (same entry).** |

## P3 — the root for tvOS: the gates of Road B (2026-12-06)

Road B prelinks the kexts of the IPSW's kernelcache and boots the system volume as it is; the
gates are those of [ADR 0011](decisions/0011-the-root-for-tvos-two-roads.md), the measurements
those of [the study](research/2026-12-06-tvos-root-two-roads.md). Gates B0 and B1 were run on
2026-12-06: `docs/patches.md`, "The kit on the host" and "Under QEMU (gate B1)".

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q41 | Does a kernel prelinked with this cache start on BCM2712? | Decides the road | B0 on the host, then B1 under QEMU |
| Q42 | Do kexts built on `xnu-8796.143.1` agree with the structures of our `141.3`? | The source of 143.1 is not published | Only a boot: a fault in a path of `com.apple.kpi.private` closes Road B |
| Q43 | What does APFS do without a root hash, and with `UF_COMPRESSED` files? | B2 | A block driver under QEMU, the raw system image, the serial log |
| Q44 | Does `AppleARMPE` (`IONameMatch` `AppleARM`) take the expert from ours? | The closure of AMFI brings it | Drop its personalities, boot |
| Q45 | Does the closed AMFI run anything outside the trust caches? | Our helper programs cannot be signed | Boot with the four trust caches of the IPSW |
| Q46 | Is the HFS+ of ios-sweet and of Inokinoki case-sensitive only? | The root image of Road A | Read ios-sweet 0026 and Inokinoki 0035 |
| Q47 | Which name passed to `hdiutil create` gives a journaled, case-sensitive HFS+? | ios-sweet journals its root | Try the names; `diskutil info` |
| Q48 | Does `/private/var` need a data volume? | The system volume holds a skeleton | Read `096-56456-077.dmg` (Q20) |
| Q51 | Which root sets beyond APFS can the kit emit? | Road B needs AMFI, sandbox and AppleKeyStore, and every set with `AppleSEPKeyStore`, `IOMobileGraphicsFamily` or `AppleARMPlatform` stops in `com.apple.kec.Libm` | Read `instruction_inventory()` and its list of known inline data in `emit_prelink.py` at `com.apple.kec.Libm` `__TEXT_EXEC+0x11cc`; add the range in a fork or upstream; run the ten-root set again |
| Q52 | Does a prelinked image of the kit boot, and does a kext of the cache run on our kernel? | Gate B1 of ADR 0011; the kernelcache is built from `xnu-8796.143.1` | **2026-12-06:** yes since patch 0040 (12:10: the shell was reached and every kext refused; 12:34: a kext runs its module start). The gate then stopped on four demands of `/chosen` in a row, three answered from the tree of the IPSW; the fourth is Q53 |
| Q54 | Why do the trees give the console UART SPI 121 where the board answers at 120, and what does Linux count there? | A driver of the console follows the board today (`Board.uart_spi`); the other numbers of the trees (SDHCI 273, the display 97) rest on the same trust | On the same board, under Raspberry Pi OS: `cat /proc/interrupts` before and after typing on the serial line. The line of `uart-pl011` carries the GIC ID: 153 says the trees are right under Linux, and the firmware routes the line otherwise for a bare kernel (then find how); 152, or no count, says the trees are wrong for this board revision, and every number of a tree is read on the board before a driver trusts it |
| Q55 | Is the kernel in the Secure state on the bench? | Decides whether a write of `GICD_IGROUPR` can move an SPI to Group 1, and how a driver of IOKit will take one | In the kernel, at the end of `pe_gicv2_init()`: write 1 in bit 1 of `GICD_CTLR` (`EnableGrp1`, writable from Secure only: ignored from Non-secure, where the bit reads 0) and read it back: 1 says Secure. Print the answer with the line of the controller |
| Q56 | Is the GPU of the bench alive at the clock the EEPROM bootloader leaves, with no `start4.elf`? **Closed 2026-12-08: yes.** The firmware of the EEPROM answers the mailbox with no `start4.elf`; it leaves the power domain up and the reset deasserted, the clock reported off at 500 MHz (about 1,150 MHz measured); after `SET_CLOCK_STATE {5, 1}` and the SMS, the GPU answers: version 71 (`docs/facts.md`, "The GPU of the bench as the firmware leaves it") | Its clock is a clock of the firmware (`firmware_clocks` 5), and the network boot loads no firmware: the answer decides whether a driver of the GPU needs `start4.elf` and a change of the boot path | From the loader, where a fault costs one cycle and never the kernel: read the identification registers of the hub (`0x10_02000000`), once, after checking that the PM block powers the domain by default. Then time one job at that clock, and again after a boot that loads `start4.elf` (`docs/research/2026-12-06-gpu-through-mesa.md`) |
| Q57 | Are the two interrupts of the GPU where the tree puts them, SPI 250 and 249? **Closed 2026-12-08: yes.** The core's is SPI 249 (INTID 281), read pending at the end of a render on the board; the hub's is SPI 250 (INTID 282), read pending after a job of the TFU at 20:08 (`docs/facts.md`, "The interrupts of the GPU") | The first driver of the GPU; the trees were wrong for the console (Q54) | With a job that ends by interrupt: read the pending bits of INTIDs 282 and 281 at the Distributor before the handler acknowledges, and type the numbers as the console's were read |
| Q58 | Does a device of the Pi 5 reach the RAM at its physical address through the IOMMU, or must it be mapped? **Answered for the GPU 2026-12-08: it reaches the RAM at its physical address, through its own MMU only** (it read its lists and page table and wrote the HDMI framebuffer where the processor put them; `docs/facts.md`, "The GPU's path to memory, on the board"). Other devices are not read | The GPU reads the surfaces that the processor wrote; a driver that assumes one answer and gets the other corrupts memory | Under Linux on the card: the IOMMU group and the domains of `v3d` (`/sys/kernel/iommu_groups`). From our kernel: the GPU reads a pattern the processor wrote and returns its checksum |

## P2 — Apple's launchd and the daemons of tvOS (2026-12-06, night)

Gate G1a is passed under QEMU (`docs/patches.md`, "Apple's launchd on a root of tvOS"), and gate
G1b on the Pi 5 (2026-12-07: `docs/facts.md`, "The root of tvOS from the card"). What the boot
still shows, in the order in which it stops things:

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q60 | Who makes the root with root's account? **Answered for an image on 2026-12-07, night:** `tools/tvosroot/hfsowners.py` writes the owners of the system volume into the catalog of an unmounted image, as a plain user (`docs/facts.md`, "The owners of the system volume written into an image by a plain user"); the card needs the same pass on its raw device, which asks for root's account on the Mac | Every file of the present root belongs to the user who copied it; the kernel reports them all as root's (patch 0046), so `mobile` has no file of its own, and tvOS keeps its data under `/private/var/mobile` | Build the image once with root's account on the Mac (`chown -R 0:0` in the mount, then the owners of the volume): the rule of 0046 stays unused, since the root directory is root's |
| Q61 | What do `PineBoard` and `backboardd` need to stay up and to draw, and why do `locationd`, `mediaserverd` and `bluetoothuserd` crash in loops? | They draw the interface of tvOS (G1c). With the sandbox policy (0048) the first two start under QEMU and do not stay; the others crash 80, 52 and 28 times in five minutes | The crash reports in the kernel (ios-sweet 0043, 0044, 0051, 0066) to learn why they leave, then `IOSurface` and `IOMobileFramebuffer` in software (ios-sweet 0046, 0056; the rows 0047 and 0052 of the plan). `Setup.app`, `mobileactivationd` and `PineBoard` are read, never written to: Q40 asks before any local state |
| Q62 | The watchdog: a store of ours, or nothing? **Closed on 2026-12-08: patch 0068, an `IOWatchdog` of ours that arms nothing; under QEMU `watchdogd` no longer dies** | `watchdogd` finds no kext `IOWatchdog` and leaves, 29 times in five minutes; it no longer stops the boot, its key `_PanicOnCrash` being renamed in the root, but it will ask again as soon as a root keeps its key. **2026-12-07, night:** booted with `launchd_unsecure_cache=1`, `launchd` reads the job cache `System/Library/xpc/launchd.plist`, where the key stayed: the third death of `watchdogd` panicked the kernel (`logs/qemu_20261207-s4c-g-unsecure-cache.log`); `nopanic.py` renames it there too, and `wdt_test=no_user_checkin` does not help (`watchdogd` looks for its service first: `-s4c-h-wdt-test.log`). **The store landed on 2026-12-07 as patch 0062** (ios-sweet 0038, MIT): it says on the console that it is software, and userland takes it; the watchdog remains | ios-sweet has 0040 (an `IOWatchdog` with no hardware behind it) and 0045. The board has no watchdog in the tree that we know: a store of ours must say so, as theirs does; nothing may claim a hardware watchdog (`AGENTS.md`). **Since 2026-12-07:** the data migration of tvOS stops at `KeychainMigrator` for want of a key store (Q76), so the store comes first: ios-sweet 0038 (MIT) is being ported as patch 0062; a second stand-in, with a whitelist of callers, is read in the OnePlus Pad 2 Pro port (BSD-2-Clause-Patent) |
| Q63 | What does `launchd` lack in `assertion failed: 99Z999: launchd + 66148 …: 0xffffffffffffffff`, and in `Unable to record system event. Result: -1 errno: 1`? | Neither stops the boot; the second follows each boot task, and may be the audit of the kernel refusing an event | `launchd + 66148` from the UUID of `launchd` in the shared cache (`dyld_shared_cache_arm64`), disassembled; the second by stopping the kernel on the entry points of the audit (`bsd/kern/kern_audit.c`) under QEMU and reading the error they return |
| Q65 | Which image does `xpcproxy` execute that no load command names? | The root that boots the board is 616 MiB, and the firmware reads it in 29.5 s: within half a second of what it allows over TFTP (Q66). A root by ranged stubs would be 250 MiB, with room for the files over 1 MiB that were left out and for more of tvOS; but with eight subcaches keeping the header of every image, the images of 64 KiB or less and 92 images of the closures of `launchd`, `xpcproxy`, `libcryptex_trampoline`, `libcryptex` and ten daemons, every `xpcproxy` dies at once on a page of text put to zero (`logs/qemu_20261207-g1b-ranged-c.log`) | The address of the page is in the log (`cs_invalid_page(0x…)`), but the slide of the cache changes at each boot and nothing prints it: (a) print the base of the shared region once from the kernel (a line of ours, beside `vm_shared_region_start_address()`), then name the image with the table of the images of the cache (`cachemap.py images`, beside the IPSW); or (b) bisect under QEMU, keeping the whole text of one half of the images of each subcache at a time. Then rebuild with `tools/tvosroot/dyldstub.py --keep`, and boot the board |
| Q66 | Does the firmware end a read from the card at 30 s, as it ends one over TFTP? **And does it take a `ramfsfile` of 2.5 GiB?** | The read of `payload.bin` of 682,967,040 bytes took 29.5 s and 29.4 s in two boots, 0.5 s under the limit seen over TFTP. If the limit holds there too, the root cannot grow by this route on this card, and a slower card would not boot. Under QEMU a root of the interface of 1,935 MiB (the whole cache, the applications, the frameworks) runs `PineBoard` and `backboardd` and 76 services: if the firmware reads 2.5 GiB from the card, about 110 s at the 23 MB/s measured, the interface comes by the ramdisk and G1c does not wait for the driver of the card | **Closed 2026-12-07 (fourth session), without a boot: the second part cannot be.** The ramdisk of the firmware has 653 MiB of room at `ramfsaddr=0x06000000`, under its device tree at `0x2efec200` (`docs/facts.md`, "The ramdisk of the firmware cannot hold the root of the interface"): a payload of 2.5 GiB would run over it, whatever the size of `BOOT`. The root of the interface comes by the card (Q70). The first part, the 30 s, stays unanswered: it matters only for a payload over 653 MiB, which this card cannot carry |
| Q68 | In which state does the firmware leave the card, and does CMD0 return it to the default speed? **Partly answered 2026-12-07 (13:46):** after CMD0 the card answers CMD8 and ACMD41 and reads at 25 MHz with no error | The firmware reads 682 MB in 29.5 s, 23 MB/s: the default speed by its rate. The driver resets the card by CMD0 and sets 25 MHz; a card left in the timing of the high speed by a CMD6 of the firmware would show CRC errors on CMD8 or ACMD41 | The first boots on the board (`dtv_sdhci:` lines); if errors show, a CMD6 to the default function, with M4 |
| Q70 | How does a boot go on when its root is on a block device? | `launchd` runs `/sbin/mount -P 1` as pid 3, and a non-zero exit panics the kernel, 0.3 s after `hello` (`docs/facts.md`, "The disk of DarwinTV and its driver") | The kernel side is patches 0049, 0050 and 0064; the shim of ours is `scripts/tvosroot-mount-shim.sh` (`dtv shim: mount -P answers 0`). What the boot tasks do past that point is outside this repository |
| Q71 | Why does `backboardd` get no shared system container while `containermanagerd` is up, and why does the daemon leave after each of its crashes? **Answered in part 2026-12-07:** on a RAM root that userland can write to (patch 0057), the daemon answers and stands, and `backboardd` goes on to the display | Under QEMU, with the services of the display (ios-sweet 0046, ported in a checkout of their own), `backboardd` aborts 17 times in 421 s on `-[NSURL initFileURLWithPath:]: nil string parameter`, thrown in BaseBoard after `Error getting shared system container`; the daemon is up when it asks and exits 0.1 to 1.1 s after each crash (`exit(0)`, "a dirty state"). `PineBoard` runs and waits. So the next wall of G1c is the container, not the display | A root that userland can write (row 0047: ios-sweet 0029, 0031, 0052): whether the daemon then answers and stands. The crash reports of ReportCrash and the store of `logd`, read from the RAM of the guest; the entitlement `com.apple.security.system-container` read in the signature of `backboardd`; a boot where `backboardd` is not started |
| Q72 | What does `backboardd` ask of the service of the display on tvOS 16.6, and is the service's guess right? **Partly answered 2026-12-07:** under QEMU it asks 16 selectors of the framebuffer and 5 of the surface root, creates four surfaces 1920x1080 BGRA and swaps, and does not crash in 1,000 s; the dot pitch, the swap record and the properties were accepted, not read. On the board (14:42) the pattern of the service is on HDMI with its colours and its order: the pixel word is `A R G B` in little-endian there too | The dot pitch (selector 28: 55, a guess), the swap record (0x46c bytes, taken from iOS 16.7), the properties `AppleTV`, `dfr` and `external`, and the order of the bytes of a surface (blue, green, red, alpha on the guest of QEMU) were not exercised: `backboardd` stopped before | The first `dtv fb: backboardd sel …` lines once `backboardd` reaches the display; on the board, `dtvfb_pattern=1` and the capture of the HDMI output |
| Q73 | Is `amfid` loaded on a root of tvOS? | No line of `launchd` names it in 421 s, and a daemon that evaluates the entitlements of a client may need it (Q71) | Its job under `/System/Library/LaunchDaemons` of the root, and its state under a `logd` that stands |
| Q74 | What is the value of `display-scale` on a device of Apple's? | The layout of the interface, in points against pixels. Ours is 1: at 0, `backboardd` dies on a display mode at a scale of 0; the tree of the IPSW carries the property with four zero bytes that iBoot fills | The layout at 1x on 1920x1080 points is the documented one for tvOS; on the bench, whether `backboardd` accepts the mode with 1 |
| Q75 | Why does the recovery of the journal of `lsd` take six minutes under QEMU? | Six minutes lost before the front end starts, on every boot: `lsd` sits in `performJournalRecovery` and `PineBoard` in `getServerStoreBlockingWithCompletionHandler:`. It is the first plugin of the migration: `com.apple.-0LaunchServicesMigrator`, of which `datamigrator` takes a precautionary stackshot after two minutes (`docs/facts.md`, "Why the data migration does not end") | The logs of `lsd` (a longer boot, so that `logd` writes its store), and the sampler of 0060 on `lsd` at a finer interval |
| Q76 | The data migration: how does the shell go past `checkInAndWaitForDataMigration:`? | `backboardd` holds the check-in of the shell until the migration ends; `com.apple.datamigrator` dies in a boot when it cannot finish | The migration is a step outside this repository; what the tree carries are the instruments that read it (`dtvsample`, `dtvcrashscan`, patches 0098 to 0101, 0111) |
| Q77 | Why is the frame black? | The first present is reached, but nothing is drawn on tvOS while the migration runs | The surface of `backboardd` read at a present (a sum of its bytes in the log); a boot after the migration |
| Q78 | Does Security read the XML blob when `csops` for the DER blob gives nothing? | With patch 0059 that is what every entitled process gets; nothing asked the DER blob in 1,000 s | `SecTaskCopyValueForEntitlement` in Security of the cache, or a probe in the guest |
| Q79 | The daemons that crash in loops: `tccd`, `watchdogd`, `accountsd` 95 times in 1,000 s, `triald` 89, `contextstored` 83, `assistantd` 79, `mobileactivationd` 78 | None stops the display today; they take the CPU. **Since the key store (2026-12-07, evening):** `tccd` 112 times on the image of QEMU (none with the modes of the full root), `accountsd` 107, `installcoordinatord` 90, `cloudd` 55, `profiled` and `dmd` (Q88, Q91) | One at a time in `dtvcrashscan` |
| Q80 | Is patch 0058 (the swap of two files) needed? | It is in the series with no line to show it | Log the exchange; the line of the kernel that answers it is patch 0058's own |
| Q81 | Why does ReportCrash write no report for `backboardd` ("Too many corpses being created")? | `logd`, `watchdogd`, `contextstored` and `assistantd` have one | The limit of corpses and the rate of the crashes |
| Q82 | What is the CID of the card of the bench as another host prints it? | The driver reads `6f0303434241445310aa00041f0169`: MID `0x6f`, OID `0x0303`, PNM `CBADS`, which look odd for a 16 GB card | Linux on a reader that holds the card: `cat /sys/block/mmcblk0/device/cid` |
| Q83 | What is at the offset `0x200` of the host registers of the controller? | The first two boots of the driver wrote `0x0200` there eleven times, with no effect seen; Linux maps the registers of its command queue there | Read `0x200` to `0x25f` after the reset and compare with what Linux expects |
| Q84 | Does the slot detect its card by itself? | The driver forces the presence of the card in the `cfg` control register, as Linux does for a slot it polls; the tree of the board names a `cd-gpios` | A boot with `sdhcicfg=0` and the Card Inserted bit of the Present State read |
| Q85 | Where do the 122 us of a block go, and does the card take the high speed? | The line is used at a third of its capacity at 25 MHz (about 41 us a block); the rest is per-block cost. CMD6 was never sent, and the controller announces the high speed | A boot with `sdhciconfig=1 sdhstrate=64`; then M4 (blocks by several, SDMA or ADMA2, the high speed) and the same measure |
| Q86 | Why does a block fail its CRC at 25 MHz, at the read that follows block 0, in the two boots that carried the patches of the display (2026-12-07, 14:42 and 17:57)? | The four boots that read at 25 MHz without those patches had no error (262,144 blocks in two of them); the driver fell back to 12.5 MHz each time and lost 7.6 s to `hello` | Ten boots with `sdhstrate=64` on the kernel through 0062, and the same on the kernel of 0050 alone: whether the display is in the cause; the error counter of the driver read after each |
| Q87 | Why does `SecKeychainForceUpgradeIfNeeded()` return nonzero? | It is what makes the KeychainMigrator answer NO, with and without the key store, on an erase install | Read the method of `/usr/libexec/securityd` that answers `secKeychainForceUpgradeIfNeeded:`, or the line `Failed to perform keychain migration: %d` of the guest, once the store of `logd` holds it: it has the status |
| Q88 | Why does `accountsd` die, and does the migration end once it stays up? **Answered in part on 2026-12-07, night: it cannot write its home (Q60). Closed 2026-12-08: with the owners of the IPSW written into the card (`scripts/tvosroot-card-owners.sh`, by the author), the migration ends on the board and `PineBoard` launches `Setup`** | With `tccd` up, the migration of the profiles waits on `profiled`, which waits for `accountsd`: an exception under CoreData, in a process of `mobile` that owns no file (Q60) | Read the exception (`AccountsDaemon+0x9af4`, `CoreData+0xae324`); then a root where `mobile` has its directories, a boot of 3,000 s, the reports of `datamigrator` |
| Q89 | Where does the builder of the image of QEMU lose the modes of `/private/var/tmp` and `/private/var/run`? | The image of the display has `0755` where the system volume of the IPSW has `1777` and `0775`: `tccd`, `dmd` and `assistantd` die of it. **The root of the card had lost them too**: it was copied by `ditto` from the full root, which had itself lost the write bits of the group and of the others | `ls -ld` on the staging directory of the builder and on its volume before the copy of the cache; then the image built again. **Answered 2026-12-07 (fourth session): in two copies.** The full root was made without its modes (`/private/var/tmp` `1755`, `/private/var/run` `0755`: the umask of the Mac at the creation), and `ditto --hfsCompression`, run by a plain user, drops the set-user-ID, the set-group-ID and the sticky bit of every entry it creates. The builder of the display (`scripts/mktvosroot-display.sh`) ends with a pass of `tools/tvosroot/tvosroot_display.py`, which takes each mode from the system volume where it has the entry, then from the full root: `tvos-root-display-d3.img`, 0 of 102,769 shared entries differing. The same pass on the card, on 2026-12-07 at 19:29: 5,999 entries changed, 0 differing after (`docs/facts.md`, "Where the modes are lost", "The root of the card had lost the modes too"). What rests: a boot of d3 under QEMU and one of the card on the board, to see `tccd` stay up | |
| Q90 | What does `mobile` still lack? | Its files are root's (the limit written in the commit of 0046), so its daemons may fail after their temporary directory | The `dtv crash:` of each daemon that still dies on an image that keeps the modes |
| Q91 | Why do `watchdogd` and `installcoordinatord` die? | `watchdogd` finds no `IOWatchdog` and leaves; `installcoordinatord` dies of a mode the image lost | `tools/tvosroot/nopanic.py` renames the panic key of the jobs; whether the rest of their crash loop matters is outside this repository |
| Q92 | Is the platform identity needed for the migration to be recorded as done? | `ios-sweet` writes that its migration ran again at each boot for lack of a `ByHost` preference (`LastSystemVersion`) | The identity of ours stands, and `tools.payload pack --machine-identifier` is the instrument (`/chosen/unique-chip-id` and `chip-id`, from which XNU derives `IOPlatformUUID`). It is a necessary condition, not the answer: with the two properties in the tree the loop continued (`docs/facts.md`, "A platform identity alone changes nothing") |
| Q93 | Why does the first present of `backboardd` come at +5:31 in one boot and at +1:27 in another, the same payload and root? | In the first its layers are made at +1:25, as in the second, and the first swap waits four minutes | Boots of 400 s with `dtvsample=backboardd,PineBoard`, a few times; the thread that presents in the stackshot of +2:59 |
| Q94 | How does a boot on a root of a disk go past the boot task `keybag`? | The boot task asks for a state the Pi 5 has not, and the kernel panics when it fails | **Answered 2026-12-07 on the board**, and the step that answers it is outside this repository |
| Q95 | Why does the kernel abort on a NULL parent in `IODTResolveAddressCell`, once in five boots? | `Kernel data abort` at `IODTGetCellCounts+0x28`, called from `IODTResolveAddressCell+0x158` (`IODTPlatformExpert::getNubResources`), before the line of the framebuffer service: one boot of five under QEMU on 2026-12-07 (`logs/qemu_20261207-s4q-a3-disk-shims.log`, line 112), none in thirteen before | Read the loop (`copyParentEntry` unchecked), name the node, fix the cause and the dereference in one patch; ten boots under QEMU with the fix |

Road B keeps its reserve questions above; two readings of 2026-12-06 sharpen them: by its code,
`AppleImage4` cannot finish its start without a node `/options` that carries the NVRAM variable
`40A0DDD2-77F8-4392-B4A3-1E7304206516:nonce-seeds`, which is where boot p7 stood; and the APFS of
the cache has a path of its own for `rd=mdX` ("boot from ramdisk"), so Road B may not need a block
driver under QEMU (`docs/facts.md`, the rows of the two readings).

## P2 — the frame of tvOS and the scaler (2026-12-08, G1c, under QEMU)

**Q77 ("Why is the frame black?") is answered under QEMU:** CoreAnimation draws every frame with the
processor, and QuartzCore
moves it to the page of the display through the scaler `AppleM2ScalerCSCDriver`, which our kernel
did not have; with a scaler of ours the boot screen of tvOS is on the framebuffer of QEMU
(`docs/facts.md`, "The frame of tvOS under QEMU"). The numbers below follow Q95; another session
may number at the same time.

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q96 | Does the interface of tvOS reach HDMI on the board? | It is the gate of the tvOS route | **Answered 2026-12-14: the home screen is on HDMI, and the keys of the bench scroll it** ([proofs](proofs.md), `docs/facts.md`) |
| Q97 | Why does the shell wait in `lockdown_enable_wireless_pairing` under QEMU and not on the board? | It decides whether QEMU can show the first screen of tvOS at all | Outside this repository: the wait is on `lockdownd` and FairPlay, which nothing here touches (L1, L2) |
| Q98 | What makes the IOMFB display of tvOS render into a surface of its own and move it, where iOS 16.7 renders into the page? | The scaler copies 8 MiB a frame by the processor; on the board that is time taken from everything else. `framebuffer_needs_intermediate()` answers false for equal sizes, so the reason is elsewhere (a property of the display our service gives or lacks, the detached layers, the HDR path) | `IOMFBDisplay::finish_update` and the creation of its surfaces (`allocate_surface`, the 10 and 11 keys of the surfaces, logged as a dictionary by the IOSurface of the kernel) |
| Q99 | Are the rectangles of a transform read right? | The scaler of ours takes the source rectangle in 16.16 at 0x28 and the destination at 0x58 of the request; QuartzCore sent zeros (whole surfaces) in every transform of boot `sf-c`, so a non-zero rectangle has not been seen | A boot where the display scales (another size of the framebuffer) or a detached layer; the first eight transforms are logged |
| Q100 | What keeps the boot logo on the board once the shell is up? | The main thread of the shell and the daemons it starts | The captures of 2026-12-14 answer what the screen shows (the home screen, the keys that scroll it); the logo is not what a reader can reproduce with this repository |

## P2 — the clock of the board (2026-12-10)

From a reading of another project, kept outside this repository. The kernel publishes no
`IORTC` (patch 0018 skips the wait for one), so the userland of tvOS and of macOS boots without a
date.

| ID | Question | Why it matters | How to answer |
|---|---|---|---|
| Q101 | Does the firmware's RTC answer our loader and our kernel, and what does the bench's RTC hold? | Certificates, `launchd`'s calendar jobs and the logs want a date; under Linux the bench's RTC read 55 s at boot +1.46 s, so it counts from the PiKVM's power-on (`docs/facts.md`, "The RTC of the bench"). A driver of ours is worth writing only if the firmware answers without Linux, and it gives a date only with a battery or a date set at each boot | From the loader's mailbox stub, as for Q56: `GET_RTC_REG` `TIME` twice, 5 s apart (it must advance by 5), and `BBAT_VOLTS`; then `SET_RTC_REG` `TIME` to the bench Mac's date, a warm reboot, and a read; then a cycle by `hil-power` and a read. A refused tag (status `0x80000001`, as `GET_BOARD_MODEL` in Q56) closes the question for this boot path |

## Answered questions

Move answered items here with a one-line answer and a link to the fact row. Do not delete the
history; it is how the next agent knows what was already tried.

- **Q89 — where are the modes of `/private/var/tmp` lost?** In two copies: the full root was made
  without its modes, and `ditto` by a plain user drops the special bits. The builder of the display now
  ends with a pass that takes each mode from the system volume of the IPSW, and the card received the
  same pass on 2026-12-07. `docs/facts.md`, "Where the modes are lost".
- **Q66 — does the firmware take a `ramfsfile` of 2.5 GiB?** It cannot: its ramdisk has 653 MiB of
  room under its device tree at `0x2efec200`, refused anywhere higher. Closed without a boot on
  2026-12-07: the root of the interface comes by the card. `docs/facts.md`, "The ramdisk of the
  firmware cannot hold the root of the interface".
- **Q59 — how does a root of tvOS reach the Pi 5 for G1b?** In the file the firmware reads from
  the card: `payload.bin` is the kernel, then a root of tvOS pruned to 616 MiB
  (`scripts/mktvosroot-g1b.sh`); the firmware reads the 651 MiB from the FAT partition in 29.5 s,
  with no driver of ours (`logs/uart_20261207-075924.log`). Over TFTP the same file is refused:
  the firmware ends a read 30 s after its request. The driver of the card (SDHCI, the row 0049 of
  the plan) stays needed for G1c, whose daemons link the whole cache (1.59 GiB), more than the
  ramdisk can carry. Closed on 2026-12-07. See `docs/facts.md`, "The root of tvOS from the card".
- **Q64 — can the cache of dyld be made to fit the lower bank?** Yes, at 607 MiB for the root:
  the kernel prelinked with Apple's `AppleFSCompressionTypeZlib` reads the files stored
  compressed by `ditto --hfsCompression`; nine text subcaches, `.25` and `.26` whole and
  compressed make 524 MiB; `.07`, `.11` and `.19` as stubs of their first 224 KiB and their
  signature. The seven others cannot be stubs: `xpcproxy` imports weakly the trampoline of the
  cryptexes, whose closure stands in eight subcaches. No daemon links `.01` and `.09` alone: the
  closure of `launchd` is in `.01` and `.23`. What the firmware takes from the card: 682,967,040
  bytes (Q66 asks for more). Closed on 2026-12-07. See `docs/facts.md`, "The root of tvOS from
  the card".
- **Q53 — what answers AppleImage4's demand for `BNCH`, the boot nonce hash?** A value of our
  own, decided by Anthony ([ADR 0012](decisions/0012-resume-behind-two-gates.md), point 4): 48
  bytes, the SHA-384 of one sentence of ours, written in the node
  `/chosen/manifest-properties`. Not in `/chosen`: the first boot with it there, on 2026-12-06
  at 21:19, panicked as before (`failed to read boot nonce hash: secure boot level = 0: 2`), and
  the code of the kext reads it in the handle of that node, a length of 48 in and out. The next
  boot, at 21:22, passed it and stopped on the next demand, the node `/product`
  (`docs/patches.md`, "Under QEMU (gate B1)"). Closed on 2026-12-06. See `docs/facts.md`, "Where
  AppleImage4 reads `BNCH`".
- **Q50 — is the bootloader's framebuffer always at the end of the first bank?** Yes in three
  boots: `0x3f400000` over the network at 32 bpp, `0x3f800000` from the card and over the
  network at 16 bpp; the firmware ends the first bank where its framebuffer starts and keeps 4 MiB
  above it. The loader does not need the rule: it reads the framebuffer in the log of the
  bootloader (`/chosen/log`), and followed it to 16 bpp at 14:10. Closed on 2026-12-06. See
  `docs/facts.md`, "The framebuffer the bootloader sets" and "The log of the bootloader".
- **Q37 — how is the upper bank of the Pi 5 given to the kernel?** As one window: the
  payload carries `/chosen/reserved-ranges` (empty, as a mark) and the loader widens the
  window to the top of the highest `/memory` bank, then fills the property with the ranges
  of the tree inside it (here the 12 MiB hole between the banks, which XNU could never
  cross: its pages are numbered by index). Patch 0039 keeps those pages out of the free
  lists. Closed on 2026-12-06 at 12:50: `mem 0xfd000000`, `ram end 0x100000000`, 255,606
  free pages on the board (60,779 before), `reserved ranges: 1, 768 pages withheld`, the
  shell answering. See `docs/facts.md`, "Memory the kernel is given" and "The hole
  between the banks is withheld", `docs/patches.md` (0039) and `HIL_JOURNAL.md`, entry of
  12:50.
- **Q39 — the reservation printed above the range handed to XNU:** no contradiction. The
  reservation of 55 bytes lies above the first bank, in the hole below `0x40000000`
  (`0x3fd23240` over the network, `0x3fd233a0` from the card), and the range never covered it.
  The reader of `/reserved-memory` did take its cells from defaults and not from the parent
  nodes: a real defect on other trees, fixed (cells are inherited; `tests/test_loader_fdt.py`,
  83 tests). Closed on 2026-12-06 at 10:58: the loader prints `cells root 2/2 memory 2/2
  reserved 2/2` on the board. See `docs/facts.md`, "The firmware's 55-byte reservation", and
  `HIL_JOURNAL.md`, entry of 10:58.
- **Q36 — exit of process 1 on the Pi 5:** a SIGBUS. The kernel leaves `sp` at `argc`, eight
  bytes off a multiple of 16, and it checks the alignment of the stack pointer; the first
  SP-relative access of `dtv-init` faulted, which is where its line was cut. Closed on
  2026-12-06 at 09:41 by the entry point of `tools/init` (`dtv_start.S`, shared by `init.c`
  since); the shell `dtv# ` on the board at 09:43. See `docs/facts.md`, "Stack alignment
  check" and "Initial stack of a process", and `HIL_JOURNAL.md`, entry of 09:20.
- **Q38 — can the bench type into the Pi 5's console?** Yes: the wire from the adapter's TX to
  the RX pin was already in place, and `hil-uart --send TEXT --at SEC` types through the
  capture (which holds the port). Closed on 2026-12-06 at 10:07: `dtv-fork` and `dtv-echo`
  typed at the prompt ran on the board, the DUT's line 200 ms after the write. See
  `docs/facts.md`, "Serial input of the bench", and `HIL_JOURNAL.md`, entry of 09:45.
- **Q5 — `GICD_PIDR2`, `GICD_TYPER`, `GICC_IIDR` on the Pi 5:** `0x2b`, `0xfc69`, `0x0202143b`,
  read on the board on 2026-12-06 at 10:16 by the probe payload (`GICD_IIDR` `0x0200143b`): 320
  interrupts, 4 CPU interfaces, the Security Extensions, the distributor and the CPU interface
  both disabled as the firmware leaves them. See `docs/facts.md`, "GIC-400 as the firmware leaves
  it", and `HIL_JOURNAL.md`, entry of 10:15.

- **Q3 — Pi 5 RAM/revision:** first recorded as 8 GB, board revision `d04171` (rev 1.1, Sony UK):
  another unit than the bench. The bench unit measured on 2026-12-05 is `c04171`, rev 1.1,
  **4 GB**, Sony UK (`total-size: 32Gbit`). See `docs/facts.md` ("The bench unit") and
  `docs/hardware/test-rig.md`.
- **Q6 — microSD controller:** `sdio1`; the Pi 5 board DTS says "SDIO1 is used to drive the SD
  card" and "SDIO2 drives the WLAN interface". See `docs/facts.md`.
- **Boot contract of `deviceTreeP` (was an open point of
  `docs/research/2026-12-05-xnu-8796-boot-contract.md`):** the pointer is a kernel virtual
  address, `virtBase + (ADT - physBase)`. With a physical address the kernel is silent; with the
  kernel address it boots to its banner (QEMU, 2026-12-05). See `docs/facts.md`,
  "`boot_args.deviceTreeP`".

- **Q16 (part), SD quirk names:** `cfg`, `busisol` and `lcpll` are `reg-names` of the `sdio1` node on
  `rpi-6.6.y`; only `cfg` (`0x10_00fff400`) remains on the branch that built the firmware DTB, and the
  driver of the slot is `sdhci-brcmstb.c`. See `docs/facts.md`, "microSD `cfg` writes".
- **Q23 (part), RP1 topology:** RP1 is `1de4:0001` behind `pcie2`, addressed at `0x1f_00000000` plus
  offset, with 61 MSI-X interrupts through `mip0` on GIC SPIs 128 to 191. See `docs/facts.md`, "RP1".
- **Q67 — the interrupt of the controller `sdio1`:** the tree of the firmware is right: SPI 273,
  INTID 305. On the board, 2026-12-07 at 14:15 (`logs/uart_20261207-141537.log`), the handler of
  the driver found the status of the controller at each of its 262,123 interrupts and 0 times
  anything else. See `docs/facts.md`, "The card read by its driver on the board".
- **Q69 — the rate of the reads of the driver:** 4.01 MiB/s as the driver is (one block by
  CMD17, through the Buffer Data Port register, four bits at 25 MHz): 64 MiB in 15.955 s, 121.7 us
  a block. The same capture. M4 is not started (Q85).

- **Q102 — does the Pi 5's A76 have SHA-512 (and SHA-3)?** The QEMU `cortex-a76` model reports
  `ID_AA64ISAR0.SHA2 = 1` (SHA-256 only) and `SHA3 = 0`, and its `sha512h` and `eor3` take a
  synchronous exception (`tools/bench/instruction-probe/`). A SHA-384/512 digest through the asm of
  `libcorecrypto` — 144 words of the `0xCE` class in each of its two images — would therefore be a
  SIGILL there. The board is the only place to answer it: read `ID_AA64ISAR0_EL1` on the Pi 5 (one
  line in the loader's banner, or `mrs` in a probe payload) and compare the fields. Test: `make
  testpayload BOARD=pi5 VARIANT=probe` with the register added, one boot, the banner.
- **Q103 — which range does `fipspost_post_integrity` hash?** Nothing measures it yet: the M2
  experiment that was said to rule the three corecrypto images out restored them in the cache
  directory while the booted images still carried the rewritten cache, so it observed nothing
  (retracted 2026-12-10). Test, no boot needed: `otool -tv /usr/libexec/cc_fips_test` and `nm` of the
  cache's `libcorecrypto` for `cc_fips_IntegrityCheck` / the `FIPS_POST` table, then read which
  addresses are fed to the digest; one session, and it decides whether the FIPS wall is the rewrite
  at all.
- **Q105 — what does the Pi 5's A76 execute, and what does it trap on?** Everything this repository
  knows about the board's instruction set comes from its feature registers, and the QEMU model of the
  same core has now been measured (`docs/facts.md`, "What QEMU 11.1's `cortex-a76` model executes"):
  the two can differ, and a class the board executes without help is a class the fallback need not
  carry. Test: `tools/bench/instruction-probe/probe.S` on the board, as a payload of its own
  (`make testpayload BOARD=pi5` with the probe's two UART writes replaced by the loader's console, one
  boot), then compare the line with `out-cortex-a76.txt`. Confidence in the board's answer today: C.
- **Q104 — why does `/dev/rmd0` read zeros while `md0` serves the mount?** `fsck_hfs -n /dev/rmd0`
  prints `volumeType is 0` and exits 8; the same device read through `mdevstrategy()` mounts and
  serves every file. Test: a program of `tools/init` that reads block 0 and the volume header through
  the character node and prints them, run under QEMU (a few minutes) and on the board.

- **Q106 — why does no character reach the guest's console any more? Closed 2026-12-10: the console
  input was never switched on — `serial=` is a mask, and `serial=1` has bit 1 clear.** The argument
  is read once, in `osfmk/arm/arm_init.c:534`, and its bits are `SERIALMODE_OUTPUT` 0x01 and
  `SERIALMODE_INPUT` 0x02 (`osfmk/console/serial_protos.h`): bit 0 puts `printf` on the port, bit 1
  starts `serial_keyboard_init()`, which returns at its first line without it
  (`osfmk/console/serial_general.c:57`) and so never polls the PL011. Every payload of M2r carries
  `serial=1`, which is the default of `tools.payload pack`; the outputs were right all along and the
  input was off. Two boots on this bench, same root (`root-mac-m3.img`, the six pristine corecrypto
  digests), same payload, same line but for that bit: with `serial=1` two commands typed at 150 s and
  180 s leave no echo and no output (`outside the repository`); with `serial=3` the
  same commands are echoed and answered (`…/m3-q106-serial3b.log`: `S3-TYPED-AT-75`, `S3_42_OK`). The
  addressed nine boots of M2r are the same experiment, unread: `rev-s3m1.log`, `rev-pan2.log` and
  `rev-s3m2rb.log` type with `serial=3`, `rev-inputC.log` and `rev-poll.log` do not with `serial=1`.
  The default line of the bench is now `serial=3` (`tools/adt/adt.py`, `tools/payload/payload.py`),
  and no experiment needs to be written as a program installed in the image any more.
- **Q107 — `EndpointSecurityDriver`: which of the three roads? Decided 2026-12-10: road (1), the
  author's word, and road (2) is forbidden for the rest of the macOS route.** `endpointsecurityd`
  fails its boot task because our kernel has no `EndpointSecurityDriver`, and `launchd` panics on a
  required boot task. (1) Prelink Apple's `EndpointSecurity` kext as `com.apple.filesystems.hfs.kext`
  is prelinked: more of Apple's kernel in ours, no stand-in, untested for an `IOService` with a user
  client. (2) A stand-in service that answers and enforces nothing: a third security-subsystem
  stand-in, which is where the mission's stop-wire sits — **forbidden here**. (3) Stop the macOS
  route at fifteen boot tasks and go to W3. The test of (1) is one prelink and one boot; what it
  gave is in `docs/research/2026-12-11-m3-macos-card.md`.
  **Measured 2026-12-11, 06:20: the road is gated, not closed.** The kext's closure is 11 kexts and
  its pointer graph terminates (8,267 sites internal, 9,821 into `com.apple.kernel`, none elsewhere);
  the 9,821 name **1,087** kernel symbols, of which our kernel exports **919**. The 168 it does not
  are 151 libkern/IOKit **vtable-padding slots** (`_RESERVED*`) and 17 **macOS-platform** entry
  points (`_csfg_get_supplement_*`, `_csproc_*`, `_csr_check`, `_bufattr_delayidlesleep`,
  `_cs_vm_supports_4k_translations`, `_kalloc`, `_kfree`), fifteen of which are in
  `config/Private.arm64.MacOSX.exports` and in no embedded export list. The fileset geometry is a
  second, avoidable matter (our image is not a fileset, so the old `__PLK_*` path applies).
  **Corrected 2026-12-11 (review of M3): the cause of the 151 slots, the cost of the road, and the
  wall of the build were wrong.** What stood here said the slots were dropped by LTO and could be
  kept alive with a keep-list, that road (a) needed `PLATFORM=MacOSX`, and that this build could not
  start on the bench for want of `availability.pl`. Each is corrected below.
  - **The slots are an ABI, not a symbol list.** `APPLE_KEXT_VTABLE_PADDING` is 0 whenever
    `XNU_TARGET_OS_OSX` is not set (`libkern/libkern/c++/OSMetaClass.h:165-169`): our kernel's
    classes are declared without padding, and so is every class of Apple's tvOS kernelcache, which
    is why neither carries a `_RESERVED*` name. `OSMetaClassBase` itself has eight padding slots on
    macOS arm64 (`OSMetaClass.h:935-947`), so every virtual method of every `OSObject` subclass sits
    at another vtable index in a macOS kext than in our kernel. A keep-list cannot repair that, and a
    count of symbols cannot see it: the kext's virtual calls into kernel objects are offsets compiled
    into its code, not fixups. Road (a) as first written would have loaded the kext and then called
    the wrong methods.
  - **Padding moves the containers too.** `APPLE_KEXT_ALIGN_CONTAINERS` is 1 on macOS arm64 and
    `(0 == APPLE_KEXT_VTABLE_PADDING)` elsewhere (`OSMetaClass.h:184-189`): padding forced on in an
    embedded build would drop it to 0 and change the layout of `OSString`, `OSNumber`, `OSSet` and
    `OSData`. The two must be set together. Apple ships exactly that pair on arm64 in every
    Apple-silicon Mac, so a kernel of ours built with both is a configuration the sources support,
    without `PLATFORM=MacOSX`.
  - **The seventeen entry points are an export patch and two shims.** Fifteen are already compiled
    into our objects without a platform gate (`bsd/kern/kern_cs.c`, `bsd/kern/kern_csr.c`,
    `bsd/vfs/vfs_bio.c`) and are dropped only because no embedded export list names them. `_kalloc`
    and `_kfree` are aliases of `kalloc_external` and `kfree_external`
    (`config/Unsupported.arm64.MacOSX.exports:42-43`), which `osfmk/kern/kalloc.c:2503-2512` compiles
    only under `XNU_PLATFORM_MacOSX`.
  - **The HFS+ of the macOS route has to change with it.** The macOS card prelinks the HFS+ of the
    tvOS 16.6 kernelcache (`m3-hfs5`, `docs/research/2026-12-10-m1-shared-cache-and-launchd.md`),
    an embedded-ABI kext that a padded kernel can no longer host. The macOS collection
    (`kc-mac14g.bin`) carries `com.apple.filesystems.hfs.kext`, its encodings and
    `AppleFSCompressionTypeZlib` beside `EndpointSecurity`: the macOS route takes them from there,
    and the tvOS route keeps the embedded build.
  - **The build wall was not one.** `availability.pl` is in the bench's own overlay SDK,
    `third_party/xnu-deps/sdk/iPhoneOS.xnu.sdk/usr/local/libexec/availability.pl` (from
    `AvailabilityVersions`, `docs/facts.md`), and that overlay is the macOS SDK plus `usr/local`
    (`third_party/xnu-deps/NOTES.md`); the build of 2026-12-11 pointed `SDKROOT` at the bare Command
    Line Tools SDK. No network was needed. `PLATFORM=MacOSX` itself was tried on 2026-12-05 and stops
    on real drift — the board's `MASTER` configuration is embedded (`docs/facts.md`) — which is why
    the corrected road does not use it.
  **Q107 now reads:** (a′) a kernel of ours with vtable padding and aligned containers, the seventeen
  exports, macOS's own HFS+ and decompressor prelinked into `__PLK_*` by a prelinker of ours (the
  address→name inversion of the closure is done), then the `EndpointSecurity` closure the same way;
  (b) stop the macOS route at twenty boot tasks; (c) a local neutralisation of the `EndpointSecurity`
  boot task, which switches a security subsystem off and is **not** covered by the decision of
  2026-12-10 — the author's to allow, as a one-boot diagnostic of how far the next walls are, or as a
  road. Mission M4 takes (a′); (c) waits on the author's written word.
  **Decided 2026-12-11: (c) is allowed as a local workaround, and (a′) stays the durable road**
  ([ADR 0015](decisions/0015-endpointsecurity-boot-task-neutralised-locally.md)). Only the boot
  task is neutralised — no stand-in, no AMFI or Sandbox loaded or made permissive — by a
  reversible step of the image's recipe, said in every log that runs it; it is removed once the
  rest of the boot to a desktop is understood and the closure can take its place.
  **M4, 2026-12-11: step (a′) is half done, and the half that was measured says the ABI was the
  right diagnosis.** [VERIFIED: patches 0095 and 0096, `docs/research/2026-12-11-m4-macos-kext-abi.md`]
  The kernel now has a build variant at the macOS kext vtable ABI (`DTV_KEXT_ABI_MACOSX=1`:
  padding 1, containers aligned 1, `XNU_TARGET_OS_OSX` untouched), and the variant's export list
  carries the 394 `_RESERVED*` names of Apple's own arm64 macOS lists plus all seventeen entry
  points: `nm` of the padded kernel shows 427 `_RESERVED*` globals and the seventeen names, the
  embedded build keeps its 5,815 exported names (diff empty), and the padded kernel boots under
  QEMU to process 1 and to a shell. What remains of (a′) is the prelinker of ours and the macOS
  HFS+ through it: its specification is written down, and the gate is the card of macOS under
  QEMU with that HFS+ mounted (`tools/prelink/`, palier 4 of the mission).
- **Q108 — why does the tvOS card's first boot task now end the boot? Closed 2026-12-11: it is not
  the first boot task, and it is not the command line's `launchd` flags either.** [VERIFIED:
  `logs/uart_20261211-052110.log`, `logs/uart_20261208-223921.log`] After `fsck` prints `not booting
  main or diagnostic OS. Skipping fsck on OS container` the boot goes on through `mount-phase-1`,
  `data-protection`, `finish-obliteration`, `detect-installed-roots`, `commit-boot-mode`,
  `restore-datapartition`, `mount-phase-2`, `init-with-data-volume` and `MSUEarlyBootTask`.
  The mount's flags on that boot are `NO CPROTECT:0x480d001` — `MNT_RDONLY` set — and the boot of
  2026-12-08, which ran 160 services, has `0x480d000`; the arguments that mount the root read-write
  are `dtv_cow=1 dtv_root_rw=1`, and they are the ones the line of 2026-12-11 dropped. Measured
  under QEMU: with the pair the root is `mounted read-write` and the `fsck` boot task is **absent**
  from the list; without it the root is read-only and `fsck` runs (boots `m4-q108-a`, `-a4`, `-ro`,
  `-rw`). `launchd_unsecure_cache=1` is not the decider. The line for the next tvOS card is in
  `docs/facts.md`. Confidence: A for the mount and for the two board boots.
- **Q109 — on the Pi 5, does a disk on its ports pay for a read-ahead?** [Measured in part on 2026-12-14 (cycle 41), the cache not tried on the board: 0.28 ms a read and the longest 5 ms (`docs/facts.md`, "The USB root on the Pi 5, and what the bench could not see"), `HeadBoard` at launchd +51.6 s and +53.4 s; at 0.28 ms a read the second half of the test below stands.] Under QEMU the answer
  is no: a transfer of the emulated device costs what it carries, and a cache that reads a segment
  whole for the first block of it that is asked launched `HeadBoard` 16 s and 35 s later than the
  kernel without it (`docs/facts.md`, "The root on USB, read", boots `lotf24` to `lotf26`). A real
  disk answers one Bulk-Only Transport command at a time, and a small command may cost it most of
  its latency: the cache could pay there. **Test:** with the image of Lot F on a USB disk of the
  board, boot the kernel of 0112 and read the lines `dtv_disk: host usb-msd:` of patch 0111 (the
  reads, the milliseconds in them, the longest); apply `xnu-read-ahead-on-0112.patch` from
  `notes-lotf/read-ahead/` of a directory outside the repository, build, and boot again with
  `dtvusb_ra=256 dtvusb_ra_mb=1024`. The cache pays if `HeadBoard` is launched sooner and the kill of
  L35 comes less often; under 0.1 ms a read it has nothing to win. The code is not in the tree: it
  was built and measured in cycle 37 (547 checks on the host), and no boot under QEMU asked for it.
- **Q110 — what puts an app of ours on the home screen of tvOS, and what keeps nine of its twelve
  default apps off it? Answered on 2026-12-14 (cycle 40): two things, and the signature is neither.**
  (`docs/facts.md`, "The sideload listed, launched and drawn"; the limit was L36.)
  - LaunchServices must hold the app, and it takes none of `/Applications` by itself. Asked for the
    sync of MobileInstallation (`-[LSApplicationWorkspace _LSPrivateSyncWithMobileInstallation]`), it
    holds the app 46 to 48 s later (cycles 39 and 40). `installd`, which asks for that sync on a
    device of Apple's, is not launched in a boot of the bench: `tools/lssync/dtv-lssync` asks in its
    place, from the job `org.darwintv.lssync` (twice: at 8 s and at 45 s). Measured necessary: the
    policy below off and no sync, the screen has twelve tiles and none is ours (`loth26`).
  - The policy of the shell must be off. Read in the executable of `/Applications/PineBoard.app/PineBoard`
    of tvOS 16.6 with `objdump` (confidence B): `-[PBAppInfoPolicy isApplicationEnabled:reasons:]`
    sets `disabledReasons` on an app of `/Applications` that is neither in
    `+[PBAppInfoPolicy _provisioningExemptBundleIdentifiers]` (`com.apple.TVSettings`,
    `com.apple.TVPhotos`, `com.apple.TVHomeSharing`, `com.apple.dt.XcodePreviews`, and
    `com.apple.TVWatchList` under `TVAppEnabledOverride`) nor among the provisioned identifiers of
    `PBProgrammingGuide`, when `EnforceProvisioningOnSystemApps` is on; `-[PBAppInfoPolicy
    _queueUpdateCachedPreferences]` reads it from the standard defaults of the shell, and
    `+[PBSMigrator pb_registerMigrations]` sets it on again only under
    `HumeFamilyCarryConfigurationEnabled` or `HumeDeveloperConfigurationEnabled`. Measured: off, the
    nine apps of Apple's are back and ours is listed (`loth24`, `loth25`, `loth28`); on, three tiles.
  - **The hypothesis of cycle 39 was false:** `signatureTrusted` and `adHocCodeSigned` do not hide an
    app, and the nine were not waiting for a record of the App Store.
  - What an app of ours needs under tvOS 16.6, learned on the way: a launch screen in its bundle
    (`UILaunchStoryboardName`, compiled by `ibtool`), or the shell spawns it and shows nothing; and
    `CFBundlePrimaryIcon` naming an image stack of its catalog, as `App Icon - Small` does in the apps
    of Apple's — named by the folder of the brand assets, the shell draws its placeholder grid.
  - The app of the lot is the author's to give or approve (§7.4); `tools/hellotv` is a test app. The
    probes of cycle 39 stay beside the IPSW (`notes-loth/` of a directory outside the repository); the two
    instruments are in the tree.

- **Q111 — why did the frame of the bench stay on the home screen of the press after the launch of an
  app of ours, in some boots? Answered on 2026-12-14 (cycle 40): `dtvfb_rendered=1`, the diagnostic
  mode of the framebuffer.** (L37; `docs/facts.md`, "The sideload listed, launched and drawn".)
  - Measured first: in four boots of six the frame was the home screen as it was at the press, from 12 to
    25 s after the launch, while the app was launched and active in every boot, 4 to 6 s after the press.
    `loth32` said that the system held the app in the foreground: it received `right`, `select` and `menu`
    sent after the frame had stayed, and `menu` made it resign active and put its content on the frame for
    an instant. The first reading, the shell taking the foreground back, was withdrawn.
  - Then read in the kernel: in the mode, the framebuffer copies the surface backboardd last drew into only
    when a new render comes, and a boot logs one line of a hundred copies. An app whose screen is static
    draws nothing more: the frame stays on the last copy, which is the home screen of the press or the
    content of the app as the last render fell.
  - Without the argument (`loth33`, `loth34`, the latter with the payload of the recipe packed again): the
    app on the frame from +11 s to +90 s and to +68 s, the keys received, `menu` honoured, `TVSettings`
    and the home screen as before. The recipe no longer packs it.
  - Not searched further: why the mode was needed for the earlier benches (proof 4 of §0 was measured
    through it), whether the swap path lacks anything it showed. A screen that draws again is not
    affected either way.

- **Q112 — what does the Pi 5 show on its HDMI while tvOS runs from the USB SSD? Answered on
  2026-12-14 (cycle 42): the boot screen of tvOS and then black while no keyboard is attached, the home
  screen when one is.** (Lot E; `docs/facts.md`, "The USB root on the Pi 5, and what the bench could not
  see", then "The transceiver of the keyboard on the Pi 5".) Cycle 41: `backboardd` opened the display,
  seven swaps were logged and `HeadBoard` runs in both boots, and no frame was seen: the capture stick
  of the PiKVM was off its USB bus since its boot of 2026-12-10 10:06 UTC, and fifteen captures had said
  "signal" over its placeholder.
  - Test: the stick back on the hub of the PiKVM (§7.6); one boot of 420 s with `hil run`; frames at
    +60 s, +130 s and +400 s, compared with the dashboard of QEMU (the home screen at +130 s: 1057
    colours, mean red 52.23 green 49.41 blue 49.85).
  - If the frame stays black while the swaps are logged: read, in a boot that writes nothing, the state
    of the HDMI encoder as the firmware left it (L13).
  - Then the keys of Lot B on the board (§7.1) and the launch of `TVSettings`: the kill of L35 on the
    board, and the ping in the first seconds of the lease (8 of 10 answered there on 2026-12-14).
  - **The finding (cycle 42, the capture stick back on its bus since about 08:47 Atlantic on
    2026-12-14):** without a keyboard on the board, the boot screen of tvOS (the Apple TV logo and its
    bar), then black: with the GPU from +95 s, with the software renderer from +165 s; at launchd +5:52
    (boot +392.9 s) launchd spawns `com.apple.IdleScreen` and the frame goes black (lit 1.35 %). With the
    transceiver `045e:0745` attached, the home screen of tvOS: with the GPU at boot +112 s, with the
    software renderer at +160 s at the latest; the tiles with their coloured border and a black inside,
    the artwork of the apps not drawn, as under QEMU — until a key before the idle screen, with the
    GPU: then the wallpaper and the large icon of the focused application are drawn (the boot
    `lotpi8`, the keyboard self-test of the kernel). `HeadBoard`'s flow is the same on the board and
    under QEMU (11.1.0, `hvf`, `virt` with GICv3: the same 11 mach messages and the same surfaces 18 to
    27): `HeadBoard`'s flow was never the anomaly of the black frame. The keys of Lot B are on the
    board, at tvOS's level with the software renderer; the launch of an app from them, and so the kill
    of L35 on the board, is not measured. **Why the frame needs a keyboard is Q113.**

- **Q113 — does tvOS wait for a keyboard to draw its home screen, or was the attach failing every
  second the cause?** (Cycle 42; `docs/facts.md`, "The transceiver of the keyboard on the Pi 5".) On the
  Pi 5 on 2026-12-14, tvOS from the USB SSD: in the boots where no keyboard was attached — the kernel
  through 0112, whose keyboard attach ended with a USB Transaction Error (completion code 4) at every
  retry — HDMI showed the boot screen and then black; in the boots where the kernel of 0113 attached the
  transceiver, the home screen was on the HDMI. Two readings fit what was seen: tvOS draws its home
  screen only once a keyboard is on the bus, or the attach retried every second kept the screen from
  being drawn.
  - **Test:** one boot of the kernel of 0113 with the transceiver unplugged (the author's move: the plug
    is on the board, §7.7), the frames read as in the test of Q112. The home screen on the HDMI says the
    failing attach was the cause; a black frame says tvOS waits for a keyboard.
  - Until it is read, a frame of the home screen on the board is captured with a keyboard on its port:
    the frames of cycle 42 were.

- **Q114 — what does the GPU of the Pi 5 fault on at the first redraw after the idle screen?**
  (Cycle 42; L38; `docs/facts.md`, "The transceiver of the keyboard on the Pi 5".) With the renderer
  of the GPU on the Pi 5, on 2026-12-14, three states were met, and no cause is derived from them:
  - **The author's key after the idle screen: a fault.** With the GPU (`dtvmetal=2`, without `dtvmetal_software`)
    on the kernel of 0113 (`logs/uart_20261214-095346.log`, a capture begun at 09:53:46; the run's
    own capture, `logs/uart_20261214-094445.log`, ended at 09:51:45): the home screen is drawn and
    stays; after the idle screen (`IdleScreen` spawned at +392.9 s) the author presses the four arrows
    at 09:57:25 Atlantic (Up, Right, Left, Down: 760 s after the power-on of that boot, 09:44:45);
    20 key events reach `backboardd`; at its first redraw `backboardd` builds a CoreAnimation pipeline
    that screen had not used (`com.apple.coreanimation.draw.PBGRABsovXm_TcimA2Xhf_IsrcM1`) and the GPU
    faults: "dtv gpu: mmu violation hub_sts=0x00000010 client=L2T (0x2e) addr=0x9e25600", then
    "client=L2T (0x28) addr=0xb170c00", then two "dtv gpu: render timeout". No swap follows and the
    frame is black.
  - **A key before the idle screen is taken.** With the GPU on the kernel `lotf29` (patches 0113 and
    0114; `logs/uart_20261214-110623.log`), the keyboard self-test of the kernel (`dtvhid_test=120`)
    presses Right Arrow (0x4F) at +182.3 s: swaps 19 to 30 follow within 1.2 s, the next presses
    follow, no line of "dtv gpu: mmu violation" and none of "render timeout", and the HDMI shows the
    wallpaper and the large icon of the focused application.
  - **A simulated press after the idle screen: nothing at all.** With the GPU on the kernel `lotf29`
    and the self-test at `dtvhid_test=400` (`logs/uart_20261214-111829.log`, the boot `lotpi9`): the
    idle screen is spawned at boot +396.2 s and the frame goes black (lit 1.78 %); the kernel's
    simulated press at +462.1 s and the five that followed (one every five seconds) reach `backboardd`
    ("dtv hid: key 0x07/0x4f down -> 1 client(s)", "dtv fb: backboardd notifications type 5 on"), and
    nothing follows: no swap, no "dtv gpu: mmu violation", no "render timeout"; the frame stays black.
  - **So, with the renderer of the GPU, the state after the idle screen is:** one boot with a fault at
    the presses and one boot with nothing at all at a simulated press; in neither does a key bring the
    picture back.
  - **With the software renderer**, the frame did not go black at the idle screen in two boots (the
    frames kept the statistics of the home screen after the swap that followed `IdleScreen`), and the
    author's keys at 10:24 and 10:28 Atlantic moved the focus (swaps 14 to 20): it lets the keys
    through in every state known so far.
  - **Test 1, run (`lotpi9`):** the self-test with `dtvhid_test=400`, a simulated press after the idle
    screen. Its result is the third state above: the presses reach `backboardd`, no swap and no line
    of fault follow, and the frame stays black. The fault of 09:57:25 did not come at that press.
  - **Test 2, not run:** say which buffer each of the two addresses belongs to in the page tables of
    the GPU at the fault, with the diagnostics the driver of the GPU already has; or a boot with
    `dtvgpu` quieter and the pipeline named above.
  - The row is lifted when, with `dtvmetal=2` and without `dtvmetal_software`, a press after the idle
    screen is followed by swaps and the frame is not black.

- **Q115 — does tvOS take a mouse? Answered in part on 2026-12-14 (cycle 42): tvOS takes the
  service, and the reports of the mouse reach `backboardd`; what tvOS does with them is not seen.**
  (`docs/facts.md`, "The transceiver of the keyboard on the Pi 5".) The transceiver of the board
  holds a boot mouse on its interface 1 (`0x82`, interrupt IN, 10 bytes, bInterval 1;
  `logs/uart_20261214-104013.log`), and until patch 0115 the kernel bound its boot keyboard alone.
  - **The patch (0115; `363e3b7` in the XNU tree, `b3b3c61` in the main repository; the kernel
    `lotf31`):** the keyboard attach configures the endpoint of the mouse in the same slot (DCI 5),
    sends SET_PROTOCOL(boot) and SET_IDLE(0) to its interface, queues its transfers and hands each
    report to the new `mouse` callback of `struct dtv_xhci_ops`; `DtvHIDMouse`, a second
    `IOHIDEventService` (Generic Desktop, Mouse), is fed by `dtv_hid_mouse_event()`: a relative
    pointer movement, one button event by button changed, a scroll event for the wheel byte when the
    transfer carries it. A device without a boot mouse is driven as before. Host fake: 280 checks,
    0 failed (61 failed before the change). Under QEMU (11.1.0, `hvf`, `-M virt,gic-version=3`,
    `qemu-xhci` and its `usb-kbd` `0627:0001`, the kernel `lotf31`) a plain keyboard attaches as
    before and no mouse is bound for it: "keyboard attached (0627:0001, ctrl 0, port 5, slot 1)", and
    `backboardd` opens both services.
  - **Measured on the board** (the boot `lotpi11`, `logs/uart_20261214-114257.log`, the software
    renderer): "mouse configured, slot 1, endpoint 5"; "dtv hid: DtvHIDMouse user client for
    backboardd" and "dtv hid: DtvHIDMouse open by IOHIDEventServiceUserClient -> ok, 1 client(s)" at
    +63.506 s, 0.087 s before `backboardd` opens the keyboard. From +162.545 s, 40 reports are
    logged, all movement ("dtv hid: mouse dx=-13 dy=30 wheel=0 buttons=0x0 -> 1 client(s)"), and
    each reaches its one client.
  - **Not seen:** what tvOS does with them — no pointer appeared, and the frame kept the statistics
    of the home screen. A click or a turn of the wheel was not in the logged reports: the log of the
    service stopped at its cap of 40 reports.
  - **The patch of 0116** (`1b2b85f` in the XNU tree, `e01a5ba` in the main repository; the kernel
    `lotf32`): in `DtvHIDMouse` (`iokit/Kernel/arm/hid/DtvHID.cpp`), past that cap, a report whose
    buttons or wheel differ from the report before is still logged, 200 times at most. No host fake
    covers the HID services: kernel-only code.
  - **Test:** the boot `lotpi12` (`logs/uart_20261214-115743.log`, power-on 11:57:47 Atlantic, the
    software renderer) carries the kernel of 0116: "mouse configured, slot 1, endpoint 5", and the
    home screen at boot +139 s. What is left is a click and a turn of the wheel in a boot on that
    kernel, with the mouse moved, clicked and wheeled; the lines of the service for each — the ones
    kept past the cap — and the frames before and after. A click or a turn of the wheel past the cap
    is not measured at the time of this writing. A pointer, a focus that moves or a scroll says what
    tvOS does with a mouse.
