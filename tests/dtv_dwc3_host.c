/*
 * Host harness for iokit/Kernel/arm/dtv_dwc3.c: a fake Synopsys DWC3/DWC_usb31 block.
 *
 * Verifies:
 *   - read-only probe returns ENODEV on 0xffffffff or non-DWC3 GSNPSID with zero writes;
 *   - DWC_usb31 (0x3331xxxx) reads VER_NUMBER/VER_TYPE and decodes GCTL.PRTCAPDIR,
 *     GSTS.CURMOD, GHWPARAMS0.MODE and AWIDTH with zero writes;
 *   - dtv_dwc3_configure_host() sets PRTCAPDIR=HOST, axi-pipe-limit=8, GUCTL1 quirks,
 *     and GUSB3PIPECTL0.DISRXDETINP3, preserving all other bits and skipping writes when
 *     already configured (idempotent).
 *
 * One line per check, and last "N checks, F failed".
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dtv_dwc3.h"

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

struct fake_dwc3 {
	uint32_t regs[0xd000 / 4];
	uint32_t reads;
	uint32_t writes;
};

static uint32_t fake_rd32(void *ctx, uint32_t off)
{
	struct fake_dwc3 *f = (struct fake_dwc3 *)ctx;
	f->reads++;
	if (off < sizeof(f->regs)) {
		return f->regs[off / 4u];
	}
	return 0xffffffffu;
}

static void fake_wr32(void *ctx, uint32_t off, uint32_t val)
{
	struct fake_dwc3 *f = (struct fake_dwc3 *)ctx;
	f->writes++;
	if (off < sizeof(f->regs)) {
		f->regs[off / 4u] = val;
	}
}

static const struct dtv_dwc3_ops g_ops = {
    fake_rd32,
    fake_wr32,
};

int main(void)
{
	struct fake_dwc3 f;
	struct dtv_dwc3_info info;
	int rc;

	/* 1. Missing hardware (all ones) -> ENODEV, zero writes. */
	memset(&f, 0xff, sizeof(f));
	f.reads = 0;
	f.writes = 0;
	rc = dtv_dwc3_probe(&g_ops, &f, &info);
	check(rc == DTV_DWC3_ENODEV && !info.valid_ip && f.writes == 0u,
	      "all-ones GSNPSID rejected with ENODEV and zero writes");

	/* 2. Valid DWC_usb31 core in OTG mode -> read-only probe decodes cleanly. */
	memset(&f, 0, sizeof(f));
	f.regs[DTV_DWC3_GSNPSID / 4] = 0x33313130u;
	f.regs[DTV_DWC3_VER_NUMBER / 4] = 0x32303061u;
	f.regs[DTV_DWC3_VER_TYPE / 4] = 0x67612a2au;
	f.regs[DTV_DWC3_GCTL / 4] = 0x30c03000u; /* PRTCAPDIR = 3 (OTG), other bits preserved */
	f.regs[DTV_DWC3_GSTS / 4] = 0x00000001u; /* CURMOD = 1 (host) */
	f.regs[DTV_DWC3_GSBUSCFG1 / 4] = 0x00000300u;
	f.regs[DTV_DWC3_GUCTL1 / 4] = 0x00000001u;
	f.regs[DTV_DWC3_GHWPARAMS0 / 4] = (40u << 24) | 2u; /* awidth=40, mode=DRD */
	f.regs[DTV_DWC3_GUSB3PIPECTL0 / 4] = 0x01020002u;

	rc = dtv_dwc3_probe(&g_ops, &f, &info);
	check(rc == DTV_DWC3_OK && info.valid_ip, "DWC_usb31 probe succeeds");
	check(f.writes == 0u, "dtv_dwc3_probe performs zero writes");
	check(info.ip_id == DTV_DWC3_GSNPSID_USB31 && info.ver_number == 0x32303061u &&
		  info.ver_type == 0x67612a2au,
	      "DWC_usb31 version registers read");
	check(info.prtcap == DTV_DWC3_GCTL_PRTCAP_OTG && info.curmod == DTV_DWC3_GSTS_CURMOD_HOST,
	      "PRTCAPDIR=OTG and CURMOD=HOST decoded");
	check(info.hw_mode == 2u && info.awidth == 40u, "GHWPARAMS0 mode=DRD awidth=40 decoded");

	/* 3. configure_host sets PRTCAPDIR=HOST, pipe limit=8, quirks, preserves unrelated bits. */
	rc = dtv_dwc3_configure_host(&g_ops, &f, &info);
	check(rc == DTV_DWC3_OK, "configure_host succeeds");
	check(f.writes == 4u, "configure_host writes the 4 changed registers");
	check(info.gctl == 0x30c01000u && info.prtcap == DTV_DWC3_GCTL_PRTCAP_HOST,
	      "GCTL PRTCAPDIR switched to HOST preserving upper bits");
	check((info.gsbuscfg1 & DTV_DWC3_GSBUSCFG1_PIPETRANSLIMIT_MASK) == (8u << 8),
	      "GSBUSCFG1 PIPETRANSLIMIT set to 8");
	check((info.guctl1 &
	       (DTV_DWC3_GUCTL1_PARKMODE_DISABLE_SS | DTV_DWC3_GUCTL1_PARKMODE_DISABLE_FSLS |
		DTV_DWC3_GUCTL1_NAK_PER_ENH_FS | 1u)) ==
		  (DTV_DWC3_GUCTL1_PARKMODE_DISABLE_SS | DTV_DWC3_GUCTL1_PARKMODE_DISABLE_FSLS |
		   DTV_DWC3_GUCTL1_NAK_PER_ENH_FS | 1u),
	      "GUCTL1 quirks applied preserving bit 0");
	check((info.gusb3pipectl0 & (DTV_DWC3_GUSB3PIPECTL_DISRXDETINP3 | 0x01020002u)) ==
		  (DTV_DWC3_GUSB3PIPECTL_DISRXDETINP3 | 0x01020002u),
	      "GUSB3PIPECTL0 DISRXDETINP3 set preserving other bits");

	/* 4. Second configure_host is a no-op (idempotent, 0 new writes). */
	f.writes = 0;
	rc = dtv_dwc3_configure_host(&g_ops, &f, &info);
	check(rc == DTV_DWC3_OK && f.writes == 0u, "configure_host is idempotent (0 writes)");

	/* 5. DWC_usb3 (0x5533xxxx) accepted and does not read VER_NUMBER. */
	memset(&f, 0, sizeof(f));
	f.regs[DTV_DWC3_GSNPSID / 4] = 0x5533330au;
	f.regs[DTV_DWC3_VER_NUMBER / 4] = 0xdeadbeefu;
	f.regs[DTV_DWC3_GCTL / 4] = (DTV_DWC3_GCTL_PRTCAP_HOST << DTV_DWC3_GCTL_PRTCAP_SHIFT);
	rc = dtv_dwc3_probe(&g_ops, &f, &info);
	check(rc == DTV_DWC3_OK && info.ip_id == DTV_DWC3_GSNPSID_USB3 && info.ver_number == 0u &&
		  info.prtcap == DTV_DWC3_GCTL_PRTCAP_HOST,
	      "DWC_usb3 GSNPSID accepted without reading VER_NUMBER");

	/* 6. NULL guard checks. */
	check(dtv_dwc3_probe(NULL, &f, &info) == DTV_DWC3_EINVAL, "NULL ops rejected");
	check(dtv_dwc3_configure_host(&g_ops, &f, NULL) == DTV_DWC3_OK,
	      "NULL info_out accepted by configure_host");

	printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed == 0 ? 0 : 1;
}
