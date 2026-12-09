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

> **This is the active fork of [Vincas94/darwintv](https://github.com/Vincas94/darwintv).**
> DarwinTV was started there; the work on real hardware happens here since 2026-12-05, and all of
> it is offered upstream ([#13](https://github.com/Vincas94/darwintv/pull/13),
> [#14](https://github.com/Vincas94/darwintv/pull/14)). See [Origin and credits](#origin-and-credits).

## Where it stands (2026-12-08)

On a stock Raspberry Pi 5 (4 GB, rev 1.1, its EEPROM bootloader never updated; only its boot order
set to try the network first), with a serial cable and an HDMI screen:

| Date | What runs on the board | Details |
|---|---|---|
| 2026-12-06 | XNU (`xnu-8796.141.3` + our patches) boots to a root shell on the serial console | [walls](docs/walls.md) |
| 2026-12-07 | Apple's own `launchd` of tvOS 16.6 is process 1 and starts the tvOS daemons | gate G1b |
| 2026-12-07 | the whole tvOS root is read off the microSD card by an SDHCI driver of ours; every boot task of `launchd` passes; `backboardd` presents frames on HDMI | patches 0049–0067 |
| 2026-12-08 | the V3D 7.1 GPU clears the HDMI frame through Mesa's `v3d` driver, running on tvOS over a GPU driver in our kernel (1920×1080 in 7.8 ms) | gate G2a |
| 2026-12-08 | **tvOS's CoreAnimation draws its boot screen through the GPU**: Apple's Metal → a Metal device of ours → AIR → NIR → Mesa `v3d` → our kernel driver → V3D | gate G2b |

What it does **not** do yet: no setup screen or home screen (the boot stops at a wall described
below), one CPU only, no USB, no Ethernet, no Wi-Fi, no Bluetooth, no input device. The boot is
slow: about a minute and a half to the first frame. Everything that fell and everything that still stands is in
**[docs/walls.md](docs/walls.md)**, with the evidence for each line.

## Help wanted

One person and a bench got this far. The rest of the board needs people who know low-level work on
the Raspberry Pi, XNU/IOKit, or Mesa:

| Track | Why it matters |
|---|---|
| PCIe root complex and RP1 | the gate to USB, Ethernet and GPIO; since 2026-12-08 the link can be inherited from the bootloader (`pciex4_reset=0`) |
| Ethernet (RP1, Cadence GEM) | network for tvOS, and a faster dev loop |
| USB host (RP1, 2× DWC3) | keyboards, storage, a remote |
| Wi-Fi and Bluetooth (on BCM2712) | wireless, and the tvOS remote over Bluetooth |
| Input for tvOS | nothing can drive the interface yet |
| SMP and IOKit interrupts | the kernel runs on one core of four |
| SD card: DMA, high speed, writes | the root is read by the CPU (PIO), at 25 MHz, read-only |
| GPU and display | asynchronous submissions, the per-frame copy done by the CPU |

Each track has its state, its entry points, its open questions and how to test it in
**[docs/help-wanted.md](docs/help-wanted.md)**. Open a discussion or an issue naming the track
before you start, so two people do not write the same driver.

## The wall in front: FairPlay

After the boot screen, tvOS launches its first-setup application (`Setup`). `Setup` waits on
`lockdownd`, and `lockdownd` waits on an answer from FairPlay, Apple's DRM. **This project does not
circumvent FairPlay, activation, or any other DRM, contacts no Apple server, and will not merge code
that does.** The work continues on everything that does not depend on that wall: the hardware above,
the boot time, and the daemons that still crash. See [docs/legal.md](docs/legal.md).

## How it boots

```text
BCM2712 boot ROM → EEPROM bootloader (network or microSD)
  └─ DarwinTV loader (bootloader/): reads the firmware's device tree, builds an Apple Device Tree
     and boot_args, EL2 → EL1, jumps to XNU
      └─ XNU xnu-8796.141.3 + patches/0001–0074
          ├─ PL011 console, GICv2 + timer, PRNG, memory map of the Pi 5
          ├─ SDHCI driver → the HFS+ root of tvOS 16.6 on the microSD card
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
  series 0014 to 0074, the SD card and GPU drivers, the tools that build a tvOS root, the Metal path.
  It is offered upstream as Vincas94/darwintv#13 and #14; the upstream repository has been quiet
  since 2026-11-22, so the work continues here, and it can go back the day upstream wants it.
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
