# Roadmap

Status as of 2026-12-14, branch `hil/pi5-bringup` (Forgejo). A milestone is done
only when its exit criterion is reproducible by someone else. The journal of every run is
`HIL_JOURNAL.md`; the kernel's patches are `patches/` (0001 to 0116), their plan `docs/patches.md`.

## Where it stands

On a stock Raspberry Pi 5 (4 GB, rev 1.1, EEPROM untouched but for `BOOT_ORDER`), from the network
and the microSD card: XNU `xnu-8796.141.3` with our patches runs Apple's `launchd` of tvOS 16.6 and its
daemons on **four CPUs**, from the whole root of tvOS on the card; `backboardd` composes the **boot
screen of tvOS through our Metal device, Mesa's `v3d` and the V3D 7.1 GPU**, which renders straight
into the IOSurfaces, on its interrupts; the frame reaches HDMI. `Setup`, the first setup, waits on
`lockdownd`, which waits on FairPlay. The rest of the hardware behind RP1 followed on 2026-12-13 and
2026-12-14 ([ADR 0014](docs/decisions/0014-pcie-and-rp1.md), accepted): the PCIe link inherited, RP1
read, its two USB controllers driving a keyboard and a boot mouse, Ethernet at tvOS's level, and a
root of tvOS on a USB SSD, with the home screen of tvOS on the HDMI when a keyboard is attached.
Sound is not there yet: gate G3e.

The other route, macOS on this kernel, stands at gate **M2** of
[the report of 2026-12-09](docs/research/2026-12-09-real-macos-on-pi5.md), re-measured by the mission M2r
of 2026-12-10 ([the note](docs/research/2026-12-10-m2r-review.md)): under QEMU, Apple's `launchd` of
macOS 13.5 leaves single-user, runs its boot tasks, and `fips` **passes** once Apple's own corecrypto
text is in the image the guest boots (patches 0091 and 0092 cover the three encodings a Cortex-A76
lacks), a MAC of `CDDCC828…` where the rewritten text gives `D03020A2…` and `-74`. The boot then runs
sixteen boot tasks and panics at `EndpointSecurity`, whose daemon waits thirty seconds for a kext of
the macOS system volume that this kernel does not load. Two walls, then, and neither is FIPS:
`mount-phase-2` wants an APFS volume group an HFS+ root cannot carry, and `EndpointSecurityDriver`
wants a kext this kernel cannot load from a cryptex. The next step of that route is W3 — the platform
kernel — for those two reasons, and the stop-wire of the mission (a daemon that fails because the
kernel is an embedded one) is what named the second.

The mission M3 of 2026-12-10 to 11 ([the note](docs/research/2026-12-11-m3-macos-card.md)) took that route
three steps further and stopped it on a fourth, all of it under QEMU and on the host:
the console input of the kernel was a bit and not a mode (`serial=` is a mask, Q106 closed, the bench's
line is `serial=3`); the intermittent `Kernel data abort` of M2r is a device-tree entry with no parent
that `IODTResolveAddressCell` dereferences, closed by patch 0093, which ends the walk where Apple's
code already ends it; `tools.cardimage` and `scripts/mkcard-macos.sh` write the **whole card** of macOS
(MBR, `p1` FAT32 `BOOT`, `p2` HFS+ root) and one QEMU boot mounts `disk0s2` out of that image and gives
the prompt, which is the first time the root of macOS comes from a disk and not from a ramdisk.
`EndpointSecurity` is where the multiuser line stops for this mission: the kext is
`com.apple.iokit.EndpointSecurity`, Apple publishes no source for it, and the prelinker cannot lay our
kernel's code beside the system collection's kexts (`ValueError: Native code would collide with
collection data`). What the real Pi 5 would show is written as a procedure, not as a claim: the bench's
PiKVM was unreachable on the night of 2026-12-11 and the card is in the Mac's reader, so phase A and
phase B of that procedure are the gestures the author still has to make.

**Since 2026-12-11 05:52 the board does what only QEMU did**: the same card image, written to the
card and read back, boots the Pi 5 with the kernel of `HEAD` (`xnu-8796.141.3-61-g6bea729`) and
Apple's HFS+ prelinked — `the root device is disk0s2: b(1, 512)`, `hfs: mounted DTVROOT`,
`dtv root: … mounted read-write (dtv_cow=1, dtv_root_rw=1)`, `-sh-3.2#` at 83.6 s, then `uname -a`,
`kern.dtv.disk.blocks_read` = 123,032 with 0 failed requests, `sysctl hw.pagesize` = 16384, `vm_stat`
(`Pages free: 248726` on a 4 GB board) and `ls /`. **A root of macOS 13.5 out of a card, on the real
Pi 5, with a shell**: single-user, no network, no display beyond the framebuffer.

**The same evening, the multi-user half, on the board** (06:13): the same card, the same kernel, the
card's line minus `-s`. `launchd` runs **twenty boot tasks** in its own order and stops at
`EndpointSecurity`: `endpointsecurityd: Timed out waiting for EndpointSecurityDriver to appear
(30.000000 seconds)` at 84.2 s, `Boot task failed: EndpointSecurity - exited due to exit(242)`, the
panic at 87.2 s (`logs/uart_20261211-061256.log`; the same sequence in QEMU, `m3-mu1.log`). The wall
is no longer a shape: **road (1) of Q107 is gated by the kernel's symbol surface**, counted — the
kext's closure needs 1,087 kernel symbols, our kernel exports 919, and the 168 it does not are 151
libkern/IOKit vtable-padding slots and 17 macOS-platform entry points that our `PLATFORM=iPhoneOS`
build never exports (`docs/open-questions.md`, Q107; `docs/research/2026-12-11-m3-macos-card.md`).
**Corrected the same day, after review:** the 151 slots are macOS's vtable ABI, which an embedded build
does not declare, so the road is a kernel of ours built with vtable padding and macOS's container
alignment, seventeen exports, macOS's own HFS+ from the same collection, and a `__PLK_*` prelinker of
ours — road (a′) of Q107, mission M4. It needs neither `PLATFORM=MacOSX` nor a new SDK.

**Mission M4, 2026-12-11** ([the note](docs/research/2026-12-11-m4-macos-kext-abi.md)) took the first two
steps of (a′). The kernel has a **build variant at the macOS kext ABI** — vtable padding, aligned
containers, the 394 padding slots and the seventeen private entry points in its export surface — off
for the embedded build, which keeps its 5,815 exported names and its size (patches 0095 and 0096),
and the padded kernel boots under QEMU to process 1 and to a shell. What is left of (a′) is the
`__PLK_*` prelinker (`tools/prelink/`) and its gate: macOS's own HFS+ mounted on the padded kernel,
first under QEMU, then on the card. Q108 was closed on the way, and not on the cause the review
suspected: the tvOS card's boot ends at `keybag`, on a root mounted read-only, and
`dtv_cow=1 dtv_root_rw=1` are the arguments that decide it.

## Milestones

| Milestone | Status | Exit criterion | Where it stands |
|---|---|---|---|
| **M0 — Reference** | done | the tools and the bench | QEMU `raspi4b`, `virt`, `virt` with a device tree; IPSW tooling, ADT writer (`tools/adt`), payload packer (`tools/payload`), HIL bench (`hil_tools/`) |
| **M1 — Hello UART** | done (2026-12-05) | the loader's banner on the Pi 5's UART | `bootloader/`, at `0x80000` on the stock path; network boot by TFTP from the PiKVM (ADR 0008) |
| **M2 — XNU console** | done (2026-12-06, 09:43) | XNU's banner and a shell on the Pi 5's UART | the kernel's console on the UART and on HDMI (`serial=3`); the whole memory of the board (0039) |
| **M3 — Interrupts** | done (2026-12-08) | the timer, the console and the drivers' interrupts, IPIs | GICv2 (0021, 0041): the timer, the console's receive (SPI 120, 0042), the card (SPI 273), the GPU (SPI 250 and 249, 0078), IPIs as SGI 1 and each CPU's interface (0080) |
| **M4 — Root** | done for reading; writes and speed remain | an HFS+ root of tvOS mounts on the board and `launchd` starts | the whole root of tvOS 16.6 on the card's `TVOS` volume, read by our SDHCI driver (0049, 0050, 0061, 0067, 0079), by PIO at about 4 MiB/s; the writes of userland kept in RAM (0063, 0064); DMA and high speed are gate G3f |
| **M5 — The interface (G1c)** | the boot screen and then the home screen drawn | tvOS's interface drawn at 1080p | the boot screen of tvOS (the logo and the bar of the data migration) on HDMI since 2026-12-08 08:26 (by the CPU) and 16:58 (by the GPU); the home screen of tvOS on 2026-12-14, a keyboard attached, with the software renderer (cycle 42; the tiles' artwork is not drawn, Q113) |
| **M6 — The GPU (G2a, G2b)** | done (2026-12-08) and consolidated | CoreAnimation draws through a Metal device of ours over Mesa | `DtvV3D` (0069 to 0078), `tools/gpu/` (dtvdrm, `libdtv-air`, the Metal bundle), Mesa patches 0001 to 0010; ADR 0013 |
| **M7 — SMP** | done (2026-12-08) | `cpus=4` stable on the board | PSCI `CPU_ON`, `DtvCPU`, the GICv2's SGIs (0079 to 0081); `cpus=` is opt-in, 1 by default |
| **M8 — The rest of the hardware** | accepted (ADR 0014, 2026-12-13) | USB, Ethernet, RP1 interrupts, SSD, sound, a faster card | ordered G3a → G3d → G3c → G3b → G3g → G3e/G3f; D1 (`pciex4_reset=0`) and D2 accepted on 2026-12-13 |

## Gates

### Gates 1 and 2 ([ADR 0012](docs/decisions/0012-resume-behind-two-gates.md))

| Gate | Criterion | Where | Result |
|---|---|---|---|
| G1a | Apple's `launchd` is process 1 and starts one of Apple's daemons | QEMU | **passed** in one session of three or four (2026-12-06, 23:01) |
| G1b | the same | the Pi 5 | **passed** in two sessions (2026-12-07, 07:59) |
| G1c | a frame of Apple's interface on HDMI, drawn by the processor | the Pi 5 | the boot screen of tvOS on HDMI (2026-12-08, 08:26); the home screen on 2026-12-14 with a keyboard attached and the software renderer (cycle 42) |
| G2a | a program of ours clears the screen through Mesa | the Pi 5 | **passed** in one session (2026-12-08, 06:07) |
| G2b | CoreAnimation draws through a Metal device of ours over Mesa | the Pi 5 | **passed** (2026-12-08, 16:58), ADR 0013's four steps in one session |

### The consolidation of G2b (2026-12-08, evening)

Each step measured on the board (and under QEMU first where QEMU can say anything), each a patch.

| Step | What changed | Measured | Where |
|---|---|---|---|
| 0 | Mesa's CLIF decoder reads V3D 7.1 (expat and zlib in the build); `dtv-clif` replays a dump captured without a spec | the lists decoded live on the board, no "Unknown packet"; a host test against the decoding by hand of boot D2 | Mesa patch 0009, `tests/test_clif_host.py` |
| 1a | the scaler of the `Setup` session and the display's diagnostics become patches | the kernel of the series draws the boot screen, 601 s under QEMU | 0074, 0075 |
| 1b | the GPU renders into the IOSurface in place (import as a BO, caches kept coherent) | no surface copied; **28 → 56 swaps a second** | 0076, dtvdrm, Mesa 0010 |
| 1c | the scaler copies by the GPU's TFU | 14,000 copies, none failed; the scaler's CPU work 2,183 → 667 us a frame; Q57 closed (the hub is SPI 250) | 0077 |
| 1d | the GPU's jobs end on its interrupts | three interrupts a frame, no abort in 600 s; the cadence unchanged (the display's 60 Hz) | 0078, the ADT's `gpu` node |
| 1e | four CPUs by PSCI `CPU_ON`; a race in the card's driver found and closed | `4 of 4 CPUs running`, 600 s; the first frame 17 s sooner; Q13, Q26 closed | 0079 to 0081, the ADT's `cpus` and `psci` |

### Gates 3: the rest of the hardware ([ADR 0014](docs/decisions/0014-pcie-and-rp1.md), accepted 2026-12-13)

On 2026-12-13 the author accepted D1 (inherit the link to RP1 with `pciex4_reset=0` in
`configs/pi5/config-netboot.txt` and `config-sdcard.txt`; EEPROM untouched) and D2 (order:
G3a → G3d → G3c → G3b → G3g → G3e/G3f). Session budgets were lifted (L3, L4).

| Gate | Criterion | State | First step |
|---|---|---|---|
| **G3a — RP1 read** | the kernel checks link-up, reads RP1's configuration space (`1de4:0001`, class, firmware-assigned BARs), maps BAR1 and reads chip id `0x20001927`; no write to RP1 | **passed (2026-12-13)** | patch 0104 (`DtvPCIe` + `dtv_pcie_brcm.c`), host fake (43 checks), QEMU non-regression (`lota-virt`), Pi 5 board log `logs/uart_20261213-154933.log` (`1de4:0001`, BAR0 `0x80410000`, BAR1 `0x80000000` → CPU `0x1c_00000000`, chip id `0x20001927`, platform `0x2` ASIC) |
| **G3d — USB, the keyboard** | a key of a USB keyboard reaches `backboardd` | QEMU passed (cycle 30, patches 0102/0103); **Pi 5 controllers + DMA verified (cycle 32, patch 0105)**; **passed on the Pi 5 at tvOS's level (cycle 42, patches 0113 and 0114)**, with the software renderer | `dtv_dwc3.c` + `dtv_xhci.c` + `DtvXHCI.cpp` on RP1 `USBHOST0` (`+0x200000`) & `USBHOST1` (`+0x300000`): both xHCI 1.10 hosts reset/started, live `NO OP` Command TRB passed via 1:1 DMA (`logs/uart_20261213-161656.log`), polling active. On 2026-12-14 (cycle 42): a wireless transceiver `045e:0745` on the port 2 of `xhci[1]`, `keyboard attached (045e:0745, ctrl 1, port 2, slot 1)` 0.35 s after the controllers start, in three boots (`logs/uart_20261214-094445.log`, `logs/uart_20261214-100652.log`, `logs/uart_20261214-104013.log`), where the kernel through 0112 failed Address Device at every retry; the keys of the author reach `backboardd`, and with `dtvmetal_software=1` swaps 14 to 20 follow them and the home screen scrolls (L38: with the GPU a key is taken before the idle screen and does not bring the picture back after it); since patch 0115 the boot mouse of the same transceiver is bound and opened by `backboardd` before its keyboard, and the movement reports of the author reach it (`logs/uart_20261214-114257.log`; a click, the wheel and what tvOS does with a mouse are not seen: Q115) |
| **G3c — Ethernet** | an IP in `192.168.77.0/24`, `ping` and file transfer verified with PiKVM; `en0` DHCP lease under tvOS | **passed: kernel-on-board (cycle 33, patch 0106) and tvOS's level on the board (cycle 41)** — tvOS's own DHCP client gets a lease and the PiKVM's pings are answered, tvOS running from the USB SSD | RP1 Cadence GEM (`MID 0x00070109`) + BCM54213PE PHY (`0x600d84a2`, 1000FD) + OTP MAC from firmware FDT (`xx:xx:xx:xx:xx:01`) + BSD `ifnet` `en0` + IOKit `IONetworkStack`/`IOEthernetInterface`: 10/10 ping (`0%` loss, `0.348 ms` min), PiKVM ARP verified, 256 KiB random TCP transfer at `5.17 MiB/s` with matching SHA-256 across 3 RX / 2 TX ring wraps (`logs/uart_20261213-172534.log`); with tvOS 16.6 from the USB SSD (2026-12-14): `IONetworkStack opened by configd`, `DHCPACK(eth0) 192.168.77.21 … Apple-TV` on the PiKVM, 10 of 10 pings answered 90 s and 200 s after the lease (`0.254` and `0.210 ms` on average), the lease without router nor DNS |
| **G3b — interrupts of RP1** | `mip0` and RP1's MSI-X programmed for USB and Ethernet; interrupt counters rise, polling removed, G3d/G3c proofs re-pass | **passed (cycle 34, patch 0107)** | BCM2712 `mip0` + `pcie2` `in[bar3]` (`0xff_fffff000` → `0x10_00130000`) + RP1 BAR0 MSI-X/`PCIE_APBS`: `USBHOST0` vec 31 / INTID 191 (`irq=1`), `USBHOST1` vec 36 / INTID 196 (`irq=1`, xHCI `IMOD=0`), Ethernet `en0` vec 6 / INTID 166 (`irq=372`, 10/10 ping `0.145 ms` min, 256 KiB random TCP SHA-256 at **`46.38 MiB/s`**, `bna=0/drop=0/RES=0/OVR=0`, polling removed; `logs/uart_20261213-184021.log`) |
| **G3g — USB mass storage** (amendment of 2026-12-10) | a USB SSD enumerated on RP1's xHCI, capacity read, sustained read measured, root `hfs: mounted` | **passed on the Pi 5 (cycle 41, no new patch) and under QEMU (cycle 36, patch 0110)** — L35 measured in cycle 37 and on the board in cycle 41; open under QEMU and at an app's launch on the board, the keyboard being on the board since cycle 42 with no app launched from it there | bulk endpoints and a Bulk-Only Transport disk in the xHCI core, the host `usb-msd` of the disk (`dtvdisk=usb`): under QEMU `QEMU HARDDISK 2.5+`, 2500 MiB, `hfs: mounted TVOS` from the disk, the dashboard and the keyboard from that root (L35: the scene watchdog kills `HeadBoard` at each launch of an app); on the Pi 5 (cycle 41): `USB HIKVISION PSSD 1401`, 122104 MiB, 168.5 MiB/s, `hfs: mounted TVOS` at +54 s, tvOS to `HeadBoard` with no watchdog; since cycle 42 the SSD carries the image of the recipe and the home screen is on the HDMI with the keyboard attached, no app launched from it there yet; [the note of 2026-12-10](docs/research/2026-12-10-boot-from-an-ssd.md) |
| **G3e — sound on HDMI (Q61)** | `mediaserverd` up with an output on HDMI | study first | the BCM2712's HDMI audio, the HAL plug-in `VirtualAudio` that faults (moved aside on the card) |
| **G3f — the card by DMA** | ADMA2 and high speed, the root read well above 4 MiB/s | pending | the SoC's SDHCI (0050) |

## Known issues and small tasks, in no order

- **The scaler's default** (the author's): with four CPUs the TFU gives 52.9 swaps a second and the
  CPU's copy 55.3; the TFU saves 1.5 ms of CPU a frame. 0077 keeps the TFU; `dtvscaler_gpu=0` keeps
  the CPU.
- **HDMI at ten frames a second**: `DtvFramebuffer` copies the presented frame into the loader's
  framebuffer by the CPU, ten times a second unless `dtvfb_hz` says otherwise; the GPU could
  present (a TFU copy, or the scan-out of the surface itself).
- **The cost of coherence**: 16.6 MB of cache cleaned and invalidated per submission for an
  imported target (about 0.9 GB/s at 56 frames a second); a target only the GPU writes may not need
  the clean before.
- **The TFU's own 8 ms** for a raster copy of 8 MB; a blit by the GPU's render pipeline may be faster.
- **The console's receive buffer** (0042) still relies on masking the CPU's interrupts; its ring of
  one producer and one consumer is safe, its direct FIFO read with four CPUs is not proven.
- **With several CPUs**, each idle entry flushes the data cache by set and way (XNU's own code for
  this case); no `CPU_OFF`, no sleep (`haltCPU`, `quiesceCPU`).
- **`cpus=4` in the bench's payloads**: opt-in today; the next payloads should carry it.
- `assetsd` (`sig 6`) and `softwareupdated` (`sig 11`) die in every boot; `mediaserverd`'s plug-in
  `VirtualAudio` faults (Q61); the scene-create watchdog kills `Setup` while it waits (`0x8badf00d`).
- The ADT's `pcie2` node (registers, `mip0`, interrupts) comes with G3a, as `gpu` came with 0078.

## Paused on 2026-12-08 at 23:15

- The bench is neutral (plug off, the TFTP root empty, the service uninstalled, the EEPROM
  untouched since `BOOT_ORDER`), since 22:44:49.
- The card is in the Pi 5: `TVOS` carries the root of tvOS 16.6, `libdtv-air.dylib` `481ec7cd…`
  (Mesa 0001 to 0010, expat and zlib, the import of surfaces) and `DtvMetal.bundle` `88d5d2e9…`; its
  `BOOT` volume still carries the kernel of G1b (the GPU's kernels come by TFTP).
- The clone `third_party/xnu`, branch `darwintv`, holds the series through 0081 (`0d6643e`), which
  `patches/` exports; the netboot trees of the evening are beside the IPSW
  (`notes-t3/s4/claude/netboot-s1e2-cpus4` is the last: `cpus=4`, the TFU).
- Next: the author's word on ADR 0014 (D1, D2), then G3a.

## Paused on 2026-12-11 at 00:00

- The bench is unreachable: from the Mac (`192.0.2.103`), the PiKVM (`192.0.2.152`) and the
  plug (`192.0.2.29`) answer `No route to host` since 23:02 on 2026-12-10. Nothing was flashed,
  nothing was powered, the EEPROM is untouched since `BOOT_ORDER`.
- The DarwinTV card is in the Mac's reader, unmounted, its two volumes copied file by file to a
  backup outside the repository (`backup/card-darwintv/{BOOT,TVOS}`). The image of a macOS card is
  built and read back outside the repository too (`card-macos-5g-m7.img`); writing it over the card
  needs the author to name the device.
- `third_party/xnu` is clean at `6bea729` (patches 0093, 0094), `patches/` exports them, and
  `make check` is green (546 tests).
- The bench was used at 05:14 on 2026-12-11 and put back neutral at 05:58: service uninstalled
  (`inactive`, `not-found`), TFTP root empty, plug off. **The card of macOS is in the Pi 5.**
- Phase A (tvOS) is not a pass (the first boot task ends the boot at `Halt/Restart Timed Out`);
  phase B (the card of macOS) passed, single-user, to a shell — see `HIL_JOURNAL.md`.
- Next: why the tvOS boot ends at `fsck`/`MACH Reboot` where the log of 2026-12-08 ran 160 services;
  and the multiuser road, which palier 4 stopped at `EndpointSecurity`.

## Deliberately deferred

- High memory above 4 GB (the board has 4 GB; the window stops below the peripherals' hole).
- The Bluetooth and the Wi-Fi of the board: after G3, their bus not yet read.
- Training the link to RP1 ourselves (ADR 0014, point 1), until inheriting it is not enough.
- An SSD as the boot medium: USB mass storage (gate G3g, after G3d) or NVMe on the PCIe connector;
  the card remains the medium of the experiments until it hinders
  ([ADR 0014](docs/decisions/0014-pcie-and-rp1.md), amendment of 2026-12-10).

## Non-goals

- Apple ID, iCloud, the App Store, Apple's activation servers: nothing of DarwinTV talks to them.
- Distributing Apple firmware or userland.
