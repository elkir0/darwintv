# AGENTS.md — instructions for AI coding agents

This file is the contract for AI-assisted work in DarwinTV. Read it before changing anything.

## Read first

1. `STATUS.md`
2. `docs/facts.md`
3. `docs/open-questions.md`
4. `docs/ai-handoff.md`
5. `README.md` and `ARCHITECTURE.md`
6. `docs/hardware/pi5.md` and `docs/boot-flow.md`
7. `docs/patches.md` and `docs/decisions/`

## Hard rules

- **Never commit Apple binaries.** No IPSWs, DMGs, kernelcaches, IM4P/IM4P payloads, device
  trees, userland, keys or certificates. `third_party/xnu/` is fetched, not committed.
- **No activation/DRM circumvention.** Do not add code whose purpose is to impersonate an Apple
  device to Apple's servers.
- **Do not invent hardware facts.** Every address, IRQ or register claim must be traceable to
  `docs/hardware/pi5.md`, the Raspberry Pi DTS, a datasheet, or a captured serial log.
- **Do not break the patch model.** Kernel changes go in `patches/`, one logical change per
  patch, exported with `git format-patch`.
- **Do not run destructive commands on hardware.** No `dd` to a boot disk without an explicit
  human confirmation. No flashing, no EEPROM writes, no `rm -rf` on mounted volumes.
- **QEMU before hardware.** If a change cannot be tested under QEMU, say so and list the exact
  hardware test.
- **`make check` does not build the cross loader.** Run `make loader BOARD=pi5`,
  `BOARD=qemu-raspi4b` and `BOARD=qemu-virt` for bootloader changes; CI uses the cross compiler.
- **No AMFI/sandbox/trust-cache stand-ins in `main`** without an ADR and owner sign-off. They
  belong in the HIL lab or a named development branch, development-only.
- **State the board.** A 4 GB `c04171` result is not an 8 GB `d04171` result; record revision,
  RAM size, EEPROM version and a serial log.

## Build and test

```sh
./scripts/bootstrap.sh
source .venv/bin/activate
make check
make loader BOARD=pi5
make loader BOARD=qemu-raspi4b
make qemu                 # needs qemu-system-aarch64
```

- `make check` must pass before proposing a PR.
- New host-side Python code needs a test in `tests/`.
- New C code must build with `-Wall -Wextra -Werror` and `clang-format`.

## Style

- C11, freestanding, tabs (8 columns), `clang-format` (`.clang-format`).
- AArch64 assembly: one instruction per line, comments explain the architectural state.
- Python 3.11+, type hints, `ruff` (`.ruff.toml` via `pyproject.toml`).
- Shell: `#!/usr/bin/env bash`, `set -euo pipefail`, `shellcheck` clean.
- Markdown: one sentence per line is welcome; keep links valid for `mkdocs --strict`.

## Documentation

- **Every hardware fact** gets a row in `docs/facts.md` with a source and `A`/`B`/`C` confidence.
- A `C` fact also gets an entry in `docs/open-questions.md` with a concrete test.
- New architectural decision → `docs/decisions/NNNN-title.md` and the index.
- New hardware detail → `docs/hardware/pi5.md` and `docs/facts.md`.
- New milestone/status change → `STATUS.md`, `ROADMAP.md`, `CHANGELOG.md`.
- New research → `docs/research/YYYY-MM-DD-short-title.md`.
- If a source contradicts a fact, fix the fact and record the change in the commit.

## PRs

- Conventional Commits, DCO sign-off (`git commit -s`).
- Describe the test environment: QEMU version, board revision, EEPROM version, serial log.
- Disclose AI tools used. You are responsible for every line.
- Keep PRs small and reviewable; do not mix refactors with behavior changes.

## When unsure

Ask. A wrong register address costs days of bring-up. A question costs minutes.

## Task runner

Use `make`. There is no `justfile`; do not add a second runner.
