# Changelog

All notable changes to this project are documented here.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [Unreleased]

Branch `hil/pi5-bringup`, 2026-12-06 to 2026-12-14:

### Changed (the repository reduced to one branch, 2026-12-14 afternoon)

- **One local branch, `hil/pi5-bringup`.** At the author's word the six other local branches were
  removed; each was an ancestor of it, a head on the fork or on the Forgejo, or became a tag:
  `public-pr13-2026-12-06` (`f6bd7b0`), `public-pr14-2026-12-08` (`66e44bc`),
  `public-fork-home-2026-12-08` (`14c2b48`) and `ready-pr13-ci-2026-12-14` (`ab34f61`, was
  `pr13/ci-loader`). The tree of `third_party/xnu` was measured equal to what `patches/0001`–`0116`
  give.
- **`THIRD_PARTY_LICENSES.md`:** the row of `oosexgang/hakios-xnu-kernel` says what was ported and
  its MIT licence is reproduced; Mesa has its row. These lines were on the public fork only.
- `docs/ai-handoff.md` has a section, "One branch, and where things live".

### Fixed (the loader's comparison of a name reads no byte past the end, 2026-12-14)

- **`bootloader/src/adt.c`:** `name_equal()` ended with `return name[ADT_NAME_MAX] == '\0';`, a read
  at index 32 of a name of 32 bytes at most. The cross compilers of the upstream's CI refuse it
  (out-of-bounds read, `bootloader/src/adt.c:25`) and its jobs `bootloader` and `qemu smoke` fail
  on PR #13 and on PR #14 (`docs/reviews/2026-12-12-hil-prs.md`, on the upstream's `main`: "#13 —
  review checklist", "#14 test failures to fix first"). The cross compiler of this Mac (the clang of
  the NDK) builds it without a word, and `make check` does not build the cross loader, so neither
  had shown it. When the 32 bytes match and `name` has not ended in them, the names are equal: the
  function returns 1. Every name it is given is shorter than 32 bytes (`find()` refuses a path
  component of 32 bytes or more), so no answer changes. Built on the Mac after the change with
  `hil_tools/cross/bin/aarch64-linux-gnu-`: `make loader BOARD=pi5`, `make loader
  BOARD=qemu-raspi4b` and `make testpayload`, then 228 passed and 1 skipped under
  `pytest -k 'payload or adt or loader or gpuprobe'`, and `make check`: 700 passed, 1 skipped.
  **With GCC on Linux as well** (Alpine 3.23 in a container on the Mac, linux/arm64, `gcc` 15.2.0 native,
  the flags of `bootloader/Makefile`): on the public head `f6bd7b0` of PR #13 the three loaders do not
  build — `src/adt.c:25:20: error: array subscript 32 is outside array bounds of 'char[5]'
  [-Werror=array-bounds=]`, then the same with `'char[32]'` — and with the change they build for `pi5`,
  `qemu-raspi4b` and `qemu-virt`. The GCC 16 cross compiler of the upstream's CI was not run here.

### Fixed (a kernel base outside the RAM of the firmware is refused, 2026-12-14)

- **`bootloader/src/boot.c`, `fdt.c`:** the job `qemu smoke` of the upstream's CI boots the loader of
  `virt` (`-m 2G`) with a payload packed by the defaults of the tool — `--phys-base 0x03000000`, the ADT
  of the Pi 5, whose RAM starts at 0 — and the tree of that machine says "fdt: memory
  0x0000000040000000+0x0000000080000000". The loader copied the ADT to 0x3008000, where nothing keeps
  it, walked what it read back, and faulted on a read at 0xc0000020, the end of the RAM (`x0 =
  0x3008000` at the fault, QEMU 11.1.0 under TCG; the same fault on `f6bd7b0` with the fix of
  `name_equal()` below). `fdt_base_in_ram()` says whether a bank of `/memory` holds the base, and
  `boot_handoff()` refuses one that no bank holds — "load error: kernel base is not in the RAM the
  firmware describes" — before it writes anything. Without a tree, or with a tree that describes no
  bank, nothing changes. RED, then GREEN, before the build: the driver of the host test does not
  compile without the function; 2 tests in `tests/test_loader_fdt.py` (`in-ram` in
  `tests/loader_fdt_host.c`).
- **On the Pi 5** (the boot `lotpi13`, `logs/uart_20261214-130325.log`, power-on 13:03:25 Atlantic; the
  image `bootloader/build/pi5-0x80000/loader8.img` of 40,404 bytes, the kernel `lotf32` and the
  payload of `netboot-0116soft`): "DarwinTV loader" at +40.9 s, "fdt: memory
  0x0000000000000000+0x000000003f400000", "phys: 0x0000000003000000", "payload valid" at +54.841 s,
  the kernel starts, "keyboard attached (045e:0745, ctrl 1, port 2, slot 1)" at +58.053 s, and
  `launchd` runs at +104 s: no "load error", no fault.

### Added (the loader says the payload is valid, 2026-12-14)

- **`bootloader/src/main.c`:** once `payload_validate()` has taken a payload, the loader prints "payload
  valid": the third line the job `qemu smoke` of the upstream's CI reads (the first two are "DarwinTV
  loader" and "payload:  DTVPLD01"), which the loader of the upstream prints where it stops. This one
  goes on. The boot of that job on the Mac (QEMU 11.1.0, TCG, the commands of `.github/workflows/ci.yml`,
  the payload of `tests.test_payload.make_macho()`): the three lines are found, then "load error:
  kernel base is not in the RAM the firmware describes", and no fault.

### Added (the xHCI core says what a device holds, 2026-12-14)

- **Patch 0114:** `dtv_xhci_walk_config()` hands each interface descriptor and each endpoint
  descriptor after it to two callbacks, and the keyboard attach prints what it read: the class, the
  subclass and the protocol of an interface; the address, the type, the direction, `wMaxPacketSize`
  and `bInterval` of an endpoint. The first run of the host fake caught a table of endpoint types that
  was wrong in the new code (3 is interrupt, 2 is control); 187 checks in `tests/dtv_xhci_host.c`.
  On the Pi 5 the kernel then says what the transceiver `045e:0745` holds
  (`logs/uart_20261214-104013.log`): "045e:0745: interface 0: class 0x03 (HID), subclass 0x01,
  protocol 0x01, 1 endpoint(s)", "interface 1: class 0x03 (HID), subclass 0x01, protocol 0x02",
  "interface 2: class 0x03 (HID), subclass 0x00, protocol 0x00": a boot keyboard, a boot mouse and an
  HID interface of no subclass. The commit of 0113 had written the last two as facts of the board;
  they came from the register of USB IDs (L13). It was amended, and the patch prints what the kernel
  reads. Under QEMU (11.1.0, `hvf`, `virt`, `qemu-xhci` and its `usb-kbd` `0627:0001`) the keyboard
  of the bench still attaches: "keyboard attached (0627:0001, ctrl 0, port 5, slot 1)".

### Added (the xHCI core drives the boot mouse of a composite device, 2026-12-14)

- **Patch 0115:** `dtv_xhci_find_boot_mouse()` and `dtv_xhci_boot_mouse_parse()` in the core; the
  keyboard attach configures the endpoint of the mouse in the same slot (DCI 5), sends
  SET_PROTOCOL(boot) and SET_IDLE(0) to its interface, queues its transfers and hands each report to
  the new `mouse` callback of `struct dtv_xhci_ops`. `DtvHIDMouse`, a second `IOHIDEventService`
  (Generic Desktop, Mouse), is fed by `dtv_hid_mouse_event()`: a relative pointer movement, one
  button event by button changed, a scroll event for the wheel byte when the transfer carries it. A
  device without a boot mouse is driven as before. Host fake: 280 checks, 0 failed (61 failed before
  the change). Under QEMU (11.1.0, `hvf`, `virt` with GICv3, `qemu-xhci` and its `usb-kbd`
  `0627:0001`, the kernel `lotf31`) a plain keyboard attaches as before and no mouse is bound for
  it: "keyboard attached (0627:0001, ctrl 0, port 5, slot 1)", and `backboardd` opens both services.
  Commits `363e3b7` in the XNU tree (the banner `xnu-8796.141.3-82-g363e3b7`, the kernel
  built 11:40:46, 10,663,320 bytes) and `b3b3c61`; the kernel `lotf31`.
- **On the Pi 5** (the boot `lotpi11`, `logs/uart_20261214-114257.log`, the software renderer):
  "dtv xhci: boot mouse: configuration 1, interface 1, endpoint 0x82, 10 bytes, bInterval 1",
  "mouse configured, slot 1, endpoint 5"; "dtv hid: DtvHIDMouse user client for backboardd" and
  "dtv hid: DtvHIDMouse open by IOHIDEventServiceUserClient -> ok, 1 client(s)" at +63.506 s,
  0.087 s before `backboardd` opens the keyboard. From +162.545 s, 40 reports of the mouse are
  logged, all movement ("dtv hid: mouse dx=-13 dy=30 wheel=0 buttons=0x0 -> 1 client(s)"), and each
  reaches `backboardd`. **Not seen:** what tvOS does with them — no pointer appeared and the frame
  kept the statistics of the home screen; a click or a turn of the wheel was not in the logged
  reports, the log of the service stopping at its cap of 40 (Q115, answered in part; the cap is
  moved by patch 0116, the entry after this one).

### Added (the log of the mouse keeps a press and a turn of the wheel past its cap, 2026-12-14)

- **Patch 0116:** in `DtvHIDMouse` (`iokit/Kernel/arm/hid/DtvHID.cpp`), past the cap of 40 logged
  reports, a report whose buttons or wheel differ from the report before is still logged, 200 times
  at most. No host fake covers the HID services: kernel-only code. Commits `1b2b85f` in the XNU tree
  (the banner `xnu-8796.141.3-83-g1b2b85f`) and `e01a5ba` in the main repository; the kernel
  `lotf32`.
- **On the Pi 5** (the boot `lotpi12`, `logs/uart_20261214-115743.log`, power-on 11:57:47 Atlantic,
  the software renderer): "DtvHIDMouse registered" at +56.645 s;
  "boot mouse: configuration 1, interface 1, endpoint 0x82, 10 bytes, bInterval 1" and
  "mouse configured, slot 1, endpoint 5" at +57.488 s;
  "keyboard attached (045e:0745, ctrl 1, port 2, slot 1)"; the home screen on HDMI at
  boot +139 s (the frame of 12:00:06, lit 64.16 %, mean 47.72). **Not measured at the time of
  this writing:** a click or a turn of the wheel past the cap (Q115).

### Fixed (a keyboard left addressed by the probe of the mass storage never attached, 2026-12-14)

- **Patch 0113:** the probe of the mass storage addresses the device of every port it looks at and
  then disables its slot; the device stays addressed, and a device takes SET_ADDRESS only in its
  default state. The keyboard attach found the port enabled, did not reset it, and Address Device
  ended with a USB Transaction Error (completion code 4) at every retry: 1,283 failures in 1,200 s
  (`logs/uart_20261214-085300.log`), 414 between +57.4 s and +424.5 s
  (`logs/uart_20261214-093341.log`). `take_port_from()` now resets a USB2 port at every call,
  enabled or not. With it: "keyboard attached (045e:0745, ctrl 1, port 2, slot 1)" 0.35 s after the
  controllers start, and no line of completion code, in three boots
  (`logs/uart_20261214-094445.log`, `logs/uart_20261214-100652.log`, `logs/uart_20261214-104013.log`).
  The host fake keeps the addressed state of a device and refuses a second Address Device unless its
  port was reset: RED, then GREEN, before the build — 4 failures without the change, 177 checks with
  it (`tests/dtv_xhci_host.c`).

### Verified on the board (the home screen on the HDMI and the keys of a keyboard on the Pi 5, 2026-12-14)

- **The frame of the board is seen** (cycle 42): the capture stick of the PiKVM is back on its USB
  bus since about 08:47 Atlantic, and the "Not seen" of the entry of cycle 41 below is superseded.
  The frames are kept outside the repository.
- **Lot B (gate G3d) at tvOS's level on the Pi 5, with the software renderer:** the keys the author
  pressed (`logs/uart_20261214-101628.log`: Down 0x51, Enter 0x28, Esc 0x29, then Up 0x52, Right
  0x4F, Down 0x51, Left 0x50) are followed by swaps 14 to 20; the home screen is scrolled to its
  lower rows and the tile Search is focused. No app was launched by those presses.
- **With the keyboard attached, the home screen of tvOS is on the HDMI:** with the GPU at boot +112 s
  (`logs/uart_20261214-094445.log`), with the software renderer at +160 s at the latest
  (`logs/uart_20261214-100652.log`); launchd spawns `com.apple.IdleScreen` at +392.9 s and at
  +419.2 s in the two boots. The tiles show their coloured border and a black inside: the artwork of
  the apps is not drawn, as under QEMU.
- **Without a keyboard, the boot screen of tvOS and then black:** with the GPU from +95 s
  (`logs/uart_20261214-085300.log`), with the software renderer from +165 s
  (`logs/uart_20261214-091333.log`). `HeadBoard` sends the same 11 mach messages and creates the
  same surfaces 18 to 27 as a reference boot under QEMU (11.1.0, `hvf`, `-M virt,gic-version=3`):
  the cause of the black is Q113.
- **With the GPU, a key is taken before the idle screen and does not bring the picture back after
  it** (L38, Q114): the keyboard self-test of the kernel (`dtvhid_test=120`) presses Right Arrow
  (0x4F) at boot +182.3 s, swaps 19 to 30 follow within 1.2 s, the wallpaper and the large icon of the
  focused application are drawn, and the log holds no "dtv gpu: mmu violation" and no "render
  timeout" (`logs/uart_20261214-110623.log`). After the idle screen, the arrows of the author at
  09:57:25 reach `backboardd` (20 key events), a new CoreAnimation pipeline is built
  (`com.apple.coreanimation.draw.PBGRABsovXm_TcimA2Xhf_IsrcM1`), and the GPU prints "dtv gpu: mmu
  violation hub_sts=0x00000010 client=L2T (0x2e) addr=0x9e25600", then "client=L2T (0x28)
  addr=0xb170c00", then two "dtv gpu: render timeout"; no swap follows, the frame is black
  (`logs/uart_20261214-095346.log`). In a ninth boot the self-test at `dtvhid_test=400` presses after
  the idle screen (at +462.1 s, then five presses five seconds apart): they reach `backboardd`, no
  swap follows and no line of fault either, and the frame stays black
  (`logs/uart_20261214-111829.log`). With the software renderer the frame did not go black at the
  idle screen, in two boots: it is the instrument that lets the keys through in every state known so
  far.
- **Not measured on the board:** the launch of an app from the keyboard, so L35 at an app's launch;
  and what tvOS does with the boot mouse of the transceiver: `backboardd` opens its service and its
  reports reach it since patch 0115 (the entry above; Q115, answered in part).
- The SSD carries the image of the recipe since the morning of 2026-12-14, written by the author
  with `dd` (the same image as `loth40/root.img`, which lists the test app).

### Fixed (the HDMI verdict of the bench, 2026-12-14)

- **`hil-screen` (`hil_tools/hilkit/screen.py`)** read the presence of an HDMI signal in the lit
  fraction of the picture alone, and the streamer of the PiKVM draws a placeholder when it receives
  nothing (`< NO LIVE VIDEO >`, lit at 1.78 %): fifteen captures of the board said `signal` over it
  between 2026-12-11 and 2026-12-14, the capture stick (`345f:2130`) being off the PiKVM's USB bus
  since its boot of 2026-12-10. The tool reads the streamer's state first (`/api/streamer`,
  `source.online`) and answers `pas de signal (le stick ne fournit aucune image)` when it is
  offline; the fallback through the socket of ustreamer serves the record only
  (`tests/test_hilkit_screen.py`, 9 tests).

### Verified on the board (Lot F and Lot C at tvOS's level on the Pi 5, 2026-12-14)

- **Lot F (gate G3g) passes on the Pi 5** (cycle 41, the kernel of patches 0111 and 0112, no new
  patch): a USB SSD of 128 GB on the lower USB 3 port, written by the author — `250069680 blocks x
  512 B (122104 MiB)`, `64 MiB in 379 ms (168.5 MiB/s)`, `hfs: mounted TVOS on device b(2, 0)` 8.3 s
  after the banner of XNU, in two boots (`logs/uart_20261214-073055.log`,
  `logs/uart_20261214-080423.log`). tvOS runs from it: `HeadBoard` launched about 52 s after
  launchd and running at +420 s, 0 watchdog, 0 panic. L35 measured on the board: 0.28 ms a read,
  the longest 5 ms; no app was launched there.
- **Lot C (gate G3c) at tvOS's level on the board:** tvOS's own DHCP client gets a lease on `en0`
  (`Apple-TV`, `192.168.77.21`, no router and no DNS server: no way out of the bench), and the
  PiKVM's pings are answered 10 of 10.
- **Not seen in cycle 41** (both seen in cycle 42, the entry above): the frame of the board (the
  capture stick of the PiKVM was off its USB bus since 2026-12-10; Q112), a key on the board.

### Added (an app of ours under tvOS, 2026-12-14)

- **`tools/hellotv` (`make hellotv`):** `HelloTV.app`, a tvOS app of ours in Objective-C and UIKit,
  built with the tvOS SDK of Xcode for a minimum of 16.0 and ad hoc signed; `tests/test_hellotv.py`
  reads the bundle. Under QEMU launchd runs it from a job of ours, and the home screen does not
  list an app put in `/Applications` with or without an entry in the default order of
  `HeadBoardHome` (Q110): Lot H is not passed, and the app of the lot is the author's to give or
  approve.
  - The app has its icon: `Assets.xcassets`, compiled by `actool` in the bundle.
  - Cycle 39: LaunchServices holds the app 46 to 48 s after a helper of ours calls
  `_LSPrivateSyncWithMobileInstallation`, and the home screen still does not list it; the kernel
  of the tree makes every signed binary of the root a platform binary, so the refusal is read in
  user space, in a service of the shell.

### Changed (the sideload on the home screen, 2026-12-14)

- **`tools/lssync` (`make lssync`):** `dtv-lssync`, a program of ours that asks LaunchServices to
  sync with MobileInstallation, and its job `org.darwintv.lssync.plist`. Without that ask, which
  `installd` makes on a device of Apple's, LaunchServices holds no app of `/Applications`.
- **`tools.tvosroot.sideload`:** puts the app of `tools/hellotv`, the program and the job on a
  mounted root, and says with `--check` what the root carries. `scripts/mktvosroot-bench.sh` builds
  and runs it when Xcode has its tvOS SDK, and checks it with the rest.
- **`HelloTV` has a launch screen** (`LaunchScreen.storyboard`, compiled by `ibtool`; without it the
  shell launched the app and showed nothing) **and an icon the shell finds:** `CFBundlePrimaryIcon`
  names the stack `App Icon - Apple TV Light`; named by the folder of the brand assets, the shell drew
  a placeholder grid. The two top shelf images have the sizes of the apps of Apple's.
- **Measured** (QEMU 11.1.0, `hvf`, GICv3): the four proofs of Lot H in five boots, `loth28` on an
  image made by the two steps, `loth29` to `loth32` on the image the recipe builds and its copies — 13
  tiles, `Successfully spawned HelloTV[232] because launch job demand`, the content of the app on the
  screen.
- **The recipe builds the image with the two steps** (`scripts/mktvosroot-bench.sh`, under 14 min); its
  final check says them in place.
- **`HelloTV` writes a journal** to `/private/var/tmp/hellotv.txt`: what UIKit tells it and the presses it
  receives. Launched in 4 to 6 s; in `loth31` it received `right`, `select` and `menu`.
- **L37, lifted — `scripts/mktvosroot-bench.sh` no longer packs `dtvfb_rendered=1`:** in four boots of
  six the frame of the bench stayed on the home screen of the press from 12 to 25 s after the launch,
  while the system held the app in the foreground (`loth32`: the keys reached the app, and `menu` put
  its content on the frame for an instant). The argument is the diagnostic mode of the framebuffer,
  which copies the surface backboardd last drew into only when a new render comes: a static app never
  replaces the last copy. Without it (`loth33`, `loth34`, the last on the image of the recipe with its
  own payload): the app on the frame from +11 s to +90 s and to +68 s, the keys received, `menu`
  honoured, the home screen and `TVSettings` as before.

### Changed (the root on USB, measured — L35, 2026-12-14)

- **Patch 0111:** `dtv_disk` times every read asked of its host and counts the asks by size; with
  `dtv_cow=1` the console says every thirty seconds how many reads, how long they took and the
  longest (`docs/facts.md`, "The root on USB, read").
- **Patch 0112:** the xHCI driver waits for a transfer on the clock: a delay under a millisecond
  spins instead of `IODelay()`, which blocks on this kernel (`cpu_idle_latency` is 0). On the bench
  the boot from the USB disk went from 38,001–45,133 timer interrupts on CPU 0 in thirty seconds to
  2,357–3,005; the boot is no shorter, and the kill of the scene watchdog (L35) is still there.
- **Measured and not kept:** commands of 1 MiB; a read-ahead of segments of 256 KiB and 128 KiB,
  which made the boot slower under QEMU (`HeadBoard` at 83 s and 102 s instead of 67 s). The
  kill follows none of the three things put on the first USB image (the program of Q70,
  `no-effaceable-storage`); the root on USB mounts without them under QEMU.
- The kernel of 0111 and 0112 keeps the proofs of Lots B, C and D on the Pi 5.

### Added (USB mass storage over the xHCI core, 2026-12-13)

- **Patch 0110 (gate G3g):** the xHCI core drives a second device, a Bulk-Only Transport disk
  (`dtv_usb_msd.c`, read-only: no WRITE command), and the disk of DarwinTV has a host `usb-msd`
  (`bsd/dev/dtv_usb_disk.c`, `dtvdisk=usb`, `usbrate=<MiB>`). Under QEMU (`TVOS_USB_DISK=PATH` in
  `scripts/boot-tvos-qemu.sh`) the root of tvOS mounts from the disk and the keyboard works from
  that root; **L35** names what it costs: the scene watchdog kills `HeadBoard` at each launch of
  an app. The Pi 5 keeps the proofs of Lots B, C and D on the same kernel.
- **Lot G (L34), earlier the same day:** patches 0108 and 0109 and the focus sounds kept in the
  bench image: the keyboard of the bench moves the focus of the dashboard, opens `TVSettings` and
  comes back, with no crash.

### Added (the Metal device put back into the bench image, 2026-12-13)

- **`scripts/tvosroot-image-metal.sh`**: installs `DtvMetal.bundle` and `libdtv-air.dylib` into a root
  image of the QEMU bench, ad-hoc signed, at the two paths patch 0071 has Metal read. The device had
  been installed only on the SD card, so every root image built after 2026-12-08 carried **none**:
  `grep -a -c -m1 DtvMetalDevice` answers 0, and the kernel's `dtv metal: … published` line says only
  that a name was published from the boot argument. L30 in `docs/limits.md`.
- **The device's own boots**: with it present under QEMU, the guest loads `softpipe`
  (`dtvmetal[backboardd 32]: the compiler library softpipe`), the boot screen is drawn **through the
  device**, and `PineBoard` writes **972 IOSurfaces with content** over 58 lives — where every boot
  without it committed nothing at all.
- **The wall behind it, named**: `MetalPerformanceShaders` refuses a device that answers no to
  `-supportsFamily:` 1002, 1003 and 1005 (`MPSCore+0x52e10`), `-[MPSKernel initWithDevice:]` reports
  the refusal through `_MTLReportFailure`, and that report **aborts** — `PineBoard` took `SIGABRT` at
  one pc 35 times in a row. Apple2 alone moves the question to 1008; Apple2 to Apple9 makes
  QuartzCore build over `BGR10_XR` (554), which the device refuses, and `backboardd` dies. Both family
  answers were measured and withdrawn.
- `docs/research/2026-12-13-the-device-was-not-in-the-image.md`.

### Added (the bench at native speed, 2026-12-13)

- **The store `accountsd` needs** (`tools/tvosroot/mkaccountsstore.swift`, `scripts/mktvosroot-display.sh`):
  the image carried a zero-byte `Accounts3.sqlite` of mode 644 that the daemon could neither write nor
  recreate; a valid store of its own model, seeded mode 666, keeps it alive for the whole boot (one
  spawn, zero `SIGABRT`) where it died fifteen milliseconds after launch a hundred times. **L27.**
- **`dtvmsg=<names>`, an instrument of ours** (patch 0101): `mach_msg_trap_send()` prints the pid of the
  task that holds the receive right of the destination port, for the requests of the named processes —
  the one thing a blocked client's stack can never say. **L29.**
- **A GICv3, and `hvf`**: `pexpert/arm/pe_gicv3.c` (patch 0099) reads the Distributor and the
  redistributors from the device tree, keeps the v2's names so that `pe_gicv2_init()` can hand every
  call to it when `GICD_PIDR2` says the architecture is 3, and puts the timer's PPI and the IPI's SGI
  in each CPU's own redistributor frame. With it, `TVOS_GIC=3 TVOS_ACCEL=hvf TVOS_CPU=host` runs the
  guest **at 1:1 with the host's clock** (boot `b1`: 190 s of guest time in 190 s of wall clock,
  against one guest second per four under TCG), and the same payload still boots the faithful bench
  under `gic-version=2` (boot `a9`). **L24 is lifted.**
- **One payload, both benches**: the bench's ADT names three register blocks — the Distributor, the
  CPU interface of a GICv2 and the redistributors of a GICv3 — so a single payload boots either
  machine (`tools/adt/adt.py`, `scripts/boot-tvos-qemu.sh` with `TVOS_GIC`).
- **`dtvfs=<names>`, an instrument of ours** (patch 0100): the kernel prints every `open()` of the
  named processes that fails or creates a file, every refused `setxattr()`, and every failing syscall
  with its number and `errno`. The unified log is not kept on this bench
  (`private/var/db/diagnostics` stays empty), so the kernel is the only witness a daemon's error has.
  **L26 is lifted.**
- **A guard against a stale prelink**: `scripts/build-tvos-qemu.sh` now refuses to pack a
  `kernel.macho` older than the kernel it should hold — the kit refuses to overwrite a candidate and
  said so in a line nobody read, which is how boot `c1` of the night ran a kernel from the previous
  session.

### Changed (the walls that did not move, measured 2026-12-13)

- **The accelerator answers three questions by saying "not me"**: at native speed the LaunchServices
  plugin still takes **4 m 04 s of guest time** (4 m 23 s under TCG), `accountsd` still dies of
  `SIGABRT` on `NSManagedObjectContext` a hundred times a boot, and `backboardd` still reaches 14,000
  swaps on the same schedule with the same Apple-logo frame. The suspicion of cycle 12 — that the
  hundred deaths were a race the emulator invented — is infirmed.
- **`accountsd` dies fifteen milliseconds after it starts**, before it opens anything: a boot with
  `dtvfs=accountsd` prints no `dtv fs:` line at all, so its persistent store is never created, opened
  or given an attribute, and the failure is decided above the file (the URL, not the volume).

### Changed (native speed, and what it costs, 2026-12-12)

- **Native speed is one driver wide**: measured on the bench Mac with QEMU 11.1.0, `-accel hvf`
  refuses `-M virt,gic-version=2` ("HVF does not support GICv2 emulation") and accepts
  `-M virt,gic-version=3 -cpu host`. The port has no GICv3 (`pexpert/arm/pe_gicv2.c` only), so the
  next change is that driver, not the accounts wall.

### Added (the shell of tvOS draws its own surfaces, under QEMU, 2026-12-12)

- **The wall behind that point, named**: `accountsd` dies of `SIGABRT` on an
  `NSManagedObjectContext` queue a hundred times a boot (since before any instrument of this session)
  while `PineBoard` waits in a synchronous `AppleMediaServices` → `Accounts` XPC send; `backboardd`'s last present is 15,000 swaps,
  before the migration ends, and nothing follows it.

### Added (the QEMU bench prepared for the shell, 2026-12-12)

- **`scripts/tvosroot-qemu-writable.sh`** gives the writable state of an image built by a plain user
  the modes its daemons need.
- **The QEMU bench has a framebuffer**: `scripts/boot-tvos-qemu.sh` publishes a `simple-framebuffer`
  (1920×1080, `a8r8g8b8`, at `0x80000000`) and its withheld range with `fdtput`, because the machine
  tree of QEMU 11.1.0 has no `/reserved-memory` node and the old `awk` never fired. It also takes
  `TVOS_ACCEL`, `TVOS_CPU` and `TVOS_CMDLINE`.
- **`/.file` out of the display image's verification**: the root-owned marker of the source volume
  made the builder's verifier fail on an otherwise complete image (`0 difference(s)` now).
- **The accounts**: `docs/research/2026-12-12-qemu-dashboard-attempt.md` — the tree's kernel was the
  macOS kext-ABI variant (427 `_RESERVED*`), the tvOS prelink panicked at `pc 0x3` with it, and the
  wall after the rebuild is that every file `ditto --hfsCompression` stored reads as garbage
  (`ChunkCompression.cpp:428`), which kills `backboardd` with SIGBUS.

### Fixed (the root's pages, 2026-12-12)

- **The root image is no longer handed to the guest as free memory.** `scripts/boot-tvos-qemu.sh`
  names the root's range in `/reserved-memory` (`ramdisk@90000000`, 0x9C400000 bytes at 0x90000000)
  beside the framebuffer's, with `fdtput`; the loader withholds both and the kernel never releases
  them (`reserved ranges: 2, 160507 pages withheld`). The `awk` that used to insert the range was
  anchored on a `reserved-memory {` node the machine tree of QEMU does not have, so it had never
  fired. **This was the whole of it**: the guest's own allocations had been writing over the image,
  the HFS+ catalog B-tree (fileID 4) came back as garbage — 8,319 `hfs_swap_BTNode: invalid forward
  link` in a minute — and, with it, the decmpfs attributes, which is why every compressed file of the
  root "failed to decompress" and why `backboardd` died of SIGBUS. With the range withheld: **0**
  B-tree errors, **0** decompression failures, and `backboardd` alive past the fourth minute of guest
  time, aborting on its own code instead of the medium. Two hypotheses were refuted on the way
  (patch 0097, and the framebuffer range).

### Decided (2026-12-11)

- **The register of limits**: every limit of the project lives in [`docs/limits.md`](docs/limits.md)
  with its class, its owner and the instrument that lifts it; the hard-rule list of `AGENTS.md` keeps
  the two limits that cost nothing (no Apple binary in the tree, no Apple server ever contacted). The
  session budgets and the stop rule of ADR 0012 are withdrawn.
- **The `EndpointSecurity` boot task may be neutralised locally on the macOS route**
  ([ADR 0015](docs/decisions/0015-endpointsecurity-boot-task-neutralised-locally.md), Q107): the
  author's word, so that the walls after the twentieth boot task can be measured. Only that task:
  no stand-in, no AMFI or Sandbox loaded or made permissive, a reversible step of the image's
  recipe, said in every log that runs it. Road (a′) stays the durable road and the exit.
- A research note compares Apple's binary `vma2` kernel (ProjectMalum's road) with our source-built
  XNU, and names a middle road the tree holds (`VMAPPLE`) and an oracle on the bench (the 13.5
  `vma2`): `docs/research/2026-12-11-two-kernel-roads.md`.

### Added (mission M4, 2026-12-11)

- **A kernel built to the macOS kext ABI, as a variant of the build** (patch 0095):
  `DTV_KEXT_ABI_MACOSX=1` compiles every kernel source with `-DDARWIN_TV_KEXT_ABI_MACOSX`, which sets
  `APPLE_KEXT_VTABLE_PADDING` 1 and `APPLE_KEXT_ALIGN_CONTAINERS` 1 — Apple's pair on arm64 — without
  touching `XNU_TARGET_OS_OSX`. The embedded build is unchanged: 5,815 exported names, same size.
- **The export surface of that variant** (patch 0096): `config/Private.arm64.darwintv.exports`
  carries the 394 `_RESERVED*` names of Apple's arm64 macOS lists, the fifteen private entry points
  of `bsd/kern/kern_cs.c`, `bsd/kern/kern_csr.c` and `bsd/vfs/vfs_bio.c`, and the two `_kalloc` /
  `_kfree` aliases; `osfmk/kern/kalloc.c` compiles the two halves of macOS's `kalloc_external` /
  `kfree_external` for the variant, and `bsd/kern/kern_csr_nvram.c` compiles Apple's own
  `csr_check()` for it. The padded kernel exports 427 `_RESERVED*` names and all seventeen entry
  points, and boots under QEMU to process 1 and to a shell.
- **`tools/prelink/`**: the `__PLK_*` prelinker of ours, which lays a closure of a macOS kernel
  collection into the coalesced segments of this kernel (palier 4 of the mission): 2685 pointer
  sites for the HFS+ triple with 15 unresolved names (the quota subsystem, absent from this board's
  configuration), and 18,088 sites for the `EndpointSecurity` closure with none unresolved.
- **A sparse prelink no longer needs split-segment kexts** (patch 0097): Apple's macOS 13.5
  collection declares no `LC_SEGMENT_SPLIT_INFO` on its 357 kexts and tvOS 16.6 declares it on all
  150 of its own; XNU refused the first kind although the stride that property serves is unused when
  `__PRELINK_TEXT,__macho_list` names every header.

### Corrected (mission M4, 2026-12-11)

- **Q108 was not the `fsck` boot task, and not `launchd_unsecure_cache=1`**: the tvOS card's boot
  ends at `keybag`, because `keybagd` cannot validate the system keybag on a root mounted read-only
  (`NO CPROTECT:0x480d001`), and asks a reboot into recovery the port cannot perform. The boot of
  2026-12-08 had the root read-write (`0x480d000`) and 160 services; `dtv_cow=1 dtv_root_rw=1` are
  the arguments that decide it, and they also put the `fsck` task out of the boot list.

### Corrected (review of M3, 2026-12-11)

- **The 151 `_RESERVED*` slots are not dropped by LTO**: `APPLE_KEXT_VTABLE_PADDING` is 0 in an
  embedded build (`libkern/libkern/c++/OSMetaClass.h:165-169`), so our kernel and Apple's tvOS
  kernelcache declare no padding, and a macOS kext expects every `OSObject` subclass's methods at
  other vtable indices. The keep-list of the first account could not have worked; the road is a
  kernel built with padding *and* `APPLE_KEXT_ALIGN_CONTAINERS` at 1, the pair macOS arm64 uses.
- **The seventeen macOS entry points need an export patch and two shims**, not `PLATFORM=MacOSX`:
  fifteen are compiled with no platform gate, and `_kalloc`/`_kfree` alias `kalloc_external` and
  `kfree_external`, gated by `XNU_PLATFORM_MacOSX` (`osfmk/kern/kalloc.c:2503-2512`).
- **`availability.pl` was not missing**: it is in the bench's overlay SDK
  (`third_party/xnu-deps/sdk/iPhoneOS.xnu.sdk/usr/local/libexec/`); the build of the night pointed
  `SDKROOT` at the bare Command Line Tools SDK. No network was needed.
- **The tvOS boot of 05:21 was compared with a boot of another command line** (Q108): the boot of
  2026-12-08 had `dtv_cow=1 dtv_root_rw=1 launchd_unsecure_cache=1 launchd_log_serial=1`.
- Q107 now names road (a′); `docs/facts.md` gains four rows (the vtable layout, the containers'
  alignment, the seventeen entry points in our sources, macOS 13.5's own HFS+ and decompressor).

### Verified on the board (mission M3, 2026-12-11 06:13)

- **The multi-user boot of macOS 13.5 on the Pi 5 runs twenty `launchd` boot tasks and stops at
  `EndpointSecurity`.** The same card and prelinked kernel as the shell boot, with the card's line
  minus `-s`: `dtv_disk: the root device is disk0s2` and `hfs: mounted DTVROOT` at 48.7 s,
  `Darwin Bootstrapper Version 7.0.0` at 50.5 s, twenty boot tasks from `mount-phase-1` to
  `EndpointSecurity`, `endpointsecurityd: Timed out waiting for EndpointSecurityDriver to appear
  (30.000000 seconds)` at 84.2 s, `Boot task failed: EndpointSecurity - exited due to exit(242)`,
  panic at 87.2 s (`logs/uart_20261211-061256.log`). Not fatal on the way: no SEP, no APFS role, no
  `RENAME_SWAP` on HFS+, and `launchd`'s own log file unopenable.
- **The `EndpointSecurity` kext's dependency on our kernel, counted**: 11 kexts in the closure,
  18,088 pointer sites (8,267 internal, 9,821 into `com.apple.kernel`, none elsewhere), **1,087**
  distinct kernel symbols needed, **919** exported by our kernel, **168** not — 151 libkern/IOKit
  vtable-padding slots (`_RESERVED*`, which our build drops) and 17 macOS-platform entry points
  (`_csfg_get_supplement_*`, `_csproc_*`, `_csr_check`, `_bufattr_delayidlesleep`,
  `_cs_vm_supports_4k_translations`, `_kalloc`, `_kfree`), fifteen of them listed only in
  `config/Private.arm64.MacOSX.exports`. Q107 becomes a decision about the kernel's platform.
- **The fileset prelink road closed for a measured reason**: XNU defines a fileset kernel's kext
  code range from the end of its own `__LAST` and its kext const range from
  `end(__LASTDATA_CONST)` (`arm_vm_init.c:2034-2046`); our kernel's `__LASTDATA_CONST` ends exactly
  at `__LAST` (a 0-byte slot) while the closure's const→code gap is 18.36 MiB. Our emitted image is
  not a fileset (`MH_DYLIB_IN_CACHE` clear), so the old `__PLK_*` path is the one that applies.

### Verified on the board (mission M3, 2026-12-11 05:52)

- **A root of macOS 13.5, out of a card, on the real Raspberry Pi 5, to a shell.** The card image of
  the note below, written to the card and read back (p1 identical; the 422 files of the root with the
  same SHA-256), and the kernel of `HEAD` (`xnu-8796.141.3-61-g6bea729`) prelinked with Apple's HFS+,
  served by TFTP: `dtv_disk: the root device is disk0s2: b(1, 512), 7759872 blocks`,
  `hfs: mounted DTVROOT on device b(1, 512)`, `dtv root: … mounted read-write (dtv_cow=1,
  dtv_root_rw=1)`, `-sh-3.2#` at 83.6 s, then `uname -a`, `kern.dtv.disk.blocks_read` = 123,032 with
  `requests_failed` = 0, `sysctl hw.pagesize` = 16384, `vm_stat` and `ls /` = `System etc tmp`
  (`logs/uart_20261211-055243.log`, `-055646.log`).
- **The real A76's registers**: `isar0` `0x0000100010211120`, `isar1` `0x0000000000100001`, the same
  values QEMU's `cortex-a76` model presents.
- **The tvOS side is not a non-regression**: its first boot task ends at `MACH Reboot` →
  `Halt/Restart Timed Out`, where the log of 2026-12-08 ran 160 services; recorded as open.

### Added (mission M3, 2026-12-10/11)

- **The image of a macOS card, as a file outside the repository.** `tools/cardimage` writes a master
  boot record with two primary entries as `bsd/dev/dtv_disk.c` reads it, a 1 GiB FAT32 `BOOT` volume
  (made with `newfs_msdos -F 32` on a raw file, copied in byte for byte, with the AppleDouble and the
  Spotlight directory macOS leaves on a mounted FAT volume removed first) and an HFS+ root behind it;
  it refuses a name that exists, five entries, an empty one and an overlap, and it prints the
  SHA-256 of both slices read back out of the image. `scripts/mkcard-macos.sh` fills it from the
  repository's loader, device tree, `config.txt` and payload, and 14 tests pin the table and the
  refusals. One QEMU boot mounts `disk0s2` out of the image (`dtvdisk=ramdisk`): `dtv_disk: the root
  device is disk0s2`, `dtv root: … mounted read-write`, `-sh-3.2#`.
- **`sysctl kern.dtv.disk`** (patch 0094): the blocks the boot read of the medium and the requests
  that failed, which is the numerator of a card's boot estimate; `tools/init/sysctl.c` (`dtv-sysctl`)
  reads them from the single-user shell.

### Fixed (mission M3, 2026-12-10/11)

- **Q106: the console input was never switched on.** `serial=` is a mask (`SERIALMODE_OUTPUT` 0x01,
  `SERIALMODE_INPUT` 0x02), `serial_keyboard_init()` returns at its first line without bit 1, and
  every payload of M2r carried `serial=1` — the default of `tools.payload pack`. Two boots measure
  it; the default line is now `serial=3` and Q106 is closed.
- **`IODTResolveAddressCell` no longer asks a null entry for its cell counts** (patch 0093): the walk
  ends where Apple's own code ends it when a level has no `ranges`, and names the entry once. This is
  the data abort at 0 that a single-user boot of the macOS root took 1 time in 8 with the M2r
  payload.

### Decided (mission M3)

- **Q107 is settled for road (1)**, Apple's kext prelinked rather than a stand-in, and the road is
  closed by a shape: the arm64e collection's `__TEXT_EXEC` is immediately followed by
  `__PRELINK_INFO` and `__DATA`, so the prelinker has nowhere to lay our kernel's code, and the
  collection's pointer slots carry no symbol names. Apple publishes no source for the kext, so the
  second road does not exist. The multiuser line of the macOS route stops there.

### Fixed (mission M2r, 2026-12-10, the review of M2)

- **Two claims of the M2 note are retracted, and the bench that produced them is fixed.** The note
  said the FIPS integrity failure was "not the rewrite of corecrypto", on an experiment that restored
  corecrypto outside the repository and then booted images built from a tree that still held
  the rewritten cache: the six code sections of the three images are byte-identical, rewritten, in
  `root-mac.img`, `s2-mu.ram.img`, `s2-fips.ram.img` and `s2-fips2.ram.img` alike
  (`e71344a4…` for `libcorecrypto`'s `__text`, against `ec2f7fe7…` in the pristine cache), so the
  invariance of the MAC measured nothing. The cause of the failure is now recorded as **not
  established**. The second claim, that a kernel built with `HAS_APPLE_PAC` needs no rewrite, is
  impossible on a Cortex-A76, which has no pointer authentication at any exception level.
- **`ldapur`/`stlur` are not architectural on this core.** `ID_AA64ISAR1.LRCPC = 1` is `LDAPR`/`STLR`
  only; the 147 sites of the cache (86 `stlur`, 61 `ldapur`) take a synchronous exception on QEMU's
  `cortex-a76`, measured by a bare-metal probe now kept in `tools/bench/instruction-probe/`.
- **The recipe of the root image, and the fingerprint of what it holds.** `tools/rootimage/build.py`
  writes an HFS+ image from a tree and a cache directory (never overwriting an image) and
  `tools/rootimage/fingerprint.py` prints the SHA-256 of the six corecrypto code sections as the image
  holds them; the bench calls it before QEMU starts, and a boot whose log lacks that line proves
  nothing about corecrypto.

### Added (mission M2r, 2026-12-10, the FIPS wall passed and the tvOS non-regression)

- **`fips` passes on Apple's own corecrypto text.** With the three corecrypto images restored *in
  the image the guest boots* and patches 0091 and 0092 in the kernel, `fipspost_post_integrity`
  passes in 2 ms; the same kernel, tree and command line on the rewritten text fails with `-74` and
  a computed MAC of `D03020A2…` against the `CDDCC828…` stored in `__TEXT,__fips_hmacs`. The
  fallback runs from corecrypto's own text (`pac`/`aut` at `0x1AB0410A4`, `braa` at `0x1AB08DC58`,
  `blraa` at `0x1AB08BD8C`, `retaa` at `0x1AB08BD9C`), which is the proof that no rewritten byte
  was left.
- **Patch 0091: the RCpc accesses a Cortex-A76 does not have.** `ldapur`, `ldapurb`, `ldapurh`,
  `ldapursb`, `ldapursh`, `stlur`, `stlurb` and `stlurh` are decoded in `handle_uncategorized()`
  and served by a `copyin`/`copyout` at `Xn + simm9`; 147 words of the 13.5 cache reach them. The
  guest proof is `tools/init/trap.c`: nine checks pass, `dtvtrap=1` names both classes
  (`first ldapur pc=0x1000011d4 instr=d94002a8`, `first stlur pc=0x100001310 instr=d90082a8`), and
  an invalid address turns into a `SIGILL` after the fault is reported, as a missing page must.
- **Patch 0092: the `S3_3_c4_c2` state registers.** `mrs Xt, S3_3_c4_c2_5/6/7` gives 0 and `msr`
  does nothing — the answer `tools/pacstrip` has always written statically, now executed instead;
  1,039 words of the 13.5 cache need it once corecrypto is Apple's again.
- **`tools/bench/instruction-probe/`**: a bare-metal program that runs one instruction per letter
  and reports which ones the emulated core executes; its two recorded runs are the reason 0091 and
  0092 exist.
- **The tvOS root boots again, at the same point.** `scripts/mktvosroot.sh`, `tools.tvosroot.nopanic`,
  `scripts/mktvosroot-g1b.sh` and the prelink of this tree reach the G1b milestone under QEMU: the
  same 52 services at `service state: running` as the board's `logs/uart_20261207-075924.log`, the
  same exit reasons, no panic — 0091 and 0092 are inert on an arm64 cache, as predicted.

### Added (mission M2, 2026-12-10, gate M2 of the macOS route)

- **The multiuser boot of macOS 13.5, up to its twelfth boot task.** Without `-s`, Apple's `launchd`
  runs `mount-phase-1`, `data-protection`, `detect-installed-roots`, `select-boot-mode`,
  `commit-boot-mode`, `auto-pivot-root`, `allow-non-platform-code`, `mount-phase-2` (through a shim,
  see below), `enable-swap`, `sandbox-enable-root-translation` and `init-with-data-volume`, then
  panics at `fips`. It never enters single-user by itself: the M1 milestone had `-s` in its boot
  arguments (`docs/research/2026-12-10-m2-multiuser.md`).
- **The `ldraa`/`ldrab` family, read whole.** The mask of `tools/pacstrip/rewrite.py` and of patch
  0084 kept the key bit and the sign bit, so two of the four encodings were never seen; the family
  is 7,687 words of the 13.5 cache, 7,670 of them with key A and a negative offset. Patch 0088.
- **The v8.3+ classes of the cache, counted.** `tools.pacstrip.cache --census` decodes
  `fjcvtzs`, `ldapur`/`stlur`, `fcmla`/`fcadd` and the `0xCE` crypto space per instruction section,
  and the count is 2,527 + 789 + 61 + 86 + 15 words; each is placed against the capability bit the
  kernel publishes in the commpage.
- **The counters of the EL0 fallback (0089).** `dtvtrap=1` gives one counter per class, names the
  first hit of each with its PC and its word, prints the table every 30 s, and names the first
  sixteen words it does not emulate — the SIGILL a process is about to take.
- **The preemption-leak check, for Unix calls and Mach traps (0090).** `dtvpreempt=1` names a call
  that returns holding a preemption disable, with its number, its level and its pid.
- **The serial line on a socket, for the QEMU bench.** A script outside the repository: `-nic none`, 6 GiB,
  the guest's console typed into and captured, which is what made S1 and S2 measurable at all.

### Fixed
- **The M1 note's two numbers and the M0 note's two hashes.** An erratum in the M1 note gives the
  `ldraa` count and the v8.3 census as measured; the M0 note names `35f2620` and `f5252c7` and says
  which commit each replaced.

### Changed
- **`docs/patches.md` gains the register of stand-ins** the mission asked for: every patch that
  answers for a call macOS would find, with what removes it, and the two userland stand-ins of a
  root (`/sbin/fsck`, `/sbin/mount`) beside them.

### Added
- **An SSD as a boot medium for later; the card meanwhile (2026-12-10, ADR 0014 amended).** A new
  proposed gate, G3g (USB mass storage, after G3d), NVMe as the other road, the facts of the
  firmware gathered with their sources, and the loader kept on the network or on the card so that
  the root alone moves to the SSD, with no EEPROM write
  (`docs/research/2026-12-10-boot-from-an-ssd.md`).
- **ADR 0014 proposed (2026-12-08): the PCIe of the BCM2712 and RP1, gates G3a to G3f.** Inherit
  the link to RP1 (`pciex4_reset=0`), read RP1 first, then its interrupts, Ethernet, USB, HDMI sound and
  the card by DMA, one gate at a time (`docs/decisions/0014-pcie-and-rp1.md`).
- **Four CPUs on the Pi 5 (2026-12-08, step 1e).** The ADT describes the four cores and the PSCI
  conduit; the kernel starts them by `CPU_ON` (`cpus=4`, opt-in), with the GICv2's SGIs as IPIs and
  each core's interface and timer (ported from ios-sweet 0018, 0065 and 0078, MIT). Four cores found a
  race in the driver of the card (a lost Transfer Complete), now closed by a spin lock. `cpus=4` runs
  600 s on the board; the boot screen's first frame comes 17 s sooner (`HIL_JOURNAL.md`, the entry
  of 21:25). Q13 and Q26 closed. Kernel patches 0079 to 0081.
- **The driver of the GPU waits on its interrupts (2026-12-08, step 1d).** The ADT of the Pi 5 has a
  node `gpu` with the two lines (SPI 250 and 249); the bin, the render and the TFU end on an
  interrupt instead of a poll (`dtvgpu_irq=0` keeps the poll). On one CPU the cadence does not move
  (`HIL_JOURNAL.md`, the entry of 20:35). Kernel patch 0078.
- **The scaler copies by the GPU's TFU, and Q57 is closed (2026-12-08, step 1c).** Kernel patch 0077: a
  whole-frame copy of the scaler goes to the Texture Formatting Unit, the rest stays on the CPU
  (`dtvscaler_gpu=0`). On the Pi 5 the scaler's CPU work drops by 70 %, the cadence by 9 % while the
  driver polls; the hub's interrupt is SPI 250 (`HIL_JOURNAL.md`, the entry of 19:45).
- **The GPU renders into the IOSurface in place (2026-12-08, step 1b).** `DtvV3D` imports a surface
  as a BO (selector 8, version 2 of `dtv_v3d_abi.h`) and keeps the CPU caches coherent around each
  submission; dtvdrm's `drmPrimeFDToHandle()` calls it and Mesa patch 0010 takes the size from
  dtvdrm. On the Pi 5 the copy of each surface around each draw is gone and `backboardd` swaps 56
  times a second instead of 28 (`HIL_JOURNAL.md`, the entry of 18:30). Kernel patch 0076.
- **Mesa's CLIF decoder reads the control lists of V3D 7.1 (2026-12-08).** "Unknown packet" was our
  build, not the version: `scripts/build-mesa.sh` disabled expat and zlib, and without expat
  `v3d_spec_load()` returns an empty spec. Both builds now have them (the tvOS library links the
  system's `libexpat.1.dylib` and `libz.1.dylib`, both in the dyld cache of tvOS 16.6). Mesa patch
  0009 adds `dtv-clif`, a host tool that replays a CLIF dump captured without a spec (a raw UART
  log will do) through Mesa's own `clif_dump()`; `tests/test_clif_host.py` checks it on the first
  job of boot D2 (`tests/fixtures/clif/`), against the decoding made by hand that day (delegated
  to AGY Neon, reviewed, two faults fixed).
- **Gate G2b, 2026-12-08: CoreAnimation of tvOS draws the boot screen through the GPU of the Pi 5.**
  ADR 0013's four steps in one session: HakiOS's Metal device (`tools/gpu/metal/`, APSL-2.0) and its
  AIR front end on our Mesa (`tools/gpu/air/`, `libdtv-air`, MIT) answer the Metal of tvOS 16.6; under
  QEMU `backboardd` composes through them and `softpipe`, then on the Pi 5 through `v3d`, the logo
  and its bar on HDMI at 16:58 (`HIL_JOURNAL.md`, the entries of 06:40 and 14:20). For `v3d`:
  Mesa patches 0007 (the 5551 formats with alpha on top) and 0008 (`lower_flrp16`); constant buffer
  n at slot n + 1; 8- and 16-bit values widened; the IO of every stage left to v3d. Kernel patches
  0072 (`dtvmetal=2` names our device at start) and 0073 (`dtv kill:`). The device answers no to
  tile shaders and to the GPU families Apple2 to 9, and the library serves Apple's private formats
  550 and 551; `scripts/tvosroot-card-metal.sh` puts the bundle and the library on the card
  (delegated to AGY Neon, reviewed); probes switched by boot-args (`dtvmetal_sync`, `_white`,
  `_stderr`, `_v3d_debug`). The scaler of the `Setup` session, which the kernel of the board
  carried, is patch 0074 since 2026-12-08 18:17, and its diagnostics of the display 0075 (the copy
  tested on the host: `tests/test_dtv_scaler.py`).
- **Gate G2a, 2026-12-08: the GPU of the Pi 5 clears the HDMI frame through Mesa.** A probe of the GPU
  in the test payload of the loader (`bootloader/test/gpuprobe.c`; Q56 closed: the firmware's mailbox
  answers with no `start4.elf`, V3D 7.1 wakes at the firmware's clock); a driver of the GPU in the
  kernel, `DtvV3D` (`dtvgpu=1`: one GPU address space, buffer objects, synchronous submissions, the
  HDMI framebuffer as buffer object 1); `dtvfb_hold=1` for the display; Mesa's gallium `v3d` built
  for tvOS arm64 over a libdrm of ours that talks to IOKit (`tools/gpu/`, `scripts/build-mesa.sh`);
  `tools/tvosroot/addjob.py` and `scripts/tvosroot-card-gpu.sh` to put a job of ours on the card.
  On the board `dtv-v3d-clear` clears 1920×1080 in 7.8 ms. The loader now reads the framebuffer
  statement when it is the last record of the firmware's log. Delegated to AGY Neon, reviewed.
- **The night of 2026-12-07: from a black frame to the first setup of tvOS, under QEMU, and the wall of
  FairPlay.** `tools/tvosroot/hfsowners.py` writes the owners of the system volume into the catalog of
  an image (`accountsd` could not write its home); patch 0065 answers a class of data protection asked
  of a volume without content protection (`installcoordinationd`); patch 0066 empties the walks of the
  secondary per-CPU slots with one CPU (a panic in `mbuf_drain_locked()`); `tools.payload pack
  --machine-identifier` carries a machine identifier of ours, the author's decision (`configd` waited
  forever in `gethostuuid()`, `lockdownd` on `configd`, `PineBoard` on `lockdownd`). Then `PineBoard`
  launches `Setup`, which waits on `lockdownd`, which waits on FairPlay. Patch 0067 reads the card by
  CMD18 (on the board
  `backboardd` opens the display at +82.92 s instead of +266.35 s). Tools: `tools/dyldcache`,
  `tools/qemufb`, `scripts/tvosroot-card-owners.sh`. Patch 0068 gives `watchdogd` an `IOWatchdog` of
  ours that arms nothing (ios-sweet 0040, 0045, MIT): it no longer dies (Q62). Delegated to AGY Neon
  and Mistral Large, reviewed.
- **On the Pi 5, every boot task passes and `backboardd` presents (2026-12-07, 21:40):** from the
  root of the card, with the kernel through 0064 over TFTP, `dtv_cow=1 dtv_root_rw=1
  launchd_unsecure_cache=1 rd=disk0s2`, and the job cache renamed: `Early boot complete` at boot
  +89.35 s, and `backboardd` presents its first frame on HDMI at +324.57 s. The frame is black while
  the data migration of tvOS runs: gate G1c is not passed (`logs/uart_20261207-214048.log`).
- **The root of the card writable in memory (2026-12-07, patches 0063 and 0064, ours):**
  `dtv_cow=1` makes the disk of DarwinTV keep what is written in memory, in chunks of 4096 bytes,
  and never write the medium; `dtv_root_rw=1` mounts that root read-write. `tests/test_dtv_cow.py`
  builds the layer from the patches on the host, under the sanitizers. With it `tzinit` passes,
  which a read-only root stopped.
- **`launchd_unsecure_cache=1` (2026-12-07, night):** `launchd_cache_loader` asks for the service
  `AppleMobileFileIntegrity`, which our kernel has not, unless that boot argument is given (the
  road of ios-sweet); `tools/tvosroot/nopanic.py` now renames `_PanicOnCrash` in the job cache
  `System/Library/xpc/launchd.plist` too, which `launchd` reads in that mode: without it, the third
  death of `watchdogd` panicked the kernel.
- **`tools.payload pack --no-effaceable-storage`** puts `/defaults/no-effaceable-storage` in the tree
  (`tools/adt/adt.py`), as the reference carries it: what it changes on the board is not shown.
- **The modes of a root of tvOS given back (2026-12-07, evening, Q89):** two copies lose bits of
  the modes of the system volume of the IPSW: a root copied without its modes loses the write bits
  of the group and of the others, and `ditto` by a plain user drops the set-user-ID, the
  set-group-ID and the sticky bit. `scripts/mktvosroot-display.sh`, the builder of the root of the
  display, now in the repository, ends with a pass of `tools/tvosroot/tvosroot_display.py`
  (`tvos-root-display-d3.img`: 0 of 102,769 shared entries differ from Apple's volume), and
  `tools/tvosroot/tvosroot_verify.py` compares an image with its sources. **On the card**, with it
  in the reader: 5,999 entries changed, 0 differing after; the loader and the kernel through 0062
  in `BOOT`, the root being read from the card (`configs/pi5/SD_CARD_README.txt`).
- **A program of ours in place of Apple's `mount` on a root of tvOS (2026-12-07, evening, Q70):**
  tvOS 16.6 has no shell, so the two scripts of the OnePlus port cannot run there;
  `tools/init/shim_mount.c` (`make -C tools/init shim`) answers 0 to `mount -P` and gives every
  other call to Apple's `mount`, renamed `mount.real`; `scripts/tvosroot-mount-shim.sh` installs
  it on a root mounted on the Mac and puts Apple's file back with `--remove`. `launchd` reads the
  identifier of the signature of each boot task and stops the machine when it is not Apple's, so
  the program is signed ad hoc `com.apple.mount`. Under QEMU, on the root of a disk, the boot goes
  on through ten boot tasks to `keybag`, which fails for want of the system keybag and of a SEP:
  the next wall, for the author to decide. **Closed:** Q66: the ramdisk of the firmware has 653 MiB
  of room, the root of the interface cannot come by it.
- **A new reference (2026-12-07), asked by the author: macOS 27.3 on a OnePlus Pad 2 Pro**
  (`yzddmr6/onepluspad-2pro-macos`, BSD-2-Clause-Patent for its own code): another XNU
  (`xnu-12377`), macOS where we run tvOS, a tablet where we have a Pi. It answers the boot tasks
  of `launchd` with two scripts over the root, gives its machine an identity at each boot and
  carries a key store in software. `scripts/fetch-refs.sh` clones it;
  `docs/research/2026-12-07-oneplus-pad-2pro-macos.md`.
- **AppleKeyStore, a store of ours in software (2026-12-07, patch 0062, from ios-sweet 0038,
  MIT):** the service Apple's userland asks for the keybags, built in: it says on the console that
  it is software, with no hardware key store behind it, and logs each call (`dtv aks:`). The
  selector map was read again on tvOS 16.6. Under QEMU 285 calls of 287 are answered, from 25
  processes; the data migration ends no more than without it (it stops on `tccd`, then on
  `accountsd`: Q87, Q88). On the Pi 5 (17:57): registered at boot +49.57 s; no call before
  the boot task `mount -P 1` panics (Q70).
- **The disk of DarwinTV and its driver (2026-12-07, patches 0049, 0050 and 0061):** the microSD
  card as a block device with its MBR slices, read-only, and as the root (`rd=disk0s2`: under QEMU,
  behind a fake host, the second partition is mounted and `launchd` says `hello`); the SD Host
  Controller of the BCM2712 behind the slot, written from the two specifications, by PIO, one
  block by CMD17; the node of the controller in the ADT; `sdhstrate=<MiB>` measures the rate.
  **On the Pi 5 (13:46):** the controller answers where the tree of the firmware says, the card is
  identified at boot +44.44 s, `TVOS` is the root at +44.64 s and `launchd` says `hello` at
  +53.02 s; 64 MiB read in 15.955 s (4.01 MiB/s), no error; one block failed its CRC at 25 MHz
  in a later boot and the driver fell back to 12.5 MHz (Q86). With a root on a block device,
  `launchd` runs `/sbin/mount -P 1` and its exit panics the kernel: Q70.
- **The display (2026-12-07, patches 0051 to 0060, from ios-sweet):** `IOSurface` and
  `IOMobileFramebuffer` on the framebuffer the loader hands over (the loader reads a
  `simple-framebuffer` node of its tree; `/chosen/display-scale` and `/arm-io/disp0` in the ADT);
  a crash diagnostic on the console (`dtvcrash=1`, `dtvcrashscan=`), a sampler of threads
  (`dtvsample=`), a RAM root read-write (`dtv_root_rw=1`), and AMFI answering `csops` with the XML
  entitlements (two null hooks panicked at 331 s). Under QEMU, on a RAM root that userland can
  write to, `backboardd` stays up, creates its surfaces and presents: a black frame while
  `PineBoard` waits on the data migration (Q77). **On the Pi 5 (14:42), with
  `dtvfb_pattern=1`, the four bands of the service are on the capture of HDMI**:
  `logs/screen_20261207-144207.jpg`. Nothing of Apple's interface is drawn yet (G1c).
- **The loader takes a root behind the payload** (2026-12-07): the file the firmware loads as
  its ramdisk is the packed payload, then the image of a root at the next multiple of 16 KiB.
  The loader reads `/chosen/linux,initrd-start` and `-end` whatever their width (4 or 8 bytes
  each: the firmware of the bench does not write two cells), names what follows the payload
  as `/chosen/memory-map/RAMDisk`, withholds it through `/chosen/reserved-ranges`, and copies
  nothing. Under QEMU, on a guest whose RAM is backed by a file, XNU mounts that root as `md0`
  and the daemons of tvOS start (`logs/qemu_20261207-g1b-q2.log`); on the board the region is
  read (`initrd: 0x0000000008000000+0x0000000000100000`). 138 tests on the reader of the tree.
- **Gate G1b passed on the Pi 5 (2026-12-07, 07:59):** Apple's `launchd` of tvOS 16.6 is
  process 1 on the board and its daemons run: at boot +106.8 s at the latest,
  `(system/com.apple.notifyd [49]) <Notice>: service state: running`, with `configd`, `logd`,
  `remoted`, `mediaserverd` and `distnoted.xpc.daemon`; `notifyd`, `distnoted.xpc.daemon` and
  `timed` up at the end of a capture of 330 s, and in a second boot (`HIL_JOURNAL.md`, the entry
  of 07:59). The firmware reads `payload.bin` (651 MiB: the kernel, then the root) from the SD
  card in 29.5 s, at `ramfsaddr=0x06000000`, with the netboot service uninstalled.
- `scripts/mktvosroot-g1b.sh`: a root of tvOS of 616 MiB for that file: nine text subcaches of
  the dyld cache, `.25` and `.26`, whole and stored compressed; `.07`, `.11` and `.19` as stubs;
  outside the cache, the files of 1 MiB or less.
- `tools/tvosroot/dyldstub.py`: a stub of a subcache that keeps its size, its first 224 KiB
  (the table of its images), its code signature and the ranges asked for; tests.
- Apple's `AppleFSCompressionTypeZlib` prelinked beside HFS+ (`scripts/build-tvos-qemu.sh`, a
  roots file of two lines): the kernel reads the files stored compressed by
  `ditto --hfsCompression`; no patch of the kernel.
- `configs/pi5/config-sdcard.txt`: `ramfsaddr=0x06000000`; `configs/pi5/SD_CARD_README.txt`
  describes the card as it boots. Q59 and Q64 closed; Q65 and Q66 opened.
- **Measured for G1b in the first session (2026-12-07, before 01:00):** the firmware of the bench
  refuses its ramdisk in the upper bank (`ramfsaddr=0x40000000`: `Failed to load ... initramfs
  disabled`) and keeps it in the lower bank, about 948 MiB of room; the cache of dyld of the
  root is 1.59 GiB and dyld refuses it with any subcache missing or cut; HFS+ has no sparse
  file, and a compressed file asks for a decompressor that the kernel does not carry
  (`unregistered type 8`). Three routes left (Q59, Q64). Eight boots were spent on one
  configuration, a script having pushed each trial under its own name.
- The budget of gate 2: six sessions, G2a being passed by the third (ADR 0012, amendment).
- The budget of gate G1c: six sessions, set by the author on 2026-12-07 (ADR 0012, second
  amendment).

- **Gate G1a passed under QEMU (2026-12-06, 23:01): Apple's `launchd` of tvOS 16.6 is process 1
  and starts the daemons of tvOS** — `Successfully spawned watchdogd[28]`,
  `service state: running`, and the daemon's own `watchdogd: ERROR: failed to discover watchdog
  KEXT service`; more than 25 daemons in the first 37 seconds, `PineBoard` and `backboardd` exec'd
  and crashing, the boot ending on `watchdogd[68] exited`. Four patches of the kernel, one boot
  each: 0044 the shared cache of a root made by a plain user maps; 0045 the SHA-1 of the kernel
  image (ours, from FIPS 180-4, checked against CommonCrypto on the host); 0046 the files of such
  a root reported as root's; 0047 AMFI with entitlements and the binaries of the root as platform
  binaries (ios-sweet 0035 and 0036, MIT). In session 1 of the three or four allowed
  (`docs/patches.md`, "Apple's launchd on a root of tvOS").
- XNU 0048, a policy named `Sandbox`, which runs without one (ios-sweet 0050, MIT), and
  `tools/tvosroot/nopanic.py`, which renames `_PanicOnCrash` in the job plists of the root (the
  idea of a tool of ios-sweet): under QEMU the boot of tvOS then runs five minutes without a
  panic, 49 daemons spawned, `PineBoard` and `backboardd` starting and leaving (23:32).
- The recipe of that boot, in three scripts: `scripts/mktvosroot.sh` (the pruned copy of the
  system volume, outside the repository), `scripts/build-tvos-qemu.sh` (the kernel of the tree
  prelinked with HFS+, packed for 4 GiB of guest RAM) and `scripts/boot-tvos-qemu.sh` (the RAM
  of the guest backed by a file, the root at `0x90000000`).
- On the way, a fact corrected: the ceiling of 64 MiB on a payload is the loader's own
  (`PAYLOAD_MAX_SIZE`), not a limit of QEMU's `-initrd`.

- `BNCH`, the boot nonce hash, a value of our own in the ADT: 48 bytes, the SHA-384 of one
  sentence of ours, a property of the node `/chosen/manifest-properties` and not of `/chosen`
  (the first boot with it in `/chosen` panicked as before; the kext reads it in that node, a
  length of 48 in and out). ADR 0012, point 4. Under QEMU the prelinked `AppleImage4` passes
  the nonce (Q53 closed) and asks next for a node `/product`, then for a node `/options`: gate
  B1 continues one boot at a time (`docs/patches.md`, "Under QEMU, the gate resumed").
  `MANIFEST_PROPERTIES_OF_OURS` in `tools/adt/adt.py`; one test more in `tests/test_adt.py`.
- XNU 0043, mockfs claims only a device that holds a Mach-O (the part on mockfs of ios-sweet
  0026, MIT): `vfs_mountroot()` calls every file system of `vfsconf` in the order they
  registered, and mockfs, built into the image, took any device before a file system that came
  as a kext. With it, **Apple's closed HFS+ of the tvOS 16.6 kernelcache, prelinked by the kit as
  its only component, mounts a case-sensitive HFS+ volume of ours as the root under QEMU**:
  `hfs: mounted DTVROOT on device b(1, 0)`, then fork, exec, a pipe, threads and the shell from
  the files of that volume (2026-12-06, 21:50 and 21:53). That is Road A's root with no port of
  the open-source HFS+, and without the closure of APFS (AppleImage4, CoreTrust,
  AppleEffaceableStorage). `make -C tools/init root-hfs.img` (`tools/init/mkhfsroot.sh`).
  Measured on the way: the loader takes a payload up to 64 MiB only.
- An empty node `/product` in the ADT: `AppleImage4` looks it up by its path and stops with
  `ENODEV` without it ("failed to get ephemeral data mode property: 19"); with it, the boot
  under QEMU passes that demand and stops on the next, the node `/options` ("unexpected nvram
  read return: 19"). One test more.
- The branch was published on 2026-12-06: the fork `elkir0/darwintv`, the pull request
  `Vincas94/darwintv#13`, and a note to each project this one read.
- A study of the GPU of the Pi 5 through Mesa (`docs/research/2026-12-06-gpu-through-mesa.md`):
  what HakiOS, UniXNU and `metal2vulkan` built, with sizes and licences; what Mesa and Linux have
  for this GPU; the node of the GPU in the firmware tree; what nobody has.
- ADR 0012: the work resumes behind two exit gates, gate 1 Apple's userland drawn by the
  processor, gate 2 the GPU through Mesa. A local `BNCH` is accepted (Q53 decided); Q56 to Q58
  opened; the rows of the GPU and of the IOMMU in `docs/facts.md` and `docs/hardware/pi5.md`.
- XNU 0041, the entry of the IRQ gives each shared peripheral interrupt of the GIC to the handler
  installed for its ID (`pe_gicv2_configure()`, `pe_gicv2_install()`, `pe_gicv2_enable()`,
  `pexpert/pexpert/arm/gicv2.h`; `GICD_IGROUPR` is never written for an SPI), and 0042, the
  receive interrupt of the PL011 feeds the console's input (a buffer of 1024 bytes that the
  poll reads first; `uartirq=0` keeps the console polled). `Board.uart_spi` in `tools/adt/adt.py`
  gives `uart0` its `interrupt-parent` and `interrupts`. Under QEMU: `armed: INTID 33`, then
  `taken (INTID 33)` at the first line typed. On the Pi 5 at 18:46: `armed: INTID 152`, `taken
  (INTID 152)`; the line of the console is SPI 120 on that board, where the trees say 121.
  Two tests more in `tests/test_adt.py`.
- `scripts/apply-patches.sh` knows an applied series on a clone where the patches are committed,
  or where a later patch changed the lines of an earlier one: a patch is applied when the
  clone holds its commit or when it can be reversed, and a patch that is applied proves that
  every patch before it is. Six tests in `tests/test_apply_patches.py`.
- XNU 0039, the loader and the packer give the kernel the whole memory of the Pi 5 (Q37): the
  payload of `tools.payload pack --upper-bank` carries `/chosen/reserved-ranges`, empty, as a mark;
  the loader widens the kernel's window to the top of the highest bank of the firmware's tree and
  fills the property with the ranges that lie inside (up to eight, 16 KiB aligned, none within
  64 MiB of the image); the kernel keeps those pages out of its free lists. First boot on the
  Pi 5 at 12:50: `mem 0xfd000000`, `ram end 0x100000000`, `255606 free pages`, the 768 pages of
  the hole between the banks withheld. 21 tests more in `tests/test_loader_fdt.py` (104)
  and ten in `tests/test_upper_bank.py`; `QEMU_MEMORY` in `scripts/run-qemu.sh`.
- The console of the kernel on the HDMI of the Pi 5, without a patch of the kernel: the loader
  reads the framebuffer in the log of the bootloader (`/chosen/log`: a `GOLV` head, then records
  of 12 bytes of header, the time in microseconds, the flags and `0x00010000`, and the text;
  `fdt_fb_from_log`), refuses one the kernel could allocate, and fills `boot_args.Video`: a
  physical address with bit 0 set, as `initialize_screen` reads it, and no display. With
  `serial=3` the screen shows the log of the early boot (14:05); with `serial=2` the console of
  the kernel is on HDMI and the serial line keeps the input (14:07); at 16 bpp the loader follows
  the bootloader (14:10). 31 tests more in `tests/test_loader_fdt.py`, with the bytes of the dump.
- `dtv-page`, a program of the RAM disk: maps 2560 MiB and writes and reads each page of 16 KiB.
  On the Pi 5 at 13:44: 163,840 pages, 0 wrong, the upper bank under a program (Q37).
- XNU 0040: the slid window of a native prelink reaches the kexts a prelink keeps above
  `__PRELINK_INFO`; under QEMU a prelinked kext runs its module start (gate B1 of ADR 0011).
- The ADT carries three facts of `/chosen` that `AppleImage4` of tvOS 16.6 panics without, each
  with the value of the IPSW's own device tree (`crypto-hash-method`, `mix-n-match-prevention-status`,
  the node `manifest-properties`), each proven by a boot under QEMU. The fourth demand, the boot
  nonce hash, has no source in the IPSW: gate B1 stops there (Q53).
- XNU 0037 and 0038, the two exports the kit XnuPrelink looks for in a kernel (taken from
  UniXNU's kit, BSD-2-Clause-Patent): with them the kit emits, on the host, an image of our
  kernel prelinked with the 9 kexts of the APFS root set of tvOS 16.6's kernelcache, with no
  unresolved binding (gate B0 of ADR 0011). `tools.payload pack` takes a kernel whose kexts
  are not below its header and says where the header is; seven tests.
- The loader reads the firmware's tree alike everywhere (the cells of `/memory`, of the children
  of `/reserved-memory` and of the initrd are inherited from the parent nodes) and reports what a
  port of the secondary CPUs and of drivers needs: `fdt:     cells`, `/psci` (`smc` on the board),
  one line per core (`0x0` to `0x300`), the interrupt of the console (`uart intid: 153`) and the
  total of the banks (`0xff400000`). `mpidr:` and `secondaries entered:` join the banner; a core
  whose Aff0 or Aff1 is not 0 is kept out of the boot path. First boot on the Pi 5 10:58.
  `tests/test_loader_fdt.py`: 83 tests on the host, with ASan and UBSan.
- `hil-uart --send TEXT --at SEC` (and the same flags on `hil run`): the capture types TEXT on
  the Pi 5's console, since it is what holds the serial port. First real write 10:01, Pi 5 off;
  at 10:03 and 10:07 `echo`, `dtv-fork` and `dtv-echo` typed at the prompt of the board ran
  there: the wire of the serial input was already in place (Q38 closed). Twenty-nine tests
  offline.
- `hil-deploy --empty`: removes every entry of the TFTP root of the PiKVM (`rw`, `find -delete`,
  `ro`, and `ro` again from the `EXIT` trap if anything fails), and exits non-zero if anything
  survived: what leaves the bench neutral. First real run 09:45. Fifteen tests offline.
- XNU boots on a real Pi 5 (04:46 Atlantic time): through the loader over the network, the kernel
  prints its banner at boot +27 s, registers its platform expert, mounts a RAM disk as root and
  starts a first process, which exits with a reason that is not decoded (Q36).
  `HIL_JOURNAL.md` has the entry of the night (the EEPROM change, the network boot, nine boots
  without a line from the kernel, the first XNU boot) and `docs/facts.md` fourteen rows measured
  on the board: the timer at 54 MHz, `CTR_EL0`, the ID registers, the memory banks, the GIC, the
  load address `0x80000`, the PXE option, the boot timings.
- BCM2712 port, fourth step (`patches/0031`–`0034`): IOKit matching completes, the platform
  expert registers itself, MD5 and Apple's msdosfs are built into the kernel.
- `tools/init`: a userland of our own for the RAM disk (`launchd`, a shell, test programs, a
  runtime on raw syscalls) and `tools/init/rootfs.img`, a FAT volume. Under QEMU the kernel boots
  to the prompt `dtv#` at boot +0.55 s; console input is the boot argument `serial=3`.
- [The survey of the other ports of XNU](docs/research/2026-12-06-comparable-projects.md) and
  three notes (ios-sweet; xnu-on-pi on the Pi 5; HakiOS, UniXNU and the Pi 4 ports): what each
  solved, under which licence, and what DarwinTV takes.
- A card of its own for the bench (2026-12-06, 08:10): a 16 GB microSD card partitioned as
  `docs/updates.md` plans, with a FAT32 boot volume that holds the loader, a known-good
  payload and the device tree, and an empty HFS+ volume for the root. Its configuration and
  its readme are `configs/pi5/config-sdcard.txt` and `configs/pi5/SD_CARD_README.txt`;
  `configs/pi5/README.md` now describes the stock path of the firmware (loader at `0x80000`).
- `make refs` (`scripts/fetch-refs.sh`): clones the seven reference repositories into
  `third_party/refs/` (ignored), at the commits the notes were written from.
- ADR 0010: the patches of `ios-sweet` (MIT) are ported from `0035` instead of being derived
  again; a source without a licence is read and written again. It supersedes point 4 of ADR 0001.
- The IPSW of tvOS 16.6 is on the bench Mac, outside the repository, with its SHA-256 equal to the
  published one. `docs/ipsw.md` tells how to mount its system volume read-only on a Mac, what the
  volume holds, and what the records of `DeviceTree.j42dap.im4p` say of the identity of the
  board (`J42d`, `J42dAP`, `AppleTV5,3`).

### Fixed

- **Q39, the reservation above the range given to XNU:** the range had nothing to fix (the 55
  bytes sit in the hole above the first bank), and the reader of `/reserved-memory` did read its
  cells from defaults: it now inherits them from the parent nodes, with the tests that fail on
  the reader of before (42 of 83).
- **The shell on the real Pi 5** (2026-12-06, 09:43 Atlantic time): `launchd`, the four test
  programs of the RAM disk and the prompt `dtv# ` on the board's serial port, from a FAT RAM disk
  fetched over the network. Process 1 died of a SIGBUS (Q36): the kernel hands a static
  executable a stack pointer aligned to eight bytes, and it checks its alignment to sixteen,
  which QEMU does not. The entry point of `tools/init` (`dtv_start.S`, now shared by `init.c`)
  aligns it. `docs/facts.md` has the two source rows and the boot; `HIL_JOURNAL.md` the captures.

### Changed

- `hil_tools/hil.env.example`, the inventory of the bench and the journal no longer name the LAN,
  the plug, the MAC addresses or the serial numbers of the author's bench: documentation
  addresses and placeholders stand in.
- `STATUS.md`, `docs/ai-handoff.md`, `ROADMAP.md` and `HIL_JOURNAL.md` follow the resumption;
  `STATUS.md` counts the sessions spent on gate G1a.
- `STATUS.md` and `docs/ai-handoff.md` describe the bench after the night: the EEPROM tries the
  network first, the loader runs at `0x80000`, the NAS OS boots again when nothing is served.
- `docs/patches.md`: the fourth step is applied and the board series is planned from `0035`,
  starting with the `isb` the kernel still lacks after its FP/SIMD enable.
- `hil eeprom check` reads the installed bootloader release, and the dnsmasq template carries the
  PXE option the EEPROM bootloader needs to send its `REQUEST`.
- The research note on storage: the PERSTB mask of the Pi 5 is `0x4`, and a 0 in a direction bit
  of the AON GPIO block means output.

Branch `hil/pi5-bringup`, 2026-12-05:

### Added

- HIL bench harness (`hil_tools/`): four non-interactive tools run from the host (`hil-power`,
  `hil-uart`, `hil-screen`, `hil-deploy`), PiKVM provisioning (`hil setup`: static `eth0`, dnsmasq
  DHCP + TFTP bound to it), and the one-command loop `hil run`. Bench addresses and passwords
  live in a gitignored `hil.env`.
- `HIL_JOURNAL.md`: every run on the real Pi 5, dead ends, and the plan for the EEPROM change.
- The loader reads the firmware device tree (`/memory`, `/reserved-memory`, the reservation
  block, `/chosen`), reports the memory map and `CNTFRQ_EL0`, and takes the payload from
  `/chosen/linux,initrd-start` when the firmware loaded one.
- The loader hands off to XNU: segments copied to `phys_base + 16 KiB`, ADT patched
  (`dram-base`, `dram-size`, `timebase-frequency`, `random-seed`), `boot_args` built, jump at
  EL1 with `x0` = physical `boot_args`. Checked under QEMU with a test stub (`make testpayload`).
- Board `qemu-virt-dtb`: the `virt` machine booted the way the Pi firmware boots (raw image,
  device tree in `x0`). `tools/payload/macho.py` wraps a flat binary as a Mach-O.
- Cross-compilation on macOS through Android NDK wrappers (`hil_tools/cross/`).
- `docs/research/2026-12-05-xnu-8796-boot-contract.md` and
  `docs/research/2026-12-05-xnu-on-pi-reference.md`.
- Facts measured on the bench unit (4 GB, `c04171`, bootloader `086b83e3`, boot timings, what
  `SD_OC: 0` really means) in `docs/facts.md`.
- XNU build without the KDK: `scripts/build-xnu.sh` compiles `xnu-8796.141.3` plus
  `patches/0001`–`0013` with Xcode 27.2 alone into `RELEASE_ARM64_BCM2837` (9.6 MB, no undefined
  symbol, 92 s on an M4). `scripts/xnu/deps.sh` replaces what the KDK ships: an SDK overlay,
  `availability.pl`, `libfirehose_kernel.a` compiled from libdispatch, `libcc_kext.a` from Xcode.
  The kernel is not booted, and `BCM2837` is not the Pi 5's SoC.
- BCM2712 port, first step (`patches/0014`–`0018`): the `BCM2712` machine configuration of XNU
  (`-mcpu=cortex-a76`, 16 KiB pages), a PL011 console that takes its address from the device
  tree, and three fixes the published tree needs to reach its banner. Under QEMU `virt` the
  kernel prints `Darwin Kernel Version` and stops at `Unable to find driver for this platform`.
  Nothing has run on a Pi 5.
- BCM2712 port, second step (`patches/0019`–`0021`): a platform expert in the kernel, matched by
  the root `compatible` of the Pi 5 and of the QEMU `virt` tree; the kernel's random numbers
  without the crypto module; the timer's interrupt taken through a GICv2 driver of pexpert, as an
  IRQ. Under QEMU the kernel reaches `bsd_init` and stops at the pthread panic.
- `tools/adt/adt.py` takes a board: `--board pi5` (the default) or `--board virt`; the tests
  parse the tree and check what XNU reads before its first panic.
- The loader prints `CTR_EL0` (`ctr:`), the cache line sizes the kernel assumes for the board.
- The loader prints `ID_AA64MMFR1_EL1`, `ID_AA64ISAR0_EL1` and `ID_AA64PFR0_EL1` (`mmfr1:`,
  `isar0:`, `pfr0:`): PAN, the architected random number generator and the exception levels the
  core reports.
- BCM2712 port, third step (`patches/0022`–`0030`): the kernel half of libpthread linked into the
  kernel image (`scripts/xnu/deps.sh` builds it from Apple's published libpthread), mockfs built,
  a RAM disk as root, a static executable as the first process, and the fixes the boot needed on
  the way (no Fast Open without the crypto module, SHA-256 from the kernel's own corecrypto, PAN).
  Under QEMU `virt` the kernel mounts the RAM disk, runs `/sbin/launchd` and a static program
  prints as process 1.
- `tools.payload pack --ramdisk FILE`: the RAM disk as the last segment of the payload, named in
  the ADT as the root device; `--board virt|pi5` chooses the addresses and the timebase.
- `tools/init/dtv-init`: a static arm64 program (`make -C tools/init`) that opens the console and
  ticks; the first userland process of the port.
- `docs/research/2026-12-06-pi5-storage-pcie-rp1.md`: the microSD slot, the PCIe root complexes
  and RP1 read from the firmware's device tree and from the Linux sources at the commit that
  built it (`raspberrypi/linux` `c9052a63`). The slot is the SoC's own SDHCI controller on SPI
  273 (`sdhci-brcmstb.c`), so the microSD driver does not wait for PCIe; RP1 is `1de4:0001` on
  `pcie2`, its interrupts MSI-X through `mip0` on SPIs 128 to 191. Rows added to `docs/facts.md`
  and `docs/hardware/pi5.md`; Q16 and Q23 are partly answered.
- A read-only probe of the test payload (`bootloader/test/probe.c`, `make testpayload
  VARIANT=probe`): it prints, one register a line, the state in which the firmware leaves the
  GIC-400, the core's system registers and, on the Pi 5, the always-on GPIO block, the SDHCI
  controller with its `cfg` block, the PCIe root complex `pcie2` and its two reset controllers,
  and writes nothing. The stub built without `VARIANT` is unchanged byte for byte. The GIC lines
  are checked under QEMU `virt`; the Pi 5 blocks have not run on a board.
- The loader enables floating point and SIMD at EL1 just before the jump to the kernel, and the
  test stub prints what it left (`cpacr:`). XNU's `start.s` enables them with one write to
  `CPACR_EL1` and no context synchronization event after it; QEMU applies the write at once, and
  on the bench Pi 5 the kernel took an SIMD trap from kernel mode in its first instructions and
  printed nothing (9 boots, `HIL_JOURNAL.md`). Under QEMU the stub reads `0x300000`.
- The loader can be built for `0x80000`, the address the Pi 5 firmware gives an arm64 kernel
  when nothing says otherwise: `make BOARD=pi5 LOAD_ADDR=0x00080000 BUILD_NAME=pi5-0x80000`.

### Changed

- `xnu-on-pi` is 23 commits on top of `xnu-12377.121.6`; the "33 ahead, merge base
  `xnu-8796.101.5`" of the compare view counts 10 release snapshots. `docs/facts.md`,
  `docs/patches.md`, `docs/building-xnu.md`, `docs/tvos.md` and a dated note under ADR 0009.
- `make qemu` passes a `qemu-*` `BOARD` to the runner; before, every board ran `raspi4b`.
- The network-boot configs set `arm_64bit=1` and say the file is served at the TFTP root.
- `make testpayload BOARD=pi5` builds the handoff stub for the Pi 5.
- `check-yaml` checks syntax only: it could not build mkdocs-material's `!!python/name:` tag.
- `trailing-whitespace` and `end-of-file-fixer` skip `patches/`: they rewrote the 13 patch files
  in place (blank context lines of a unified diff are one space long).
- The board patch series is planned from `patches/0031`. `docs/patches.md` lists the build series
  (0001–0013) and the three steps of the board series (0014–0030), and puts IOKit matching
  before the interrupt controller, because no driver matches while it never completes.
- `scripts/build-xnu.sh`: a make variable that names one of its settings (`MACHINE_CONFIGS=BCM2712`
  for instance) can be given as an argument; the board define of the library the script compiles
  itself follows the first machine configuration.

### Fixed

- The row "Firmware base DTB" of `docs/facts.md` said the pinned device tree has no `/chosen` and
  no `/reserved-memory`. The file of `d38af811` has both: `/chosen` with `bootargs` and
  `stdout-path`, `/reserved-memory` with the 512 KiB reserved for TF-A and a 64 MiB CMA pool. It
  has no `/memreserve/` entry.
- The loader gave XNU a `virtBase` one page above the page below the kernel image, and the
  packer took a fixed `virt_base` (`0xfffffff006000000`) instead of the kernel's own header
  address. XNU maps its image as `VA = virtBase + (PA - physBase)`, so a real kernel would have
  run 16 KiB off. The test stub now checks that rule: with the old loader it reports
  `xnu layout: WRONG by 0x4000`.
- The kernel is loaded at `0x03000000`, no longer `0x02000000`. XNU maps its image with whole
  32 MiB blocks whose index comes from the virtual address, and its link base
  (`0xfffffff007000000`) is 16 MiB into a block: the physical base has to be too. The loader
  refuses a base that does not line up.
- `make fetch-dtb`: the blob pin was stale. It now fetches from a pinned `raspberrypi/firmware`
  commit and no longer depends on GNU `stat`.
- The loader handed XNU the device tree as a physical address. XNU keeps `boot_args.deviceTreeP`
  as it is given and still reads the tree after the identity map is gone, so the kernel was
  silent. The tree is handed over at its kernel address, `virtBase + (ADT − physBase)`. Found
  with the first real kernel under QEMU; `docs/facts.md` and `docs/boot-flow.md` said the
  opposite and are corrected.

Earlier entries:

### Added

- Initial repository scaffold: docs, ADRs, CI, devcontainer, AI-agent instructions.
- Architecture, hardware and tvOS research notes.
- Apple Device Tree writer and IPSW listing tools.
- M1 bare-metal AArch64 loader: EL3/EL2→EL1, PL011 console, Pi 5 and QEMU targets.
- Update workflow: FAT32 boot files, separate `payload.bin`, incremental root updates, A/B slots.
- Large-image strategy: block-backed root, RAM-disk bring-up path, U-Boot/EDK2 first stage.
- Testing strategy: test pyramid, QEMU-first, fast hardware smoke, UART as fallback.
- Ethernet-first network boot loop, TFTP tree helper, and Pi 5 vs phone comparison.
- Status, canonical facts, open questions, AI handoff, XNU build, IPSW, patch, glossary,
  test-rig, safety and CI docs.
- `qemu-virt` loader target; anchored `.gitignore` so `tools/ipsw` and `tools/rootfs` are tracked.
- Payload format, packer/inspector (`tools/payload`), 6 tests, and loader-side CRC/bounds validation.
- TFTP first-boot EEPROM config, no-payload M1 config, and the detected host/network values.
- QEMU smoke CI for `virt` with a synthetic payload; `raspi4b` local target; dependency/action bumps.
- Host TFTP server (`tftp-hpa`/`tftpd.socket`), publish helper, and UFW rule.

## [0.0.1] - 2026-11-08

### Added

- Project created as a fresh repository rather than a fork of an existing port.
