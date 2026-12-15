# DarwinTV status

**Snapshot:** 2026-12-14 · **Phase:** pre-alpha · **Pi 5 hardware mission:**
ADR 0014 accepted on 2026-12-13 (D1 `pciex4_reset=0` in Pi 5 `config.txt`, EEPROM untouched; D2
ordered G3a → G3d → G3c → G3b → G3g → G3e/G3f). **Lot A (gate G3a) passed on the real Pi 5**
(cycle 31, patch 0104, `logs/uart_20261213-154933.log`): `DtvPCIe` verifies the inherited Gen2 x4
link, decodes firmware outbound (`0x1c_00000000` → PCIe `0x80000000`, 1 GiB) and inbound
(`in[bar2]` PCIe `0x0` → CPU `0x0`, 64 GiB) windows, reads RP1 `1:00.0` (`1de4:0001`, BAR0
`0x80410000`, BAR1 `0x80000000`, BAR2 `0x80400000`, MSI-X 61 entries) with zero writes to RP1, and
reads SYSINFO `chip_id 0x20001927` (`ASIC`) through BAR1. **Lot B (gate G3d, controller + DMA level)
passed on the real Pi 5** (cycle 32, patch 0105, `logs/uart_20261213-160755.log` & `-161656.log`):
both RP1 `USBHOST0` (`+0x200000`) and `USBHOST1` (`+0x300000`) DWC3 3.30b / xHCI 1.10 controllers
reset, start with 2 scratchpads, complete a live `NO OP` Command TRB via 1:1 PCIe DMA, and enter
polling for USB HID boot keyboards (QEMU `TVOS_USB=1` non-regression passes with Right + Return keys
reaching `DtvHIDKeyboard`); **its keyboard is attached on the Pi 5 and its keys reach `backboardd`**
(cycle 42, patches 0113 and 0114: the wireless transceiver `045e:0745` on the port 2 of `xhci[1]`,
`keyboard attached (045e:0745, ctrl 1, port 2, slot 1)` 0.35 s after the controllers start, in three
boots; Lot B's tvOS level, with the software renderer). **Lot C (gate G3c,
kernel-on-board level) passed on the real Pi 5** (cycle 33, patch 0106; its level at tvOS in cycle 41, below, `logs/uart_20261213-165938.log`
& `-172534.log`): RP1 Cadence GEM (`MID 0x00070109`), BCM54213PE PHY (`0x600d84a2` @ addr 1,
`1000Mbps FD`), board OTP MAC (`xx:xx:xx:xx:xx:01`) propagated from firmware FDT by the loader,
BSD `ifnet` `en0` + IOKit `IONetworkStack`/`IOEthernetInterface` publication: 10/10 ICMP ping
replies from PiKVM (`0%` loss, `0.348 ms` min), PiKVM ARP verified, and 262,144-byte random TCP
transfer via `/bin/dtv-nettest` at `5,171.9 KiB/s` with matching SHA-256 across 3 RX / 2 TX ring
wrap-arounds (`drop=0`, `err=0`). **Lot D (gate G3b — RP1 `mip0` + MSI-X interrupts) passed on the
real Pi 5** (cycle 34, patch 0107, `logs/uart_20261213-181452.log` & `-184021.log`): `pcie2`
`in[bar3]` (`0xff_fffff000` → `0x10_00130000`, 4 KiB) + `mip0` + RP1 MSI-X deliver live hard
interrupts to GICv2 for both USB controllers (`USBHOST0` vec 31 / INTID 191 `irq=1`, `USBHOST1`
vec 36 / INTID 196 `irq=1`, with xHCI `IMOD=0`) and Ethernet `en0` (vec 6 level/IACK / INTID 166,
`irq=372` flat when idle), removing polling and lifting Ethernet performance to `0.145 ms` min ping
(10/10, 0% loss) and **`46.38 MiB/s`** on 256 KiB random TCP SHA-256 (`bna=0, drop=0, RES=0, OVR=0`);
`hil setup --check` and QEMU `TVOS_USB=1` stay green. **Lot G (L34 — tvOS dashboard keyboard
navigation under QEMU) passed** (cycle 35, patches 0108 and 0109 + `scripts/mktvosroot-display.sh`
keeping `System/Library/Audio/UISounds/`): `DtvFramebuffer` publishes `IOMFBUUID` so `PineBoard`
defers keyboard focus to the focused app, `UISounds/focus_change_*.caf` avoids `_UIFocusSoundPool`'s
empty-array crash, and `amfi_static.c` grants `PRIV_WORK_INTERVAL` for UIKit apps (`lotg7`,
`logs/qemu_20261213-lotg7-nav.log` & `g7-0..5-*.png`: `right` moves Photos → Computers → Settings,
`ret` opens `TVSettings`, `down` moves General → Users and Accounts, `esc` returns to `HeadBoard`,
zero crashes). **Lot F (gate G3g — USB mass storage) passed under QEMU** (cycle 36, patch 0110):
the xHCI core drives a Bulk-Only Transport disk beside the keyboard (`QEMU HARDDISK`, 2500 MiB),
and with `dtvdisk=usb rd=disk0 dtv_cow=1` the root of tvOS mounts from it (`hfs: mounted TVOS`):
the dashboard is drawn at +93 s and the keyboard moves the focus, opens `TVSettings` and comes
back, at the price of L35 (the scene watchdog kills `HeadBoard` at each launch of an app). The
same kernel on the Pi 5 keeps the proofs of Lots B, C and D (`logs/uart_20261213-215518.log`).
**L35 measured** (cycle 37, patches 0111 and 0112): a boot from the USB disk asks the disk for about
27,000 pieces (three quarters of 32 KiB or less, 720 MiB) and spends 9.7 s inside them on an idle
host; `IODelay()` blocks on this kernel, and the poll of each transfer cost a timer interrupt and
two changes of context (38,001–45,133 timer interrupts on CPU 0 in thirty seconds; 2,357–3,005 with
the wait spinning, the boot no shorter); the kill of RunningBoard follows none of the three things
put on the first image (15 boots of 16 from the USB disk, 0 from RAM), and its trigger is not
identified. Commands of 1 MiB and a read-ahead of 256 KiB and 128 KiB segments were measured and
not kept (the read-ahead made the boot slower under QEMU: `HeadBoard` at 83 s and 102 s instead of
67 s). The kernel of 0111 and 0112 keeps the proofs of Lots B, C and D on the Pi 5
(`logs/uart_20261214-001738.log`, `logs/uart_20261214-002021.log`). Under QEMU the root on USB
mounts without the program of Q70 and `no-effaceable-storage`.
**Lot F passed on the Pi 5** (cycle 41, the kernel of 0111 and 0112, no new patch; `logs/uart_20261214-073055.log`, `logs/uart_20261214-080423.log`): on a USB SSD of 128 GB that the author put on the lower USB 3 port and wrote himself — `USB HIKVISION PSSD 1401: 250069680 blocks x 512 B (122104 MiB)`, `64 MiB in 379 ms (168.5 MiB/s)`, `hfs: mounted TVOS on device b(2, 0)` 8.3 s after the banner of XNU, in two boots — tvOS runs from it on the board: `HeadBoard` launched 52 s after launchd and still running at +420 s, seven swap lines, 0 watchdog, 0 panic. L35 measured on the board: 0.28 ms a read, the longest 5 ms (the emulator: 0.35 ms, 41 ms); no app was launched there, so its kill is not measured on the board. **Lot C has its three proofs at tvOS's level on the board:** `configd` opens our `en0`, tvOS's own DHCP client gets a lease from the PiKVM (`Apple-TV`, `192.168.77.21`, no router and no DNS: no way out of the bench), and the PiKVM's pings are answered 10 of 10 (`0.25 ms` on average). **In cycle 41 the frame of the board was not seen:** the PiKVM's capture stick was off its USB bus since 2026-12-10, and `hil-screen` had answered `signal` over its placeholder (withdrawn; the tool reads the streamer's state since cycle 41).
**Cycle 42 (2026-12-14): the keyboard on the Pi 5, the home screen on the HDMI, the keys to the shell.** The capture stick of the PiKVM is back on its bus since about 08:47 Atlantic, and the author put a wireless transceiver (`045e:0745`) on the port 2 of `xhci[1]`. **Lot B (gate G3d) passes on the Pi 5 at tvOS's level, with the software renderer** (patches 0113 and 0114): the kernel through 0112 ended Address Device with a USB Transaction Error (completion code 4) at every retry — the probe of the mass storage had left the device addressed, and a device takes SET_ADDRESS only in its default state; with 0113, `keyboard attached (045e:0745, ctrl 1, port 2, slot 1)` 0.35 s after the controllers start, in three boots, and with the software renderer the keys of the author are followed by swaps 14 to 20 and move the home screen (scrolled to its lower rows, Search focused). **With the keyboard attached the home screen of tvOS is on the HDMI:** with the GPU at boot +112 s, with the software renderer at +160 s at the latest; the tiles show their coloured border and a black inside, the artwork of the apps is not drawn, as under QEMU. **Without a keyboard, the boot screen of tvOS and then black** (`docs/open-questions.md`, Q113: does tvOS wait for a keyboard, or was the attach failing every second the cause?). `HeadBoard`'s flow is the same on the board and under QEMU (the same 11 mach messages and the same surfaces 18 to 27). **With the GPU, a key is taken before the idle screen and does not bring the picture back after it:** in the eighth boot the keyboard self-test of the kernel (`dtvhid_test=120`) pressed Right Arrow (0x4F) at +182.3 s — swaps 19 to 30 follow, the wallpaper and the large icon of the focused application are drawn, no line of `dtv gpu: mmu violation` (`logs/uart_20261214-110623.log`); after the idle screen, the arrows of the author at 09:57:25 faulted the GPU at the first redraw (`dtv gpu: mmu violation`, the client L2T, then two render timeouts, a black frame: `logs/uart_20261214-095346.log`), and in a ninth boot a simulated press of the kernel (`dtvhid_test=400`, at +462.1 s) reached `backboardd` and brought nothing at all — no swap, no line of fault, the frame staying black (`logs/uart_20261214-111829.log`). With the software renderer the frame did not go black at the idle screen, in two boots (L38, Q114). **Not measured on the board:** the launch of an app from the keyboard, so L35 at an app's launch; what tvOS does with the mouse of the transceiver. **The boot mouse is bound, and `backboardd` opens it** (patch 0115, `b3b3c61`, the kernel `lotf31`; the boot `lotpi11`, `logs/uart_20261214-114257.log`, the software renderer): "mouse configured, slot 1, endpoint 5"; `backboardd` opens `DtvHIDMouse` at +63.506 s, 0.087 s before the keyboard; from +162.545 s, 40 reports of movement are logged, all reaching it; no pointer appeared and the frame did not change, and a click or a turn of the wheel was not in the logged reports (Q115, answered in part). **Patch 0116** (`e01a5ba`, the kernel `lotf32`) keeps, past the cap of 40 reports of that log, a report whose buttons or wheel differ from the report before; the boot `lotpi12` (`logs/uart_20261214-115743.log`) carries it and reaches the home screen at boot +139 s — a click or a turn of the wheel past the cap is not measured at the time of this writing. The SSD carries the image of the recipe since that morning (the author's `dd`). **The session of 2026-12-14 was closed at the author's word, about 13:30 Atlantic:** the bench neutral from 13:06:57, the commits local and not pushed (through `3f6d2ad`: two fixes of the loader for the CI of the upstream, also over the public head `f6bd7b0` on `ready-pr13-ci-2026-12-14`, the tag that was the branch `pr13/ci-loader`), the launch of an app by `Enter`, a click and a turn of the wheel (Q115) and the boot without the transceiver (Q113) not measured on the board; the publication is his to decide.
**2026-12-14, afternoon: one branch.** At the author's word the repository was reduced to one local branch, `hil/pi5-bringup`: the six others removed, each an ancestor of it, a head on the fork or on the Forgejo, or a tag (`public-pr13-2026-12-06`, `public-pr14-2026-12-08`, `public-fork-home-2026-12-08`, `ready-pr13-ci-2026-12-14`); `docs/ai-handoff.md`, "One branch, and where things live". The worktree of the publication, outside the repository, the clone of the display tree and two worktrees of the kernel tree were removed once checked to hold nothing unique, and the tree of the kernel was measured equal to its 116 patches. The prompts of the past missions are the author's own and stay outside the repository. `forgejo/hil/pi5-bringup` was at `b7aaf02`, the head before the tidy; the commits of the tidy wait for the author's push.
**Lot H (the sideload), passed under QEMU with the test app: its four proofs are in seven boots, the
last on the image of the recipe and its payload** (cycle 40, `tools/hellotv`, `tools/lssync`, `tools.tvosroot.sideload`): an app of ours — Objective-C
and UIKit, ad hoc signed — is on the home screen of tvOS 16.6 (13 tiles with it), the press on its tile
makes FrontBoard spawn it, its frame shows its content, and the line of launchd and the process are in the
log; in `loth31` it received the keys and `menu` sent it to the background as it should.
**L37 is lifted:** in four boots of six the frame of the bench had stayed on the home screen of the
press while the app was in the foreground; it was `dtvfb_rendered=1`, the diagnostic mode of the
framebuffer, and the recipe no longer packs it (`loth33`, `loth34`). The level of Lot H on the Pi 5
waits for a launch of the app from the keyboard on the board, and the app of the lot is the author's to give or
approve. The SSD of Lot F carried the image that boots from the USB disk under QEMU (the QEMU boot `lotf28` of cycle 37, not the kernel of that name) until the
morning of 2026-12-14; since then it carries the image of the recipe (`loth40/root.img`), written by the author,
which lists the test app.
Waiting: the sideload app to give or approve (Lot H), the push, and — for Q113 — one boot with the
transceiver unplugged. No longer waiting: a physical keyboard on the Pi 5 (Lot B) and the capture stick of
the PiKVM (Lot E), both there since cycle 42 (2026-12-14); a new write of a disk of boot waits for the confirmation
of the author (L16; do not touch `darwin-pi5` SD card without go).
**macOS 13.5 on a Pi 5:** a root shell out of a
card on the real board (2026-12-11, 05:52), and the multi-user boot of the same root running twenty
`launchd` boot tasks before it stops at `EndpointSecurity` (2026-12-11, 06:13).
**XNU on a Pi 5:** a root shell on the serial console (2026-12-06, 09:43 Atlantic time). **XNU under QEMU:** Apple's `launchd` of tvOS 16.6 is
process 1 and starts the daemons of tvOS (gate G1a, 2026-12-06, 23:01 Atlantic time).
**Apple's tvOS on the Pi 5:** `launchd` and its daemons run (gate G1b, 2026-12-07, 07:59 Atlantic
time), from a root of 616 MiB that the firmware reads from the SD card behind the kernel.
**From the root of the card:** every boot task of `launchd` passes and Apple's `backboardd`
presents a frame on HDMI (2026-12-07, 21:46 Atlantic time), black. **Under QEMU, PineBoard launches
the first setup of tvOS** (`Setup`, 2026-12-07, 23:05), which waits on `lockdownd`, which waits on
FairPlay. The board reached the same wall (2026-12-08, 01:38). This repository carries no FairPlay,
activation or DRM circumvention code, and nothing in it contacts an Apple server
([`docs/limits.md`](limits.md), L1).
**2026-12-13, the night — the shell runs and the app draws black.** Past `accountsd` (L27: a store of
the daemon's own model, mode 666), the system shell's synchronous check-in turned out to be
`checkInAndWaitForDataMigration:` on `backboardd`'s `com.apple.backboard-system-app-server`, answered
when the data migration ends (`+4:36.891`), after which `PineBoard` runs its `UIApplicationMain` — it
was never blocked. From that moment the boot UI hands the display to the application at `+0:29` and
`PineBoard` creates eight IOSurfaces of its own. The swap counter does not climb and the frame is a
uniform black, because an application's pixels under QEMU come from its own renderer through the
Metal device of `tools/gpu/metal/`, which cannot yet execute what `RenderBox` asks (visible function
tables, vector function constants, framebuffer reads). The next wall is that implementation, and it
is ours.

**2026-12-13 — the bench runs at native speed, and the walls behind it are real.** Patch 0099 adds
`pexpert/arm/pe_gicv3.c`, so `-M virt,gic-version=3 -accel hvf -cpu host` boots the same payload: the
guest now runs **at 1:1 with the host's clock** (boot `b1`: 190 s of guest time in 190 s of wall) where
TCG gave one guest second per four, and the faithful bench (`TVOS_GIC=2` under TCG) is unchanged
(boot `a9`). **L24 is lifted.** The accelerator then answered three questions by saying "not me": the
LaunchServices plugin still takes 4 m 04 s **of guest time**, `accountsd` still dies of `SIGABRT` on
`NSManagedObjectContext` a hundred times a boot, and `backboardd` still reaches 14,000 swaps on the
same schedule with the same Apple-logo frame. The wall left is now measured to fifteen milliseconds:
`accountsd` starts at `+8.1985 s` and dies at `+8.2132 s`, and a boot with the new instrument
`dtvfs=accountsd` (patch 0100) prints **no** file operation at all — its persistent store is never
created or opened, so the failure is decided above the file. **L26 is lifted** by that instrument.
The frame of `PineBoard`'s dashboard has not arrived.

**The GPU of the Pi 5 clears the HDMI frame through Mesa** (gate G2a, 2026-12-08, 06:07 Atlantic
time): a program of ours, Mesa's `v3d` driver over our libdrm, and a driver of the GPU in our kernel.

**The evening of 2026-12-08, the consolidation of G2b** (`ROADMAP.md`; `HIL_JOURNAL.md`, the
entries from 17:35): the GPU renders into the IOSurfaces themselves (the window server's cadence from
28 to 56 swaps a second), the scaler copies by the GPU's TFU, the GPU's jobs end on its interrupts
(Q57 closed), and **the kernel runs on the Pi 5's four CPUs** by PSCI `CPU_ON` (`cpus=4`, 600 s
stable; Q13, Q26 closed), patches 0074 to 0081; Mesa's CLIF decoder reads V3D 7.1. Next, the rest of
the hardware behind RP1: ADR 0014, proposed, its gates G3a to G3f.

**The night of 2026-12-09/10, gate M0** (the first milestone of
[the macOS-on-Pi-5 report](research/2026-12-09-real-macos-on-pi5.md), full account in
[docs/research/2026-12-10-m0-first-attempt.md](research/2026-12-10-m0-first-attempt.md)):
the PAC rewriter `tools/pacstrip` reproduces the report's counts on the three 13.5 binaries and
passes `make check`; patches 0082–0084 let our kernel grade arm64e, pass `ptrauth_disabled=1` to
dyld and emulate the leftover PAC encodings at EL0; under QEMU `virt -cpu cortex-a76` the rewritten
`/bin/ls` is accepted and the rewritten dyld runs and logs its own diagnostic (S1 and S2 passed).
`/bin/ls` does not print yet (S3 blocked): cache-extracted images have no rebase info, so the file
route fails at the first dangling pointer; the working route is the rewritten shared cache mapped
by the kernel, the natural M1.

**The night of 2026-12-10, gate M1** (full account in
[docs/research/2026-12-10-m1-shared-cache-and-launchd.md](research/2026-12-10-m1-shared-cache-and-launchd.md)):
`tools/pacstrip/cache.py` rewrites the arm64e dyld shared cache of 13.5 in place (13,630,305 PAC
encodings in 437,443,448 instruction words, audit at zero, sizes unchanged), our kernel maps it, and
**`/bin/ls` of macOS 13.5 prints and exits 0** on the serial line (S3 closed). Patch 0085 has the
dyld pager apply the 13.5 chained fixups, 0086 and 0087 stand in for the audit subsystem launchd
needs; **Apple's `/sbin/launchd` of 13.5 is then pid 1** on a pruned macOS root, runs the whole
boot-task list of the system, and gives **a root shell on the serial console** (`-sh-3.2#`,
single-user). M1c passed. The walls left towards a frame are ordered at the end of the note; the
first is a userland device node for the root device (`devfs`).

**The night of 2026-12-10, gate M2** (full account in
[docs/research/2026-12-10-m2-multiuser.md](research/2026-12-10-m2-multiuser.md)):
**S0 passed** — the `ldraa`/`ldrab` decoder reads the four encodings (the family is 7,687 words in the
cache, not the 9 M1 counted), the v8.3+ classes are visible and counted (2,527 SHA-512/SHA-3, 789
`fjcvtzs`, 61 `ldapur`, 86 `stlur`, 15 `fcmla`), the fallback counts what it emulates (`dtvtrap=1`),
the preemption-leak check is in the tree for Unix calls **and** Mach traps (`dtvpreempt=1`), and the
record is corrected. **S1 answered, not passed** — `/dev/md0` and `/dev/rmd0` exist and always have;
Apple's `fsck_hfs` runs on the raw node and reports `volumeType is 0` (exit 8). **S2 blocked** —
launchd does not enter single-user by itself: the M1 boot asked for it with `-s`. Without it, launchd
runs eleven boot tasks and panics at `fips`: `cc_fips_test` runs, its nineteen algorithm tests pass,
and its integrity check fails with `-74` (EBADMSG) on a MAC of Apple's whose input range is **not
established**: the experiment of that night restored corecrypto in the cache directory while the
booted images still held the rewritten cache, and the note retracts its conclusion (mission M2r,
2026-12-10). **S3 not reached.** W3 is argued by the APFS wall alone — `mount-phase-2` wants a volume
group — and by nothing about FIPS until the range that MAC covers is named.

**The night of 2026-12-10, mission M2r, the review of M2** (full account in
[docs/research/2026-12-10-m2r-review.md](research/2026-12-10-m2r-review.md)): **the bench first** — the
cache rewritten again and audited (`--check` exits 0), the recipe of the root image a versioned
script (`tools/rootimage/`, twelve tests), and every boot's log now carries the SHA-256 of the six
corecrypto code sections read from the image the guest is about to boot. **The FIPS question is
answered** — with the three corecrypto images restored to Apple's own text *inside the booted root*
and patches 0091 (the `ldapur`/`stlur` this core does not have) and 0092 (`mrs`/`msr
S3_3_c4_c2_5/6/7`), `fipspost_post_integrity` **passes in 2 ms**, where the same tree, same kernel
and same command line on the rewritten text fails with `-74` and the MAC `D03020A2…` against the
`CDDCC828…` stored in `__TEXT,__fips_hmacs`: the failure was the rewrite, measured this time.
**The wall moved to `EndpointSecurity`** — that boot runs sixteen boot tasks and panics on
`Timed out waiting for EndpointSecurityDriver to appear (30.000000 seconds)`, `Failed to obtain
EndpointSecurity kext service (-14)`: a kext of the macOS system volume, which this kernel does not
load. **tvOS does not regress** — the root of 16.6 rebuilt and prelinked with this tree reaches the
G1b point again, the same 52 services at `service state: running` as the board's
`logs/uart_20261207-075924.log`, the same exit reasons and no panic under QEMU. Q106 (the serial
input that stopped answering) and Q107 (three roads past `EndpointSecurity`) are the author's to
settle.

**The night of 2026-12-10/11, mission M3** (full account in
[docs/research/2026-12-11-m3-macos-card.md](research/2026-12-11-m3-macos-card.md)): **Q106 closed** —
`serial=` is a mask and bit 1 is the console input; `serial=1`, the default of every payload of M2r,
is a console one can read and not type into, and two QEMU boots measure it (`serial=1` answers
nothing to two typed commands, `serial=3` answers both). The bench's default line is `serial=3` and
the workaround that turned a typed command into a program installed in the image is withdrawn.
**The panic of `IODTResolveAddressCell` has a cause in the sources** — a parent entry that is absent
from the device-tree plane and a cell-count query on it — and patch 0093 ends the walk instead of
dereferencing it, naming the entry once; the fault came back 1 boot in 8 with the M2r payload and 0
in 50 other boots, so the rate is real and small, and the dereference cannot happen any more.
**The card of macOS has a recipe** — `tools/cardimage` writes the master boot record, a 1 GiB FAT32
volume and an HFS+ root, `scripts/mkcard-macos.sh` fills it from the repository, and one QEMU boot
mounts `disk0s2` **out of that image**: `dtv_disk: the root device is disk0s2`, `dtv root: … mounted
read-write`, `-sh-3.2#`. **`EndpointSecurity` stops the multiuser line on a shape**: the arm64e
collection of 13.5 is a fileset whose `__TEXT_EXEC` is full of kexts and immediately followed by
`__PRELINK_INFO` and `__DATA`, so the prelinker cannot lay our kernel's code down (`Native code
would collide with collection data`, whatever the slide); its 873,575 pointer slots carry no symbol
name (`nundefsym = 0`); and Apple publishes no source for the kext, so the second road of the mission
does not exist. The multiuser line stops there, as the mission says. **And on 2026-12-11 at 05:52 the
board did what only QEMU had done**: the same image, written to the card, boots the Pi 5 — `the root
device is disk0s2: b(1, 512)`, `hfs: mounted DTVROOT`, `dtv root: … mounted read-write`, then
`-sh-3.2#` at 83.6 s, `uname -a`, `kern.dtv.disk.blocks_read` = 123,032 with 0 failures,
`sysctl hw.pagesize` = 16384 and `vm_stat` (`Pages free: 248726`). A root of macOS 13.5 has never
been on a disk of this board before. The tvOS side of the same session is *not* a non-regression:
its first boot task ends the boot at `Halt/Restart Timed Out` (`HIL_JOURNAL.md`, 05:14 to 05:58).
At 06:13 the multi-user half of the macOS card ran twenty boot tasks on the board and stopped at
`EndpointSecurity`, the same sequence as under QEMU.

**Review of M3, 2026-12-11** (the section "Corrections after review" of the M3 note): three of its
conclusions about `EndpointSecurity` were wrong and are corrected. The 151 `_RESERVED*` slots are
macOS's vtable layout — an embedded build declares no padding (`OSMetaClass.h:165-169`) — so the road
is a kernel of ours with padding and macOS's container alignment, not a keep-list; the seventeen
macOS entry points are an export patch and two shims, not `PLATFORM=MacOSX`; and `availability.pl`,
called missing, is in the bench's own overlay SDK. A padded kernel takes macOS's own HFS+ from the
same collection, and the tvOS route keeps the embedded build. The tvOS boot of 05:21 ran another
command line than the boot it was compared with (Q108). Q107 now names road (a′); mission M4 takes it.

**Mission M4, 2026-12-11** (full account in
[docs/research/2026-12-11-m4-macos-kext-abi.md](research/2026-12-11-m4-macos-kext-abi.md)):
**Q108 is closed, and its cause was not the one written down.** The tvOS card's boot does not stop at
its first boot task: `fsck` prints and twenty-odd tasks follow. It stops at `keybag`, where `keybagd`
cannot validate the system keybag on a **read-only** root (`NO CPROTECT:0x480d001`) and asks a reboot
into recovery this port cannot perform; the boot of 2026-12-08 had the root read-write
(`0x480d000`), `DONE MKB_INIT` and 160 services. The arguments that mount it writable are
`dtv_cow=1 dtv_root_rw=1`, and they also put the `fsck` task out of the list — measured on four QEMU
boots and against the two board logs. The next tvOS card's line is in `docs/facts.md`.
**Then the kext ABI of macOS, as a variant of our build** (patches 0095 and 0096): a build that
passes `DTV_KEXT_ABI_MACOSX=1` compiles the kernel with Apple's vtable padding and container
alignment, and exports the 394 padding slots and the seventeen private entry points a macOS kext
binds to. The padded kernel shows 427 `_RESERVED*` globals and all seventeen
names, boots under QEMU to process 1 and to a shell; the embedded build of the same tree keeps its
5,815 exported names (diff of `nm` empty) and its size, so tvOS is untouched. The prelinker that
will lay macOS's HFS+ into the `__PLK_*` segments is written to a specification recorded in the note
(`tools/prelink/`); its gate — the card of macOS with that HFS+ on the padded kernel — is not passed.

**State of the work:** closed and published on 2026-12-06, then resumed the same evening behind
two exit gates (ADR 0012 (`docs/decisions/0012-resume-behind-two-gates.md`)). The fork
[`elkir0/darwintv`](https://github.com/elkir0/darwintv) and the pull request
[`Vincas94/darwintv#13`](https://github.com/Vincas94/darwintv/pull/13) show the branch as it was
published, at `f6bd7b0`; the new work goes to the author's Forgejo, and on 2026-12-08 he asked for it to be published as a separate draft pull request on `Vincas94/darwintv` (ADR 0012, third amendment). The
**Budget of gate G1a: passed in session 1 of three or
four**, on 2026-12-06 at 23:01 Atlantic time: under QEMU, Apple's `launchd` is process 1 on a
pruned copy of the system volume of tvOS 16.6 and starts its daemons (`docs/patches.md`, "Apple's
launchd on a root of tvOS"; `HIL_JOURNAL.md`, the entry of 21:13). With 0048 and the key of the jobs
renamed, that boot runs five minutes; what it still lacks is in Q61 to Q63. **Budget of gate G1b:
passed in session 2**, on 2026-12-07 at 07:59 Atlantic time: on the board, the firmware reads
`payload.bin` (651 MiB) from the card, the kernel prelinked with Apple's decompressor mounts a
root of tvOS pruned to 616 MiB, and `launchd` runs its daemons (`HIL_JOURNAL.md`, the entry of
07:59; `docs/facts.md`, "The root of tvOS from the card"). What that boot still lacks: the daemons
that draw, whose images are not in that root; a driver of the card for a root that keeps the whole
cache (Q59, closed, says why). **Budget of gate G2b: six sessions, G2a being passed by the
third; G2a passed in session 1**, on 2026-12-08 at 06:07 (`HIL_JOURNAL.md`, the entry of 01:30), and steps 1 to 3 of ADR 0013 under QEMU in the same session: at 10:45, `backboardd` composes the boot screen of tvOS through our Metal device and `softpipe` (the entry of 06:40); **step 4 on the Pi 5 at 16:58: the same through `v3d`, the logo and its bar drawn by the GPU on HDMI** (the entry of 14:20; the budget set on 2026-12-07, G1a having taken one session: gate 2 has no recipe for this GPU, and
asks for a driver, a port of Mesa, a Metal device and the drawing of CoreAnimation). **Budget of gate G1c: six
sessions**, set by the author on 2026-12-07 (ADR 0012, second amendment), `PineBoard` on the
HDMI output being the goal he names. **The third session (2026-12-07, from 08:30) goes to it.**
The whole root of tvOS 16.6 is on the card, and the driver of the card reads it there (patches
0049, 0050 and 0061: on the board, `TVOS` is the root at boot +44.64 s and `launchd` says `hello`
at +53.02 s; the reads go at 4.01 MiB/s, one block at a time). The services of the display are in
the tree (patches 0051 to 0060, from ios-sweet): under QEMU, on a RAM root that userland can write
to, `backboardd` stays up and presents, a black frame while `PineBoard` waits on the data
migration of tvOS; on the board the four test bands of the service are on HDMI (14:42). **The frame of Apple's interface was not there on 2026-12-08: two of the six sessions of G1c are spent** (the fourth session of task 3 is the second; Claude took it over from ZCode at 21:05 and went on alone through the night, at the author's request). On the board, from the root of the card made writable in memory (0063, 0064: nothing is written to the card), every boot task of `launchd` passes and `backboardd` presents, black; with the reads of several blocks (0067) it opens the display at boot +82.92 s instead of +266.35 s. Under QEMU the night read the chain that kept the frame black and answered it link by link: the owners of the system volume written into the image (`tools/tvosroot/hfsowners.py`; `accountsd`), a class of data protection answered (0065; `installcoordinationd`), one CPU and the per-CPU walks (0066; a panic at +374 s), a machine identifier of ours (the author's decision; `configd` in `gethostuuid()`, then `lockdownd`, then `PineBoard`). **`PineBoard` then launches `Setup`, the first setup of tvOS, and `Setup` waits on `lockdownd`, which waits on FairPlay** (`docs/facts.md`, "Where `PineBoard` waits once `Setup` is up"). The ramdisk is no road for the root of the interface (Q66, closed).

**Test target (HIL bench, branch `hil/pi5-bringup`):** Raspberry Pi 5 Model B, 4 GB, board
revision `c04171` (rev 1.1, Sony UK), bootloader `086b83e3`, FT232R adapter on the PiKVM's
`/dev/ttyUSB0`, boot from **TFTP** served by the PiKVM at `192.168.77.1` over a direct Ethernet
link. The EEPROM tries the network first since 2026-12-05 (`BOOT_ORDER=0xf12`, the upper slot;
the lower one keeps `0xf461`). Power and HDMI capture go through the PiKVM; the log of every run
is `HIL_JOURNAL.md`. (The first snapshot named another unit, 8 GB `d04171`.)

This is the first file a new contributor or AI agent should read. It separates what is built
from what is assumed, and lists what is blocked on hardware.

## What exists and is verified in this repo

| Item | State | Evidence |
|---|---|---|
| Host tooling | works | `pytest` (42 tests), `ruff`, `shellcheck`, `clang-format`, `mkdocs --strict` |
| ADT writer | works | `tools/adt/adt.py`, one table per board (`pi5`, `virt`); the `virt` tree is read by the real kernel under QEMU, the `pi5` tree by the real kernel on the board |
| IPSW listing/extraction | works on local ZIPs | `tools/ipsw/extract.py`, tests |
| tvOS IPSW | on the bench Mac, verified | `AppleTV5,3_16.6_20M73_Restore.ipsw`, outside the repository: 3,887,550,686 bytes, archive intact, SHA-256 equal to the published one; the system volume mounted read-only and inventoried; the device tree records decoded (`docs/ipsw.md`) |
| M1 loader | builds | `make loader BOARD=pi5`, `qemu-raspi4b`, `qemu-virt`, `qemu-virt-dtb`; 20 KB raw image (banner, firmware device tree, payload validator, XNU handoff, FP/SIMD on before the jump); at `0x80000` for the stock path of the Pi 5 firmware |
| M1 loader on QEMU | **verified** | `raspi4b` banner (local QEMU 11 and CI `virt`); `qemu-virt-dtb` boots it with a device tree at the Pi firmware's load address |
| M1 loader on hardware | **verified** | its banner on the Pi 5's UART in the captures of the night; on the stock path at `0x80000` since 04:43 (`HIL_JOURNAL.md`, entry of 2026-12-05 23:20) |
| M2 loader handoff | **verified under QEMU and on the Pi 5** | segments copied, ADT patched, `boot_args` built, jump at EL1 with `x0` = `boot_args`; the test stub ends in `payload done` on the board (+24.5 s), and the real `BCM2712` kernel boots through it |
| Payload packer/validator | works | `tools/payload`; a real Mach-O round-trips, a flat binary can be wrapped as one |
| HIL bench harness | works on the real bench | `hil_tools/`: `hil-power`, `hil-uart`, `hil-screen` and `hil-deploy` exercised on 2026-12-05 and 2026-12-06; `hil setup` installs the DHCP + TFTP service on the PiKVM (uninstalled at the end of a run); `hil eeprom apply` refuses on this bench, the change was made by hand |
| Console input of the bench | **verified on hardware** | `hil-uart --send TEXT --at SEC` types through the capture, which holds the port: `dtv-fork` and `dtv-echo` typed at the prompt of the Pi 5 ran on the board on 2026-12-06 10:07 (Q38 closed); `hil-deploy --empty` leaves the TFTP root without a `kernel8.img` (09:45) |
| XNU patches, build series | 0001–0013 applied | what makes the published tree compile and link; none of it is Pi 5 work (`docs/patches.md`) |
| XNU build | **builds**, no KDK | `scripts/build-xnu.sh -j10 MACHINE_CONFIGS=BCM2712`: `xnu-8796.141.3` + `patches/` on the bench Mac with Xcode 27.2 (`docs/building-xnu.md`) |
| XNU under QEMU | **root shell** | `RELEASE_ARM64_BCM2712` (10.2 MB, no undefined symbol) on the `virt` machine: the RAM disk `md0` mounted as root, `/sbin/launchd` of the image running four test programs (fork, exec, a pipe, threads), then a shell on the serial console at boot +0.55 s; input through the boot argument `serial=3` (`docs/building-xnu.md`) |
| XNU patches, board series | 0014–0068 applied | PL011 console, `BCM2712` machine configuration, platform expert, GICv2 timer, libpthread in the kernel, a RAM-disk root, PAN, IOKit matching, MD5 and Apple's msdosfs in the kernel; 0035 the `isb` after the FP/SIMD enable (validated on the board at 10:41 with a loader that enables nothing); 0036 a PRNG of the kernel (ported from ios-sweet 0014, MIT; the board prints its line at 10:43); 0037 and 0038 the two exports the prelinking kit needs (taken from XnuPrelink, BSD-2-Clause-Patent); 0039 the RAM the loader withholds, never released to the free lists (the board prints `reserved ranges: 1, 768 pages withheld` at 12:50); 0040 the slid window of a native prelink (under QEMU a prelinked kext runs its module start); 0041 every shared peripheral interrupt given to its handler and 0042 the receive interrupt of the console (ours; on the board at 18:46, the line of the console being SPI 120 there); 0043 mockfs claims only a device that holds a Mach-O (the part on mockfs of ios-sweet 0026, MIT), so that a file system that came as a kext can mount the root; 0044 the shared cache of a root made by a plain user maps, 0045 the SHA-1 of the kernel image (ours, from FIPS 180-4) and 0046 the files of such a root reported as root's; 0047 AMFI with entitlements and the binaries of the root as platform binaries (ios-sweet 0035 and 0036, MIT); 0048 a policy named "Sandbox", which runs without one (ios-sweet 0050, MIT). 0049 the card as a block device with its MBR slices and as the root, and 0050 the SD Host Controller of the BCM2712 behind the slot, by PIO (ours, from the two specifications; on the board since 2026-12-07 13:46), 0061 its measure of rate; 0051 and 0052 `IOSurface` and `IOMobileFramebuffer` in software, on the framebuffer the loader hands over, 0053 a throttled present, 0054 a log of the surfaces, 0055 a cached lookup, 0056 a crash diagnostic on the console, 0060 a sampler of threads, 0057 a RAM root read-write, 0058 a swap of two files, 0059 AMFI answering `csops` (all from ios-sweet, MIT, except 0054 and 0061), 0062 a key store in software, `AppleKeyStore` saying what it is (ios-sweet 0038; registered on the board at 17:57); `docs/patches.md` |
| XNU on the Pi 5 | **root shell** | 2026-12-06 09:43: `Darwin Kernel Version 22.6.0` at boot +40.055 s, `launchd: process 1, pid 1`, the four test programs of the RAM disk (fork, exec, a pipe, threads) and `dtv# ` at +40.6 s, over the network; the same image with the bare `dtv-init` ticks every 2 s (09:41). The process 1 of the first boot (04:46) died of a SIGBUS: the stack pointer's alignment (Q36, closed); `logs/uart_20261206-094209.log`, quoted in `HIL_JOURNAL.md`. At 10:41 the kernel of patch 0035 printed its banner with a loader that enables no FP/SIMD (its own `isb`), and at 10:43 the kernel of 0036 installed its PRNG: `logs/uart_20261206-104044.log`, `logs/uart_20261206-104318.log`. At 12:50 the kernel of 0039 took the whole memory of the board: `mem 0xfd000000`, `ram end 0x100000000`, `vm_page_bootstrap: 255606 free pages`, the hole withheld (768 pages), and `dtv-fork` typed at the prompt answered: `logs/uart_20261206-124956.log` (Q37 closed). At 13:44 `dtv-page`, typed at the prompt, wrote and read 163,840 pages of 16 KiB (2.5 GiB, more than the first bank holds), 0 wrong: `logs/uart_20261206-134354.log` |
| The root file system | **Apple's HFS+ mounts a root of ours** (2026-12-06, 21:50, under QEMU) | the closed `com.apple.filesystems.hfs.kext` of the kernelcache, prelinked by the kit as its only component, mounts a case-sensitive HFS+ volume made by `hdiutil` as the root (`hfs: mounted DTVROOT on device b(1, 0)`), and the four programs and the shell run from it; patch 0043 lets `vfs_mountroot()` reach it. No port of the open-source HFS+, and none of the demands that APFS brings (`docs/patches.md`, "The HFS+ of the cache on a root of ours") |
| tvOS root image | **a pruned copy, for QEMU** (2026-12-06, 22:15) | the files of the system volume of tvOS 16.6 copied by a plain user into a case-sensitive HFS+ volume of 2.5 GiB, outside the repository: 2.3 GiB on the volume, 26,553 entries, the frameworks and the symbol file of the cache left out. It is the root as a RAM disk under QEMU, where the guest RAM is backed by a file |
| A root that fits the ramdisk of the firmware | **built, 616 MiB** (2026-12-07) | `scripts/mktvosroot-g1b.sh`: the cache of dyld with nine text subcaches, `.25` and `.26` whole and compressed, `.07`, `.11` and `.19` as stubs of their first 224 KiB and their signature (`tools/tvosroot/dyldstub.py`); outside it, the files of 1 MiB or less. It reads on the kernel prelinked with Apple's `AppleFSCompressionTypeZlib` (`scripts/build-tvos-qemu.sh`, a roots file of two lines: no patch of the kernel). What the cache must keep is measured: `xpcproxy`, through which `launchd` starts its jobs, imports weakly the trampoline of the cryptexes, 81 images in eight subcaches (`docs/facts.md`, "The root of tvOS from the card") |
| A root behind the payload | **under QEMU** (2026-12-07, 00:05) | the loader names what follows the payload in the ramdisk as `/chosen/memory-map/RAMDisk` and withholds it; XNU mounts it as `md0` and the daemons of tvOS start (`logs/qemu_20261207-g1b-q2.log`; `5a7efb8`, `6c48e03`). On the board since 2026-12-07 07:59: `initrd: 0x0000000006000000+0x0000000028b54000`, `root: 0x0000000008354000`, `BSD root: md0` (`logs/uart_20261207-075924.log`) |
| Apple's launchd on the Pi 5 | **gate G1b passed** (2026-12-07, 07:59) | from the card, with the netboot service uninstalled: the firmware gives the network up at boot +49.10 s, reads `payload.bin` of 682,967,040 bytes in 29.5 s, `launchd` says `hello` at +96.5 s, and at +106.8 s at the latest `(system/com.apple.notifyd [49]) <Notice>: service state: running`, with `configd`, `logd`, `remoted`, `mediaserverd` and `distnoted.xpc.daemon`. At the end of 330 s: `notifyd`, `distnoted.xpc.daemon` and `timed` up, 26 services having run, no panic. A second boot (08:09): the same up to `fseventsd` and `runningboardd` holding (`logs/uart_20261207-080926.log`). The HDMI capture shows the console of the kernel, not the interface |
| The driver of the card on the Pi 5 | **verified on hardware** (2026-12-07, 13:46) | with the kernel from TFTP and the root from the card: the controller found at boot +44.28 s where the tree of the firmware says (SPI 273), the card identified at +44.44 s, block 0 and its MBR read, `hfs: mounted TVOS on device b(1, 512)` at +44.64 s, `hello` at +53.02 s; 64 MiB read in 15.955 s (121.7 us a block, 4107 KiB/s), 262,123 interrupts answered, no error (`logs/uart_20261207-134637.log`, `-141537.log`); then the panic of `mount -P 1` (Q70) |
| The modes of a root of tvOS | **kept by the builder, given back to the card** (2026-12-07) | the
system volume of the IPSW has `/private/var/tmp` in `1777`; the copies had lost the write bits of
the group and of the others, `ditto` by a plain user the set-user-ID and the sticky bit.
`scripts/mktvosroot-display.sh` ends with a pass of `tools/tvosroot/tvosroot_display.py`:
`tvos-root-display-d3.img` differs from Apple's volume on 0 of 102,769 shared entries; on the
card, 5,999 entries changed and 0 of 203,718 differ after (Q89) |
| The boot tasks of `launchd` on a root of the card | **answered up to `keybag` on the board**
(2026-12-07 19:39) | tvOS 16.6 has no shell, so a static program of DarwinTV,
`tools/init/shim_mount.c`, stands as `/sbin/mount` beside Apple's `mount.real`; it is signed ad
hoc `com.apple.mount` because `launchd` compares the identifier of each boot task. Apple's `fsck`
passes alone. On the board: `mount -P 1` and `-P 2` answered at boot +64.25 s and +72.77 s,
`fips: all tests PASSED`, then the boot task `keybag` fails for want of the system keybag and the
machine stops (`logs/uart_20261207-193858.log`; `docs/facts.md`, "The root of the interface
by the card") |
| The display on the Pi 5 | **the test pattern, then the boot screen and the home screen of tvOS on HDMI** (2026-12-07, then 2026-12-14) | the loader describes the framebuffer of the firmware in the tree, the kernel's `IOMobileFramebuffer` opens it (`dtv fb: 1920x1080 stride 7680 at 0x3f400000` at boot +49.53 s), and with `dtvfb_pattern=1` the capture shows its four bands, the whole frame (`logs/screen_20261207-144207.jpg`). Userland reaches it since 2026-12-14: the boot screen of tvOS and then its home screen on the HDMI, a keyboard attached, the tiles' artwork not drawn (cycle 42; `logs/uart_20261214-094445.log`) |
| The boot screen of tvOS under QEMU | a capture in the tree | `docs/assets/2026-12-12-qemu-tvos-boot-screen.png` (2026-12-12): Apple's logo and the bar of the data migration, drawn through the Metal device of the bench (`scripts/tvosroot-image-metal.sh`) |
| The display under QEMU | **`backboardd` presents** (2026-12-07) | on a root of the interface of 1,935 MiB as a RAM disk, read-write with `dtv_root_rw=1`, and `/chosen/display-scale` at 1: `containermanagerd` stands, `backboardd` stays 1,000 s, creates four surfaces 1920x1080 BGRA and swaps; the frame is black while `PineBoard` waits on the data migration (`logs/qemu_20261207-s3d-d8-c.log`; Q77). The guest's own stack reports say why: the migration fails at `KeychainMigrator`, the kernel having no key store (`docs/facts.md`, "Why the data migration does not end") |
| A key store of ours | **in the tree, taken by userland** (2026-12-07, patch 0062) | `AppleKeyStore` built in as software that says so; under QEMU 285 calls of 287 answered, from 25 processes; the data migration ends no more for it (Q87, Q88). On the Pi 5 (17:57): `dtv aks: AppleKeyStore registered: a store of DarwinTV in software, no hardware key store behind it (no passcode, unlocked)` at boot +49.57 s (`logs/uart_20261207-175753.log`) |
| Apple's launchd under QEMU | **gate G1a passed** (2026-12-06, 23:01) | kernel 0047 + HFS+ on that root: `(system/com.apple.watchdogd [28]) <Notice>: service state: running`, `Successfully spawned watchdogd[28] because semaphore`, and `watchdogd: ERROR: failed to discover watchdog KEXT service`; `runningboardd`, `fseventsd`, `configd`, `logd`, `notifyd`, `timed`, `keybagd`, `lockdownd` and `mediaserverd` among those spawned in the first 37 s. With 0048 and the key `_PanicOnCrash` of the jobs renamed (`tools/tvosroot/nopanic.py`), the boot runs five minutes without a panic: 49 daemons spawned, `PineBoard` and `backboardd` starting and leaving (`logs/qemu_20261206-t3-tv13.log`). `docs/patches.md`, "Apple's launchd on a root of tvOS" |
| Pi 5 network boot | **verified on hardware** | DHCP at +15.8 s with the PXE vendor option, then TFTP from the PiKVM: 10 MB in 2.94 s (`docs/network-boot.md`) |
| TFTP DTB | fetched from a pinned firmware commit | `make fetch-dtb`; `raspberrypi/firmware` `d38af811`, blob `8a2e69fd…` |
| Hardware facts | catalogued with confidence | `docs/facts.md`: the bench unit has its own table, filled on 2026-12-05 and 2026-12-06; the probe payload read the GIC, the SDHCI controller, the PCIe root complex and the AON GPIO on the board on 2026-12-06 at 10:16 (Q5 closed) |
| The loader on the Pi 5 | **reads the firmware's tree** | since 2026-12-06 10:58: the cells in use, `/psci` (`smc`), the four cores (`0x0` to `0x300`), the interrupt of the console (INTID 153) and the total of the banks (`0xff400000`); no secondary enters it; since 2026-12-07 00:34 it reads the ramdisk of the firmware from `/chosen` on the board (`initrd: 0x0000000008000000+0x0000000000100000`, `logs/uart_20261207-003446.log`); 138 tests on the reader (`bootloader/src/fdt.c`, `tests/test_loader_fdt.py`) |
| Display on the Pi 5 | **the console of the kernel on HDMI** (2026-12-06 14:07) | the framebuffer the EEPROM bootloader sets is not in the tree; its log states it (`/chosen/log`: records of 12 bytes of header and text), and the loader fills `boot_args.Video` from it (`ba9a534`). No patch of the kernel: with `serial=2` the kernel's console is on HDMI (1920×1080, 240 columns), the serial line keeps the input, and `dtv-fork` typed from the Mac is answered on the screen (`logs/screen_20261206-140727.jpg`); at 16 bpp the loader follows the bootloader (`-140959.jpg`). Before: four bands painted by the stub at 11:11. No driver for userland |
| Road B for the root of tvOS (ADR 0011) | **gate B0 passed** (2026-12-06, on the host) | XnuPrelink emits a prelinked image from our kernel and the kernelcache of tvOS 16.6: 9 kexts for the APFS root set, 12,856 binding sites, none unresolved. The packer takes such a kernel. **B1: not passed (2026-12-06, under QEMU)**: since patch 0040 a prelinked kext runs its module start; `AppleImage4` then panics four times in a row for want of facts of `/chosen`. Three are answered with the values of the IPSW's own tree (`crypto-hash-method`, `mix-n-match-prevention-status`, the node `manifest-properties`); the fourth, the boot nonce hash `BNCH`, has no source in the IPSW: decided as a value of our own (ADR 0012, point 4) and closed (Q53), a property of the node `/chosen/manifest-properties` (2026-12-06, 21:22). Past it the kext asks for a node `/product` (done), then a node `/options`, the NVRAM, where XNU itself panics for want of a bank in Apple's format: B1 stands there (`docs/patches.md`, "Under QEMU, the gate resumed") |
| Open research | listed | `docs/open-questions.md` |
| The other ports of XNU | surveyed, cloned, decided | `docs/research/2026-12-06-comparable-projects.md` and three notes; `make refs` clones the references (ignored); ADR 0010 ports the patches of `ios-sweet` from `0035` |

## What is not done

- No controller of IOKit for the interrupts (a driver built into the kernel takes its own
  through pexpert since 0041; only the console's SPI is proven on the board), no secondary CPU,
  no entropy source measured on the board (Q49).
- The driver of the card reads one block at a time, at 4.01 MiB/s, and writes nothing: blocks by
  several, DMA, the high speed and the measure of Q85 remain (M4 of the card); no APFS, no HID, no
  RP1 driver (the firmware leaves the PCIe link down: Q23). The services of the display are in
  software only (a copy into the framebuffer the loader hands over; no swap chain of the GPU), and
  userland has not reached them on the board.
- An SSD as the boot medium (decided on 2026-12-10: a possibility for later, the card meanwhile,
  « tant que ça gêne pas »): nothing of it exists, no PCIe, no RP1 and no USB driver
  ([ADR 0014](decisions/0014-pcie-and-rp1.md), amended the same day: gate G3g for USB mass
  storage after G3d; NVMe is the other road). The loader stays on the network or on the card and
  the root alone moves to the SSD, so no EEPROM write is needed
  ([the note](research/2026-12-10-boot-from-an-ssd.md)).
- The whole root of tvOS is on the card (`TVOS`), the driver reads it on the board, and since
  2026-12-07 19:25 the boot volume carries the kernel through 0062 alone: the root comes from the
  card itself, and it is read-only (the driver writes nothing; a layer that keeps the writes in RAM
  is being rehearsed). The interface cannot come by the ramdisk of the firmware: a window of
  653 MiB (Q66, closed), where the root of the interface is 2.5 GiB as a payload. TFTP carries
  100 MB.
- The interface of tvOS on the Pi 5 (gate G1c, not reached; one of six sessions spent): on the
  root of the card, `launchd`'s boot task `mount -P 1` panics the kernel (Q70: the author decides
  three knobs); on a RAM root that userland can write to, `backboardd` presents a black frame
  while `PineBoard` waits on the data migration of tvOS (with the key store of 0062 the
  migrator of the keychain answers NO all the same, for a reason not read, and the migration
  waits on `tccd`, then on `accountsd`); no watchdog of Apple (IOWatchdog: Q62), and
  `locationd`, `mediaserverd`, `watchdogd` and six others crash in loops (Q61, Q79).
- A smaller root by ranged stubs is not reached: with the images named by load commands kept,
  `xpcproxy` still dies on a page of text that nothing names (Q65).
- No driver of the GPU. The road is measured in the study of 2026-12-06
  (`docs/research/2026-12-06-gpu-through-mesa.md`): Mesa knows this GPU,
  a Metal device for Darwin 16 exists elsewhere, and the driver of the kernel is to be written.

## The bench

The Pi 5's SD card held a NAS OS (NasPi, Debian 13) until 2026-12-06. Its owner took the card out
during the afternoon of 2026-12-05, put it back in the evening and delegated the following night
to autonomous testing: power cycles, the `BOOT_ORDER` write, and risks on the card were accepted.
What ran and where the bench was left is in `HIL_JOURNAL.md`.
On 2026-12-06 a card of its own was prepared for DarwinTV (a 16 GB card: a FAT32 boot volume
with the loader and a known-good payload, an HFS+ volume for the root; `HIL_JOURNAL.md`,
the entry of 08:10), and it is in the Pi 5 since the morning; the NAS card is out of the board.
Since 2026-12-07 09:04 its HFS+ volume
`TVOS` carries the whole root of tvOS 16.6, the root of gate G1c: 7.2 GiB, 162,197 files checked
against the image, name and size (`HIL_JOURNAL.md`, the entry of 08:30). The driver of the card
(plan row 0049) reads it on the board since 13:46, with the kernel from TFTP. Since 2026-12-07
19:25 the boot volume carries the kernel through 0062 alone (`payload.bin`, 37,137,152 bytes) and
the card boots its own root: the modes of Apple's system volume are on `TVOS` again, and a
program of DarwinTV stands as `/sbin/mount` beside Apple's `mount.real`
(`configs/pi5/SD_CARD_README.txt`; `HIL_JOURNAL.md`, the entry of 18:22). The payload of G1b,
the kernel and the RAM root of 616 MiB, is kept in `payloads/`.
Which card is in the Pi 5 is still read on the UART at the start of a session (`DarwinTV
loader` against the lines of the NAS OS: the entry of 09:20 shows the boot).

What the night settled, and what stays:

1. The EEPROM tries the network first. That is the only EEPROM write of the project; the
   bootloader was not updated, and it must not be: the `rpi-eeprom` package of the NAS OS is
   newer than the installed release.
2. The network boot works from the PiKVM's TFTP root, with the stock firmware path: no armstub.
3. XNU boots on the board through the loader, which enables FP/SIMD before the jump.
4. The NAS OS boots again when nothing is served (proven at 06:39: `NasPi login:` at boot
   +141.7 s); the service is uninstalled at the end of a run, and the Pi 5 is left off from the
   plug.

### The QEMU bench's Metal device, and what it changed (2026-12-13)

The bench's root images carried **no** Metal device between 2026-12-08 and 2026-12-13: the only
installing script wrote to the SD card, and the kernel's `dtv metal: … published` line names the plugin
from the boot argument and says nothing about a file (L30). `scripts/tvosroot-image-metal.sh` puts
`DtvMetal.bundle` and `libdtv-air.dylib` back into an image, and with them the guest loads `softpipe`,
draws the boot screen **through** the device, and `PineBoard` writes 972 IOSurfaces with content where
it committed nothing before. What kills the shell now is `MetalPerformanceShaders`: it takes no device
that answers no to `-supportsFamily:` 1002, 1003 and 1005, and the refusal reaches `-[MPSKernel
initWithDevice:]`, whose failure report **aborts** (one pc, 35 times in a row). Both cheap counters were
measured and withdrawn — Apple2 alone moves the question to 1008, Apple2 to Apple9 kills `backboardd`
on `BGR10_XR` (554) (`docs/research/2026-12-13-the-device-was-not-in-the-image.md`).

## Task queue

The order is ADR 0012 (`docs/decisions/0012-resume-behind-two-gates.md`): gate G1a first (a local
`BNCH`, then Apple's `launchd` under QEMU) — **passed**; then G1b on the board — **passed**
(2026-12-07) — and G1c (a frame of Apple's interface drawn by the processor, which asks for the
driver of the card), then the GPU through Mesa. The list
below is what those gates draw on.

1. **The loader and the serial input, before the kernel series:** the `ram end` of the loader,
   which runs over a reservation of the firmware (Q39); what the loader reads of the firmware
   tree for the cores, PSCI and the UART's interrupt. The stack
   alignment of process 1 (Q36) and the serial input (Q38) are closed.
2. **Port from the ecosystem** (ADR 0010): the plan of `docs/patches.md` from the next free
   number, with the upstream number beside each patch: what the daemons of tvOS still ask of the
   kernel under QEMU (IOWatchdog, SHA-384/512; the sandbox policy landed as 0048, the key store
   as 0062), then driver interrupts, secondary CPUs.
3. **The tvOS root**: the whole root is on the card and the driver reads it on the board
   (2026-12-07); the root of the interface comes by the card, never by the ramdisk (Q66, closed:
   a window of 653 MiB). The boot task `mount -P 1` of `launchd` is answered by a program of
   DarwinTV as `/sbin/mount` (Q70, on the board since 19:39). The boot stops at the boot task
   `keybag`, and a layer that keeps
   the writes of the read-only root in RAM is to follow. On a RAM root, the data migration of
   tvOS (with the key store of 0062 and the modes restored, it waits on `accountsd`, Q88).
4. **The storage**: the driver reads, one block at a time (patches 0049, 0050, 0061). M4 remains:
   blocks by several, DMA, the high speed (Q85), and a write the day one is needed.
5. **The interface (gate G1c)**: the services of the display are in the tree (0051 to 0060) and
   the key store (0062); the image of QEMU keeps the modes of the system volume (Q89), and the
   author chose to follow the migration chain without writing a state of tvOS. In order: which boot task of
   `launchd` stops next; the layer of the writes; `accountsd` (Q88) and the migrator of the
   keychain (Q87); `backboardd` and `PineBoard` to a visible frame under QEMU, then on the board.
6. **Fact pass:** replace every `C` row of `docs/facts.md` that the board can answer.
7. **macOS build job in CI:** `.github/workflows/xnu.yml` only applies the series on Linux.

## Confidence legend

Used in `docs/facts.md` and `docs/open-questions.md`:

- **A — primary source.** Datasheet, DTS line, XNU source, measured on hardware, or a directly
  inspected file (e.g. IPSW central directory).
- **B — strong secondary source.** Documentation, upstream project behavior, or a well-supported
  inference from an A fact.
- **C — unverified assumption.** Must be checked before it is relied on.

## Read next

1. `docs/facts.md` — what is known, with sources and confidence.
2. `docs/open-questions.md` — what is not known and how to answer it.
3. `docs/ai-handoff.md` — how to continue without guessing.
4. `docs/patches.md` — the kernel patch plan.
5. `docs/research/2026-12-06-comparable-projects.md` — what the other ports solved.
6. `docs/hardware/test-rig.md` — fill in your actual hardware.
