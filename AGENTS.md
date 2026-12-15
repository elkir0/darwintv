# AGENTS.md — instructions for AI coding agents

This file is the contract for AI-assisted work in DarwinTV. Read it before changing anything.

## Read first

1. `README.md` and `STATUS.md`
2. `docs/limits.md` — every limit of the project, who owns it, and what lifts it
3. `docs/decisions/`, starting with ADR 0010 (this repository is the HIL lab of `Vincas94/darwintv`)
4. `docs/facts.md` and `docs/open-questions.md`
5. `docs/ai-handoff.md` and `ARCHITECTURE.md`
6. `docs/hardware/pi5.md` and `docs/boot-flow.md`
7. `docs/patches.md` and `patches/README.md`

## The two limits that do not move

They are L10 and L11 of `docs/limits.md`, and they do not cost the mission anything:

- **Never commit or distribute Apple binaries.** No IPSWs, DMGs, kernelcaches, IM4P payloads,
  device trees, userland, keys or certificates. `third_party/xnu/` is fetched, not committed.
  The mission runs on files that the reader fetches, on the author's own disk.
- **No Apple server is ever contacted.** No activation record, no online challenge, no
  `albert.apple.com`. Every answer the boot needs is computed locally.

Everything else is a row in `docs/limits.md`, with a class, an owner and a way to be lifted.
**Do not write a limit in prose.** A "do not", a budget or a prohibition found anywhere else — a
prompt, `STATUS.md`, a comment — is either a row in the register or a sentence to delete.

**No FairPlay, activation or DRM circumvention.** This repository carries no code whose purpose is
to make activation, the first setup or FairPlay pass, and none that impersonates an Apple device to
Apple's servers (ADR 0010, L1 and L2 of `docs/limits.md`). The images the bench boots are built
outside it. If you think a limit is missing, ask; do not re-invent one in prose.

## The bench first

- **L24 is the first limit of the mission: the emulator's speed.** A guest under TCG runs at a
  twentieth of a core, and it makes walls that tvOS does not have — a 20-second scene watchdog, a
  four-minute migration. A wall measured under TCG is a fact about TCG until it is re-measured at
  native speed.
- The road is one driver wide: a GICv3 in `pexpert` (register blocks from the device tree, as
  `pe_gicv2.c` does it), then `-M virt,gic-version=3 -accel hvf -cpu host`. `hvf` refuses GICv2
  ("HVF does not support GICv2 emulation") and accepts GICv3 — measured on the bench Mac, QEMU
  11.1.0.
- QEMU first, at native speed, wherever it can answer; the board first where it models nothing — the
  card controller, the GPU's scaler, the owners of the HFS+ root, the capture (L14).

## Defaults, not walls

- **No invented hardware facts** (L13). Every address, IRQ or register claim is traceable to
  `docs/hardware/pi5.md`, the Raspberry Pi DTS, a datasheet, or a captured serial log. A `C` fact may
  be acted on under QEMU; it may not be quoted as a result.
- **One logical change per patch**, in `patches/`, exported with `git format-patch` (L15).
- **No destructive commands on hardware** (L16). No `dd` to a boot disk without an explicit human
  confirmation; no flashing, no EEPROM writes, no `rm -rf` on mounted volumes.
- **No budget stops work.** A gate that is missed is a fact to report, not a reason to stop.

## Instruments

A wall falls to one of four instruments, and each is reversible from the image's recipe:

1. a stub or a driver in our kernel;
2. a program of ours in place of a program of Apple's;
3. a preference, a store or a state seeded in the root;
4. a word or two changed in a binary of Apple's, then re-signed ad hoc with its own entitlements.

Every instrument is named in the boot log that carries it, dated in `docs/limits.md` with the row it
lifts, and has the test that says the wall fell. A stub without a test is a wall moved by one file.

## Build and test

```sh
./scripts/bootstrap.sh
source .venv/bin/activate
make check
make loader BOARD=pi5
make loader BOARD=qemu-raspi4b
make qemu                 # needs qemu-system-aarch64
```

- `make check` (ruff, pytest, shellcheck, clang-format, `mkdocs build --strict`) must pass before
  proposing a PR.
- New host-side Python code needs a test in `tests/`.
- New C code must build with `-Wall -Wextra -Werror` and `clang-format`.
- A tvOS boot of the bench: `TVOS_WORK=/tmp/tv-x scripts/boot-tvos-qemu.sh <root.img> <payload> <name>
  <seconds>`, with `TVOS_ACCEL=hvf TVOS_CPU=host TVOS_GIC=3` (the GICv3 of patch 0099).
- The bench image is built outside this repository: the tree builds the kernel, the loader and the
  tools, and the image that boots them is the author's own. Nothing in `scripts/` writes a root of
  tvOS; what the tree carries for a root is read-only tooling (`tools/tvosroot/`), and a step done by
  hand on an image is a step the next image loses (L30).

## Style

- C11, freestanding, tabs (8 columns), `clang-format` (`.clang-format`).
- AArch64 assembly: one instruction per line, comments explain the architectural state.
- Python 3.11+, type hints, `ruff` (`.ruff.toml` via `pyproject.toml`).
- Shell: `#!/usr/bin/env bash`, `set -euo pipefail`, `shellcheck` clean.
- Markdown: one sentence per line is welcome; keep links valid for `mkdocs --strict`.

## Documentation

- **Every hardware fact** gets a row in `docs/facts.md` with a source and `A`/`B`/`C` confidence.
- A `C` fact also gets an entry in `docs/open-questions.md` with a concrete test.
- A fact about the bench says so: the emulator's version, the accelerator, the machine.
- New architectural decision → `docs/decisions/NNNN-title.md` and the index.
- New hardware detail → `docs/hardware/pi5.md` and `docs/facts.md`.
- New milestone/status change → `STATUS.md`, `ROADMAP.md`, `CHANGELOG.md`.
- New research → `docs/research/YYYY-MM-DD-short-title.md`.
- If a source contradicts a fact, fix the fact and record the change in the commit.

## PRs

- Conventional Commits, DCO sign-off (`git commit -s`).
- Describe the test environment: QEMU version, accelerator, board revision, EEPROM version, serial log.
- Disclose AI tools used. You are responsible for every line.
- Keep PRs small and reviewable; do not mix refactors with behavior changes.

## When unsure

Ask. A wrong register address costs days of bring-up. A question costs minutes.
But do not ask what the register, the log or the binary already answers: read it, measure it, write
the row.

## Task runner

Use `make`. There is no `justfile`; do not add a second runner.
