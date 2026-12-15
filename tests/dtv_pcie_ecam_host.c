/*
 * Host harness for iokit/Kernel/arm/dtv_pcie_ecam.c: a fake PCIe bus 0 behind ECAM.
 *
 * Each function has a 256-byte configuration header with the semantics the helper depends on
 * (PCI Local Bus Specification 3.0): BARs whose address bits below their size read back 0 and
 * whose type bits are read-only, the upper half of a 64-bit BAR in the next register, a command
 * register beside a status register whose error bits are RW1C, an interrupt pin that is
 * read-only, and all ones from an absent function.  A single-function device may answer on
 * every function number, as hardware that does not decode them does; the helper must not ask.
 *
 * The first bus is QEMU 11.1's `-M virt` with `-device qemu-xhci` (the bench, 2026-12-13): the
 * host bridge 1b36:0008 at 00.0, virtio-net 1af4:1000 at 00.1, the xHCI 1b36:000d at 00.2 with
 * a 64-bit BAR0 of 16 KiB and INTA.
 *
 * One line per check, and last "N checks, F failed".
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dtv_pcie_ecam.h"

static int g_checks;
static int g_failed;

__attribute__((format(printf, 2, 3))) static void check(bool cond, const char *fmt, ...)
{
	va_list ap;

	g_checks++;
	if (!cond) {
		g_failed++;
	}
	printf("%s: ", cond ? "PASS" : "FAIL");
	va_start(ap, fmt);
	vprintf(fmt, ap);
	va_end(ap);
	printf("\n");
}

/* ---- The fake bus ---------------------------------------------------------------------- */

#define CMD_RW_MASK 0x0547u /* I/O, memory, master, parity, SERR, INTx Disable */
#define STATUS_RW1C 0xf900u /* the error bits of the status register */

struct fake_fn {
	bool present;
	uint32_t cfg[64];
	uint32_t bar_mask[6];
	uint32_t bar_flags[6];
	bool bar_hi[6];
};

struct fake_bus {
	struct fake_fn fn[32][8];
	bool alias[32]; /* a single-function device answering on every function number */
	uint32_t reads;
	uint32_t writes;
	uint32_t unaligned;
	uint32_t other_bus;
	uint32_t aliased;	 /* accesses to functions 1..7 of a single-function device */
	uint32_t sized_decoding; /* all ones written to a memory BAR with memory decode on */
	uint32_t moved_decoding; /* a memory BAR changed with memory decode on */
};

static struct fake_fn *fn_init(struct fake_bus *b, uint32_t dev, uint32_t fn, uint16_t vendor,
			       uint16_t device, uint32_t class_code, uint8_t header, uint8_t pin)
{
	struct fake_fn *f = &b->fn[dev][fn];

	memset(f, 0, sizeof(*f));
	f->present = true;
	f->cfg[0] = vendor | ((uint32_t)device << 16);
	f->cfg[2] = (class_code << 8) | 0x01;
	f->cfg[3] = (uint32_t)header << 16;
	f->cfg[15] = (uint32_t)pin << 8;
	return f;
}

static void bar_mem32(struct fake_fn *f, uint32_t i, uint32_t size, bool prefetch)
{
	f->bar_mask[i] = ~(size - 1u) & 0xfffffff0u;
	f->bar_flags[i] = prefetch ? 0x8u : 0x0u;
	f->cfg[4 + i] = f->bar_flags[i];
}

static void bar_mem64(struct fake_fn *f, uint32_t i, uint64_t size, bool prefetch)
{
	uint64_t mask = ~(size - 1u);

	f->bar_mask[i] = (uint32_t)mask & 0xfffffff0u;
	f->bar_flags[i] = 0x4u | (prefetch ? 0x8u : 0x0u);
	f->cfg[4 + i] = f->bar_flags[i];
	f->bar_mask[i + 1] = (uint32_t)(mask >> 32);
	f->bar_hi[i + 1] = true;
	f->cfg[4 + i + 1] = 0;
}

static void bar_io(struct fake_fn *f, uint32_t i, uint32_t size)
{
	f->bar_mask[i] = ~(size - 1u) & 0xfffffffcu;
	f->bar_flags[i] = 0x1u;
	f->cfg[4 + i] = f->bar_flags[i];
}

/* The function an access reaches, or NULL for all ones. */
static struct fake_fn *reach(struct fake_bus *b, uint32_t off, uint32_t *reg)
{
	uint32_t bus = off >> 20;
	uint32_t dev = (off >> 15) & 31u;
	uint32_t fn = (off >> 12) & 7u;
	struct fake_fn *f0 = &b->fn[dev][0];

	*reg = off & 0xfffu;
	if ((off & 3u) != 0) {
		b->unaligned++;
	}
	if (bus != 0) {
		b->other_bus++;
		return NULL;
	}
	if (fn != 0 && f0->present && (f0->cfg[3] & (0x80u << 16)) == 0) {
		b->aliased++;
		return b->alias[dev] ? f0 : NULL;
	}
	return b->fn[dev][fn].present ? &b->fn[dev][fn] : NULL;
}

static uint32_t f_rd32(void *c, uint32_t off)
{
	struct fake_bus *b = c;
	uint32_t reg;
	struct fake_fn *f = reach(b, off, &reg);

	b->reads++;
	if (f == NULL) {
		return 0xffffffffu;
	}
	return reg < 256 ? f->cfg[reg / 4] : 0;
}

static void f_wr32(void *c, uint32_t off, uint32_t val)
{
	struct fake_bus *b = c;
	uint32_t reg;
	struct fake_fn *f = reach(b, off, &reg);
	uint32_t command;

	b->writes++;
	if (f == NULL || reg >= 256) {
		return;
	}
	command = f->cfg[1] & 0xffffu;
	if (reg == DTV_PCIE_COMMAND) {
		uint32_t status = (f->cfg[1] >> 16) & ~((val >> 16) & STATUS_RW1C);

		f->cfg[1] = (status << 16) | (val & CMD_RW_MASK);
	} else if (reg >= DTV_PCIE_BAR0 && reg < DTV_PCIE_BAR0 + 24) {
		uint32_t i = (reg - DTV_PCIE_BAR0) / 4;
		uint32_t old = f->cfg[reg / 4];
		bool memory = f->bar_hi[i] || (f->bar_flags[i] & 1u) == 0;

		if (f->bar_hi[i]) {
			f->cfg[reg / 4] = val & f->bar_mask[i];
		} else {
			f->cfg[reg / 4] = (val & f->bar_mask[i]) | f->bar_flags[i];
		}
		if (memory && f->bar_mask[i] != 0 && (command & DTV_PCIE_CMD_MEMORY) != 0) {
			if (val == 0xffffffffu) {
				b->sized_decoding++;
			} else if (f->cfg[reg / 4] != old) {
				b->moved_decoding++;
			}
		}
	} else if (reg == DTV_PCIE_INTERRUPT) {
		f->cfg[15] = (f->cfg[15] & ~0xffu) | (val & 0xffu); /* the pin is read-only */
	}
}

static const struct dtv_pcie_ops g_ops = {.rd32 = f_rd32, .wr32 = f_wr32};

/* QEMU 11.1's bus 0 with -device qemu-xhci: 00.0, 00.1, 00.2. */
static void qemu_bus(struct fake_bus *b)
{
	struct fake_fn *f;

	memset(b, 0, sizeof(*b));
	fn_init(b, 0, 0, 0x1b36, 0x0008, 0x060000, 0x00, 0);
	f = fn_init(b, 1, 0, 0x1af4, 0x1000, 0x020000, 0x00, 1);
	bar_io(f, 0, 0x20);
	bar_mem32(f, 1, 0x1000, false);
	bar_mem64(f, 4, 0x4000, true);
	b->alias[1] = true;
	f = fn_init(b, 2, 0, 0x1b36, 0x000d, DTV_PCIE_CLASS_XHCI, 0x00, 1);
	bar_mem64(f, 0, 0x4000, false);
	f->cfg[1] = (0x2010u << 16) | DTV_PCIE_CMD_INTX_DISABLE; /* master abort seen, cap list */
}

static uint32_t cfg(struct fake_bus *b, uint32_t dev, uint32_t fn, uint32_t reg)
{
	return b->fn[dev][fn].cfg[reg / 4];
}

/* ---- Tests ----------------------------------------------------------------------------- */

static void test_qemu_bus(void)
{
	static struct fake_bus b;
	struct dtv_pcie_func fn, other;
	struct dtv_pcie_bar bar;
	uint64_t addr = 0;
	int rc;

	qemu_bus(&b);
	rc = dtv_pcie_find_class(&g_ops, &b, DTV_PCIE_CLASS_XHCI, &fn);
	check(rc == DTV_PCIE_OK && fn.bus == 0 && fn.dev == 2 && fn.fn == 0,
	      "qemu: the xHCI is found at 00.2 (%d, %u.%u)", rc, fn.dev, fn.fn);
	check(fn.vendor == 0x1b36 && fn.device == 0x000d && fn.class_code == 0x0c0330 &&
		  fn.int_pin == 1 && fn.header_type == 0,
	      "qemu: 1b36:000d, class 0x0C0330, INTA, header type 0");
	check(b.aliased == 0, "qemu: functions 1..7 of single-function devices never read");
	check(dtv_pcie_find_class(&g_ops, &b, 0x060000, &other) == DTV_PCIE_OK && other.dev == 0,
	      "qemu: the host bridge (class 0x060000) at 00.0");
	check(dtv_pcie_find_class(&g_ops, &b, 0x020000, &other) == DTV_PCIE_OK && other.dev == 1 &&
		  other.vendor == 0x1af4,
	      "qemu: virtio-net (class 0x020000) at 00.1");
	check(dtv_pcie_find_class(&g_ops, &b, 0x0c0320, &other) == DTV_PCIE_ENODEV,
	      "qemu: no EHCI: ENODEV");

	rc = dtv_pcie_bar0_size(&g_ops, &b, &fn, &bar);
	check(rc == DTV_PCIE_OK && bar.size == 0x4000 && bar.is64 && !bar.prefetchable,
	      "qemu: BAR0 is 64-bit, non-prefetchable, 0x4000 bytes (%d, 0x%llx)", rc,
	      (unsigned long long)bar.size);
	check(cfg(&b, 2, 0, DTV_PCIE_BAR0) == 0x4 && cfg(&b, 2, 0, DTV_PCIE_BAR1) == 0,
	      "qemu: both halves of BAR0 restored after sizing");
	check((cfg(&b, 2, 0, DTV_PCIE_COMMAND) & 0xffffu) == DTV_PCIE_CMD_INTX_DISABLE &&
		  b.sized_decoding == 0,
	      "qemu: memory decode off while sizing, the command register restored");

	/* A BAR left decoding by whatever ran before: the helper turns decode off to size it. */
	b.fn[2][0].cfg[1] |= DTV_PCIE_CMD_MEMORY;
	rc = dtv_pcie_bar0_size(&g_ops, &b, &fn, &bar);
	check(rc == DTV_PCIE_OK && b.sized_decoding == 0 &&
		  (cfg(&b, 2, 0, DTV_PCIE_COMMAND) & DTV_PCIE_CMD_MEMORY) != 0,
	      "qemu: a decoding BAR is sized with decode off, then decode is on again");
	b.fn[2][0].cfg[1] &= ~DTV_PCIE_CMD_MEMORY;

	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10000000, 0x2eff0000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x10000000 &&
		  cfg(&b, 2, 0, DTV_PCIE_BAR0) == 0x10000004 && cfg(&b, 2, 0, DTV_PCIE_BAR1) == 0,
	      "qemu: assigned at 0x10000000, the start of the 32-bit window (BAR0 0x%08x)",
	      cfg(&b, 2, 0, DTV_PCIE_BAR0));
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10001000, 0x2eff0000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x10004000 && cfg(&b, 2, 0, DTV_PCIE_BAR0) == 0x10004004,
	      "qemu: an unaligned window start gives the next 16 KiB boundary, 0x10004000");
	addr = 0x1234;
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10000000, 0x2000, &addr);
	check(rc == DTV_PCIE_ENOSPC && addr == 0x1234 && cfg(&b, 2, 0, DTV_PCIE_BAR0) == 0x10004004,
	      "qemu: a window of 8 KiB is refused, the BAR untouched");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10003000, 0x4000, &addr);
	check(rc == DTV_PCIE_ENOSPC,
	      "qemu: refused when alignment pushes it past the window's end");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0xfffffffffffff000ull, 0x1000, &addr);
	check(rc == DTV_PCIE_ENOSPC, "qemu: refused when the alignment wraps past 2^64");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x8000000000ull, 0x40000000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x8000000000ull && cfg(&b, 2, 0, DTV_PCIE_BAR0) == 0x4 &&
		  cfg(&b, 2, 0, DTV_PCIE_BAR1) == 0x80,
	      "qemu: above 4 GiB both halves are written (BAR1 0x%x)",
	      cfg(&b, 2, 0, DTV_PCIE_BAR1));
	check(b.moved_decoding == 0, "qemu: the BAR never moved while memory decode was on");
	/* Moved again with memory decode left on: off while the BAR changes, on again after. */
	b.fn[2][0].cfg[1] |= DTV_PCIE_CMD_MEMORY;
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10000000, 0x2eff0000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x10000000 && b.moved_decoding == 0 &&
		  (cfg(&b, 2, 0, DTV_PCIE_COMMAND) & DTV_PCIE_CMD_MEMORY) != 0,
	      "qemu: a decoding BAR is moved with decode off, then decode is on again");
	b.fn[2][0].cfg[1] &= ~DTV_PCIE_CMD_MEMORY;

	dtv_pcie_enable(&g_ops, &b, &fn);
	check((cfg(&b, 2, 0, DTV_PCIE_COMMAND) & 0xffffu) ==
		  (DTV_PCIE_CMD_MEMORY | DTV_PCIE_CMD_MASTER),
	      "qemu: enable sets memory space and bus master, clears INTx Disable (0x%04x)",
	      cfg(&b, 2, 0, DTV_PCIE_COMMAND) & 0xffffu);
	check((cfg(&b, 2, 0, DTV_PCIE_COMMAND) >> 16) == 0x2010,
	      "qemu: the status register's RW1C bits are left alone");

	rc = dtv_pcie_find_class(&g_ops, &b, 0x020000, &other);
	rc = rc == DTV_PCIE_OK ? dtv_pcie_bar0_size(&g_ops, &b, &other, &bar) : rc;
	check(rc == DTV_PCIE_EINVAL && cfg(&b, 1, 0, DTV_PCIE_BAR0) == 0x1 &&
		  (cfg(&b, 1, 0, DTV_PCIE_COMMAND) & 0xffffu) == 0,
	      "qemu: virtio-net's BAR0 is I/O: EINVAL, nothing changed");
	rc = dtv_pcie_find_class(&g_ops, &b, 0x060000, &other);
	rc = rc == DTV_PCIE_OK ? dtv_pcie_bar0_size(&g_ops, &b, &other, &bar) : rc;
	check(rc == DTV_PCIE_EINVAL, "qemu: the host bridge decodes no BAR0: EINVAL");

	check(dtv_pcie_intx_index(2, 1) == 2, "swizzle: 00.2 INTA reaches line 2 (GIC SPI 5)");
	check(dtv_pcie_intx_index(2, 2) == 3 && dtv_pcie_intx_index(2, 3) == 0 &&
		  dtv_pcie_intx_index(2, 4) == 1,
	      "swizzle: 00.2 INTB, INTC, INTD reach lines 3, 0, 1");
	check(dtv_pcie_intx_index(0, 1) == 0 && dtv_pcie_intx_index(1, 4) == 0 &&
		  dtv_pcie_intx_index(3, 2) == 0 && dtv_pcie_intx_index(31, 4) == 2,
	      "swizzle: (0, A) 0, (1, D) 0, (3, B) 0, (31, D) 2");
	check(dtv_pcie_intx_index(2, 0) == DTV_PCIE_EINVAL &&
		  dtv_pcie_intx_index(2, 5) == DTV_PCIE_EINVAL,
	      "swizzle: pin 0 (no interrupt) and pin 5 are EINVAL");
	check(b.unaligned == 0 && b.other_bus == 0 && b.aliased == 0,
	      "qemu: every access 32-bit aligned, on bus 0, never to an aliased function");
}

static void test_multifunction_bus(void)
{
	static struct fake_bus b;
	struct dtv_pcie_func fn;
	struct dtv_pcie_bar bar;
	struct fake_fn *f;
	uint64_t addr = 0;
	int rc;

	memset(&b, 0, sizeof(b));
	fn_init(&b, 0, 0, 0x1b36, 0x0008, 0x060000, 0x00, 0);
	/* 00.2: a single-function OHCI that would answer as itself on every function number. */
	f = fn_init(&b, 2, 0, 0x106b, 0x003f, 0x0c0310, 0x00, 1);
	bar_mem32(f, 0, 0x1000, false);
	b.alias[2] = true;
	/* 00.3: multi-function, EHCI on function 0, the xHCI on function 1, OHCI on 5. */
	f = fn_init(&b, 3, 0, 0x8086, 0x293a, 0x0c0320, 0x80, 1);
	bar_mem32(f, 0, 0x1000, false);
	f = fn_init(&b, 3, 1, 0x8086, 0x1e31, DTV_PCIE_CLASS_XHCI, 0x00, 2);
	bar_mem64(f, 0, 0x10000, false);
	fn_init(&b, 3, 5, 0x8086, 0x2934, 0x0c0310, 0x00, 3);
	/* 00.4: a 64-bit prefetchable BAR0 of 16 MiB; 00.5: a 64-bit BAR0 of 8 GiB. */
	f = fn_init(&b, 4, 0, 0x1234, 0x1111, 0x030000, 0x00, 0);
	bar_mem64(f, 0, 0x1000000, true);
	f = fn_init(&b, 5, 0, 0x1234, 0x2222, 0x120000, 0x00, 0);
	bar_mem64(f, 0, 0x200000000ull, false);

	rc = dtv_pcie_find_class(&g_ops, &b, DTV_PCIE_CLASS_XHCI, &fn);
	check(rc == DTV_PCIE_OK && fn.dev == 3 && fn.fn == 1 && fn.vendor == 0x8086 &&
		  fn.device == 0x1e31 && fn.int_pin == 2,
	      "multi: the xHCI is function 1 of the multi-function 00.3 (%u.%u, pin %u)", fn.dev,
	      fn.fn, fn.int_pin);
	check(b.aliased == 0, "multi: the single-function 00.2 is not asked for functions 1..7");
	check(dtv_pcie_intx_index(fn.dev, fn.int_pin) == 0, "multi: 00.3 INTB reaches line 0");
	rc = dtv_pcie_bar0_size(&g_ops, &b, &fn, &bar);
	check(rc == DTV_PCIE_OK && bar.size == 0x10000 && bar.is64,
	      "multi: its 64-bit BAR0 is 64 KiB");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10008000, 0x100000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x10010000 && cfg(&b, 3, 1, DTV_PCIE_BAR0) == 0x10010004,
	      "multi: assigned at the next 64 KiB boundary of the window, 0x10010000");

	rc = dtv_pcie_find_class(&g_ops, &b, 0x0c0310, &fn);
	check(rc == DTV_PCIE_OK && fn.dev == 2 && fn.fn == 0, "multi: the first OHCI is 00.2");
	rc = dtv_pcie_find_class(&g_ops, &b, 0x0c0320, &fn);
	check(rc == DTV_PCIE_OK && fn.dev == 3 && fn.fn == 0, "multi: the EHCI is 00.3.0");
	rc = dtv_pcie_bar0_size(&g_ops, &b, &fn, &bar);
	check(rc == DTV_PCIE_OK && bar.size == 0x1000 && !bar.is64 && !bar.prefetchable,
	      "multi: a 32-bit BAR0 of 4 KiB");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10000000, 0x2eff0000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x10000000 &&
		  cfg(&b, 3, 0, DTV_PCIE_BAR0) == 0x10000000 && cfg(&b, 3, 0, DTV_PCIE_BAR1) == 0,
	      "multi: the 32-bit BAR assigned, BAR1 left alone");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x8000000000ull, 0x40000000, &addr);
	check(rc == DTV_PCIE_ENOSPC, "multi: a 32-bit BAR is refused a window above 4 GiB");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0xfffff000u, 0x2000, &addr);
	check(rc == DTV_PCIE_OK && addr == 0xfffff000u, "multi: a 32-bit BAR may end at 4 GiB");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0xfffff800u, 0x2000, &addr);
	check(rc == DTV_PCIE_ENOSPC, "multi: but not start at 4 GiB");

	rc = dtv_pcie_find_class(&g_ops, &b, 0x030000, &fn);
	rc = rc == DTV_PCIE_OK ? dtv_pcie_bar0_size(&g_ops, &b, &fn, &bar) : rc;
	check(rc == DTV_PCIE_OK && bar.size == 0x1000000 && bar.is64 && bar.prefetchable,
	      "multi: a prefetchable 64-bit BAR0 of 16 MiB");
	rc = dtv_pcie_find_class(&g_ops, &b, 0x120000, &fn);
	rc = rc == DTV_PCIE_OK ? dtv_pcie_bar0_size(&g_ops, &b, &fn, &bar) : rc;
	check(rc == DTV_PCIE_OK && bar.size == 0x200000000ull && bar.is64,
	      "multi: a 64-bit BAR0 of 8 GiB, sized by its upper half");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x10000000, 0x2eff0000, &addr);
	check(rc == DTV_PCIE_ENOSPC, "multi: 8 GiB do not fit in the 32-bit window");
	rc = dtv_pcie_bar0_assign(&g_ops, &b, &fn, &bar, 0x8000000000ull, 0x1000000000ull, &addr);
	check(rc == DTV_PCIE_OK && addr == 0x8000000000ull &&
		  cfg(&b, 5, 0, DTV_PCIE_BAR1) == 0x80 && cfg(&b, 5, 0, DTV_PCIE_BAR0) == 0x4,
	      "multi: 8 GiB assigned in a 64 GiB window at 0x80_0000_0000");
	check(dtv_pcie_find_class(&g_ops, &b, 0x0c0330 | 0x1000000, &fn) == DTV_PCIE_OK &&
		  fn.dev == 3 && fn.fn == 1,
	      "multi: a class code is read as 24 bits");
	check(
	    b.unaligned == 0 && b.other_bus == 0 && b.aliased == 0 && b.sized_decoding == 0 &&
		b.moved_decoding == 0,
	    "multi: every access aligned, on bus 0, no aliased function, no BAR touched decoding");
}

static void test_empty_bus(void)
{
	static struct fake_bus b;
	struct dtv_pcie_func fn;

	memset(&b, 0, sizeof(b));
	check(dtv_pcie_find_class(&g_ops, &b, DTV_PCIE_CLASS_XHCI, &fn) == DTV_PCIE_ENODEV &&
		  b.reads == 32,
	      "empty: ENODEV after one read per device (%u reads)", b.reads);
	check(dtv_pcie_find_class(NULL, &b, DTV_PCIE_CLASS_XHCI, &fn) == DTV_PCIE_ENODEV,
	      "empty: no ops: ENODEV");
}

int main(void)
{
	test_qemu_bus();
	test_multifunction_bus();
	test_empty_bus();
	printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed == 0 ? 0 : 1;
}
