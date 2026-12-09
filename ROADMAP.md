# Roadmap

Status as of 2026-12-08. A milestone is done only when someone else can reproduce it
([docs/proofs.md](docs/proofs.md)). What fell and what stands, wall by wall:
[docs/walls.md](docs/walls.md). Where to help: [docs/help-wanted.md](docs/help-wanted.md).

## Milestones

| Milestone | Status | Exit criterion | Where it stands |
|---|---|---|---|
| **M0 — Reference** | done | XNU under QEMU; the tvOS 16.6 IPSW extracts cleanly | QEMU `virt` runs the same kernel and root as the board; the IPSW tools and the ADT writer are tested |
| **M1 — Hello UART** | **done** (night of 2026-12-05) | the DarwinTV loader's banner on the Pi 5 debug UART | boots from TFTP and from the card |
| **M2 — XNU console** | **done** (2026-12-06) | XNU's banner and `bsd_init` on the Pi 5 UART | a root shell on the serial console (patches 0014–0042) |
| **M3 — Interrupts** | partly | GICv2 timer and UART RX interrupts stable | the timer and the console's receive interrupt work through a pexpert GICv2 driver; drivers take their SPIs through pexpert, not through an IOKit interrupt controller (Q11, Q35) |
| **M4 — Root** | **done for reading** (2026-12-07) | an HFS+ root mounts; `launchd` starts | Apple's `launchd` runs from the tvOS root on the microSD card, read by our SDHCI driver (PIO, read-only, writes kept in RAM); DMA, high speed and writes remain |
| **M5 — The interface** | **boot screen** (2026-12-08) | the tvOS interface drawn at 1080p | CoreAnimation draws the boot screen through the GPU; the setup screen is behind the FairPlay wall, which this project does not cross |
| **M6 — The rest of the board** | **open, help wanted** | USB, Ethernet, Wi-Fi, Bluetooth, input, SMP | research only so far; PCIe and RP1 first ([help wanted](docs/help-wanted.md)) |

## Gates

The work was closed on 2026-12-06 and resumed behind exit gates with budgets counted in sessions
([ADR 0012](docs/decisions/0012-resume-behind-two-gates.md)).

| Gate | Criterion | Where | Result |
|---|---|---|---|
| G1a | Apple's `launchd` is process 1 and starts one of Apple's daemons | QEMU | **passed** 2026-12-06 23:01, in session 1 of a budget of 3–4 |
| G1b | the same | the Pi 5 | **passed** 2026-12-07 07:59, in session 2 |
| G1c | a frame of Apple's interface (setup or home screen) on HDMI | the Pi 5 | **not passed**: the boot screen is on HDMI since 2026-12-08, but the setup screen waits on `lockdownd` and FairPlay; two sessions of six spent |
| G2a | a program of ours clears the screen through Mesa | the Pi 5 | **passed** 2026-12-08 06:07, in session 1 of 6 (1920×1080 in 7.8 ms) |
| G2b | CoreAnimation draws through a Metal device of ours over Mesa | the Pi 5 | **passed** 2026-12-08 16:58, in session 1 of 6 ([ADR 0013](docs/decisions/0013-g2b-metal-through-gallium.md)) |

## Next, in order

1. **Make G2b reproducible from the repository alone**: the scaler is patch 0074, with its host
   test (2026-12-08); what is left is to repeat the board boot with a kernel built from the series.
2. **Publish the evidence** of every milestone, and one uncut video of a boot.
3. **PCIe and RP1**: inherit the link the bootloader leaves up with `pciex4_reset=0` (measured on
   2026-12-08) and reach RP1's registers. It is the gate to Ethernet, USB
   and GPIO, and the first track open to contributors.
4. **Input and network**: USB host (HID keyboards), then Ethernet; Wi-Fi and Bluetooth on BCM2712.
5. **The kernel**: secondary CPUs (PSCI), an IOKit interrupt controller, the SD card's DMA, high
   speed and writes.
6. **The boot time and the daemons that crash** (Q61, Q79, Q91), each one answered without
   crossing the FairPlay wall.
7. **The GPU**: asynchronous submissions; the per-frame copy of the scaler done by the GPU instead
   of the CPU (Q98).

## Deliberately deferred

- High memory above 4 GB: the kernel's window stays below the BCM2712 peripheral hole.
- APFS and Apple's kernelcache as it ships (Road B,
  [ADR 0011](docs/decisions/0011-the-root-for-tvos-two-roads.md)): stopped at the NVRAM node
  `/options`; the HFS+ root (Road A) is the road in use.

## Non-goals

- Circumventing FairPlay, activation or any DRM; Apple ID, iCloud, the App Store, activation servers.
- Distributing Apple firmware, binaries or images ([docs/legal.md](docs/legal.md)).
- Playing protected content.
