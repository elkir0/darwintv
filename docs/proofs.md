# Proofs

A port like this one is easy to claim and hard to check. This page lists the evidence behind each
milestone of the [status](status.md), says what to look for in it, and how to reproduce it on your
own board. The rule of the project: **a claim about the hardware is worth the log that shows it.**

## How a boot is recorded

The bench is a Raspberry Pi 5 Model B (4 GB, board revision `c04171`, EEPROM bootloader `086b83e3`)
whose power, serial console and HDMI output go through a PiKVM. A run of
[`hil_tools/`](https://github.com/elkir0/darwintv/tree/main/hil_tools) powers the board from off,
captures the debug UART at 115200 baud from the first line of the boot ROM, and grabs the HDMI
output at fixed times. Each line of a log carries the host's wall-clock time and the seconds since
power-on (`[17:08:06.659] +   50.017  …`). The lines before the kernel are the Raspberry Pi
firmware's; then come the DarwinTV loader, XNU, and Apple's daemons.

## The milestones and their evidence

Times are Atlantic time (UTC−4), as on the bench. The files are in the evidence bundle described
below.

| # | Milestone | Date | Serial log | What to look for | HDMI capture |
|---|---|---|---|---|---|
| 1 | XNU boots to a root shell on the Pi 5 | 2026-12-06 09:43 | `uart_20261206-094209.log` | `Darwin Kernel Version 22.6.0` at +51.5 s, the prompt `dtv# ` at +65.2 s | — |
| 2 | The kernel's console on HDMI | 2026-12-06 14:07 | — | — | `screen_20261206-140727.jpg` |
| 3 | Apple's `launchd` of tvOS 16.6 runs on the Pi 5 (gate G1b) | 2026-12-07 07:59 | `uart_20261207-075924.log` | `(system/com.apple.notifyd [49]) <Notice>: service state: running` at +112.3 s | — |
| 4 | Our SD card driver mounts the whole tvOS root | 2026-12-07 13:46 | `uart_20261207-134637.log` | `hfs: mounted TVOS on device b(1, 512)` at +54.1 s, `launchd`'s `hello` at +62.5 s | — |
| 5 | The display service of our kernel on HDMI | 2026-12-07 14:42 | — | — | `screen_20261207-144207.jpg` (its four test bands) |
| 6 | Every boot task of `launchd` passes, `backboardd` opens the display | 2026-12-07 21:40 | `uart_20261207-214048.log` | `MKB_INIT: System Keybag loaded` at +76.1 s, `Early boot complete. Continuing system boot.` at +89.4 s | `screen_20261207-214048.jpg` (black: nothing drawn yet) |
| 7 | The GPU clears the frame through Mesa (gate G2a) | 2026-12-08 06:07 | `uart_20261208-060619.log` | `dtv gpu: … v3d …` at +50.1 s, then `clear+wait: 7837 us` at +79.7 s | `screen_20261208-060619.jpg` (the colour asked, `3080ff`) |
| 8 | CoreAnimation draws the boot screen through the GPU, probes on (gate G2b) | 2026-12-08 16:56 | `uart_20261208-165646.log` | `dtvmetal[backboardd 51]: … samples passed: 8294400` (the background), `… samples passed: 328500` (the logo) at +94 s | — |
| 9 | The same, probes off | 2026-12-08 17:07 | `uart_20261208-170716.log` | `dtv metal: IOAcceleratorES registered (dtvmetal=2)` at +50.1 s, then 39 `dtv stats` lines | `screen_20261208-g2b4l-t100.jpg`, `-t150.jpg`, `-t200.jpg` (the logo and the progress bar moving) |

The story of each run, including what failed before it, is in
[`HIL_JOURNAL.md`](https://github.com/elkir0/darwintv/blob/main/HIL_JOURNAL.md) under the same date
and time, and in [the walls](walls.md).

## The evidence bundle

The logs and captures above are attached to the release `evidence-2026-12-08` of this repository,
with a `SHA256SUMS` file whose content is below, so that each file can be checked against this page.
They are the bench's files with these edits, applied by `sed` and nothing else:

- the MAC addresses of the Pi 5 and of the PiKVM, replaced by `xx:xx:xx:xx:xx:01` and `:02`;
- the path of the author's checkout, removed from the header lines;
- nothing else: the kernel's own version line still names the build user and the commit it was
  built from (`xnu-8796.141.3-38-g08f89eb-dirty` and so on).

```text
d8aa74eb21c9381670d72ef0f03f517cc00e8dc96ae6370c5ac51256361b1d11  screen_20261206-140727.jpg
ac232a7e2e6b437f3a5aa9c2f41d5d120eaaee2340fe9844c22d5c37c0959b40  screen_20261207-144207.jpg
f4ec57a08ff134218dd5c6cea7e52186f7fdfc752d6089225fc1ebc9028c06ea  screen_20261207-214048.jpg
c4bffcf7e9a0b49fb57f06c3db01ed8a01c00ada6223d841671575f70736eb0e  screen_20261208-060619.jpg
21a025f67a84ca165ac736b006953db2babc6ae4e06609b767131b1751418bd1  screen_20261208-g2b4l-t100.jpg
dbcc337aa45b5c5d2c06075bb1040fcdfa9f5c7b19587b247c269c6282831215  screen_20261208-g2b4l-t150.jpg
a413c381a9fd91107a007105928686fed2e2f8091a034b26c52f133f6ea909ec  screen_20261208-g2b4l-t200.jpg
993be5c7d29dc92dfd86f4397e81c608c1cabbe9d4049ab16f07247a20372565  uart_20261206-094209.log
0d6af14855fa8302403690dfca392b724bfce0115413af95d52c5f9b6ab2c9b8  uart_20261207-075924.log
ee23c154db82892b5899eddc6a264eb906b437b8e36fb5577b5d9ed67998c091  uart_20261207-134637.log
730b835ff60d600bffa5bcde20f33cd0aa96e490eae4bc230b2acdfdc18ce638  uart_20261207-214048.log
545ecc48be4ec548f2a34089a67e1becf0ea3c50b3c0dfd5eb7dace910908074  uart_20261208-060619.log
df36f4f0550ce9e4c092357dbd5ddb7af623a69ea9a462c1c0e163cab97f8f6d  uart_20261208-165646.log
2fdc346cf5d2e5d6dd6c93f0584fda971005a09404937e849531f3072ed0bdad  uart_20261208-170716.log
```

The bundle holds no Apple file: a log quotes what Apple's daemons print, and a capture shows what
tvOS draws ([legal](legal.md)). The payloads that booted (`payload.bin`) are not published, because
they carry Apple's kexts, prelinked; their SHA-256 is in the journal.

## Reproducing a milestone

What you need: a Raspberry Pi 5, a microSD card, a 3.3 V USB-UART adapter on the 3-pin debug
connector, a Mac with Xcode to build XNU, and **your own** copy of the tvOS 16.6 IPSW for
`AppleTV5,3` (`AppleTV5,3_16.6_20M73_Restore.ipsw`, SHA-256
`dc1bac6533e61f92cf98a2b29507088d385d823e9764ab0bffc7a02b08b6cdc4`;
see [IPSW extraction](ipsw.md)). No file of Apple's comes from this project.

| Milestones | Read |
|---|---|
| 1–2 | [Getting started](getting-started.md), [Building XNU](building-xnu.md), [Network boot](network-boot.md) |
| 3 | [The two roads to a tvOS root](decisions/0011-the-root-for-tvos-two-roads.md), `scripts/mktvosroot-g1b.sh` |
| 4–6 | `scripts/mktvosroot-display.sh`, `scripts/tvosroot-card-owners.sh`, `scripts/tvosroot-keybag.sh`, [the facts](facts.md) ("The root of the interface by the card") |
| 7 | [The GPU through Mesa](research/2026-12-06-gpu-through-mesa.md), `scripts/build-mesa.sh`, `scripts/tvosroot-card-gpu.sh` |
| 8–9 | [ADR 0013](decisions/0013-g2b-metal-through-gallium.md), `scripts/build-metal.sh`, `scripts/tvosroot-card-metal.sh` |

!!! warning "Known gap"
    The kernel of milestones 8 and 9 was built from a working tree that carried a scaler of ours
    (the service QuartzCore uses to move a frame to the display) before it became patch 0074 of the
    series. Since 2026-12-08 the series 0001 to 0074 applies to a clean `xnu-8796.141.3` and gives
    the kernel tree with that scaler, which a host test checks (`tests/test_dtv_scaler.py`). The
    board boot has not yet been repeated with a kernel built from the series alone; this page will
    say when it is.

If a milestone does not reproduce on your board, that is a result too: open an issue with your
board revision, EEPROM version, `config.txt` and the full serial log.

## A video

A single uncut video of a boot (the board, the serial console and the HDMI screen in one shot,
from power-on to the boot screen drawn by the GPU) is planned. It will be linked here.
