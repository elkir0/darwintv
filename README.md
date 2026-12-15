<div align="center">
  <img src="assets/logo.svg" alt="DarwinTV logo" width="128">
  <h1>DarwinTV</h1>
  <p><strong>Apple's open-source XNU kernel, and the tvOS 16.6 userland on top of it, on a Raspberry Pi 5.</strong></p>
  <p>
    <img alt="status" src="https://img.shields.io/badge/status-pre--alpha-orange">
    <img alt="license" src="https://img.shields.io/badge/license-MIT%20%2B%20APSL--2.0-blue">
    <img alt="platform" src="https://img.shields.io/badge/platform-Raspberry%20Pi%205-c51a4a">
    <img alt="XNU" src="https://img.shields.io/badge/XNU-xnu--8796.141.3-lightgrey">
    <img alt="help wanted" src="https://img.shields.io/badge/help-wanted-brightgreen">
  </p>
</div>

> **This is the HIL lab of [Vincas94/darwintv](https://github.com/Vincas94/darwintv).**
> `Vincas94/darwintv` remains the canonical upstream; this repository is the downstream hardware lab,
> where the bring-up runs on a real Raspberry Pi 5 and is ahead of what upstream has merged.
> [ADR 0010](docs/decisions/0010-downstream-hil-lab.md) records the relationship, and the work is
> offered upstream as [#13](https://github.com/Vincas94/darwintv/pull/13) and
> [#14](https://github.com/Vincas94/darwintv/pull/14). See [Origin and credits](#origin-and-credits).

## Where it stands (2026-12-14)

On a Raspberry Pi 5 (4 GB, rev 1.1, its EEPROM bootloader never updated; only its boot order set to
try the network first), with a serial cable, a keyboard and an HDMI screen:

| Date | What runs on the board | Proof |
|---|---|---|
| 2026-12-06 | XNU (`xnu-8796.141.3` + our patches) boots to a root shell on the serial console | [walls](docs/walls.md) |
| 2026-12-07 | Apple's own `launchd` of tvOS 16.6 is process 1 and starts the tvOS daemons | [proofs](docs/proofs.md), milestone 4 |
| 2026-12-07 | the whole tvOS root is read off the microSD card by an SDHCI driver of ours; every boot task of `launchd` passes; `backboardd` presents frames on HDMI | patches 0049–0067 |
| 2026-12-08 | the V3D 7.1 GPU clears the HDMI frame through Mesa's `v3d` driver, running on tvOS over a GPU driver in our kernel (1920×1080 in 7.8 ms) | gate G2a |
| 2026-12-08 | tvOS's CoreAnimation draws its boot screen through the GPU: Apple's Metal → a Metal device of ours → AIR → NIR → Mesa `v3d` → our driver → V3D | gate G2b |
| 2026-12-14 | the root of tvOS is a USB SSD: 168.5 MiB/s, `hfs: mounted TVOS` 8.3 s after the banner of XNU | `logs/uart_20261214-073055.log`, `-080423.log` |
| 2026-12-14 | `en0` comes up over the RP1's Cadence GEM at 1000 Mb/s full duplex; tvOS's own client takes a DHCP lease and the pings are answered | `logs/uart_20261214-080423.log`; the lease and the ping were read on the PiKVM |
| 2026-12-14 | a USB keyboard attaches on the xHCI of the RP1, and its keys reach `backboardd` | `logs/uart_20261214-092205.log`, `-104013.log` |
| 2026-12-14 | **the home screen of tvOS is on HDMI**; the keys scroll it and move the focus; the mouse is bound | `logs/uart_20261214-104013.log`, `-111829.log`; the captures of [docs/proofs.md](docs/proofs.md) |

What it does **not** do yet: no app is launched from the home screen (the press of `Enter` is not
measured), no click and no turn of the wheel, and a redraw through the GPU after the idle screen
faults ([`docs/limits.md`](docs/limits.md), L38). The Wi-Fi and Bluetooth of the BCM2712, the 40-pin
GPIO and the audio stack have no driver of theirs. Everything that fell and everything that still
stands is in **[docs/walls.md](docs/walls.md)**, with the evidence for each line.

## Help wanted

One person and a bench got this far. The rest of the board needs people who know low-level work on
the Raspberry Pi, XNU/IOKit, or Mesa:

| Track | Why it matters |
|---|---|
| The GPU after the idle screen | L38: the keys reach the shell, the first redraw through the GPU faults |
| Wi-Fi and Bluetooth (on BCM2712) | wireless, and the tvOS remote over Bluetooth |
| 40-pin GPIO | nothing drives it yet |
| SD card: DMA, high speed, writes | the root is read by the CPU (PIO), at 25 MHz, read-only |
| Audio | the audio plug-in is moved out of the HAL, which is what ended `mediaserverd`'s crash loop |
| The macOS route | the kernel builds and boots a macOS 13.5 userland to a shell (the M-series notes in `docs/research/`) |

Each track has its state, its entry points, its open questions and how to test it in
**[docs/help-wanted.md](docs/help-wanted.md)**. Open a discussion or an issue naming the track
before you start, so two people do not write the same driver.

## What the repository carries

This repository carries no FairPlay, activation or DRM circumvention code or documentation, and
contacts no Apple server ([ADR 0010](docs/decisions/0010-downstream-hil-lab.md), [`SECURITY.md`](SECURITY.md)).
What it publishes of the bench is raw: the serial logs of the boots and the captures of the screen,
as they were taken. The images the bench boots are built outside the repository, and the work that
answers the activation question of tvOS is not here and will not be merged. See
[docs/legal.md](docs/legal.md).

## How it boots

```text
BCM2712 boot ROM → EEPROM bootloader (network or microSD)
  └─ DarwinTV loader (bootloader/): reads the firmware's device tree, builds an Apple Device Tree
     and boot_args, EL2 → EL1, jumps to XNU
      └─ XNU xnu-8796.141.3 + patches/0001–0116
          ├─ PL011 console, GICv2 + timer, PRNG, memory map of the Pi 5
          ├─ SDHCI driver → the HFS+ root of tvOS 16.6 on the microSD card, or USB storage
          │  (BOT/SCSI on the xHCI of the RP1) → the same root on a USB SSD
          ├─ DtvPCIe, DtvXHCI and DtvEthernet: RP1 behind PCIe, a keyboard, a mouse, `en0`
          ├─ IOMobileFramebuffer, IOSurface and a scaler, in software → the HDMI framebuffer
          ├─ DtvV3D: a driver for the V3D 7.1 GPU
          └─ launchd (Apple) → backboardd (Apple) → CoreAnimation (Apple)
                └─ Metal (Apple) → DtvMetalDevice → libdtv-air (AIR → NIR)
                      → Mesa v3d → DtvV3D → GPU → HDMI
```

The bench is a Raspberry Pi 5 driven by a PiKVM (power, serial console, HDMI capture), so every boot
is logged from power-on. The journal of every run is [`HIL_JOURNAL.md`](HIL_JOURNAL.md).

## Proofs

Claims here are tied to serial logs captured on the real board and to HDMI captures of the same
boots. [docs/proofs.md](docs/proofs.md) lists them, with their hashes, and says how to reproduce
each milestone on your own Pi 5 with your own copy of the tvOS IPSW.
Common questions (is it real, is it legal, can it play Netflix): [docs/faq.md](docs/faq.md).

## Origin and credits

- **DarwinTV was started by [@Vincas94](https://github.com/Vincas94)** in November 2026:
  the plan, the decisions 0001 to 0009, the bare-metal loader, the Apple Device Tree writer, the
  IPSW and payload tools, the documentation skeleton and the CI. This fork builds on all of it.
- **Since 2026-12-05, [@elkir0](https://github.com/elkir0)**: the hardware bench, the kernel patch
  series 0014 to 0116, the SD card, PCIe, USB, Ethernet and GPU drivers, the tools that build a tvOS
  root, the Metal path. It is offered upstream as Vincas94/darwintv#13 and #14, and it can go back
  the day upstream wants it.
- **The two maintainers** are [@Vincas94](https://github.com/Vincas94), who owns the canonical
  upstream, its documentation, loader and releases, and [@elkir0](https://github.com/elkir0), who
  keeps this lab. [`MAINTAINERS.md`](MAINTAINERS.md) says which area each one reviews, and
  [`GOVERNANCE.md`](GOVERNANCE.md) how decisions are made.
- Ported or adapted, with their licenses kept:
  [ios-sweet](https://github.com/dipa-studio/ios-sweet) (MIT),
  [HakiOS](https://github.com/oosexgang/hakios-xnu-kernel) (MIT / APSL-2.0: the Metal device and
  the AIR front end), XnuPrelink (BSD-2-Clause-Patent), [Mesa](https://mesa3d.org) (MIT).
  [xnu-on-pi](https://github.com/tansanrao/xnu-on-pi) and the Raspberry Pi Linux tree and device
  trees are read as references. Details in [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).

## How this was made

DarwinTV is developed by one person working with AI coding agents (Anthropic's Claude as the main
one, other models for delegated tasks). That is how a kernel port moved this fast, and it is why the
project holds itself to one rule: **a claim about the hardware is worth the log that shows it.**
Every hardware fact has a source and a confidence level in [`docs/facts.md`](docs/facts.md); every
milestone has a serial log. If something here looks wrong, open an issue quoting the line: you will
get the log, or a correction.

AI-assisted contributions are welcome under the same rule: disclose the tools, and be able to
explain every line ([`CONTRIBUTING.md`](CONTRIBUTING.md)).

## What this is not

- Not a distribution of Apple software. No IPSW, kernelcache, firmware, device tree, framework,
  binary, key or image is in this repository or its releases. You bring your own IPSW.
- Not a way to bypass activation, FairPlay or any DRM, and not a way to reach Apple's services.
- Not an Apple TV replacement. Nothing here plays protected content, and nothing will.
- Not a fork of XNU: Apple's kernel is fetched at a pinned tag and patched from `patches/`.

## Quick start

The host tools and the loader:

```sh
git clone https://github.com/elkir0/darwintv.git
cd darwintv
./scripts/bootstrap.sh
source .venv/bin/activate
make check                  # lint + tests + docs
make loader                 # bootloader/build/pi5/loader8.img
make qemu                   # the loader under QEMU raspi4b
```

The kernel, the tvOS root and the bench: [docs/getting-started.md](docs/getting-started.md),
[docs/building-xnu.md](docs/building-xnu.md), [docs/ipsw.md](docs/ipsw.md),
[`hil_tools/README.md`](hil_tools/README.md). Connect a **3.3 V** USB-UART adapter to the Pi 5's
3-pin debug connector at **115200 8N1** ([docs/hardware/pi5.md](docs/hardware/pi5.md)).

## Repository layout

| Path | What |
|---|---|
| `bootloader/` | the bare-metal AArch64 loader: firmware device tree in, Apple Device Tree and `boot_args` out |
| `patches/` | the `git format-patch` series applied to Apple's XNU at the pinned tag (APSL-2.0) |
| `tools/adt/`, `tools/payload/`, `tools/ipsw/` | the Apple Device Tree writer, the payload packer, the IPSW helpers |
| `tools/tvosroot/`, `tools/dyldcache/` | build a tvOS root from **your own** IPSW: owners, modes, jobs, stubs |
| `tools/gpu/` | the GPU path: our libdrm over IOKit, the Metal device, `libdtv-air`, the Mesa patches |
| `tools/init/` | small static programs that stand in for what tvOS lacks at boot |
| `hil_tools/` | the hardware-in-the-loop bench: power, serial, HDMI capture, deploy |
| `scripts/` | build, fetch, root-building and bench scripts |
| `docs/` | facts, open questions, hardware, research notes, decisions (ADRs) |
| `tests/` | tests of the host-side tools |
| `third_party/` | fetched upstreams (XNU, Mesa); never committed |

## Legal

DarwinTV is independent research. It is not affiliated with or endorsed by Apple Inc., Raspberry Pi
Ltd. or the projects it references; "Apple", "Apple TV", "tvOS", "Metal" and "Raspberry Pi" are named
only to say what the code works with. The original code is MIT; patches derived from XNU are
APSL-2.0. What is and is not published, and how to report a concern:
[docs/legal.md](docs/legal.md), [`NOTICE`](NOTICE), [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md).
