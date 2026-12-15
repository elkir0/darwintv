/*
 * Host harness for iokit/Kernel/arm/dtv_pcie_brcm.c: a fake BCM2712 PCIe2 root complex
 * and RP1 endpoint behind indirect configuration access (EXT_CFG_INDEX / EXT_CFG_DATA).
 *
 * Models:
 *   - Link-down CPU abort trap: any write to EXT_CFG_INDEX or read/write of EXT_CFG_DATA
 *     while DL_ACTIVE or PHYLINKUP is clear increments abort_count (must stay 0).
 *   - Strict read-only RP1 invariant: any write to EXT_CFG_DATA increments ep_writes
 *     (must stay 0 for G3a).
 *   - Real board register snapshot from logs/uart_20261208-210911.log (pciex4_reset=0):
 *     PCIE_MISC_PCIE_STATUS 0x3e0b0, REVISION 0x500, MISC_CTRL 0xa8003000, CTRL 0x4,
 *     outbound window 0 (PCIe 0x80000000 -> CPU 0x1c_00000000, 1 GiB), inbound BAR2
 *     (size code 0x15 = 64 GiB, remap 0x1).
 *   - RP1 1de4:0001 endpoint on bus 1 dev 0 fn 0 with both 32-bit BAR0/BAR1 and 64-bit
 *     BAR cases, MSI-X capability walk (61 entries), and cycle-safe capability traversal.
 *
 * One line per check, and last "N checks, F failed".
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dtv_pcie_brcm.h"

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

struct fake_brcm {
	uint32_t rc_regs[0x9400 / 4];
	uint32_t ep_cfg[64]; /* bus 1, dev 0, fn 0 */
	uint32_t ext_cfg_index;
	bool ep_present;
	uint32_t abort_count;
	uint32_t ep_writes;
	uint32_t idx_writes;
	uint32_t bus_writes;
	uint32_t bad_writes;
};

static bool fake_link_is_up(const struct fake_brcm *f)
{
	uint32_t st = f->rc_regs[DTV_BRCM_PCIE_STATUS / 4];
	return ((st & DTV_BRCM_PCIE_STATUS_DL_ACTIVE) != 0u) &&
	       ((st & DTV_BRCM_PCIE_STATUS_PHYLINKUP) != 0u);
}

static uint32_t fake_rd32(void *ctx, uint32_t off)
{
	struct fake_brcm *f = (struct fake_brcm *)ctx;

	if (off >= DTV_BRCM_EXT_CFG_DATA && off < DTV_BRCM_EXT_CFG_DATA + 0x1000u) {
		uint32_t reg = off - DTV_BRCM_EXT_CFG_DATA;
		uint8_t sec = (uint8_t)((f->rc_regs[DTV_PCI_CFG_BUS_NUM / 4] >> 8) & 0xffu);
		uint8_t sub = (uint8_t)((f->rc_regs[DTV_PCI_CFG_BUS_NUM / 4] >> 16) & 0xffu);
		uint8_t target_bus = (uint8_t)((f->ext_cfg_index >> 20) & 0xffu);
		if (!fake_link_is_up(f)) {
			f->abort_count++;
			return 0xdeadbeefu;
		}
		if (sec == 0u || target_bus < sec || target_bus > sub) {
			return 0xffffffffu; /* matches Pi 5 RC UR when bus 0/0/0 */
		}
		if (f->ep_present && target_bus == sec && (f->ext_cfg_index & 0xff000u) == 0u &&
		    reg < sizeof(f->ep_cfg)) {
			return f->ep_cfg[reg / 4u];
		}
		return 0xffffffffu;
	}
	if (off < sizeof(f->rc_regs)) {
		return f->rc_regs[off / 4u];
	}
	return 0xffffffffu;
}

static void fake_wr32(void *ctx, uint32_t off, uint32_t val)
{
	struct fake_brcm *f = (struct fake_brcm *)ctx;

	if (off == DTV_BRCM_EXT_CFG_INDEX) {
		if (!fake_link_is_up(f)) {
			f->abort_count++;
			return;
		}
		f->ext_cfg_index = val;
		f->idx_writes++;
		return;
	}
	if (off == DTV_PCI_CFG_BUS_NUM) {
		f->rc_regs[DTV_PCI_CFG_BUS_NUM / 4] = val;
		f->bus_writes++;
		return;
	}
	if (off >= DTV_BRCM_EXT_CFG_DATA && off < DTV_BRCM_EXT_CFG_DATA + 0x1000u) {
		f->ep_writes++;
		return;
	}
	f->bad_writes++;
}

static const struct dtv_pcie_brcm_ops g_ops = {
    fake_rd32,
    fake_wr32,
};

static void init_pi5_firmware_state(struct fake_brcm *f, bool link_up)
{
	memset(f, 0, sizeof(*f));
	f->ep_present = true;

	/* Exact board snapshot from logs/uart_20261208-210911.log (pciex4_reset=0). */
	f->rc_regs[DTV_BRCM_PCIE_STATUS / 4] = link_up ? 0x0003e0b0u : 0x0001e080u;
	f->rc_regs[DTV_BRCM_MISC_REVISION / 4] = 0x00000500u;
	f->rc_regs[DTV_BRCM_MISC_CTRL / 4] = 0xa8003000u;
	f->rc_regs[DTV_BRCM_PCIE_CTRL / 4] = link_up ? 0x00000004u : 0x00000000u;
	f->rc_regs[DTV_BRCM_HARD_DEBUG / 4] = 0x00200080u;

	/* RC Type 1 header (0:00.0): exact Pi 5 firmware snapshot (logs/uart_20261213-153850.log):
	 * Broadcom RC 14e4:2712, class 0x060400 rev 0x30, buses 0/0/0, Gen2 x4 (lnksta 0x9042). */
	f->rc_regs[DTV_PCI_CFG_ID / 4] = 0x271214e4u;
	f->rc_regs[DTV_PCI_CFG_CMD_STS / 4] = 0x00100006u;
	f->rc_regs[DTV_PCI_CFG_CLASS_REV / 4] = 0x06040030u;
	f->rc_regs[DTV_PCI_CFG_BUS_NUM / 4] = 0x00000000u;
	f->rc_regs[DTV_PCI_CFG_MEM_BASE_LIMIT / 4] = 0x80508000u;
	f->rc_regs[DTV_BRCM_PCIE_CAP_LNKSTA_DWORD / 4] = (0x9042u << 16);

	/* Outbound window 0: CPU 0x1c_00000000..0x1c_3fffffff (1 GiB) -> PCIe 0x80000000. */
	f->rc_regs[DTV_BRCM_OUT_WIN_BASE_LIMIT(0) / 4] = 0x3ff00000u;
	f->rc_regs[DTV_BRCM_OUT_WIN_BASE_HI(0) / 4] = 0x0000001cu;
	f->rc_regs[DTV_BRCM_OUT_WIN_LIMIT_HI(0) / 4] = 0x0000001cu;
	f->rc_regs[DTV_BRCM_OUT_WIN_LO(0) / 4] = 0x80000000u;
	f->rc_regs[DTV_BRCM_OUT_WIN_HI(0) / 4] = 0x00000000u;

	/* Outbound window 1: disabled (limit_mb=0 < base_mb=1, as measured on board). */
	f->rc_regs[DTV_BRCM_OUT_WIN_BASE_LIMIT(1) / 4] = 0x00000010u;

	/* Inbound BAR2: PCIe 0x0 -> CPU 0x0, size code 0x15 (64 GiB), ACCESS_EN=1. */
	f->rc_regs[(DTV_BRCM_RC_BAR1_CFG_LO + 8u) / 4] = 0x00000015u;
	f->rc_regs[(DTV_BRCM_RC_BAR1_CFG_LO + 12u) / 4] = 0x00000000u;
	f->rc_regs[(DTV_BRCM_UBUS_BAR1_REMAP + 8u) / 4] = 0x00000001u;
	f->rc_regs[(DTV_BRCM_UBUS_BAR1_REMAP + 12u) / 4] = 0x00000000u;

	/* Inbound BAR3 (Linux-style MIP0 test): PCIe 0xff_fffff000 -> CPU 0x10_00130000, 4 KiB. */
	f->rc_regs[(DTV_BRCM_RC_BAR1_CFG_LO + 16u) / 4] = 0xfffff01cu;
	f->rc_regs[(DTV_BRCM_RC_BAR1_CFG_LO + 20u) / 4] = 0x000000ffu;
	f->rc_regs[(DTV_BRCM_UBUS_BAR1_REMAP + 16u) / 4] = 0x00130001u;
	f->rc_regs[(DTV_BRCM_UBUS_BAR1_REMAP + 20u) / 4] = 0x00000010u;

	/* Inbound BAR4 (tests BAR4+ register bank offset): PCIe 0x10_00000000 -> CPU 0x0, 4 MiB. */
	f->rc_regs[DTV_BRCM_RC_BAR4_CFG_LO / 4] = 0x00000007u; /* code 7 => 1 << 22 = 4 MiB */
	f->rc_regs[(DTV_BRCM_RC_BAR4_CFG_LO + 4u) / 4] = 0x00000010u;
	f->rc_regs[DTV_BRCM_UBUS_BAR4_REMAP / 4] = 0x00000001u;
	f->rc_regs[(DTV_BRCM_UBUS_BAR4_REMAP + 4u) / 4] = 0x0000001fu;

	/* RP1 Type 0 endpoint at 1:00.0. */
	f->ep_cfg[DTV_PCI_CFG_ID / 4] = ((uint32_t)DTV_RP1_DEVICE_ID << 16) | DTV_RP1_VENDOR_ID;
	f->ep_cfg[DTV_PCI_CFG_CMD_STS / 4] =
	    ((uint32_t)(0x0010u) << 16) | 0x0006u; /* CAP_LIST, MEM+MASTER */
	f->ep_cfg[DTV_PCI_CFG_CLASS_REV / 4] = (0x020000u << 8) | 0x02u;
	f->ep_cfg[DTV_PCI_CFG_HEADER / 4] = 0x00000000u;
	f->ep_cfg[(DTV_PCI_CFG_BAR0 + 0u) / 4] = 0x80400000u; /* BAR0: 32-bit mem */
	f->ep_cfg[(DTV_PCI_CFG_BAR0 + 4u) / 4] = 0x80000000u; /* BAR1: 32-bit mem (RP1 periphs) */
	f->ep_cfg[(DTV_PCI_CFG_BAR0 + 8u) / 4] = 0x8050000cu; /* BAR2: 64-bit pref mem */
	f->ep_cfg[(DTV_PCI_CFG_BAR0 + 12u) / 4] = 0x00000000u;
	f->ep_cfg[DTV_PCI_CFG_SUBSYS / 4] = 0x00011de4u;
	f->ep_cfg[DTV_PCI_CFG_CAP_PTR / 4] = 0x40u;
	f->ep_cfg[DTV_PCI_CFG_INT / 4] = 0x0100u; /* INTA */

	/* Cap at 0x40: PCIe (0x10), next 0x80. */
	f->ep_cfg[0x40 / 4] = 0x00028010u;
	/* Cap at 0x80: MSI-X (0x11), next 0, 61 entries (mc = 60 = 0x3c), BAR0+0x0, PBA
	 * BAR0+0x1000. */
	f->ep_cfg[0x80 / 4] = (0x003cu << 16) | 0x0011u;
	f->ep_cfg[0x84 / 4] = 0x00000000u; /* BIR 0, off 0 */
	f->ep_cfg[0x88 / 4] = 0x00001000u; /* BIR 0, off 0x1000 */
}

int main(void)
{
	struct fake_brcm f;
	struct dtv_pcie_brcm_status st;
	struct dtv_pcie_brcm_out_win out_wins[DTV_BRCM_NUM_OUT_WINS];
	struct dtv_pcie_brcm_in_win in_wins[DTV_BRCM_NUM_IN_WINS];
	struct dtv_pcie_brcm_endpoint ep;
	uint32_t val = 0;
	uint8_t sec_bus = 0;
	uint64_t cpu_addr = 0, avail = 0, dma_addr = 0;
	int rc;

	/* 1. Link-down safety: must refuse indirect config without touching EXT_CFG_INDEX/DATA. */
	init_pi5_firmware_state(&f, false);
	check(!dtv_pcie_brcm_link_up(&g_ops, &f), "link down detected from PCIE_MISC_PCIE_STATUS");
	rc = dtv_pcie_brcm_read_status(&g_ops, &f, &st);
	check(rc == DTV_PCIE_BRCM_OK, "read_status succeeds while link is down");
	check(st.rc_mode && !st.link_up && !st.perst_released,
	      "status decodes rc=1 dl=0 phy=0 perst=0");
	rc = dtv_pcie_brcm_cfg_rd32(&g_ops, &f, 1, 0, 0, 0, &val);
	check(rc == DTV_PCIE_BRCM_ENOLINK, "bus 1 cfg_rd32 returns ENOLINK when link down");
	rc = dtv_pcie_brcm_read_endpoint(&g_ops, &f, 1, 0, 0, &ep);
	check(rc == DTV_PCIE_BRCM_ENOLINK, "read_endpoint returns ENOLINK when link down");
	check(f.abort_count == 0u && f.idx_writes == 0u,
	      "zero EXT_CFG_INDEX/DATA accesses while link is down");
	/* Root complex bus 0 dev 0 fn 0 is safe even with link down. */
	rc = dtv_pcie_brcm_cfg_rd32(&g_ops, &f, 0, 0, 0, DTV_PCI_CFG_ID, &val);
	check(rc == DTV_PCIE_BRCM_OK && val == 0x271214e4u, "bus 0:00.0 direct read works down");
	rc = dtv_pcie_brcm_cfg_rd32(&g_ops, &f, 0, 1, 0, DTV_PCI_CFG_ID, &val);
	check(rc == DTV_PCIE_BRCM_ENODEV, "bus 0 non-zero dev returns ENODEV");

	/* Partial link flags (only DL_ACTIVE or only PHYLINKUP) must still count as link down. */
	f.rc_regs[DTV_BRCM_PCIE_STATUS / 4] = DTV_BRCM_PCIE_STATUS_DL_ACTIVE;
	check(!dtv_pcie_brcm_link_up(&g_ops, &f), "DL_ACTIVE without PHYLINKUP is link down");
	f.rc_regs[DTV_BRCM_PCIE_STATUS / 4] = DTV_BRCM_PCIE_STATUS_PHYLINKUP;
	check(!dtv_pcie_brcm_link_up(&g_ops, &f), "PHYLINKUP without DL_ACTIVE is link down");

	/* 2. Link-up Pi 5 firmware snapshot (pciex4_reset=0). */
	init_pi5_firmware_state(&f, true);
	check(dtv_pcie_brcm_link_up(&g_ops, &f), "link up detected (0x3e0b0)");
	rc = dtv_pcie_brcm_read_status(&g_ops, &f, &st);
	check(rc == DTV_PCIE_BRCM_OK && st.link_up && st.rc_mode && st.perst_released,
	      "status decodes link_up=1 rc=1 perst_released=1");
	check(st.revision == 0x500u && st.pri_bus == 0u && st.sec_bus == 0u && st.sub_bus == 0u,
	      "status decodes rev 0x500 and firmware bus 0/0/0");
	check(st.link_speed == 2u && st.link_width == 4u, "status decodes Gen2 x4");

	/* Without secondary bus configured, bus 1 read gets UR (ENODEV). */
	rc = dtv_pcie_brcm_read_endpoint(&g_ops, &f, 1, 0, 0, &ep);
	check(rc == DTV_PCIE_BRCM_ENODEV, "bus 1 returns ENODEV while RC bus is 0/0/0");

	/* ensure_sec_bus programs RC 0x18 = 0x00010100 once, zero writes on second call. */
	rc = dtv_pcie_brcm_ensure_sec_bus(&g_ops, &f, &sec_bus);
	check(rc == DTV_PCIE_BRCM_OK && sec_bus == 1u && f.bus_writes == 1u,
	      "ensure_sec_bus sets RC secondary/subordinate bus to 1");
	rc = dtv_pcie_brcm_ensure_sec_bus(&g_ops, &f, &sec_bus);
	check(rc == DTV_PCIE_BRCM_OK && sec_bus == 1u && f.bus_writes == 1u,
	      "ensure_sec_bus is read-only when secondary bus is already non-zero");

	/* 3. Outbound windows and PCIe->CPU translation. */
	rc = dtv_pcie_brcm_read_outbound_wins(&g_ops, &f, out_wins);
	check(rc == DTV_PCIE_BRCM_OK, "read_outbound_wins succeeds");
	check(out_wins[0].enabled && out_wins[0].cpu_addr == 0x1c00000000ULL &&
		  out_wins[0].pcie_addr == 0x80000000ULL && out_wins[0].size == 0x40000000ULL,
	      "out[0] decodes CPU 0x1c_00000000 -> PCIe 0x80000000 (1 GiB)");
	check(!out_wins[1].enabled && !out_wins[2].enabled && !out_wins[3].enabled,
	      "out[1..3] decoded as disabled");

	rc = dtv_pcie_brcm_pcie_to_cpu(out_wins, DTV_BRCM_NUM_OUT_WINS, 0x80000000ULL, 0x410000ULL,
				       &cpu_addr, &avail);
	check(rc == DTV_PCIE_BRCM_OK && cpu_addr == 0x1c00000000ULL && avail == 0x40000000ULL,
	      "pcie_to_cpu translates BAR1 base 0x80000000 -> 0x1c_00000000");
	rc = dtv_pcie_brcm_pcie_to_cpu(out_wins, DTV_BRCM_NUM_OUT_WINS, 0x80100000ULL, 0x4000ULL,
				       &cpu_addr, &avail);
	check(rc == DTV_PCIE_BRCM_OK && cpu_addr == 0x1c00100000ULL && avail == 0x3ff00000ULL,
	      "pcie_to_cpu translates interior offset +0x100000");
	rc = dtv_pcie_brcm_pcie_to_cpu(out_wins, DTV_BRCM_NUM_OUT_WINS, 0x7fffffffULL, 0x4000ULL,
				       &cpu_addr, NULL);
	check(rc == DTV_PCIE_BRCM_ENODEV, "pcie_to_cpu rejects address below window");
	rc = dtv_pcie_brcm_pcie_to_cpu(out_wins, DTV_BRCM_NUM_OUT_WINS, 0xbffff000ULL, 0x4000ULL,
				       &cpu_addr, NULL);
	check(rc == DTV_PCIE_BRCM_ENODEV, "pcie_to_cpu rejects range crossing window end");
	rc = dtv_pcie_brcm_pcie_to_cpu(out_wins, DTV_BRCM_NUM_OUT_WINS, 0xfffffffffffff000ULL,
				       0x2000ULL, &cpu_addr, NULL);
	check(rc == DTV_PCIE_BRCM_EINVAL, "pcie_to_cpu rejects u64 overflow");

	/* 4. Inbound windows & IBAR size decoding. */
	check(dtv_pcie_brcm_decode_ibar_size(0x00u) == 0u, "ibar size code 0x00 -> disabled");
	check(dtv_pcie_brcm_decode_ibar_size(0x1cu) == 0x1000ULL, "ibar size code 0x1c -> 4 KiB");
	check(dtv_pcie_brcm_decode_ibar_size(0x1fu) == 0x8000ULL, "ibar size code 0x1f -> 32 KiB");
	check(dtv_pcie_brcm_decode_ibar_size(0x01u) == 0x10000ULL, "ibar size code 0x01 -> 64 KiB");
	check(dtv_pcie_brcm_decode_ibar_size(0x07u) == 0x400000ULL, "ibar size code 0x07 -> 4 MiB");
	check(dtv_pcie_brcm_decode_ibar_size(0x15u) == (1ULL << 36),
	      "ibar size code 0x15 -> 64 GiB");
	check(dtv_pcie_brcm_decode_ibar_size(0x16u) == 0u, "ibar size code 0x16 -> invalid");

	rc = dtv_pcie_brcm_read_inbound_wins(&g_ops, &f, in_wins);
	check(rc == DTV_PCIE_BRCM_OK, "read_inbound_wins succeeds");
	check(!in_wins[0].enabled, "in[bar1] disabled");
	check(in_wins[1].enabled && in_wins[1].bar_num == 2u && in_wins[1].pcie_addr == 0ULL &&
		  in_wins[1].cpu_addr == 0ULL && in_wins[1].size == (1ULL << 36),
	      "in[bar2] decodes PCIe 0 -> CPU 0 (64 GiB)");
	check(in_wins[2].enabled && in_wins[2].bar_num == 3u &&
		  in_wins[2].pcie_addr == 0xfffffff000ULL &&
		  in_wins[2].cpu_addr == 0x1000130000ULL && in_wins[2].size == 0x1000ULL,
	      "in[bar3] decodes MIP0 PCIe 0xff_fffff000 -> CPU 0x10_00130000 (4 KiB)");
	check(in_wins[3].enabled && in_wins[3].bar_num == 4u &&
		  in_wins[3].pcie_addr == 0x1000000000ULL &&
		  in_wins[3].cpu_addr == 0x1f00000000ULL && in_wins[3].size == 0x400000ULL,
	      "in[bar4] uses BAR4+ offset bank (0x40d4 / 0x410c)");

	rc = dtv_pcie_brcm_cpu_to_pcie_dma(in_wins, DTV_BRCM_NUM_IN_WINS, 0x3c320000ULL, 0x4000ULL,
					   &dma_addr);
	check(rc == DTV_PCIE_BRCM_OK && dma_addr == 0x3c320000ULL,
	      "cpu_to_pcie_dma translates RAM 0x3c320000 -> 0x3c320000 via BAR2");
	rc = dtv_pcie_brcm_cpu_to_pcie_dma(in_wins, DTV_BRCM_NUM_IN_WINS, 0x1000130000ULL,
					   0x1000ULL, &dma_addr);
	check(rc == DTV_PCIE_BRCM_OK && dma_addr == 0xfffffff000ULL,
	      "cpu_to_pcie_dma translates MIP0 0x10_00130000 -> 0xff_fffff000");

	/* 5. Read-only RP1 endpoint discovery + BAR decoding + MSI-X cap walk. */
	rc = dtv_pcie_brcm_read_endpoint(&g_ops, &f, 1, 0, 0, &ep);
	check(rc == DTV_PCIE_BRCM_OK, "read_endpoint succeeds for 1:00.0");
	check(ep.vendor == 0x1de4u && ep.device == 0x0001u && ep.revision == 2u,
	      "endpoint identity 1de4:0001 rev 2");
	check(ep.class_code == 0x020000u && ep.command == 0x0006u && ep.int_pin == 1u,
	      "endpoint class, command, int_pin decoded");
	check(ep.bars[0].present && !ep.bars[0].is_64 && ep.bars[0].pcie_addr == 0x80400000ULL,
	      "BAR0 decoded as 32-bit mem @ 0x80400000");
	check(ep.bars[1].present && !ep.bars[1].is_64 && ep.bars[1].pcie_addr == 0x80000000ULL,
	      "BAR1 decoded as 32-bit mem @ 0x80000000");
	check(ep.bars[2].present && ep.bars[2].is_64 && ep.bars[2].prefetchable &&
		  ep.bars[2].pcie_addr == 0x80500000ULL && ep.bars[3].upper_half,
	      "BAR2/3 decoded as 64-bit prefetchable mem with upper_half flag");
	check(ep.msix.present && ep.msix.cap_offset == 0x80u && ep.msix.table_size == 61u &&
		  ep.msix.table_bir == 0u && ep.msix.table_offset == 0u && ep.msix.pba_bir == 0u &&
		  ep.msix.pba_offset == 0x1000u,
	      "MSI-X capability decoded (61 entries, BAR0+0 / PBA BAR0+0x1000)");
	check(f.ep_writes == 0u && f.bad_writes == 0u && f.abort_count == 0u,
	      "strict read-only invariant: zero writes to RP1 and zero link-down aborts");

	/* 6. Edge cases: misaligned reg, absent device, cyclic capability list. */
	rc = dtv_pcie_brcm_cfg_rd32(&g_ops, &f, 1, 0, 0, 2u, &val);
	check(rc == DTV_PCIE_BRCM_EINVAL, "misaligned config offset rejected");
	rc = dtv_pcie_brcm_cfg_rd32(&g_ops, &f, 1, 0, 0, 0x1000u, &val);
	check(rc == DTV_PCIE_BRCM_EINVAL, "out-of-range config offset rejected");
	rc = dtv_pcie_brcm_read_endpoint(&g_ops, &f, 1, 1, 0, &ep);
	check(rc == DTV_PCIE_BRCM_ENODEV, "absent device 1:01.0 returns ENODEV");

	/* Self-loop capability pointer must terminate cleanly. */
	f.ep_cfg[0x40 / 4] = 0x00024010u; /* cap 0x10 pointing to itself (0x40) */
	rc = dtv_pcie_brcm_read_endpoint(&g_ops, &f, 1, 0, 0, &ep);
	check(rc == DTV_PCIE_BRCM_OK && !ep.msix.present,
	      "cyclic capability pointer terminates without hanging");

	/* 64-bit BAR1 spanning BAR1+BAR2 with high bits set. */
	init_pi5_firmware_state(&f, true);
	(void)dtv_pcie_brcm_ensure_sec_bus(&g_ops, &f, &sec_bus);
	f.ep_cfg[(DTV_PCI_CFG_BAR0 + 4u) / 4] = 0x80000004u; /* 64-bit BAR1 */
	f.ep_cfg[(DTV_PCI_CFG_BAR0 + 8u) / 4] = 0x00000004u; /* high dword = 0x4 */
	rc = dtv_pcie_brcm_read_endpoint(&g_ops, &f, 1, 0, 0, &ep);
	check(rc == DTV_PCIE_BRCM_OK && ep.bars[1].is_64 &&
		  ep.bars[1].pcie_addr == 0x480000000ULL && ep.bars[2].upper_half,
	      "64-bit BAR1 with non-zero upper 32 bits decoded");

	/* 7. Inbound BAR3 programming for 4 KiB mip0 MSI-X window (G3b). */
	init_pi5_firmware_state(&f, true);
	check(dtv_pcie_brcm_encode_ibar_size(0x1000ULL) == 0x1cu &&
		  dtv_pcie_brcm_encode_ibar_size(0x1000000000ULL) == 0x15u &&
		  dtv_pcie_brcm_encode_ibar_size(0x3000ULL) == 0u,
	      "encode_ibar_size encodes 4 KiB (0x1c), 64 GiB (0x15), rejects non-pow2");
	rc = dtv_pcie_brcm_set_inbound_win(&g_ops, &f, 3u, 0xfffffff000ULL, 0x1000130000ULL,
					   0x1000ULL);
	check(rc == DTV_PCIE_BRCM_OK, "set_inbound_win BAR3 (4 KiB mip0) succeeds");
	rc = dtv_pcie_brcm_read_inbound_wins(&g_ops, &f, in_wins);
	check(rc == DTV_PCIE_BRCM_OK && in_wins[2].enabled &&
		  in_wins[2].pcie_addr == 0xfffffff000ULL &&
		  in_wins[2].cpu_addr == 0x1000130000ULL && in_wins[2].size == 0x1000ULL &&
		  in_wins[1].enabled && in_wins[1].size == 0x1000000000ULL,
	      "BAR3 mip0 window decoded cleanly without disturbing BAR2 64 GiB RAM window");

	/* Link-down guard on cfg_wr32. */
	init_pi5_firmware_state(&f, false);
	rc = dtv_pcie_brcm_cfg_wr32(&g_ops, &f, 1, 0, 0, 0xb0u, 0x803c0011u);
	check(rc == DTV_PCIE_BRCM_ENOLINK && f.abort_count == 0u,
	      "cfg_wr32 refuses downstream write when link is down");

	printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed == 0 ? 0 : 1;
}
