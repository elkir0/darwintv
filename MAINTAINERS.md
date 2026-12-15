# Maintainers

| Area | Maintainer | Notes |
|---|---|---|
| Upstream repository, docs, loader, tools, releases | [@Vincas94](https://github.com/Vincas94) | owner; final decision on security/legal boundaries |
| HIL bench, BCM2712 kernel patches, SDHCI, display, GPU/Mesa/Metal | [@elkir0](https://github.com/elkir0) (Anthony Dhaene) | invited 2026-12-12 with **Write** — the maximum outside-collaborator role on a user-owned repo. HIL lab at `elkir0/darwintv` |

## Review areas

- **@Vincas94:** `docs/`, `tools/`, `bootloader/`, `GOVERNANCE.md`, security policy, releases.
- **@elkir0:** `patches/`, `hil_tools/`, `tools/tvosroot/`, `tools/gpu/`, hardware facts and
  HIL evidence. Upstream merges of these areas need a CI run and the 8 GB/board-agnostic gate.

## Expectations

- Review within a reasonable time, or say when you cannot.
- Do not merge outside your area without the owner or the area maintainer.
- Hardware claims carry a log, board revision, RAM size and EEPROM version.
- Security stand-ins (AMFI/sandbox/trust-cache) stay in the HIL lab or a development branch; they
  do not enter `main` without an ADR and owner sign-off.
- AI-assisted contributions are disclosed; the contributor is responsible for every line.

See [`GOVERNANCE.md`](GOVERNANCE.md) for the decision process and the canonical-upstream/HIL-lab
relationship.
