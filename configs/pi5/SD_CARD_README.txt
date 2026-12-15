DarwinTV — SD card of the HIL bench (Raspberry Pi 5)
Prepared on 2026-12-06 from the darwintv repository, branch hil/pi5-bringup.
payload.bin replaced on 2026-12-07 for gate G1b; the root of tvOS written to TVOS
the same day for gate G1c.  On 2026-12-07 in the evening: the loader and the
kernel through 0062, the root read from the card; a program of DarwinTV in place
of /sbin/mount on TVOS; the modes of Apple's system volume given back to TVOS
(HIL_JOURNAL.md).

Layout (MBR)
  p1  FAT32  BOOT   this volume: what the firmware boots
  p2  HFS+   TVOS   a root of tvOS 16.6, complete (case-sensitive, journaled): 7.2 GiB
                    of files, 203,907 entries.  The root of gate G1c: the kernel
                    reads it from the card by its driver (patches 0049 and 0050).
                    Since 2026-12-07, 19:25:
                    - sbin/mount is a program of DarwinTV that answers 0 to
                      `mount -P` and gives every other call to Apple's mount,
                      renamed sbin/mount.real (scripts/tvosroot-mount-shim.sh;
                      `--remove` puts Apple's file back).  Apple's fsck stays.
                    - the permission modes of 5,999 entries are those of the system
                      volume of the IPSW again: the copies had lost the write bits
                      of the group and of the others, and the sticky and set-user-ID
                      bits (/private/var/tmp 1777, /private/var/run 0775).
                    Since 2026-12-07, in the night:
                    - System/Library/xpc/launchd.plist, the job cache of launchd,
                      has the key _PanicOnCrash of its 7 jobs renamed
                      _PanicOnCrasX, as the job plists already had
                      (tools/tvosroot/nopanic.py): launchd reads that cache when
                      booted with launchd_unsecure_cache=1.

BOOT
  kernel8.img              the DarwinTV loader, built for 0x80000 (the stock path),
                           from the tree of 2026-12-07: it hands the framebuffer of
                           the firmware over (sha256 199294842b27...)
  payload.bin              what the firmware loads as its ramdisk, at 0x06000000:
                           37 MB, the kernel alone.  The BCM2712 kernel through
                           patch 0062, with the services of the display, prelinked
                           with Apple's HFS+ and AppleFSCompressionTypeZlib kexts.
                           No root behind it: the command line is
                           `debug=0xc serial=3 cpus=1 keepsyms=1 -noprogress
                           rd=disk0s2 allow_static_exec dtvfb_pattern=1 dtvcrash=1`
                           (sha256 1361bae93098...)
  bcm2712-rpi-5-b.dtb      the firmware device tree (raspberrypi/firmware, d38af811)
  config.txt               the firmware configuration (configs/pi5/config-sdcard.txt)
  cmdline.txt              for a Linux kernel only; unused here

  payloads/                the earlier payloads, kept
    payload-g1b-root616.bin  what payload.bin was for gate G1b: the kernel of
                            G1b (37 MB) and behind it an image of a root of tvOS
                            (616 MiB), the RAM root (rd=md0):
                            scripts/mktvosroot-g1b.sh
    kernel8-g1b-0x80000.img  the loader of gate G1b, before the framebuffer
    payload.step4b.bin     XNU to process 1
    payload.step4.bin      XNU with a FAT RAM disk: shell, launchd, test programs
    stub-payload.bin       the handoff stub (checks the loader's work)
    probe-payload.bin      the stub plus a read-only probe of the firmware's state

  vc-firmware/             the VideoCore firmware of the same commit (start4.elf
                           and fixup4.dat), NOT at the root: copied there, it is
                           loaded and the boot changes. Not tested by us.

What boots
  The EEPROM tries the network first (BOOT_ORDER=0xf12). With the DHCP + TFTP
  service of the PiKVM installed, the TFTP root wins: any payload of 37 MB comes
  over the network that way (the restore environment, a kernel with the layer
  that keeps writes in RAM), this card giving the root.  The service uninstalled,
  the network attempt fails and this card boots, roughly 45 s after power on.
  TFTP could not carry a payload with a root behind it: the firmware ends a read
  30 s after its request, about 100 MB (2026-12-07).

Expected on the UART with this card, the service uninstalled (115200 8N1)
  Loading 'payload.bin' to 0x6000000 offset 0x0 ... Read payload.bin bytes 37137152
  DarwinTV loader ... Darwin Kernel Version 22.6.0 ...
  dtv_disk: disk0: master boot record: signature 0x55aa at byte 510
  hfs: mounted TVOS on device b(1, 512)
  com.apple.xpc.launchd|... <Notice>: hello             (boot +53 s on 2026-12-07)
  (fsck) Doing boot task ... (mount-phase-1) Doing boot task
  dtv shim: mount -P answers 0; 2 arguments: -P 1
  then the boot tasks up to where the rehearsal under QEMU stopped on 2026-12-07
  (logs/qemu_20261207-s4q-a3b-disk-shimids.log); the board has not run this
  payload yet.

  The kernel through 0064 over TFTP, with `dtv_cow=1 dtv_root_rw=1
  launchd_unsecure_cache=1 rd=disk0s2` (the root writable in memory: nothing is
  written to this card): under QEMU on 2026-12-07, every boot task passes, the
  early boot completes and backboardd presents a black frame while the data
  migration of tvOS runs (logs/qemu_20261207-s4c-i-cache-renamed.log).

  With the payload of gate G1b (payloads/payload-g1b-root616.bin), measured twice
  on 2026-12-07: hello at boot +96.5 s; notifyd, configd, logd, remoted,
  mediaserverd and distnoted.xpc.daemon running at +106.8 s; notifyd,
  distnoted.xpc.daemon and timed still up after 330 s.  The payload of 651 MiB
  was read in 29.5 s.  HIL_JOURNAL.md, the entry of 07:59.

This card replaces the NAS card in the Pi 5. Never run rpi-eeprom-update on
that board: the installed package is newer than the bootloader.
