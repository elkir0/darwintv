---
title: The device that was not in the image — the shell renders, and MPS kills it
date: 2026-12-13
kind: research
sources: the boots `x20` to `x26` of 2026-12-13 06:42 to 08:06 Atlantic time on the bench Mac (QEMU 11.1.0, `-M virt,gic-version=3 -accel hvf -cpu host`), `MISSION_LOG.md` cycles 20 to 23, an analysis sub-session (`/tmp/tv-pbcrash/ANSWER.md`)
confidence: A for every measurement quoted; B for the reading of `MPSDevice::GetMPSDevice()`'s family walk, which is a disassembly and not a symbol table
---

# The device that was not in the image

The night of 2026-12-13 was to produce one PNG of `PineBoard`'s interface. It produced something
smaller and more useful: the reason the previous night's wall was not the wall. The application now
renders real pixels under QEMU — and dies, at one instruction, in Apple's own filter library.

## 1. The device was never in the image

Cycle 19 left the mission with a named wall: our Metal device does not execute what `RenderBox` asks
of it, and the list was `DtvMetalDevice.m:1550`'s — visible function tables, vector function
constants, framebuffer reads. Before writing any of it, the image was read:

```
$ grep -a -c -m1 DtvMetalDevice /tmp/root-f1.img
0
```

The bucket every boot of the previous night used carried **no device at all**, and nothing said so.
The boot prints `dtv metal: IOAcceleratorES registered (dtvmetal=2): MetalPluginName=DtvMetal and
MetalPluginClassName=DtvMetalDevice published` — a line the **kernel** writes from the boot argument,
which publishes a *name*, never a file. So `q1` (no device), `s1` (device offered to `backboardd`) and
`v1` (offered to both) were three device-less boots, and the sentence of cycle 19 — "the app renders
through our Metal and produces black" — was wrong at its first word: it rendered through nothing.

The roots of the G2b boots of 2026-12-08 *did* carry it (`logs/qemu_20261208-g2b-h-backboardd.log`:
411 `dtvmetal[…]` lines, `the compiler library softpipe`). It was lost when the images were rebuilt
from the IPSW volume, because the only script that installed it wrote to the **card**
(`scripts/tvosroot-card-metal.sh`) and no script wrote to an **image**. That is L30, and it is lifted
by `scripts/tvosroot-image-metal.sh`: two paths, ad-hoc signed, into a root image, as a plain user.

## 2. The device works, and the shell renders through it

Boot `x21` — same payload as `v1`, same seeded root, plus those two files:

```text
dtvmetal[backboardd 32]: the compiler library softpipe
dtvmetal[PineBoard 5]: the compiler library softpipe
dtvmetal[mediaserverd 6]: not a program named in dtvmetal_procs=: no Metal device here
```

Apple's logo and its bar on the framebuffer are now the device's own blits. And the application, which
in every earlier boot created eight IOSurfaces and committed nothing, builds **1,062 pipelines** and
writes **972 surfaces with content** across 58 lives:

```text
dtvmetal[PineBoard 228]: surface 205 (1920x1080) written back: bytes on average 44 44 43 217,
                         1056 of 1056 sampled pixels not black
```

So the wall of the previous night was a file, and the renderer behind it works well enough to fill
surfaces. The `visible function tables` never came into it.

## 3. What kills the shell: MPS, and a failure report that aborts

Every life ends the same way: `SIGABRT`, one pc (`0x18b01a9a8`), one backtrace, 35 times in a row,
always immediately after our device announces `pipeline SiriSphereMask: sphereVert + sphereFrag` — and
never inside a draw (boot `x22`, `dtvmetal_sync=1`: 335 draws named, none of them Siri's). Named
against the dyld cache by an analysis sub-session, the stack is:

```text
_abort ← _err ← _MTLReportFailure (Metal+0xf82cc) ← -[MPSKernel initWithDevice:] (MPSKernel.mm:95)
       ← MPSImage ← SiriUICore ← SiriUIActivation ← SiriUI+0x29f48
```

`MPSDevice::GetMPSDevice()` (`MPSCore+0x52e10`) asks `-supportsFamily:` 1005, then 1003, then 1002 and
returns NULL for a device that answers no to the three; the answer reaches
`-[MPSKernel initWithDevice:]` as "device is not supported", and `_MTLReportFailure`'s type 0 — enabled
on this system — turns the report into `abort()`. `SiriUICore` builds an `MPSImage` blur for the
dashboard twenty seconds in.

## 4. The family, tried both ways, and withdrawn

Cycle 22 answered **Apple2** — the family MPS's walk ends at. MPS got its device, and a filter then
asked **1008** and aborted on the no. Cycle 23 answered **Apple2 to Apple9**: the shell lived longer
than in any boot so far, and the compositor died instead —

```text
dtvmetal[backboardd 186]: this render pipeline is refused: colour attachment 0: pixel format 554 is
                          one of Apple's extended-range XR formats, which has no Gallium equivalent
```

— over `com.apple.coreanimation.draw.Pw30r…`, 40 `dtv crash: backboardd`, and the framebuffer falling
back to the kernel's console. That is exactly what the code's own comment had predicted on 2026-12-08,
and it is why the answer had been *no* for three days. Both answers were withdrawn the same night; the
device is back to answering the truth, and L31 records what the two boots cost and what would lift it:
a **554** (`BGR10_XR`) colour attachment with a Gallium equivalent, after which Apple2 can be answered
yes and MPS gets the device it insists on.

## 5. What the night leaves

- The device is in an image by a **script**, not by hand, and a boot that has one says so.
- The application renders; the renderer's own facilities (`visible function tables`, `vector function
  constants`, `framebuffer reads`) were never the wall, and one of them — vector function constants —
  has an instrument that was never switched on (`dtvmetal_fc=1`) and a payload built for it (`z14`).
- The wall is `554`, named in a log line of our own device, with the two boots that closed the cheap
  route around it.
- Proof 3's instrument is dead in this configuration: with the compositor drawing through our device,
  patch 0052's `dtv fb: swap` is never walked (0 lines in `x21`, against two in `q1`). The counter has
  to move into the device, or the proof has to be rewritten — which is a decision for the register, not
  for a boot.
- Two guests on one `TVOS_WORK` happened once in the night (`x25`) and cost a repeated boot: the trap
  §2 of the task names is real, and the log of the second guest overwrites the first's.
