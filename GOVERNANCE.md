# Governance

DarwinTV is a research project. This document says who decides what, how changes reach the
canonical tree, and where experimental hardware work lives. It is a project policy, not legal
advice.

## One canonical upstream, one HIL lab

- **`Vincas94/darwintv` is the canonical upstream.** `main` contains reviewed code, docs and
  evidence. Releases and the public documentation are cut from here.
- **`elkir0/darwintv` is the downstream hardware-in-the-loop (HIL) lab.** It may be ahead of
  upstream while a bring-up is being validated on a real board. Reviewed milestones come back
  upstream through pull requests; the lab is not a second project with its own identity.
- The lab must label itself as a downstream lab in its README and keep the upstream credits. It
  must not change the upstream `CITATION.cff`, `CODEOWNERS`, project URLs or `FUNDING` as part of
  an upstream pull request.
- Forks are welcome under the MIT/APSL terms. A fork that wants to be an independent project
  should use a distinct name and say it is a fork, so users are not misled.

## Roles

| Role | Who | Responsibility |
|---|---|---|
| Owner | [@Vincas94](https://github.com/Vincas94) | final decision, repository administration, security policy, releases |
| Upstream maintainer | [@Vincas94](https://github.com/Vincas94) | review, `main`, docs, tools, loader, releases |
| HIL maintainer | [@elkir0](https://github.com/elkir0) (invited 2026-12-12) | hardware bench, BCM2712 patches, SDHCI/display/GPU tracks, HIL PR review. Has **Write**, the highest role GitHub offers an outside collaborator on a user-owned repository; admin stays with the owner. |
| Contributors | anyone | patches, drivers, docs, evidence, reviews |

A maintainer is added with **Write**, not Admin. On a user-owned repository GitHub does not offer
the org-only Maintain/Triage roles to outside collaborators, so Write is the maximum. Merge rights
are enforced with `CODEOWNERS` and branch protection, not with the repository role. Maintainers
review in their area; the owner keeps administration and the final say on security and legal
boundaries.

## How decisions are made

- Small changes: lazy consensus in the PR; one maintainer review is enough.
- Architecture, target, boot medium, XNU pin, page size, interrupt path or security boundary:
  an ADR in `docs/decisions/`, accepted by the owner.
- A security exception (for example, a stand-in for a missing Secure Enclave or trust cache)
  needs its own ADR, an explicit development-only boundary, and owner sign-off. It does not go
  into `main` by default.
- If consensus fails, the owner decides and records the reason in the PR or ADR.

## Pull requests

- One logical change or one stacked milestone per PR. Large bring-ups are split by subsystem.
- CI must pass: `lint + tests`, `bootloader`, `qemu smoke`, plus any new job the change needs.
- Hardware claims need a log (serial from power-on), the board revision and RAM size, the EEPROM
  version, and the SHA-256 of the evidence bundle when one is published.
- Commits are DCO signed-off. AI assistance is disclosed; the contributor must be able to explain
  every line.
- New third-party code needs a licence entry and a provenance row; GPL code may be read, not
  copied, unless the project explicitly changes its licence policy.
- No Apple IPSW, kernelcache, firmware, device tree, userland, key, ticket or built image is
  committed. No FairPlay, activation or DRM circumvention, and no contact with Apple's servers.

## Security stand-ins

Some hardware bring-up needs stand-ins for things the Pi 5 does not have: a trust cache, a
Secure Enclave, an enforcing sandbox. These are research tools, not a security model.

- They live in the **HIL lab or a clearly named development branch**, never in upstream `main` by
  default.
- They must be off by default in any build that is presented as usable, and documented as
  development-only.
- They must never make an Apple device or service accept a request, and never touch FairPlay or
  activation.
- The owner may accept a narrowly scoped stand-in in `main` only after an ADR and a security
  review.

## Releases and evidence

- Releases are tagged from upstream `main`; the HIL lab may publish evidence bundles separately.
- Evidence bundles may contain serial logs and screenshots, with device identifiers redacted, but
  never Apple binaries or extracted assets.
- A release notes the board revision and RAM size it was tested on. A 4 GB result is not a claim
  for an 8 GB board without a separate run or board-agnostic memory discovery.

## Maintainer expectations

- Review in your area within a reasonable time; say when you cannot.
- Do not merge outside your area without the owner or the area maintainer.
- A maintainer who is inactive for six months may be marked emeritus by the owner; the access is
  removed, the credit stays.
- Changes to this document use the same PR/ADR process.

## Credits

DarwinTV was started by Vincas94. The HIL bring-up since 2026-12-05 is by Anthony Dhaene
(`elkir0`), with the AI tools disclosed in the PRs. Both are named in `CITATION.cff` and
`MAINTAINERS.md`.
