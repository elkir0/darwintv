# Help wanted: porting tracks

XNU (`xnu-8796.141.3`) boots on a real Raspberry Pi 5 through our bare-metal loader. Apple's
`launchd` and the daemons of tvOS 16.6 run from the microSD card over our `sdio1` driver.
CoreAnimation draws the tvOS boot screen on HDMI through our `DtvV3D` kernel driver, Mesa's Gallium
`v3d` driver, and our `DtvMetal.bundle` device (snapshot of 2026-12-08; see [STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md) and
[ROADMAP.md](https://github.com/elkir0/darwintv/blob/main/ROADMAP.md)).

What you need to work on hardware tracks:

- a **Raspberry Pi 5** (4 GB or 8 GB),
- a **3.3 V USB-UART adapter** on the 3-pin JST-SH debug connector between the microHDMI ports
  (115200 8N1, no VCC; see [pi5.md](hardware/pi5.md) and [test-rig.md](hardware/test-rig.md)),
- a **Mac with Xcode** to build XNU (`RELEASE_ARM64_BCM2712`, no KDK; see [building-xnu.md](building-xnu.md)),
- **your own copy** of the tvOS 16.6 (`20M73`) IPSW for `AppleTV5,3` — never distributed by the
  project (see [ipsw.md](ipsw.md)).

## How to pick a track

- Open a GitHub Discussion or issue naming the track before starting so effort is not duplicated.
- Test under QEMU (`virt` GICv2 or `raspi4b`) before hardware ([testing.md](testing.md)).
- Keep kernel changes in [`patches/`](https://github.com/elkir0/darwintv/tree/main/patches) as one logical change per patch (`git format-patch`) and verify
  `make check` ([CONTRIBUTING.md](https://github.com/elkir0/darwintv/blob/main/CONTRIBUTING.md), [AGENTS.md](https://github.com/elkir0/darwintv/blob/main/AGENTS.md)).
- Add every new hardware fact to [facts.md](facts.md) with a source and `A`/`B`/`C` confidence, and log every
  `C` assumption in [open-questions.md](open-questions.md) with a test.

## Tracks

### 1. PCIe root complex and RP1 bring-up

This track is the gate to Ethernet, USB, and the 40-pin header: all live behind the RP1 southbridge
on PCIe root complex 2 (`pcie2`).

- **State today:** No PCIe or RP1 driver exists. The EEPROM bootloader brings `pcie2`
  (`0x10_00120000`, `0x9310` bytes, `brcm,bcm2712-pcie`, 4 lanes, gen 2; GIC SPIs 233–234, INTA–INTD
  on SPIs 229–232) up itself, enumerates RP1 (`PCIe scan 00001de4:00000001`,
  `RP1_CHIP_INFO 20001927` in its log) and netboots through RP1's Ethernet. With the default
  `config.txt` it then resets the controller: our loader finds the link down (`PCIE_MISC_PCIE_STATUS`
  at `0x10_00124068` reads `0x1e080`: `DL_ACTIVE` and `PHYLINKUP` clear; `PCIE_MISC_PCIE_CTRL` 0,
  so PERST# asserted). **With `pciex4_reset=0`**, an official Pi 5 option of `config.txt`, it does
  not: on 2026-12-08 the same probe read the link up (`0x3e0b0`: `DL_ACTIVE` and `PHYLINKUP` set)
  and PERST# released (`PCIE_MISC_PCIE_CTRL` `0x4`), with the windows unchanged: outbound 0 from
  PCIe `0x80000000` to CPU `0x1c_00000000` (1 GiB), not the window Linux programs; inbound BAR 3 (the
  MSI-X window to `mip0`) closed ([the bench journal](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md) (2026-12-08, 21:08), `logs/uart_20261208-210911.log`;
  [facts.md](facts.md), [pi5.md](hardware/pi5.md)).
- **What is needed, by the short road:** boot with `pciex4_reset=0`, read RP1's configuration space
  only behind the link-up check (an access without link aborts the CPU), find where the bootloader
  placed RP1's BAR1 and read the chip ID `0x20001927` at BAR1 + 0, quiesce RP1's Ethernet and its
  DMA after a network boot, then open the MSI-X window to `mip0` and wire RP1's interrupts as below.
  The state of RP1's own firmware at handoff is **to confirm**.
- **What is needed, by the long road (as Linux does it):** Drive RESCAL (`0x10_00119500`, `brcm,bcm7216-pcie-sata-rescal`) and SW_INIT
  (`0x10_01504318`, `brcm,brcmstb-reset`, bridge line 44 = bank 1 bit 12), program the outbound
  window (CPU `0x1f_00000000` to PCIe `0x0`) and the three inbound windows (including PCIe
  `0xff_fffff000` to `mip0` at `0x10_00130000`, `brcm,bcm2712-mip`, raising edge-triggered GIC SPIs
  128–191 / INTIDs 160–223), bring up the link before any config read (an access without link aborts
  the CPU), enumerate RP1 (`1de4:0001`, chip ID `0x20001927` at BAR1+0), and wire RP1's 61 MSI-X
  interrupt registers at BAR1 + `0x108000` plus RP1 clocks (`+0x18000`, `raspberrypi,rp1-clocks`),
  mailbox (`+0x8000`, `raspberrypi,rp1-mbox`, RP1 IRQ 58), GPIO (`+0xd0000`/`+0xe0000`/`+0xf0000`,
  `raspberrypi,rp1-gpio`, RP1 IRQs 0–2), and DMA (`+0x188000`, `snps,axi-dma-1.01a`, RP1 IRQ 40)
  ([the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) §§3–5). Exact PCI bus/device numbers, BAR sizes, MSI-X table layout, `mip0`
  data-to-SPI decoding (confidence B), and how RP1 firmware is initialised before XNU are **to
  confirm** (Q23).
- **Start here:** [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) (§§3.1–3.6, 4, 5, 7B, 8), [pi5.md](hardware/pi5.md), [facts.md](facts.md) ("PCIe 2 as the firmware
  leaves it", "RP1"), [`patches/0041`](https://github.com/elkir0/darwintv/blob/main/patches/0041-pexpert-arm-GICv2-gives-each-shared-peripheral-interrupt-to-its-handler.patch), and [`bootloader/`](https://github.com/elkir0/darwintv/tree/main/bootloader) for read-only probes.
- **Skills:** PCIe root-complex bring-up, MSI-X and GICv2 edge interrupts, ARM64 MMIO, XNU pexpert
  or IOKit.
- **How to test:** Hardware-only on a Pi 5 (QEMU does not emulate `brcm,bcm2712-pcie` or RP1); first
  capture `lspci -vv`, `/proc/interrupts`, and read-only window registers on Linux Pi 5, then boot a
  kernel probe on the Pi 5. Goal serial lines: e.g. `dtv pcie2: link up, gen2 x4`,
  `dtv rp1: 1de4:0001 chip id 0x20001927, BAR1 mapped at 0x1f00000000`, and an MSI-X interrupt
  firing on its GIC SPI.
- **Open questions:** [Q23](open-questions.md) (plus [Q11](open-questions.md) and [Q55](open-questions.md) for GIC SPI delivery).
- **Difficulty:** **hard** — the link can be inherited from the bootloader (`pciex4_reset=0`),
  but RP1's BARs, its interrupts through `mip0` and MSI-X, and every peripheral behind it are still
  to do on real silicon; the long road adds the Broadcom PCIe host bridge from scratch.

### 2. Ethernet (RP1 Cadence GEM / `macb`)

- **State today:** Not started; blocked on Track 1 (PCIe, RP1, RP1 GPIO, and RP1 clocks). The EEPROM
  bootloader uses Ethernet for TFTP netboot ([network-boot.md](network-boot.md)), then tears down the PCIe link before
  handoff.
- **What is needed:** Write a Cadence GEM driver (`compatible = "raspberrypi,rp1-gem"`,
  `"cdns,macb"`, RP1 offset `0x100000`, size `0x4000`, `ETH_CFG` `+0x104000`, RP1 IRQ 6 — inferred
  GIC SPI 134 / INTID 166, confidence B; [pi5.md](hardware/pi5.md), [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) §§3.3, 3.6, 5.2). Reset the RGMII-ID
  PHY at MDIO address 1 through RP1 GPIO 32 (active low, 5 ms pulse, then release; [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md)
  §3.6), place TX/RX DMA rings in RP1's inbound RAM window (PCIe `0x10_00000000` to CPU `0x0`,
  [facts.md](facts.md)), and expose an `IONetworkInterface` (`en0`) for BSD networking and `configd`
  ([ios-sweet notes](research/2026-12-06-ios-sweet-notes.md)). The exact Ethernet PHY chip model and its MDIO quirks are **to confirm** (no
  open question yet).
- **Start here:** [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) (§3.6, §5.4, §7B steps 8–9), [facts.md](facts.md) ("RP1 peripherals enabled"),
  and [HakiOS/UniXNU notes](research/2026-12-06-hakios-unixnu-notes.md) (`MiniIONetworkStack.cpp`).
- **Skills:** Cadence GEM / `macb` MACs, MDIO/RGMII PHYs, DMA rings, XNU `IONetworkController` and
  `mbuf` KPI.
- **How to test:** Hardware-only on a Pi 5 after Track 1, wired to a local Ethernet peer (such as
  the direct bench link in [test-rig.md](hardware/test-rig.md)). Goal serial lines: e.g.
  `dtv eth: PHY addr 1 link up 1000Mbps full-duplex` and `en0` answering ARP/ICMP ping on the link.
- **Open questions:** [Q23](open-questions.md) (RP1 prerequisite; PHY chip model has no open question yet).
- **Difficulty:** **hard** — Cadence GEM is well documented, but depends on Track 1, RP1
  GPIO/clocks, and XNU's `IONetworkInterface` glue.

### 3. USB host (RP1 DWC3) and USB HID keyboards

- **State today:** Not started; blocked on Track 1 (PCIe, RP1, and RP1 clocks). No USB host
  controller or USB HID driver exists in the kernel.
- **What is needed:** Bring up RP1's two Synopsys DWC3 controllers (`compatible = "snps,dwc3"`):
  `rp1_usb0` at RP1 offset `0x200000` (`0x100000`, RP1 IRQ 31, rising edge; inferred GIC SPI 159,
  confidence B) and `rp1_usb1` at RP1 offset `0x300000` (`0x100000`, RP1 IRQ 36, rising edge;
  inferred GIC SPI 164, confidence B) ([pi5.md](hardware/pi5.md), [facts.md](facts.md), [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) §§3.6, 5.2). Configure DWC3 in
  host mode, implement a minimal xHCI host controller (port reset, control/interrupt pipes, DMA via
  RP1 `dma-ranges`), and add a USB HID boot-protocol keyboard driver feeding key events into the
  `IOHIDEventService` of Track 6. DWC3 PHY/clock state left by RP1 firmware and RP1 DMA translation
  are **to confirm** (Q23; no dedicated USB open question yet).
- **Start here:** [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) (§3.3, §3.6, §7B step 10), [facts.md](facts.md) ("RP1 peripherals enabled"), and
  [patches.md](patches.md) (planned row 0053).
- **Skills:** Synopsys DWC3 and xHCI host controllers, USB enumeration and HID boot protocol, DMA
  coherence, XNU IOKit.
- **How to test:** Host unit tests for xHCI TRB rings and descriptors, then hardware on a Pi 5 after
  Track 1 with a wired USB keyboard plugged into a USB-A port. Goal serial lines: e.g.
  `dtv usb0: xHCI ready`, `dtv usbhid: keyboard attached`, and HID key codes logged on keypress.
- **Open questions:** [Q23](open-questions.md) (RP1 topology), [Q21](open-questions.md) (`PineBoard` HID needs); no dedicated USB open
  question yet.
- **Difficulty:** **very hard** — DWC3 + xHCI bring-up and USB enumeration add substantial driver
  complexity on top of Track 1.

### 4. Wi-Fi (BCM2712 `sdio2`)

- **State today:** Not started, though Wi-Fi sits directly on BCM2712 and does **not** require RP1
  or PCIe ([pi5.md](hardware/pi5.md)). Our `sdio1` microSD driver ([`patches/0049`](https://github.com/elkir0/darwintv/blob/main/patches/0049-bsd-dev-a-disk-of-DarwinTV-as-a-block-device-and-as-the-root.patch), [`0050`](https://github.com/elkir0/darwintv/blob/main/patches/0050-bsd-dev-the-SD-Host-Controller-of-the-BCM2712-reads-the-microSD-card.patch), [`0067`](https://github.com/elkir0/darwintv/blob/main/patches/0067-bsd-dev-the-card-read-by-CMD18-with-Auto-CMD12-up-to-64-KiB-a-command-M4.patch)) already proves
  BCM2712 SDHCI PIO reads.
- **What is needed:** Probe `sdio2` (`0x10_01100000`, SDHCI, GIC SPI 274 in DTS; [pi5.md](hardware/pi5.md), [facts.md](facts.md)),
  add SDIO commands (CMD5, CMD52, CMD53) and writes, identify the onboard wireless chip with its
  power/reset GPIOs and firmware loading path, and expose an `IONetworkInterface` to XNU. The exact
  Wi-Fi chip model, firmware blobs, power/reset pins, whether `sdio2` carries a `cfg` region like
  `sdio1`, and whether SPI 274 matches silicon (see console SPI 120 vs 121 in Q54) are **to
  confirm** (Q54; no Wi-Fi open question yet).
- **Start here:** [pi5.md](hardware/pi5.md), [facts.md](facts.md) ("Wi-Fi", "The card read by its driver on the board"),
  [`patches/0050`](https://github.com/elkir0/darwintv/blob/main/patches/0050-bsd-dev-the-SD-Host-Controller-of-the-BCM2712-reads-the-microSD-card.patch), and [HakiOS/UniXNU notes](research/2026-12-06-hakios-unixnu-notes.md) (`BoardWLAN.cpp`).
- **Skills:** SDIO protocol (CMD52/CMD53), FullMAC Wi-Fi firmware bring-up, 802.11 management, XNU
  `IONetworkInterface`.
- **How to test:** Hardware-only on a Pi 5; read the `sdio2` node in the decompiled firmware DTB
  (`make fetch-dtb`) first, then probe CMD5 / CIS tuples from a kernel or loader test. Goal serial
  lines: e.g. `dtv sdio2: CIS vendor=0x… device=0x…`, firmware loaded, and an AP scan listing local
  SSIDs.
- **Open questions:** [Q54](open-questions.md) (verify tree SPI numbers on hardware); no Wi-Fi open question yet.
- **Difficulty:** **very hard** — requires an SDIO host transport, wireless firmware loading, and
  Apple networking integration.

### 5. Bluetooth (BCM2712 `uarta`)

- **State today:** Not started. Bluetooth sits directly on BCM2712 (`uarta` at `0x10_7d50c000`,
  `compatible = "brcm,bcm7271-uart"`, GIC SPI 276 in DTS; [pi5.md](hardware/pi5.md), [facts.md](facts.md)) and does **not** require
  RP1. Under tvOS 16.6, `bluetoothd` starts at boot and `bluetoothuserd` crashes in a loop
  ([patches.md](patches.md), Q61).
- **What is needed:** Write a driver for `brcm,bcm7271-uart` (distinct from the PL011 debug
  console), verify SPI 276 on hardware (Q54), upload controller firmware over HCI H4, and expose an
  HCI transport that tvOS's Bluetooth stack (and ultimately a Siri Remote; [tvos.md](tvos.md)) can use. The
  exact Bluetooth chip model, firmware patchram path, UART register stride/clock/RTS-CTS wiring,
  power/reset GPIO, and hardware SPI number are **to confirm** (Q54; no Bluetooth open question
  yet).
- **Start here:** [pi5.md](hardware/pi5.md), [facts.md](facts.md) ("Bluetooth"), [tvos.md](tvos.md), [HakiOS/UniXNU notes](research/2026-12-06-hakios-unixnu-notes.md)
  (`BoardBluetooth.cpp`, `bluetooth.md`), and [`patches/0041`](https://github.com/elkir0/darwintv/blob/main/patches/0041-pexpert-arm-GICv2-gives-each-shared-peripheral-interrupt-to-its-handler.patch).
- **Skills:** 16550/BCM7271 UARTs, Bluetooth HCI H4 and patchram loading, BLE/HID-over-GATT, XNU
  IOKit Bluetooth/serial drivers.
- **How to test:** Hardware-only on a Pi 5; begin with an HCI Reset (`0x01 0x03 0x0c 0x00`) over
  `uarta`. Goal serial lines: e.g. `dtv bt: uarta armed`, `dtv bt: HCI Reset OK (BD_ADDR …)`, and
  `bluetoothuserd` no longer crash-looping.
- **Open questions:** [Q61](open-questions.md) (`bluetoothuserd` crash loop), [Q54](open-questions.md) (verify SPI 276 on hardware); no
  dedicated Bluetooth open question yet.
- **Difficulty:** **very hard** — combines a new SoC UART driver, HCI firmware bring-up, and tvOS's
  private Bluetooth/Siri Remote stack.

### 6. Input for the tvOS interface (remote or keyboard path)

- **State today:** No `IOHIDFamily` or input event service exists in the kernel ([STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md),
  [patches.md](patches.md) planned row 0053). The debug UART already delivers interactive RX interrupts
  (`serial=3`, patches [`0041`](https://github.com/elkir0/darwintv/blob/main/patches/0041-pexpert-arm-GICv2-gives-each-shared-peripheral-interrupt-to-its-handler.patch) and [`0042`](https://github.com/elkir0/darwintv/blob/main/patches/0042-pexpert-arm-the-receive-interrupt-of-the-PL011-feeds-the-console-s-input.patch)). HDMI-CEC is **unexplored**: [tvos.md](tvos.md) only lists it under
  what does not work yet, and no HDMI-CEC register map or IRQ is in the repository (**to confirm**,
  no open question yet).
- **What is needed:** Port a minimal `IOHIDEventService` and `IOHIDEventServiceUserClient` (modeled
  on `ios-sweet` patch 0058, which embeds Apple's APSL-2.0 `IOHIDFamily-1915.140.3` event queue;
  [ios-sweet notes](research/2026-12-06-ios-sweet-notes.md)) that `backboardd` and `PineBoard` can open. Start with a UART-injected
  remote/keyboard translator (arrows, select, menu, home mapped to HID keyboard and consumer usages;
  [tvos.md](tvos.md)) so UI input works under QEMU and on the Pi 5 without waiting for RP1, and expose an
  internal kernel hook for Track 3 (USB HID), Track 5 (Bluetooth), or future HDMI-CEC. The exact HID
  usage pages `PineBoard` accepts for navigation are **to confirm** (Q21).
- **Start here:** [patches.md](patches.md) (planned row 0053), [ios-sweet notes](research/2026-12-06-ios-sweet-notes.md) (patch 0058), [comparable projects](research/2026-12-06-comparable-projects.md),
  and [tvos.md](tvos.md).
- **Skills:** XNU IOKit (`IOHIDEventService`, user clients, shared event queues), HID usage tables,
  tvOS userland event debugging.
- **How to test:** QEMU first ([`scripts/boot-tvos-qemu.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/boot-tvos-qemu.sh) with `serial=3`), then the Pi 5 via a
  serial terminal or `hil-uart --send`. Goal serial lines: e.g. `dtv hid: DtvHIDRemote registered`,
  `dtv hid: backboardd opened event service`, and injected key events delivered without crashing
  `backboardd`.
- **Open questions:** [Q21](open-questions.md) (`PineBoard` IOKit HID requirements); HDMI-CEC has no open question yet.
- **Difficulty:** **approachable** — the UART-injected `IOHIDEventService` path runs under QEMU with
  a concrete `xnu-8796` blueprint in `ios-sweet` 0058.

### 7. Secondary CPUs (SMP through PSCI) and interrupts through IOKit

- **State today:** The kernel boots single-core (`cpus=1`). Patch [`0015`](https://github.com/elkir0/darwintv/blob/main/patches/0015-config-arm64-bcm2712-machine-configuration.patch) sets `MAX_CPUS 4` and
  `MAX_CPU_CLUSTERS 1`, patch [`0035`](https://github.com/elkir0/darwintv/blob/main/patches/0035-arm64-start-a-context-synchronization-event-after-the-fp-simd-enable.patch) added `isb sy` after `CPACR_EL1` on `common_start`, and patch
  [`0066`](https://github.com/elkir0/darwintv/blob/main/patches/0066-osfmk-arm-with-one-CPU-the-walks-of-the-secondary-per-CPU-slots-are-empty.patch) guards single-CPU per-CPU walks. On the board, `/psci` reports `method = "smc"`
  (`arm,psci-1.0`, `arm,psci-0.2`), `/cpus/cpu@0..3` use `enable-method = "psci"` with `reg` `0x0`,
  `0x100`, `0x200`, `0x300` (core index in `MPIDR_EL1` Affinity1), and `secondaries entered: 0`
  ([facts.md](facts.md)). Interrupts run through `pe_gicv2.c` (GIC-400 at GICD `0x10_7fff9000`, GICC
  `0x10_7fffa000`, 320 interrupts, 4 CPU interfaces, virtual timer INTID 27; patches [`0021`](https://github.com/elkir0/darwintv/blob/main/patches/0021-pexpert-arm-gicv2-the-timer-s-interrupt-to-rtclock-intr.patch) and
  [`0041`](https://github.com/elkir0/darwintv/blob/main/patches/0041-pexpert-arm-GICv2-gives-each-shared-peripheral-interrupt-to-its-handler.patch)), with no `IOInterruptController` and no GIC SGIs/IPIs.
- **What is needed:** Implement an `IOInterruptController` over GIC-400 registered as
  `IOInterruptController%08X` (matching `AAPL,phandle` for `IODTMapOneInterrupt()`, without writing
  `GICD_IGROUPR` blindly; [patches.md](patches.md) planned row 0043). Add a BCM2712 `IOCPU` driver, GICv2 SGI/IPI
  dispatch, and PSCI `CPU_ON` (`smc #0`) via a secondary entry trampoline (planned row 0044), plus
  `PSCI_SYSTEM_RESET` in `BCM2712PlatformExpert::haltRestart` (planned row 0058). Audit single-mutex
  PRNG callers in patch [`0036`](https://github.com/elkir0/darwintv/blob/main/patches/0036-prng-a-prng-of-the-kernel-s-own-for-the-boards-without-the-crypto-module.patch) holding spin locks before enabling SMP. Whether XNU runs Secure or
  Non-secure on the bench (Q55), whether Pi 5 TF-A answers `PSCI_CPU_ON` from our boot path (Q13),
  and why UART10 is SPI 120 vs 121 (Q54) are **to confirm**.
- **Start here:** [patches.md](patches.md) (patches 0019, 0021, 0035, 0036, 0041; planned rows 0043, 0044, 0058),
  [xnu-on-pi Pi 5 notes](research/2026-12-06-xnu-on-pi-pi5-notes.md), [ios-sweet notes](research/2026-12-06-ios-sweet-notes.md) (patches 0018, 0065, 0078), [ADR 0009](decisions/0009-bcm2712-backport.md), and [`tools/adt/`](https://github.com/elkir0/darwintv/tree/main/tools/adt).
- **Skills:** ARM64 SMP bring-up, PSCI/TF-A, ARM GICv2 (SGIs, PPIs, SPIs, security groups), XNU
  `IOCPU` and `IOInterruptController`.
- **How to test:** QEMU first (`-M virt,gic-version=2 -cpu cortex-a76 -smp 4`, without `cpus=1`),
  then the Pi 5. Goal serial lines: e.g. `dtv cpu: cpus 1..3 online via PSCI`, `hw.ncpu = 4`, and an
  `IOInterruptEventSource` client receiving its SPI cleanly.
- **Open questions:** [Q11](open-questions.md), [Q13](open-questions.md), [Q26](open-questions.md), [Q54](open-questions.md), [Q55](open-questions.md).
- **Difficulty:** **hard** — QEMU makes SMP iteration fast, but GIC security state, secondary cache
  maintenance, and XNU lock ordering on real A76 cores are subtle.

### 8. Storage: DMA, high speed, and writes for the SD card driver (M4)

- **State today:** The `sdio1` microSD driver (`brcm,bcm2712-sdhci` / `brcm,sdhci-brcmstb`, `host`
  `0x10_00fff000`, `cfg` `0x10_00fff400`, GIC SPI 273 / INTID 305, fixed 200 MHz `clk_emmc2`, AON
  GPIO 4 power / 3 IO voltage / 5 card detect at `0x10_7d517c00`; [pi5.md](hardware/pi5.md), [facts.md](facts.md)) boots the full
  tvOS 16.6 root from `disk0s2` ([`patches/0049`](https://github.com/elkir0/darwintv/blob/main/patches/0049-bsd-dev-a-disk-of-DarwinTV-as-a-block-device-and-as-the-root.patch), [`0050`](https://github.com/elkir0/darwintv/blob/main/patches/0050-bsd-dev-the-SD-Host-Controller-of-the-BCM2712-reads-the-microSD-card.patch), [`0061`](https://github.com/elkir0/darwintv/blob/main/patches/0061-bsd-dev-the-driver-of-the-card-measures-its-rate-of-reads-when-asked.patch)). Patch [`0067`](https://github.com/elkir0/darwintv/blob/main/patches/0067-bsd-dev-the-card-read-by-CMD18-with-Auto-CMD12-up-to-64-KiB-a-command-M4.patch) upgraded reads from
  single-block CMD17 (4.01 MiB/s, 121.7 µs/block) to multi-block CMD18 + Auto CMD12 up to 128 blocks
  (64 KiB) by PIO, cutting display-open time from +266.35 s to +82.92 s. Writes stay in RAM via
  [`patches/0063`](https://github.com/elkir0/darwintv/blob/main/patches/0063-bsd-dev-a-disk-of-DarwinTV-writable-in-memory-with-dtv_cow-1.patch) and [`0064`](https://github.com/elkir0/darwintv/blob/main/patches/0064-vfs-a-root-on-the-disk-of-DarwinTV-read-write-over-its-layer-with-dtv_root_rw-1.patch) (`dtv_cow=1`); the card itself is read-only.
- **What is needed:** Finish milestone M4: replace PIO Buffer Data Port reads with SDMA or ADMA2
  (the hardware capabilities register `0x55eec832` advertises both plus high speed; [facts.md](facts.md)),
  negotiate 50 MHz high-speed timing via CMD6 with the `cfg` writes (`SDIO_CFG_SD_PIN_SEL` `+0x44`,
  `SDIO_CFG_MAX_50MHZ_MODE` `+0x1ac`; [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) §6.2), diagnose the intermittent 25 MHz CRC error
  after block 0 (Q86) and per-block cost (Q85), and add opt-in card writes (CMD24/CMD25 behind a
  boot-arg so bring-up stays non-destructive by default). Whether `sdio1` DMA reaches physical RAM
  directly without IOMMU setup (Q58 was answered for the GPU only), whether cards accept 50 MHz high
  speed here (Q85), and what sits at host offset `0x200` (Q83) are **to confirm**.
- **Start here:** [the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) (§§3.5, 6, 7A), [facts.md](facts.md) ("The card read by its driver on the
  board"), [patches.md](patches.md) (planned row 0049), and [`patches/0050`](https://github.com/elkir0/darwintv/blob/main/patches/0050-bsd-dev-the-SD-Host-Controller-of-the-BCM2712-reads-the-microSD-card.patch) + [`0067`](https://github.com/elkir0/darwintv/blob/main/patches/0067-bsd-dev-the-card-read-by-CMD18-with-Auto-CMD12-up-to-64-KiB-a-command-M4.patch).
- **Skills:** SD Host Controller 3.00 spec (SDMA/ADMA2, CMD6/CMD18/CMD25), ARM64 DMA cache
  maintenance, XNU BSD block drivers.
- **How to test:** Host/QEMU fake-host unit tests for ADMA2 descriptors, then real Pi 5 boots with
  `sdhstrate=64` (patch 0061) checked against partition checksums. Goal serial lines: e.g.
  `dtv sdhci: high-speed 50 MHz ADMA2` and `dtv sdhci: rate … MiB/s, 0 errors` well above current
  PIO throughput.
- **Open questions:** [Q16](open-questions.md), [Q58](open-questions.md) (non-GPU DMA), [Q83](open-questions.md), [Q84](open-questions.md), [Q85](open-questions.md), [Q86](open-questions.md).
- **Difficulty:** **hard** — a working PIO driver provides a clean baseline, but DMA cache
  coherence, 50 MHz timing, and Q86 CRC diagnosis require board cycles.

### 9. Display and GPU: async submissions, GPU scaler, and performance

- **State today:** VideoCore VII / V3D 7.1 (`brcm,2712-v3d`, `hub` `0x10_02000000`, `core0`
  `0x10_02008000`, `sms` `0x10_02030800`, GIC SPI 250 hub / SPI 249 core0, firmware mailbox
  `0x10_7c013880` clock 5, direct physical RAM via V3D's 36-bit MMU; [pi5.md](hardware/pi5.md), [facts.md](facts.md)) clears HDMI
  in 7.8 ms via `dtv-v3d-clear` (G2a) and composes the tvOS boot screen from `backboardd` via
  `DtvMetal.bundle` and Mesa `v3d` (G2b step 4). Today [`DtvV3D`](https://github.com/elkir0/darwintv/blob/main/patches/0069-iokit-a-driver-of-the-V3D-7.1-GPU-of-the-Pi-5-DtvV3D-for-Mesa-s-v3d-driver.patch) polls for completion,
  `IOMobileFramebuffer` ([`patches/0052`](https://github.com/elkir0/darwintv/blob/main/patches/0052-iomobileframebuffer-on-the-framebuffer-the-loader-hands-over.patch)) copies into the static bootloader framebuffer (`0x3f400000`
  / `0x3f800000`), and `DtvScaler` ([patches.md](patches.md), patch 0074) copies 8 MiB per 1080p frame on the CPU.
- **What is needed:** Replace polling in `DtvV3D` with interrupt-driven asynchronous submissions on
  core0 SPI 249 (INTID 281, verified pending on `FRDONE`; hub SPI 250 / INTID 282 is **to confirm**,
  Q57), real syncobjs/fences, multi-client queues, and compute (CSD) / TFU jobs. Eliminate the CPU
  scaler bottleneck: either find why tvOS QuartzCore renders into an intermediate surface instead of
  the display page (Q98), or run `AppleM2ScalerCSCDriver` transforms and zero-copy `IOSurface`
  imports (`drawable.m`) on V3D/TFU; verify non-zero source/destination rectangles (Q99). Profile
  and accelerate `libdtv-air` shader compilation (pipeline caching), reduce scanout copies, and
  explore native HDMI page-flipping (`HDMI0` `0x10_7c701400`, `HDMI1` `0x10_7c706400`; [pi5.md](hardware/pi5.md)).
- **Start here:** [GPU through Mesa](research/2026-12-06-gpu-through-mesa.md), [ADR 0013](decisions/0013-g2b-metal-through-gallium.md), [the scaler study](research/2026-12-08-setup-black-frame.md), [patches.md](patches.md) (patches 0051–0055,
  0069–0074), [`tools/gpu/metal/README.md`](https://github.com/elkir0/darwintv/blob/main/tools/gpu/metal/README.md), [`tools/gpu/air/README.md`](https://github.com/elkir0/darwintv/blob/main/tools/gpu/air/README.md), [`tools/gpu/dtvdrm/`](https://github.com/elkir0/darwintv/tree/main/tools/gpu/dtvdrm), and
  [`tools/gpu/clear/`](https://github.com/elkir0/darwintv/tree/main/tools/gpu/clear).
- **Skills:** Mesa Gallium (`v3d`), NIR shader compilers, Linux DRM/V3D scheduling, Metal /
  QuartzCore / IOSurface, XNU IOKit.
- **How to test:** Host tests (`air_metal_test`, scaler tests) and QEMU (`softpipe` via
  `dtvmetal=2 dtvmetal_software=1`), then Pi 5 with `dtvgpu=1 dtvmetal=2 dtvmetal_procs=backboardd`.
  Goal serial lines: e.g. `dtv gpu: IRQ SPI 249 armed, async queue active`,
  `dtv scaler: GPU transform path active`, and steady frame intervals in `dtvfb_stats`.
- **Open questions:** [Q24](open-questions.md), [Q57](open-questions.md), [Q72](open-questions.md), [Q74](open-questions.md), [Q93](open-questions.md), [Q98](open-questions.md), [Q99](open-questions.md).
- **Difficulty:** **hard** — the Metal-to-V3D pipeline already runs end-to-end, but async GPU
  scheduling, zero-copy surfaces, and Mesa `v3d` tuning demand deep graphics experience.

### 10. Unexplored hardware: HDMI audio, thermal sensor and fan, RTC

Nothing is measured yet on the Pi 5 for any of these three subsystems.

- **State today:**
  - *HDMI audio:* Only the first register ranges of `HDMI0` (`0x10_7c701400`) and `HDMI1`
    (`0x10_7c706400`) are recorded ([pi5.md](hardware/pi5.md), [facts.md](facts.md)); RP1 also has disabled `audio_out@94000` and
    I2S0–I2S2 nodes ([the RP1 note](research/2026-12-06-pi5-storage-pcie-rp1.md) §3.6). On tvOS, `mediaserverd` crashed in
    `/Library/Audio/Plug-Ins/HAL/VirtualAudio.plugin` until moved aside ([facts.md](facts.md), Q61). Nothing of
    HDMI audio hardware is measured yet (**to confirm**, no open question yet).
  - *Thermal sensor and fan:* The runtime firmware DTB exposes `/thermal-zones` and `/cooling_fan`
    nodes ([facts.md](facts.md), "The framebuffer is not in the tree"), and the bench board uses an active fan
    ([test-rig.md](hardware/test-rig.md)), but no register addresses, PWM/tachometer lines, or temperature readings are
    recorded — nothing measured yet (**to confirm**, no open question yet).
  - *RTC:* Patch [`0018`](https://github.com/elkir0/darwintv/blob/main/patches/0018-bcm2712-trust-cache-and-rtc-wait-guards.patch) skips XNU's 30 s wait for `IORTC`, so wall-clock time starts without
    hardware backing ([patches.md](patches.md)). The PMIC `DA9091` is noted only for power-cycle discharge
    ([test-rig.md](hardware/test-rig.md)); no RTC register map or bus interface is recorded — nothing measured yet (**to
    confirm**, no open question yet).
- **What is needed:** Decompile the pinned firmware DTB (`make fetch-dtb`), read Raspberry Pi's
  Linux drivers for the thermal sensor, PWM fan, PMIC/RTC, and HDMI audio blocks, record verified
  addresses and IRQs in [facts.md](facts.md), and build minimal XNU drivers (`IORTC`, thermal/fan monitoring,
  and later an `IOAudio`/HDMI audio path).
- **Start here:** [pi5.md](hardware/pi5.md), [facts.md](facts.md), [test-rig.md](hardware/test-rig.md), [`patches/0018`](https://github.com/elkir0/darwintv/blob/main/patches/0018-bcm2712-trust-cache-and-rtc-wait-guards.patch), and `make fetch-dtb`.
- **Skills:** Linux device trees, BCM2712 / PMIC peripheral drivers, XNU IOKit (`IORTC`,
  `IOAudioFamily`).
- **How to test:** DTB inspection on any host, then read-only register probes via [`bootloader/`](https://github.com/elkir0/darwintv/tree/main/bootloader) on a
  Pi 5, then kernel drivers. Goal serial lines: e.g. `dtv rtc: time …` (letting us remove the
  RTC-wait skip in patch 0018), `dtv thermal: temp … C, fan … RPM`, or PCM audio out over HDMI.
- **Open questions:** [Q61](open-questions.md) (`mediaserverd` HAL crash); no open questions yet for HDMI audio hardware,
  thermal/fan, or RTC.
- **Difficulty:** **approachable** — DTB discovery, RTC, and thermal/fan reading are small
  self-contained projects (HDMI audio with CoreAudio HAL is harder).

### 11. Tooling: macOS XNU build job in CI and reproducible builds

- **State today:** [`.github/workflows/ci.yml`](https://github.com/elkir0/darwintv/blob/main/.github/workflows/ci.yml) runs host tests, lint, docs, loader builds, and a
  synthetic QEMU `virt` boot on Linux. [`.github/workflows/xnu.yml`](https://github.com/elkir0/darwintv/blob/main/.github/workflows/xnu.yml) only fetches `xnu-8796.141.3` and
  runs `scripts/apply-patches.sh` on `ubuntu-latest`; CI never compiles XNU ([ci.md](ci.md), [STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md) task
  queue item 7).
- **What is needed:** Add a macOS job in `.github/workflows/xnu.yml` running [`scripts/build-xnu.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/build-xnu.sh)
  for `MACHINE_CONFIGS=BCM2712` (with object-tree caching; [testing.md](testing.md)), and optionally boot the
  built kernel with the FAT test root under QEMU `virt` as an L2 smoke check. Document exact
  reproducible build prerequisites for XNU, [`scripts/build-mesa.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/build-mesa.sh), and [`scripts/build-metal.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/build-metal.sh)
  (Xcode, AppleTVOS SDK, Metal toolchain), and pin workflow `uses:` tags to commit SHAs ([ci.md](ci.md),
  "Hardening"). Which GitHub-hosted `macos-*` runner image and Xcode release compile patches
  0001–0074 cleanly without new clang diagnostics is **to confirm** (no open question yet).
- **Start here:** [ci.md](ci.md), [building-xnu.md](building-xnu.md), [testing.md](testing.md), [`.github/workflows/xnu.yml`](https://github.com/elkir0/darwintv/blob/main/.github/workflows/xnu.yml), and
  [`scripts/build-xnu.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/build-xnu.sh).
- **Skills:** GitHub Actions on macOS runners, Xcode/clang toolchains, XNU build flags, shell
  scripting (`shellcheck` clean).
- **How to test:** Trigger `workflow_dispatch` on a fork's `xnu.yml` workflow plus local
  `make check`. Goal CI log: e.g. `RELEASE_ARM64_BCM2712` linked with zero undefined symbols and a
  QEMU L2 boot reaching `dtv# `.
- **Open questions:** No open question yet (tracked as task queue item 7 in [STATUS.md](https://github.com/elkir0/darwintv/blob/main/STATUS.md)).
- **Difficulty:** **approachable** — requires no Pi 5 hardware and no Apple IPSW; everything is
  verifiable on GitHub Actions and QEMU.

### 12. Kernel stubs, hardware entropy, and non-DRM daemon crash loops

- **State today:** Several tvOS daemons still crash in loops and burn CPU (`locationd`, `triald`,
  `contextstored`, `assistantd`, `installcoordinatord`, `cloudd`, `profiled`, `dmd`; Q61, Q79, Q91),
  `lsd` stalls for minutes in `performJournalRecovery` under QEMU (Q75), `IODTResolveAddressCell`
  occasionally aborts on a NULL parent (Q95), and the kernel still lacks SHA-384/512, AES, and a
  board hardware entropy source (planned rows 0045, 0048, 0057; Q49). Diagnostics `dtvcrash=1`,
  `dtvcrashscan=`, `dtvsample=`, and `dtv kill:` are already built in ([`patches/0056`](https://github.com/elkir0/darwintv/blob/main/patches/0056-a-crash-of-a-process-on-the-console.patch), [`0060`](https://github.com/elkir0/darwintv/blob/main/patches/0060-bsd-a-sampler-of-the-threads-of-processes-with-dtvsample.patch),
  [`0073`](https://github.com/elkir0/darwintv/blob/main/patches/0073-bsd-with-dtvcrash-1-a-SIGKILL-says-whom-it-killed-and-why.patch)).
- **What is needed:** Triage crashing daemons one at a time with `dtvcrashscan=` and `dtvsample=`
  (excluding activation/DRM daemons, which are out of scope below), fix the NULL-parent dereference
  in `IODTResolveAddressCell` (Q95), investigate `launchd` assertion/audit errors (Q63) and
  `SecKeychainForceUpgradeIfNeeded` (Q87), land SHA-384/512 and AES fallbacks when needed, and
  verify the BCM2712 hardware RNG node in the firmware DTB before writing a kernel entropy feeder
  (Q49; exact RNG address and register map on our board are **to confirm**, see [xnu-on-pi Pi 5 notes](research/2026-12-06-xnu-on-pi-pi5-notes.md)
  as a lead).
- **Start here:** [open-questions.md](open-questions.md) (Q49, Q61, Q63, Q75, Q79, Q87, Q91, Q95), [patches.md](patches.md) (planned
  rows 0045, 0048, 0057), and [`scripts/boot-tvos-qemu.sh`](https://github.com/elkir0/darwintv/blob/main/scripts/boot-tvos-qemu.sh).
- **Skills:** XNU BSD/IOKit debugging, ARM64 crash/stack analysis, cryptography primitives.
- **How to test:** Almost all items reproduce under QEMU (`scripts/boot-tvos-qemu.sh` with
  `dtvcrash=1 dtvcrashscan=<daemon>`); hardware entropy (Q49) needs a Pi 5 boot. Goal serial lines:
  e.g. zero `Kernel data abort` across ten QEMU boots for Q95, reduced crash counts for targeted
  daemons, or `dtv rng: seeded kernel PRNG from hardware` on the board.
- **Open questions:** [Q49](open-questions.md), [Q61](open-questions.md), [Q63](open-questions.md), [Q75](open-questions.md), [Q79](open-questions.md), [Q87](open-questions.md), [Q91](open-questions.md), [Q95](open-questions.md).
- **Difficulty:** **approachable** — isolated bug fixes and small kernel stubs that reproduce
  quickly under QEMU.

## What is out of scope

The following are outside this project and will not be accepted (see [CONTRIBUTING.md](https://github.com/elkir0/darwintv/blob/main/CONTRIBUTING.md) and
[ROADMAP.md](https://github.com/elkir0/darwintv/blob/main/ROADMAP.md)):

- distributing Apple IPSWs, kernelcaches, device trees, userland binaries, disk images, keys, or
  activation material,
- any code that circumvents FairPlay, activation, or any DRM, or bypasses Apple's security model
  (`Setup` stops at that wall, which stays standing outside this project's scope),
- making a Pi 5 impersonate an Apple device to Apple's servers (Apple ID, iCloud, App Store, or
  activation servers).
