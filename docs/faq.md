# Questions people ask

## Is this real?

Every milestone has a serial log captured on a real Raspberry Pi 5 from power-on, and an HDMI
capture of the same boot. They are listed, with their hashes, in [the proofs](proofs.md), and the
journal of every run is public. If you have a Pi 5, you can reproduce them; if a milestone does not
reproduce, say so in an issue.

## Can it run Apple TV apps, Netflix or Apple TV+?

No, and it will not. The bench reaches the home screen of tvOS 16.6 on a Pi 5 ([proofs](proofs.md)),
and no app is launched from it; nothing here plays protected content. This repository carries no
FairPlay, activation or DRM circumvention code, and talks to no Apple server ([legal](legal.md)).
It is not an Apple TV replacement.

## Can I download an image and try it?

No. The project never distributes Apple software, and a bootable image would contain it. You build
everything from your own copy of the tvOS 16.6 IPSW for `AppleTV5,3`, with the scripts of this
repository ([proofs](proofs.md), "Reproducing a milestone").

## Is it legal?

The project distributes only its own code (MIT), its patches to Apple's open-source XNU (APSL-2.0)
and code ported under its original licenses. It distributes no Apple file and circumvents no
protection measure. What it publishes and what it never does is in [legal](legal.md). This is not
legal advice: the use you make of your own copy of tvOS is yours to judge.

## Why tvOS 16.6 and the Apple TV HD?

The Pi 5's Cortex-A76 has no pointer authentication (PAC). The Apple TV HD (`AppleTV5,3`, A8) runs
an arm64 userland without PAC, and tvOS 16.6 is its last release, close to the iOS 16 work of other
ports ([ADR 0003](decisions/0003-target-appletv5-3-tvos-16.md)).

## Why the Raspberry Pi 5?

It is cheap, documented, and close enough to an Apple TV's shape: a 64-bit ARM SoC, HDMI, a GPU that
Mesa already drives ([why the Pi 5](comparison.md)). And it is a hard, honest test of how much of
Darwin can run on hardware Apple never targeted.

## Was this written by AI?

Largely, yes: by one person working with AI coding agents, Anthropic's Claude first. That is why the
project's rule is that a claim about the hardware is worth the log that shows it, and why every fact
carries a source and a confidence level ([facts](facts.md)). Contributions made with AI tools are
welcome when they are disclosed and their author can explain every line.

## How fast is it?

Slow. The board shows the first frame about a minute and a half after power-on; the kernel uses one
core of four; the root is read from the card by the CPU. That is the work in
[help wanted](help-wanted.md).

## Is this a hostile fork?

No. DarwinTV was started at [Vincas94/darwintv](https://github.com/Vincas94/darwintv), and all the
work here is offered there as pull requests. The fork is where the work happens while upstream is
quiet.
