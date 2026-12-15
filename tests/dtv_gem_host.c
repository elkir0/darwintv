/*
 * dtv_gem_host.c: Host fake Cadence GEM + IEEE 802.3 Clause 22 PHY for tests/test_dtv_gem.py.
 *
 * Models real GEM register semantics, multi-queue tieoff verification, 64-bit and 32-bit DMA
 * descriptor rings with hardware WRAP bit traversal, PCIe posted-write readback checks, and
 * full loopback across multiple ring wrap-arounds (> 3 * DTV_GEM_RING_SIZE frames).
 */

#include "dtv_gem.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_checks = 0;
static int g_failed = 0;

static void check(bool ok, const char *msg)
{
	g_checks++;
	if (!ok) {
		g_failed++;
		fprintf(stderr, "FAIL: %s\n", msg);
	} else {
		printf("ok: %s\n", msg);
	}
}

#define FAKE_MAX_ALLOCS 64

struct fake_alloc {
	void *va;
	uint64_t bus;
	size_t size;
	bool active;
};

struct fake_gem {
	uint32_t regs[0x800 / 4];
	uint16_t phy_regs[32][32];
	bool phy_present[32];
	bool bmsr_latched_low[32];

	uint32_t writes;
	uint32_t tstart_writes;
	bool last_write_was_tstart;
	uint32_t tstart_flushed_reads;

	bool hw_auto_process;
	bool hw_loopback_to_rx;
	uint32_t hw_tx_idx;
	uint32_t hw_rx_idx;
	uint64_t hw_tx_count;
	uint64_t hw_rx_count;

	uint64_t next_bus;
	struct fake_alloc allocs[FAKE_MAX_ALLOCS];
	int active_allocs;
};

static void *bus_to_va(struct fake_gem *f, uint64_t bus, size_t len)
{
	for (int i = 0; i < FAKE_MAX_ALLOCS; i++) {
		if (!f->allocs[i].active) {
			continue;
		}
		uint64_t start = f->allocs[i].bus;
		uint64_t end = start + (uint64_t)f->allocs[i].size;
		if (bus >= start && bus + (uint64_t)len <= end) {
			return (uint8_t *)f->allocs[i].va + (size_t)(bus - start);
		}
	}
	return NULL;
}

static bool fake_addr64(const struct fake_gem *f)
{
	return (f->regs[DTV_GEM_DMACFG / 4] & DTV_GEM_DMACFG_ADDR64) != 0u;
}

static void fake_inject_rx(struct fake_gem *f, const uint8_t *data, size_t len, uint32_t flags)
{
	if ((f->regs[DTV_GEM_NCR / 4] & DTV_GEM_NCR_RE) == 0u) {
		return;
	}
	bool a64 = fake_addr64(f);
	size_t stride = a64 ? 16u : 8u;
	uint64_t rbqp = (uint64_t)f->regs[DTV_GEM_RBQP / 4];
	if (a64) {
		rbqp |= ((uint64_t)f->regs[DTV_GEM_RBQPH / 4] << 32);
	}
	uint32_t *d = (uint32_t *)bus_to_va(f, rbqp + (uint64_t)f->hw_rx_idx * stride, stride);
	if (d == NULL) {
		return;
	}
	uint32_t w0 = d[0];
	if ((w0 & DTV_GEM_RX_USED) != 0u) {
		f->regs[DTV_GEM_RSR / 4] |= DTV_GEM_RSR_BNA;
		return;
	}
	uint64_t buf_bus = (uint64_t)(w0 & DTV_GEM_RX_ADDR_MASK);
	if (a64) {
		buf_bus |= ((uint64_t)d[2] << 32);
	}
	uint8_t *buf_va = (uint8_t *)bus_to_va(f, buf_bus, len);
	if (buf_va == NULL) {
		return;
	}
	memcpy(buf_va, data, len);
	d[1] = ((uint32_t)len & DTV_GEM_RX_LEN_MASK) | flags;
	d[0] = w0 | DTV_GEM_RX_USED;
	f->regs[DTV_GEM_RSR / 4] |= DTV_GEM_RSR_REC;
	f->hw_rx_count++;
	if ((w0 & DTV_GEM_RX_WRAP) != 0u) {
		f->hw_rx_idx = 0u;
	} else {
		f->hw_rx_idx++;
	}
}

static void fake_process_tx(struct fake_gem *f)
{
	if ((f->regs[DTV_GEM_NCR / 4] & DTV_GEM_NCR_TE) == 0u) {
		return;
	}
	bool a64 = fake_addr64(f);
	size_t stride = a64 ? 16u : 8u;
	uint64_t tbqp = (uint64_t)f->regs[DTV_GEM_TBQP / 4];
	if (a64) {
		tbqp |= ((uint64_t)f->regs[DTV_GEM_TBQPH / 4] << 32);
	}
	for (uint32_t step = 0u; step < DTV_GEM_RING_SIZE; step++) {
		uint32_t *d =
		    (uint32_t *)bus_to_va(f, tbqp + (uint64_t)f->hw_tx_idx * stride, stride);
		if (d == NULL) {
			break;
		}
		uint32_t ctrl = d[1];
		if ((ctrl & DTV_GEM_TX_USED) != 0u) {
			f->regs[DTV_GEM_TSR / 4] |= DTV_GEM_TSR_UBR;
			break;
		}
		uint32_t len = ctrl & DTV_GEM_TX_LEN_MASK;
		uint64_t buf_bus = (uint64_t)d[0];
		if (a64) {
			buf_bus |= ((uint64_t)d[2] << 32);
		}
		const uint8_t *buf_va = (const uint8_t *)bus_to_va(f, buf_bus, len);
		if (buf_va != NULL && f->hw_loopback_to_rx) {
			fake_inject_rx(f, buf_va, len, DTV_GEM_RX_SOF | DTV_GEM_RX_EOF);
		}
		d[1] = ctrl | DTV_GEM_TX_USED;
		f->regs[DTV_GEM_TSR / 4] |= DTV_GEM_TSR_COMP;
		f->hw_tx_count++;
		if ((ctrl & DTV_GEM_TX_WRAP) != 0u) {
			f->hw_tx_idx = 0u;
		} else {
			f->hw_tx_idx++;
		}
	}
}

static uint32_t fake_rd32(void *ctx, uint32_t off)
{
	struct fake_gem *f = (struct fake_gem *)ctx;
	if (off == DTV_GEM_NCR && f->last_write_was_tstart) {
		f->tstart_flushed_reads++;
		f->last_write_was_tstart = false;
	}
	if (off >= sizeof(f->regs)) {
		return 0u;
	}
	return f->regs[off / 4];
}

static void fake_wr32(void *ctx, uint32_t off, uint32_t val)
{
	struct fake_gem *f = (struct fake_gem *)ctx;
	f->writes++;
	if (off >= sizeof(f->regs)) {
		return;
	}
	if (off == DTV_GEM_TSR || off == DTV_GEM_RSR) {
		f->regs[off / 4] &= ~val;
		return;
	}
	if (off == DTV_GEM_IER) {
		f->regs[DTV_GEM_IMR / 4] &= ~val;
		return;
	}
	if (off == DTV_GEM_IDR) {
		f->regs[DTV_GEM_IMR / 4] |= val;
		return;
	}
	if (off == DTV_GEM_MAN) {
		uint8_t rw = (uint8_t)((val >> 28) & 0x3u);
		uint8_t phy = (uint8_t)((val >> 23) & 0x1fu);
		uint8_t reg = (uint8_t)((val >> 18) & 0x1fu);
		uint16_t data = (uint16_t)(val & 0xffffu);
		if ((f->regs[DTV_GEM_NCR / 4] & DTV_GEM_NCR_MPE) == 0u) {
			f->regs[DTV_GEM_MAN / 4] = (val & ~0xffffu) | 0xffffu;
			return;
		}
		if (rw == 2u) { /* read */
			uint16_t r = 0xffffu;
			if (f->phy_present[phy]) {
				r = f->phy_regs[phy][reg];
				if (reg == DTV_MII_BMSR && f->bmsr_latched_low[phy]) {
					r &= (uint16_t)~DTV_BMSR_LSTATUS;
					f->bmsr_latched_low[phy] = false;
				}
			}
			f->regs[DTV_GEM_MAN / 4] = (val & ~0xffffu) | r;
		} else if (rw == 1u) { /* write */
			if (f->phy_present[phy]) {
				f->phy_regs[phy][reg] = data;
			}
			f->regs[DTV_GEM_MAN / 4] = val;
		}
		return;
	}
	if (off == DTV_GEM_NCR) {
		if ((val & DTV_GEM_NCR_TSTART) != 0u) {
			f->tstart_writes++;
			f->last_write_was_tstart = true;
		}
		if ((val & DTV_GEM_NCR_TE) == 0u) {
			f->hw_tx_idx = 0u;
		}
		if ((val & DTV_GEM_NCR_RE) == 0u) {
			f->hw_rx_idx = 0u;
		}
		f->regs[off / 4] = val & ~(DTV_GEM_NCR_TSTART | DTV_GEM_NCR_CLRSTAT);
		if ((val & DTV_GEM_NCR_TSTART) != 0u && f->hw_auto_process) {
			fake_process_tx(f);
		}
		return;
	}
	f->regs[off / 4] = val;
}

static void fake_udelay(void *ctx, uint32_t usec)
{
	(void)ctx;
	(void)usec;
}

static void fake_dma_sync(void *ctx, const struct dtv_gem_dma *buf, size_t off, size_t len)
{
	(void)ctx;
	(void)buf;
	(void)off;
	(void)len;
}

static int fake_dma_alloc(void *ctx, size_t size, size_t align, struct dtv_gem_dma *out)
{
	struct fake_gem *f = (struct fake_gem *)ctx;
	for (int i = 0; i < FAKE_MAX_ALLOCS; i++) {
		if (!f->allocs[i].active) {
			void *p = NULL;
			size_t a = align < sizeof(void *) ? sizeof(void *) : align;
			if (posix_memalign(&p, a, size) != 0 || p == NULL) {
				return DTV_GEM_ENOMEM;
			}
			uint64_t bus = (f->next_bus + (uint64_t)(a - 1u)) & ~(uint64_t)(a - 1u);
			f->next_bus = bus + (uint64_t)size + 4096u;
			f->allocs[i].va = p;
			f->allocs[i].bus = bus;
			f->allocs[i].size = size;
			f->allocs[i].active = true;
			f->active_allocs++;
			out->va = p;
			out->bus = bus;
			out->size = size;
			return DTV_GEM_OK;
		}
	}
	return DTV_GEM_ENOMEM;
}

static void fake_dma_free(void *ctx, struct dtv_gem_dma *buf)
{
	struct fake_gem *f = (struct fake_gem *)ctx;
	for (int i = 0; i < FAKE_MAX_ALLOCS; i++) {
		if (f->allocs[i].active && f->allocs[i].va == buf->va) {
			free(f->allocs[i].va);
			f->allocs[i].active = false;
			f->allocs[i].va = NULL;
			f->active_allocs--;
			buf->va = NULL;
			buf->bus = 0u;
			buf->size = 0u;
			return;
		}
	}
}

static const struct dtv_gem_ops g_ops = {
    .read32 = fake_rd32,
    .write32 = fake_wr32,
    .udelay = fake_udelay,
    .dma_to_device = fake_dma_sync,
    .dma_from_device = fake_dma_sync,
    .dma_alloc = fake_dma_alloc,
    .dma_free = fake_dma_free,
};

static void fake_init_rp1(struct fake_gem *f, bool addr64, uint64_t bus_base)
{
	memset(f, 0, sizeof(*f));
	f->next_bus = bus_base;
	f->hw_auto_process = true;
	f->hw_loopback_to_rx = true;

	/* Cadence GEM IDNUM=0x007, rev=0x0109 */
	f->regs[DTV_GEM_MID / 4] = (0x007u << 16) | 0x0109u;
	f->regs[DTV_GEM_NSR / 4] = DTV_GEM_NSR_IDLE;
	f->regs[DTV_GEM_NCR / 4] = DTV_GEM_NCR_MPE;
	f->regs[DTV_GEM_NCFGR / 4] = (5u << DTV_GEM_NCFGR_CLK_SHIFT) | DTV_GEM_NCFGR_GBE |
				     DTV_GEM_NCFGR_FD | (1u << DTV_GEM_NCFGR_DBW_SHIFT);
	f->regs[DTV_GEM_DCFG1 / 4] = (2u << 25) | DTV_GEM_DCFG1_IRQCOR;
	/* 4 hardware queues (bits 1..3 + queue 0) and optional 64-bit DMA */
	f->regs[DTV_GEM_DCFG6 / 4] = 0x0eu | (addr64 ? DTV_GEM_DCFG6_DAW64 : 0u);
	f->regs[DTV_GEM_IMR / 4] = 0xffffffffu;

	/* Firmware-programmed MAC 00:00:5e:00:53:01 (RFC 7042, documentation) */
	f->regs[DTV_GEM_SA1B / 4] = 0x005e0000u;
	f->regs[DTV_GEM_SA1T / 4] = 0x00000153u;

	/* BCM54213PE-like PHY at addr 1, 1000BASE-T FD up, latch-low BMSR */
	f->phy_present[1] = true;
	f->bmsr_latched_low[1] = true;
	f->phy_regs[1][DTV_MII_PHYSID1] = 0x600du;
	f->phy_regs[1][DTV_MII_PHYSID2] = 0x84a2u;
	f->phy_regs[1][DTV_MII_BMCR] = 0x1140u;
	f->phy_regs[1][DTV_MII_BMSR] =
	    0x7969u | DTV_BMSR_LSTATUS | DTV_BMSR_ANEGCOMPLETE | DTV_BMSR_ESTATEN;
	f->phy_regs[1][DTV_MII_ANAR] = 0x01e1u;
	f->phy_regs[1][DTV_MII_ANLPAR] = 0xcde1u;
	f->phy_regs[1][DTV_MII_CTRL1000] = DTV_CTRL1000_1000FD;
	f->phy_regs[1][DTV_MII_STAT1000] = DTV_STAT1000_1000FD;
}

static void test_probe_and_mdio(void)
{
	struct fake_gem f;
	struct dtv_gem_probe_info info;
	struct dtv_gem_phy_info phy;

	fake_init_rp1(&f, true, 0x100000000ULL);
	int rc = dtv_gem_probe(&g_ops, &f, &info);
	check(rc == DTV_GEM_OK, "probe: succeeds on valid GEM");
	check(f.writes == 0u, "probe: strictly zero register writes");
	check(info.idnum == 0x007u && info.rev == 0x0109u, "probe: decodes MID idnum and rev");
	check(info.addr64 && info.num_queues == 4u && info.queue_mask == 0x0fu,
	      "probe: decodes DAW64 and 4 hardware queues");
	check(info.mac_valid && info.mac[0] == 0x00u && info.mac[1] == 0x00u &&
		  info.mac[2] == 0x5eu && info.mac[3] == 0x00u && info.mac[4] == 0x53u &&
		  info.mac[5] == 0x01u,
	      "probe: unpacks firmware SA1 MAC address");

	uint8_t bad_mc[6] = {0x01, 0x00, 0x5e, 0x00, 0x00, 0x01};
	uint8_t bad_z[6] = {0, 0, 0, 0, 0, 0};
	uint8_t bad_ff[6] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
	check(!dtv_gem_mac_is_valid(bad_mc) && !dtv_gem_mac_is_valid(bad_z) &&
		  !dtv_gem_mac_is_valid(bad_ff),
	      "mac: rejects multicast, all-zero, and broadcast");

	/* MDIO read with BMSR latch-low double read */
	rc = dtv_gem_probe_phy(&g_ops, &f, 1u, false, &phy);
	check(rc == DTV_GEM_OK && phy.found && phy.addr == 1u, "phy: found at preferred addr 1");
	check(phy.phy_id == 0x600d84a2u, "phy: reads 32-bit PHY ID");
	check(phy.link_up && phy.speed_mbps == 1000u && phy.full_duplex,
	      "phy: double-reads latch-low BMSR and decodes 1000FD");

	/* Scan fallback when preferred addr is empty */
	rc = dtv_gem_probe_phy(&g_ops, &f, 0u, false, &phy);
	check(rc == DTV_GEM_OK && phy.addr == 1u, "phy: scans 0..31 when preferred addr empty");

	/* Absent hardware */
	f.regs[DTV_GEM_MID / 4] = 0xffffffffu;
	check(dtv_gem_probe(&g_ops, &f, &info) == DTV_GEM_ENODEV, "probe: ENODEV on 0xffffffff");
}

static void test_loopback_and_wraps(bool addr64, uint64_t bus_base, const char *label)
{
	struct fake_gem f;
	struct dtv_gem g;
	char msg[128];

	fake_init_rp1(&f, addr64, bus_base);
	int rc = dtv_gem_start(&g, &g_ops, &f, NULL, 1u, false);
	snprintf(msg, sizeof(msg), "%s: start succeeds", label);
	check(rc == DTV_GEM_OK && g.started, msg);

	/* Verify extra queues 1..3 were tied off */
	uint32_t tie_lo = (uint32_t)((g.rings_mem.bus + g.tieoff_off) & 0xffffffffu);
	bool tie_ok = (f.regs[DTV_GEM_Q_RBQP(0) / 4] == tie_lo) &&
		      (f.regs[DTV_GEM_Q_TBQP(0) / 4] == tie_lo) &&
		      (f.regs[DTV_GEM_Q_RBQP(2) / 4] == tie_lo) &&
		      (f.regs[DTV_GEM_Q_TBQP(2) / 4] == tie_lo);
	snprintf(msg, sizeof(msg), "%s: extra hardware queues Q1..Q3 tied off", label);
	check(tie_ok, msg);

	bool dmacfg_ok = ((f.regs[DTV_GEM_DMACFG / 4] & DTV_GEM_DMACFG_ADDR64) != 0u) == addr64;
	snprintf(msg, sizeof(msg), "%s: DMACFG.ADDR64 matches hardware DAW64", label);
	check(dmacfg_ok, msg);

	/* Send 200 distinct frames (> 3 full 64-slot ring wrap-arounds!) */
	uint8_t tx_buf[1514];
	uint8_t rx_buf[2048];
	bool all_match = true;
	const uint32_t nframes = 200u;

	for (uint32_t n = 0u; n < nframes; n++) {
		size_t flen = 60u + (size_t)((n * 37u) % 1450u);
		for (size_t j = 0u; j < flen; j++) {
			tx_buf[j] = (uint8_t)((n * 13u + j * 7u + 0x5au) & 0xffu);
		}
		if (dtv_gem_tx(&g, tx_buf, flen) != DTV_GEM_OK) {
			all_match = false;
			break;
		}
		int got = dtv_gem_rx_poll(&g, rx_buf, sizeof(rx_buf));
		if (got != (int)flen || memcmp(tx_buf, rx_buf, flen) != 0) {
			all_match = false;
			break;
		}
	}
	(void)dtv_gem_tx_reap(&g);

	snprintf(msg, sizeof(msg), "%s: 200 variable frames match byte-for-byte across ring wraps",
		 label);
	check(all_match, msg);
	snprintf(msg, sizeof(msg),
		 "%s: TX and RX rings wrapped >= 3 times (tx=%" PRIu64 " rx=%" PRIu64 ")", label,
		 g.tx_wraps, g.rx_wraps);
	check(g.tx_wraps >= 3u && g.rx_wraps >= 3u, msg);
	snprintf(msg, sizeof(msg), "%s: posted-write readback flushed every TSTART", label);
	check(f.tstart_writes == nframes && f.tstart_flushed_reads == nframes, msg);
	snprintf(msg, sizeof(msg), "%s: zero TX errors, zero RX drops, tx_in_flight == 0", label);
	check(g.tx_errors == 0u && g.rx_drops == 0u && g.tx_in_flight == 0u, msg);

	/* Link change test: drop link, then bring up 100FD */
	f.phy_regs[1][DTV_MII_BMSR] &= (uint16_t)~DTV_BMSR_LSTATUS;
	check(dtv_gem_poll_link(&g) == 1 && !g.phy.link_up, "link: detects link down");
	check((f.regs[DTV_GEM_NCFGR / 4] & (DTV_GEM_NCFGR_GBE | DTV_GEM_NCFGR_SPD)) == 0u,
	      "link: clears GBE and SPD on link down");

	f.phy_regs[1][DTV_MII_BMSR] |= DTV_BMSR_LSTATUS;
	f.phy_regs[1][DTV_MII_STAT1000] = 0u; /* partner drops 1000M */
	check(dtv_gem_poll_link(&g) == 1 && g.phy.link_up && g.phy.speed_mbps == 100u &&
		  g.phy.full_duplex,
	      "link: detects 100FD transition");
	check((f.regs[DTV_GEM_NCFGR / 4] &
	       (DTV_GEM_NCFGR_GBE | DTV_GEM_NCFGR_SPD | DTV_GEM_NCFGR_FD)) ==
		  (DTV_GEM_NCFGR_SPD | DTV_GEM_NCFGR_FD),
	      "link: updates NCFGR to SPD|FD without GBE");

	/* Corrupt RX frame (missing EOF) dropped cleanly and ring continues */
	uint8_t junk[64];
	memset(junk, 0xaa, sizeof(junk));
	fake_inject_rx(&f, junk, sizeof(junk), DTV_GEM_RX_SOF); /* missing EOF */
	check(dtv_gem_rx_poll(&g, rx_buf, sizeof(rx_buf)) == 0 && g.rx_drops == 1u,
	      "rx: drops fragment without SOF+EOF and re-arms descriptor");

	/* Backpressure: fill TX ring with auto-processing paused -> EBUSY */
	f.hw_auto_process = false;
	int busy_rc = DTV_GEM_OK;
	for (uint32_t i = 0u; i < DTV_GEM_RING_SIZE; i++) {
		busy_rc = dtv_gem_tx(&g, junk, 64u);
		if (busy_rc == DTV_GEM_EBUSY) {
			break;
		}
	}
	check(busy_rc == DTV_GEM_EBUSY, "tx: returns EBUSY when TX ring full");
	fake_process_tx(&f);
	uint32_t reaped = dtv_gem_tx_reap(&g);
	check(reaped == DTV_GEM_RING_SIZE - 1u && g.tx_in_flight == 0u,
	      "tx: reaps full burst after completion");

	/* Invalid frame sizes rejected */
	check(dtv_gem_tx(&g, junk, 10u) == DTV_GEM_EINVAL, "tx: rejects < 14B frame");
	check(dtv_gem_tx(&g, junk, 2000u) == DTV_GEM_EINVAL, "tx: rejects > 1536B frame");

	dtv_gem_stop(&g);
	snprintf(msg, sizeof(msg), "%s: stop frees all DMA allocations (%d active)", label,
		 f.active_allocs);
	check(f.active_allocs == 0 && !g.started, msg);
}

int main(void)
{
	test_probe_and_mdio();
	test_loopback_and_wraps(true, 0x100100000ULL, "gem64");
	test_loopback_and_wraps(false, 0x20000000ULL, "gem32");
	printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed == 0 ? 0 : 1;
}
