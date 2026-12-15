/*
 * dtv_rp1_irq_host.c: Host fake BCM2712 mip0 + RP1 PCIE_APBS + MSI-X table for
 * tests/test_dtv_rp1_irq.py.
 */

#include "dtv_rp1_irq.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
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

struct fake_irq_hw {
	uint32_t mip[DTV_MIP_SIZE / 4];
	uint32_t apbs[0x400 / 4];
	uint32_t msix_tbl[DTV_RP1_MAX_IRQS * 4];
	uint32_t ep_cfg[64];
	uint32_t writes;
	uint32_t raised_count[64];
	uint32_t iack_count[DTV_RP1_MAX_IRQS];
};

static uint32_t f_mip_rd(void *ctx, uint32_t off)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	return off < DTV_MIP_SIZE ? f->mip[off / 4] : 0u;
}

static void f_mip_wr(void *ctx, uint32_t off, uint32_t val)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	f->writes++;
	if (off == DTV_MIP_INT_RAISE && val < 64u) {
		f->raised_count[val]++;
		if (val < 32u) {
			f->mip[DTV_MIP_INT_STATUSL_HOST / 4] |= (1u << val);
		} else {
			f->mip[DTV_MIP_INT_STATUSH_HOST / 4] |= (1u << (val - 32u));
		}
		return;
	}
	if (off < DTV_MIP_SIZE) {
		f->mip[off / 4] = val;
	}
}

static uint32_t f_apbs_rd(void *ctx, uint32_t off)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	return off < sizeof(f->apbs) ? f->apbs[off / 4] : 0u;
}

static void f_apbs_wr(void *ctx, uint32_t off, uint32_t val)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	f->writes++;
	if (off >= DTV_RP1_APBS_REG_CLR && off < DTV_RP1_APBS_REG_CLR + sizeof(f->apbs)) {
		uint32_t base = off - DTV_RP1_APBS_REG_CLR;
		f->apbs[base / 4] &= ~val;
		return;
	}
	if (off >= DTV_RP1_APBS_REG_SET && off < DTV_RP1_APBS_REG_SET + sizeof(f->apbs)) {
		uint32_t base = off - DTV_RP1_APBS_REG_SET;
		if (base >= 8u && ((base - 8u) / 4u) < DTV_RP1_MAX_IRQS) {
			uint32_t vec = (base - 8u) / 4u;
			if ((val & DTV_RP1_MSIX_CFG_IACK) != 0u) {
				f->iack_count[vec]++;
			}
			f->apbs[base / 4] |=
			    (val & ~(DTV_RP1_MSIX_CFG_IACK | DTV_RP1_MSIX_CFG_TEST));
			if ((val & DTV_RP1_MSIX_CFG_TEST) != 0u) {
				/* Simulate RP1 firing MSI-X TLP if globally enabled and entry
				 * unmasked. */
				bool cap_en =
				    (f->ep_cfg[0xb0 / 4] & DTV_MSIX_CAP_CTRL_ENABLE) != 0u &&
				    (f->ep_cfg[0xb0 / 4] & DTV_MSIX_CAP_CTRL_FMASK) == 0u;
				bool entry_en =
				    (f->msix_tbl[vec * 4 + 3] & DTV_MSIX_ENTRY_CTRL_MASK) == 0u;
				bool cfg_en = (f->apbs[base / 4] & DTV_RP1_MSIX_CFG_ENABLE) != 0u;
				uint64_t addr = (uint64_t)f->msix_tbl[vec * 4] |
						((uint64_t)f->msix_tbl[vec * 4 + 1] << 32);
				uint32_t data = f->msix_tbl[vec * 4 + 2];
				if (cap_en && entry_en && cfg_en && addr == 0xfffffff000ULL) {
					f_mip_wr(f, DTV_MIP_INT_RAISE, data);
				}
			}
			return;
		}
		f->apbs[base / 4] |= val;
		return;
	}
	if (off < sizeof(f->apbs)) {
		f->apbs[off / 4] = val;
	}
}

static uint32_t f_msix_rd(void *ctx, uint32_t off)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	return off < sizeof(f->msix_tbl) ? f->msix_tbl[off / 4] : 0u;
}

static void f_msix_wr(void *ctx, uint32_t off, uint32_t val)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	f->writes++;
	if (off < sizeof(f->msix_tbl)) {
		f->msix_tbl[off / 4] = val;
	}
}

static int f_cfg_rd(void *ctx, uint32_t reg, uint32_t *out)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	if (reg >= sizeof(f->ep_cfg)) {
		return -1;
	}
	*out = f->ep_cfg[reg / 4];
	return 0;
}

static int f_cfg_wr(void *ctx, uint32_t reg, uint32_t val)
{
	struct fake_irq_hw *f = (struct fake_irq_hw *)ctx;
	f->writes++;
	if (reg >= sizeof(f->ep_cfg)) {
		return -1;
	}
	f->ep_cfg[reg / 4] = val;
	return 0;
}

static const struct dtv_rp1_irq_ops g_ops = {
    .mip_rd32 = f_mip_rd,
    .mip_wr32 = f_mip_wr,
    .apbs_rd32 = f_apbs_rd,
    .apbs_wr32 = f_apbs_wr,
    .msix_rd32 = f_msix_rd,
    .msix_wr32 = f_msix_wr,
    .ep_cfg_rd32 = f_cfg_rd,
    .ep_cfg_wr32 = f_cfg_wr,
};

int main(void)
{
	struct fake_irq_hw hw;
	struct dtv_rp1_irq_probe_info pinfo;
	struct dtv_rp1_irq_ctrl ctrl;

	memset(&hw, 0, sizeof(hw));
	hw.ep_cfg[0xb0 / 4] = 0x003c0011u; /* MSI-X cap 61 entries, disabled */
	hw.mip[DTV_MIP_INT_MASKL_HOST / 4] = 0xffffffffu;
	hw.mip[DTV_MIP_INT_MASKH_HOST / 4] = 0xffffffffu;

	int rc = dtv_rp1_irq_probe(&g_ops, &hw, 0xb0u, &pinfo);
	check(rc == DTV_RP1_IRQ_OK && hw.writes == 0u, "probe: read-only, zero writes");
	check(pinfo.msix_cap_word == 0x003c0011u, "probe: reads MSI-X cap word");

	rc = dtv_rp1_irq_init(&ctrl, &g_ops, &hw, 0xfffffff000ULL, 0xb0u, 61u, 128u);
	check(rc == DTV_RP1_IRQ_OK && ctrl.initialized, "init: succeeds");
	check(hw.mip[DTV_MIP_INT_MASKL_HOST / 4] == 0u && hw.mip[DTV_MIP_INT_MASKH_HOST / 4] == 0u,
	      "init: unmasks all host MSIs in mip0");
	check(hw.mip[DTV_MIP_INT_MASKL_VPU / 4] == 0xffffffffu &&
		  hw.mip[DTV_MIP_INT_MASKH_VPU / 4] == 0xffffffffu,
	      "init: masks all VPU MSIs in mip0");
	check(hw.mip[DTV_MIP_INT_CFGL_HOST / 4] == 0xffffffffu &&
		  hw.mip[DTV_MIP_INT_CFGH_HOST / 4] == 0xffffffffu,
	      "init: configures all mip0 host lines edge-triggered");
	check((hw.ep_cfg[0xb0 / 4] & DTV_MSIX_CAP_CTRL_ENABLE) != 0u &&
		  (hw.ep_cfg[0xb0 / 4] & DTV_MSIX_CAP_CTRL_FMASK) == 0u,
	      "init: enables MSI-X and clears Function Mask in RP1 cap");
	check((hw.msix_tbl[DTV_RP1_INT_ETH * 4 + 3] & DTV_MSIX_ENTRY_CTRL_MASK) != 0u,
	      "init: leaves all MSI-X entries masked initially");

	/* Enable level-triggered ETH vector 6 */
	rc = dtv_rp1_irq_enable_vec(&ctrl, DTV_RP1_INT_ETH, true);
	check(rc == DTV_RP1_IRQ_OK, "eth: enable vector 6 succeeds");
	check(dtv_rp1_irq_to_spi(&ctrl, DTV_RP1_INT_ETH) == 134u, "eth: maps to SPI 134");
	check(hw.msix_tbl[6 * 4 + 0] == 0xfffff000u && hw.msix_tbl[6 * 4 + 1] == 0x000000ffu &&
		  hw.msix_tbl[6 * 4 + 2] == 6u && hw.msix_tbl[6 * 4 + 3] == 0u,
	      "eth: programs BAR0 MSI-X table entry 6 and unmasks it");
	check((hw.apbs[DTV_RP1_MSIX_CFG(6) / 4] &
	       (DTV_RP1_MSIX_CFG_ENABLE | DTV_RP1_MSIX_CFG_IACK_EN)) ==
		  (DTV_RP1_MSIX_CFG_ENABLE | DTV_RP1_MSIX_CFG_IACK_EN),
	      "eth: enables MSIX_CFG_ENABLE + MSIX_CFG_IACK_EN in APBS");
	check(hw.iack_count[6] == 1u, "eth: arms initial IACK on enable");

	/* Test trigger delivers to mip0 vector 6 */
	rc = dtv_rp1_irq_trigger_test(&ctrl, DTV_RP1_INT_ETH);
	check(rc == DTV_RP1_IRQ_OK && hw.raised_count[6] == 1u,
	      "eth: MSIX_CFG_TEST delivers MSI-X write to mip0");
	dtv_rp1_irq_ack_vec(&ctrl, DTV_RP1_INT_ETH);
	check(hw.iack_count[6] == 2u, "eth: ack_vec writes MSIX_CFG_IACK");

	/* Enable edge-triggered USBHOST0 (31) and USBHOST1 (36) */
	rc = dtv_rp1_irq_enable_vec(&ctrl, DTV_RP1_INT_USBHOST0, false);
	check(rc == DTV_RP1_IRQ_OK && dtv_rp1_irq_to_spi(&ctrl, 31u) == 159u,
	      "usb0: enable vector 31 maps to SPI 159");
	check((hw.apbs[DTV_RP1_MSIX_CFG(31) / 4] & DTV_RP1_MSIX_CFG_IACK_EN) == 0u &&
		  (hw.apbs[DTV_RP1_MSIX_CFG(31) / 4] & DTV_RP1_MSIX_CFG_ENABLE) != 0u,
	      "usb0: edge mode clears IACK_EN and sets ENABLE");
	(void)dtv_rp1_irq_trigger_test(&ctrl, DTV_RP1_INT_USBHOST0);
	check(hw.raised_count[31] == 1u, "usb0: MSIX_CFG_TEST delivers to mip0 vector 31");
	dtv_rp1_irq_ack_vec(&ctrl, DTV_RP1_INT_USBHOST0);
	check(hw.iack_count[31] == 0u, "usb0: ack_vec is no-op for edge vector");

	rc = dtv_rp1_irq_enable_vec(&ctrl, DTV_RP1_INT_USBHOST1, false);
	check(rc == DTV_RP1_IRQ_OK && dtv_rp1_irq_to_spi(&ctrl, 36u) == 164u,
	      "usb1: enable vector 36 maps to SPI 164");
	(void)dtv_rp1_irq_trigger_test(&ctrl, DTV_RP1_INT_USBHOST1);
	check(hw.raised_count[36] == 1u, "usb1: MSIX_CFG_TEST delivers to mip0 vector 36");

	/* Disable prevents further triggers */
	rc = dtv_rp1_irq_disable_vec(&ctrl, DTV_RP1_INT_USBHOST1);
	check(rc == DTV_RP1_IRQ_OK, "disable: succeeds");
	(void)dtv_rp1_irq_trigger_test(&ctrl, DTV_RP1_INT_USBHOST1);
	check(hw.raised_count[36] == 1u, "disable: masked vector does not fire");

	/* Bounds checks */
	check(dtv_rp1_irq_enable_vec(&ctrl, 61u, false) == DTV_RP1_IRQ_EINVAL,
	      "bounds: rejects out-of-range vector 61");

	printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed == 0 ? 0 : 1;
}
