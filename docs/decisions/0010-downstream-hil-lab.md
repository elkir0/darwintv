# ADR 0010 — Canonical upstream and a downstream HIL lab

- **Status:** accepted
- **Date:** 2026-12-12
- **Deciders:** Vincas94, elkir0

## Context

A downstream fork (`elkir0/darwintv`) has brought XNU up on a real Raspberry Pi 5 and opened two
large PRs:

- **#13:** XNU to a root shell, loader handoff, patches 0014–0042, HIL harness; 4 GB board
  `c04171`.
- **#14 (draft):** Apple `launchd`, SD card root, display, GPU/Mesa, Metal; contains #13.

The evidence is substantial: serial logs and HDMI captures are published in an evidence release
with SHA-256 sums, and are reproducible in principle. The PRs have not run upstream CI
(`action_required`), #14 fails several tests on Linux/clang 23, and the work targets a **4 GB**
board while upstream's target is an **8 GB `d04171`**. Patches 0047/0048 also stand in for AMFI
and the sandbox, which the current `CONTRIBUTING.md` does not allow in `main`.

The fork's `main` calls itself the active project and changes the fork's `CITATION`, `CODEOWNERS`
and URLs. The contributor has explicitly offered to rename or co-maintain. Two active projects
with the same name would confuse users and split the community.

## Decision

1. **`Vincas94/darwintv` remains the canonical upstream.** `main` is reviewed, tested code.
2. **`elkir0/darwintv` is the HIL lab**, clearly labelled as a downstream lab, and is credited as
   such. It may be ahead while a bring-up is unvalidated.
3. **`elkir0` is invited as an upstream maintainer**, responsible for the HIL/hardware tracks.
   The invitation grants **Write**, the highest role GitHub offers an outside collaborator on a
   user-owned repository (Maintain/Triage are org-only). `CODEOWNERS` and branch protection carry
   the merge rights; the owner keeps administration and the final security/legal say.
4. **Merge #13 in stages after its gates**: upstream CI green, a clean XNU build from the tag,
   licensing/provenance review, and a run on the 8 GB `d04171` board or a board-agnostic memory
   discovery path. A 4 GB-only result is not an 8 GB claim.
5. **Do not merge #14 as one PR.** Split it into stacked PRs by milestone (root/launchd, SDHCI,
   display, GPU/Mesa, Metal, scaler, docs/bench) and fix the test failures first.
6. **AMFI/sandbox/trust-cache stand-ins stay out of upstream `main`** for now. They live in the
   HIL lab or a named development branch, development-only, with their own ADR if upstream ever
   accepts them. FairPlay/activation/DRM circumvention remains forbidden everywhere.
7. **Credit both maintainers** in `CITATION.cff`, `MAINTAINERS.md` and the README.
8. **Keep branch protection** and require CI before any merge.

## Consequences

- The project keeps one canonical name and one upstream history, while the hardware work can move
  at bench speed in the lab.
- #13 is the bridge: it does not include the security stand-ins, and its test suite passes on
  Linux today (249 passed, 1 skipped).
- #14 remains open and is not merged until split, green on CI, and tested on the 8 GB target.
- The fork's identity changes (CITATION/CODEOWNERS/URLs) are not accepted upstream; the fork
  should describe itself as the HIL lab and keep the upstream credits.
- The owner's 8 GB `d04171` board is the acceptance target, not the contributor's 4 GB `c04171`.

## Alternatives considered

- **Let the fork become the project.** Rejected for now: it would move the canonical home and the
  credits without an explicit transfer, and it would put security-sensitive patches on the main
  line.
- **Close both PRs.** Rejected: the work is real, evidenced and valuable; it should be integrated
  in stages.
- **Merge #14 as-is.** Rejected: 127k additions, no upstream CI, four Linux test failures, 4 GB
  only, and the security stand-ins.
- **Add `elkir0` as Admin.** Rejected: Write plus `CODEOWNERS` is enough for the hardware tracks;
  administration stays with the owner.
