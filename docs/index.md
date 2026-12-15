# DarwinTV

**Apple TV's tvOS userland on a Raspberry Pi 5, via a from-source XNU port.**

DarwinTV is an independent research project. It ports Apple's open-source XNU kernel to the
Raspberry Pi 5 (BCM2712) and runs the unmodified tvOS 16.6 userland on top of it: Apple's `launchd`
and daemons start from the microSD card, and tvOS's CoreAnimation draws its boot screen through the
Pi 5's V3D GPU, via a Metal device of ours over Mesa.

!!! warning "Pre-alpha, help wanted"
    One CPU, no USB, no Ethernet, no Wi-Fi, no Bluetooth, no input, and a wall at the first setup
    screen (FairPlay, which this project does not circumvent). See
    [the walls](walls.md), [the proofs](proofs.md) and [the tracks open to contributors](help-wanted.md).

## Start here

- [Status](status.md) — what exists, what is blocked, the task queue.
- [Walls, fallen and standing](walls.md) — the whole story, with the evidence for each step.
- [Proofs](proofs.md) — the logs and captures of each milestone, and how to reproduce them.
- [Help wanted](help-wanted.md) — the porting tracks open to contributors.
- [Legal](legal.md) — what is published, and what never is.
- [FAQ](faq.md) — is it real, is it legal, can it play Netflix (no).
- [Canonical facts](facts.md) — addresses, clocks, versions, sources, confidence.
- [Open questions](open-questions.md) — what is unknown and how to test it.
- [AI handoff](ai-handoff.md) — how to continue without guessing.
- [Getting started](getting-started.md) — build the M1 loader and wire the serial console.
- [Raspberry Pi 5 hardware](hardware/pi5.md) — addresses, UART, boot configuration.
- [Boot flow](boot-flow.md) — firmware → loader → XNU → userland.
- [tvOS notes](tvos.md) — which Apple TV to target, what is in the IPSW, what `PineBoard` needs.
- [Building XNU](building-xnu.md) — macOS/GitHub Actions, pins, patches, payload.
- [IPSW extraction](ipsw.md) — Apple TV 16.6 file roles and commands.
- [Patch plan](patches.md) — the proposed XNU series and dependencies.
- [Test rig](hardware/test-rig.md) — fill in the actual hardware.
- [Safety](safety.md) — 3.3 V, EEPROM recovery, known-good slots.
- [Initial survey](research/2026-11-08-initial-survey.md) — the research that motivated the project.
- [HIL PR review](reviews/2026-12-12-hil-prs.md) — how #13/#14 are being integrated.
- [Governance](https://github.com/Vincas94/darwintv/blob/main/GOVERNANCE.md) — upstream vs HIL lab.
- [Decisions](decisions/0001-fresh-repo.md) — why this is a fresh repo and not a fork.

## The shape of the project

```text
Pi 5 firmware → DarwinTV loader → XNU (patched xnu-8796.141.3)
                                      ├─ PL011 console, GIC-400 + architectural timer
                                      ├─ SDHCI → HFS+ root of tvOS on the card
                                      ├─ IOMobileFramebuffer, IOSurface, DtvV3D (the GPU)
                                      └─ launchd → backboardd → CoreAnimation
                                            └─ Metal → DtvMetalDevice → Mesa v3d → V3D
```

## What we do not do

- We do not distribute Apple firmware, IPSWs, kernelcaches, device trees or userland.
- We do not circumvent FairPlay, activation or any DRM, and our code never talks to Apple's servers.
- We do not play protected content.

See [Legal](legal.md) and the [tvOS notes](tvos.md) for the boundaries.
