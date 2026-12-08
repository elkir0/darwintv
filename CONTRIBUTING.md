# Contributing to DarwinTV

Thanks for helping. This is a research project; correctness, reproducibility and a clear
paper trail matter more than speed. The project lives at
[elkir0/darwintv](https://github.com/elkir0/darwintv), the active fork of
[Vincas94/darwintv](https://github.com/Vincas94/darwintv), where it was started.

## Where to start

1. Read [`README.md`](README.md), then [`docs/walls.md`](docs/walls.md): what works on the board, what
   does not, and why.
2. Pick a track in [`docs/help-wanted.md`](docs/help-wanted.md) (PCIe and RP1, Ethernet, USB, Wi-Fi,
   Bluetooth, input, SMP, the SD card, the GPU, tooling) and open an issue with the
   "Take a porting track" form, or a discussion, **before** you start. One person per driver at a time.
3. Read [`AGENTS.md`](AGENTS.md) ("Hard rules") and [`docs/legal.md`](docs/legal.md).

Also welcome:

- hardware facts and corrections, with a source (DTS line, datasheet page, or serial log),
- reproductions of a milestone on your own Pi 5 ([`docs/proofs.md`](docs/proofs.md)), successful or not,
- host-side tools (`tools/`) and documentation.

## Out of scope

These pull requests are closed, whatever else they do:

- Apple files of any kind: IPSWs, kernelcaches, kexts, the dyld cache, frameworks, binaries,
  firmware, device trees, shaders, assets, keys, tickets or activation material,
- built images that contain them (`payload.bin`, root or card images),
- code that circumvents FairPlay, activation or any DRM, or that talks to Apple's servers,
- code copied from GPL projects (the Linux drivers may be read to learn the hardware, not copied).

## Development setup

```sh
./scripts/bootstrap.sh
source .venv/bin/activate
make check
```

`scripts/bootstrap.sh` installs the AArch64 cross compiler, QEMU (if available), Python dev
dependencies, `clang-format`, `shellcheck` and pre-commit hooks.

## Commit style

Use [Conventional Commits](https://www.conventionalcommits.org/):

```text
feat(bootloader): add PL011 console for the Pi 5
fix(adt): encode the GIC reg property as four u64s
docs(tvos): record the AppleTV5,3 IPSW layout
```

Sign off your commits with the Developer Certificate of Origin:

```sh
git commit -s
```

## Patches against XNU

We do **not** keep a 175 MB XNU fork in this repository.

1. `scripts/fetch-xnu.sh` checks out `apple-oss-distributions/xnu` at the pinned tag.
2. Make your change in `third_party/xnu`.
3. Export it:
   ```sh
   git -C third_party/xnu format-patch -1 --stdout > patches/0001-my-change.patch
   ```
4. Name patches `NNNN-short-description.patch`, one logical change per patch.
5. `scripts/apply-patches.sh` must apply the whole series cleanly to a fresh checkout.

Patches derived from XNU are APSL-2.0. Keep Apple's copyright notices.

## AI-assisted contributions

AI assistance is welcome. By opening a PR you assert that:

- you can explain every line of the change,
- you did not paste code from a project whose license forbids it,
- you disclosed the tools used in the PR description,
- you ran the checks and, for hardware changes, attached the serial log.

## Pull request checklist

- [ ] `make check` passes.
- [ ] `make loader` builds for `BOARD=pi5` and `BOARD=qemu-raspi4b`.
- [ ] New hardware facts cite a source in `docs/hardware/pi5.md` or an ADR.
- [ ] `CHANGELOG.md` updated.
- [ ] No Apple binaries, IPSWs, keys or generated images are committed.
- [ ] PR description says how the change was tested (QEMU version, board revision, firmware).

## Reporting hardware results

Include:

- Pi 5 model and RAM size,
- EEPROM/bootloader version (`rpi-eeprom-update`),
- `config.txt`,
- the full serial log from power-on,
- what you expected and what happened.

Do not open a public issue containing a device serial number, calibration data or Apple keys.
