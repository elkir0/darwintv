# Architecture decision records

An ADR records a decision that is expensive to reverse. Add one when you change the target,
the boot medium, the test strategy, the XNU pin, or the legal boundary.

| ADR | Decision |
|---|---|
| [0001](0001-fresh-repo.md) | Fresh repository; pinned XNU + patches, not a fork |
| [0002](0002-pinned-xnu-and-patches.md) | Pin `xnu-8796.141.3`; carry a patch series |
| [0003](0003-target-appletv5-3-tvos-16.md) | Target Apple TV HD / tvOS 16.6 |
| [0004](0004-qemu-first.md) | QEMU before hardware |
| [0005](0005-update-workflow.md) | File-based updates, not reflashing |
| [0006](0006-large-image-boot.md) | Block-backed large images; RAM disk for bring-up |
| [0007](0007-test-strategy.md) | Test pyramid; hardware smoke; UART fallback |
| [0008](0008-ethernet-first.md) | Ethernet/TFTP as the primary hardware loop |
| [0009](0009-bcm2712-backport.md) | Backport BCM2712 to `xnu-8796.141.3`; 16 KiB pages; GICv2 first |
| [0010](0010-downstream-hil-lab.md) | Canonical upstream + downstream HIL lab; staged PRs; security stand-ins out of main |
| [0010](0010-port-from-the-ecosystem.md) | Port the patches of `ios-sweet` and the others instead of deriving them; supersedes point 4 of 0001 (same number as the row above: the two lines of the fork met on 0010) |
| [0011](0011-the-root-for-tvos-two-roads.md) | The root for tvOS: Apple's own kexts prelinked behind gates first; the HFS+ root of 0010 kept whole until B2 passes |
| [0012](0012-resume-behind-two-gates.md) | The work resumes behind two exit gates: Apple's userland drawn by the processor, then the GPU through Mesa; a local `BNCH` |
| [0013](0013-g2b-metal-through-gallium.md) | Gate G2b: a Metal device of ours through Gallium, on HakiOS's first generation |
| [0014](0014-pcie-and-rp1.md) | The rest of the hardware: the PCIe of the BCM2712 and RP1 behind it, one gate at a time (accepted 2026-12-13: D1 `pciex4_reset=0`, D2 ordered G3a → G3d → G3c → G3b → G3g/G3e/G3f; amended 2026-12-10 and 2026-12-13) |
| [0015](0015-endpointsecurity-boot-task-neutralised-locally.md) | The `EndpointSecurity` boot task neutralised locally on the macOS route, until the durable road is ready |

## Template

```markdown
# ADR NNNN — Title

- **Status:** proposed | accepted | superseded
- **Date:** YYYY-MM-DD
- **Deciders:** ...

## Context
...
## Decision
...
## Consequences
...
## Alternatives considered
...
```
