# What is published, and what never is

DarwinTV runs Apple's software on hardware Apple did not make. That is legitimate research only if
the project is strict about two things: it never distributes Apple's software, and it never
circumvents Apple's protection measures. This page says where the line is, for contributors and for
anyone who wants to check. It is a policy, not legal advice.

## The short version

- **No Apple software, ever**, in this repository, its history, its releases or its issues.
  You bring your own copy of the tvOS IPSW; the project tells you which one and how to check it.
- **No circumvention** of FairPlay, activation or any other DRM, and **no contact with Apple's
  servers**. The project's code never talks to an Apple service.
- **Our code is open**: original code under MIT, patches to XNU under APSL-2.0, ported code under
  the license it came with ([`THIRD_PARTY_LICENSES.md`](https://github.com/elkir0/darwintv/blob/main/THIRD_PARTY_LICENSES.md)).

## What this repository contains

| Content | License | Notes |
|---|---|---|
| The bare-metal loader, the host tools, the bench tools, the tests | MIT | written for this project |
| The XNU patch series in `patches/` | APSL-2.0 | applied to Apple's open-source XNU, fetched at a pinned tag; Apple's notices kept |
| Code ported from ios-sweet, HakiOS, XnuPrelink | their own (MIT, APSL-2.0, BSD-2-Clause-Patent) | headers keep the original copyright lines |
| Patches to Mesa in `tools/gpu/mesa-patches/` | MIT, as Mesa | Mesa itself is fetched, not committed |
| Facts about the hardware and about tvOS | documentation | each with its source in [the facts](facts.md) |

## What is never published

| Never | Why it matters |
|---|---|
| IPSWs, DMGs and anything extracted from them: the kernelcache, kexts, the dyld shared cache, frameworks, daemons, firmware, Apple device trees, `.metallib` shaders, fonts, images and other assets | Apple's copyrighted software; you extract them from your own IPSW, on your own machine |
| Built artifacts that contain any of the above: `payload.bin` (it carries Apple's closed kexts, prelinked), root images, SD card images, `.ipsw`-derived bundles | the same files, repackaged; they are built locally by the scripts and stay local |
| Keys, certificates, tickets (`IM4M`, `APTicket`), activation records, device identifiers of real Apple devices | not ours to share; the project uses a machine identifier of its own |
| Code that circumvents FairPlay, activation or any DRM, or that talks to Apple's servers | see "The FairPlay wall" below |
| Dumps, listings or decompiled sources of Apple binaries | facts read from them (an offset, a selector name, the name of a service a daemon waits on) are recorded as facts, to make our code interoperate; the code itself is not reproduced |

`.gitignore` refuses the usual file types (`*.ipsw`, `*.dmg`, `*.im4p`, `*.img`, `*.bin`, `/logs/`
and more), and the contributor checklist repeats the rule. A commit that slips through is removed
from the history, not only from the tip.

## The FairPlay wall

On the board, tvOS boots to its boot screen, then launches its first-setup application. That
application waits on `lockdownd`, which waits on FairPlay. The project stops there: it does not make
FairPlay answer, does not make `lockdownd` skip it, and does not seed an activation state. Work goes
on around it (hardware drivers, boot time, the daemons that crash), and a pull request that crosses
that line is closed. Nothing in DarwinTV plays protected content or reaches Apple's services, and
nothing will.

## Screenshots, logs and videos

The project publishes evidence of its state ([proofs](proofs.md)) with these limits:

- **Serial logs of our own boots** are published as captured, minus device identifiers (MAC
  addresses, serial numbers) and paths of the author's machine. A log quotes what Apple's daemons
  print; it is published as a measurement, not as a copy of their code.
- **HDMI captures and videos** show what tvOS draws, which on the boot screen is Apple's logo. They
  are published in small numbers, to document a milestone, never as assets. The project's own
  name and logo use no Apple mark.
- Names such as "Apple", "Apple TV", "tvOS", "Metal" and "Raspberry Pi" are used only to say what
  the code works with ([`NOTICE`](https://github.com/elkir0/darwintv/blob/main/NOTICE)).

## Contributions

- Commits are signed off (Developer Certificate of Origin, `git commit -s`): you certify that you
  have the right to submit the change under the project's licenses.
- Linux drivers (GPL-2.0) and other copyleft code may be **read** to learn how the hardware behaves;
  their code is not copied into this repository, whose files are MIT or APSL-2.0. Cite what you read
  (file and line) in the patch or in [the facts](facts.md).
- A pull request that adds Apple files, a built image, or a circumvention is closed, whatever else
  it does.

## Reporting a concern

If you hold rights in something you believe this repository should not contain, or if you see
something that breaks the rules above, please report it privately through a
[security advisory](https://github.com/elkir0/darwintv/security/advisories/new) on this repository.
Disputed content is taken down while it is reviewed. Public issues are fine for everything that is
not sensitive.
