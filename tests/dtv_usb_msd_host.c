/*
 * Host test harness for iokit/Kernel/arm/dtv_usb_msd.c against a fake USB Mass Storage
 * Bulk-Only Transport (BOT) / SCSI disk.  Compiled with -fsanitize=address,undefined.
 */

#include "dtv_usb_msd.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks_run;
static int checks_failed;

static void check(bool ok, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void check(bool ok, const char *fmt, ...)
{
	va_list ap;

	checks_run++;
	if (!ok) {
		checks_failed++;
		fprintf(stderr, "FAIL: ");
		va_start(ap, fmt);
		vfprintf(stderr, fmt, ap);
		va_end(ap);
		fprintf(stderr, "\n");
	}
}

static uint32_t get_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
	       ((uint32_t)p[3] << 24);
}

static void put_le32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v & 0xffu);
	p[1] = (uint8_t)((v >> 8) & 0xffu);
	p[2] = (uint8_t)((v >> 16) & 0xffu);
	p[3] = (uint8_t)((v >> 24) & 0xffu);
}

static uint32_t get_be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) |
	       (uint32_t)p[3];
}

static uint16_t get_be16(const uint8_t *p)
{
	return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static uint64_t get_be64(const uint8_t *p)
{
	return ((uint64_t)get_be32(p) << 32) | (uint64_t)get_be32(p + 4);
}

static void put_be32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)((v >> 24) & 0xffu);
	p[1] = (uint8_t)((v >> 16) & 0xffu);
	p[2] = (uint8_t)((v >> 8) & 0xffu);
	p[3] = (uint8_t)(v & 0xffu);
}

static void put_be64(uint8_t *p, uint64_t v)
{
	put_be32(p, (uint32_t)(v >> 32));
	put_be32(p + 4, (uint32_t)(v & 0xffffffffu));
}

/* Deterministic byte pattern for any 512-byte sector index. */
static uint8_t pattern_byte(uint64_t sector512, uint32_t off)
{
	return (uint8_t)((sector512 * 37ULL + off * 13ULL + 0x5aULL) & 0xffu);
}

enum bot_phase {
	PHASE_CBW = 0,
	PHASE_DATA_IN = 1,
	PHASE_CSW = 2,
};

struct fake_disk {
	uint8_t cbw_buf[DTV_MSD_CBW_BUF_MIN];
	uint8_t data_buf[16384]; /* 16 KiB DMA buffer: forces multi-chunk reads for >16 KiB */
	uint64_t cbw_bus;
	uint64_t data_bus;

	enum bot_phase phase;
	uint32_t cur_tag;
	uint32_t data_expect;
	uint32_t data_actual;
	uint8_t csw_status;
	uint8_t next_data[16384];

	/* Simulated disk config. */
	uint8_t pdt;
	uint64_t block_count;
	uint32_t block_size;
	bool force_cap16;
	bool stall_get_max_lun;
	uint32_t tur_ua_count;
	uint32_t tur_not_ready_count;
	uint8_t sense_key;
	uint8_t sense_asc;

	/* Fault injection counters. */
	bool stall_next_data_in;
	bool stall_next_csw;
	bool phase_err_next_csw;
	bool corrupt_next_csw_tag;
	bool ua_next_read;

	/* Observed calls. */
	uint32_t clear_halt_in_calls;
	uint32_t clear_halt_out_calls;
	uint32_t bot_reset_calls;
	uint32_t read10_calls;
	uint32_t read16_calls;
	char log[2048];
	size_t log_len;
};

static void fake_log(void *ctx, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void fake_log(void *ctx, const char *fmt, ...)
{
	struct fake_disk *d = (struct fake_disk *)ctx;
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(d->log + d->log_len, sizeof(d->log) - d->log_len, fmt, ap);
	va_end(ap);
	if (n > 0) {
		size_t add = (size_t)n;

		if (add >= sizeof(d->log) - d->log_len) {
			d->log_len = sizeof(d->log) - 1u;
		} else {
			d->log_len += add;
		}
	}
}

static void fake_dma_sync(void *ctx, const void *va, size_t len)
{
	(void)ctx;
	(void)va;
	(void)len;
}

static void fake_delay(void *ctx, uint32_t us)
{
	(void)ctx;
	(void)us;
}

static int fake_get_max_lun(void *ctx, uint8_t *max_lun)
{
	struct fake_disk *d = (struct fake_disk *)ctx;

	if (d->stall_get_max_lun) {
		return DTV_MSD_ESTALL;
	}
	*max_lun = 0;
	return DTV_MSD_OK;
}

static int fake_clear_halt(void *ctx, bool is_in)
{
	struct fake_disk *d = (struct fake_disk *)ctx;

	if (is_in) {
		d->clear_halt_in_calls++;
	} else {
		d->clear_halt_out_calls++;
	}
	return DTV_MSD_OK;
}

static int fake_bot_reset(void *ctx)
{
	struct fake_disk *d = (struct fake_disk *)ctx;

	d->bot_reset_calls++;
	d->phase = PHASE_CBW;
	return DTV_MSD_OK;
}

static void fill_read_data(struct fake_disk *d, uint64_t dev_lba, uint32_t dev_cnt)
{
	uint32_t ratio = d->block_size / 512u;
	uint32_t b;

	for (b = 0; b < dev_cnt; b++) {
		uint32_t s;

		for (s = 0; s < ratio; s++) {
			uint64_t sec512 = (dev_lba + b) * ratio + s;
			uint32_t base = (b * ratio + s) * 512u;
			uint32_t o;

			for (o = 0; o < 512u; o++) {
				d->next_data[base + o] = pattern_byte(sec512, o);
			}
		}
	}
}

static void handle_cbw(struct fake_disk *d, const uint8_t *cbw)
{
	uint32_t sig = get_le32(cbw + 0);
	uint32_t xfer_len = get_le32(cbw + 8);
	const uint8_t *cdb = cbw + 15;
	uint8_t op = cdb[0];

	check(sig == DTV_MSD_CBW_SIG, "cbw signature 0x%08x", sig);
	d->cur_tag = get_le32(cbw + 4);
	d->data_expect = xfer_len;
	d->data_actual = 0;
	d->csw_status = DTV_MSD_CSW_PASSED;
	memset(d->next_data, 0, sizeof(d->next_data));

	switch (op) {
	case DTV_SCSI_INQUIRY:
		d->next_data[0] = d->pdt;
		memcpy(d->next_data + 8, "DarwinTV", 8);
		memcpy(d->next_data + 16, "FakeUSBSSD      ", 16);
		memcpy(d->next_data + 32, "1.0 ", 4);
		d->data_actual = 36u;
		break;
	case DTV_SCSI_TEST_UNIT_READY:
		if (d->tur_ua_count > 0u) {
			d->tur_ua_count--;
			d->csw_status = DTV_MSD_CSW_FAILED;
			d->sense_key = 0x06u; /* UNIT ATTENTION */
			d->sense_asc = 0x28u;
		} else if (d->tur_not_ready_count > 0u) {
			d->tur_not_ready_count--;
			d->csw_status = DTV_MSD_CSW_FAILED;
			d->sense_key = 0x02u; /* NOT READY */
			d->sense_asc = 0x04u;
		}
		break;
	case DTV_SCSI_REQUEST_SENSE:
		d->next_data[0] = 0x70u;
		d->next_data[2] = d->sense_key;
		d->next_data[12] = d->sense_asc;
		d->data_actual = 18u;
		d->sense_key = 0;
		d->sense_asc = 0;
		break;
	case DTV_SCSI_READ_CAPACITY_10:
		if (d->force_cap16 || d->block_count - 1ULL > 0xffffffffULL) {
			put_be32(d->next_data + 0, 0xffffffffu);
		} else {
			put_be32(d->next_data + 0, (uint32_t)(d->block_count - 1ULL));
		}
		put_be32(d->next_data + 4, d->block_size);
		d->data_actual = 8u;
		break;
	case DTV_SCSI_SERVICE_ACTION_IN_16:
		if ((cdb[1] & 0x1fu) == DTV_SCSI_SAI_READ_CAPACITY_16) {
			put_be64(d->next_data + 0, d->block_count - 1ULL);
			put_be32(d->next_data + 8, d->block_size);
			d->data_actual = 32u;
		} else {
			d->csw_status = DTV_MSD_CSW_FAILED;
		}
		break;
	case DTV_SCSI_READ_10: {
		uint64_t lba = (uint64_t)get_be32(cdb + 2);
		uint32_t cnt = (uint32_t)get_be16(cdb + 7);

		d->read10_calls++;
		if (d->ua_next_read) {
			d->ua_next_read = false;
			d->csw_status = DTV_MSD_CSW_FAILED;
			d->sense_key = 0x06u;
			d->sense_asc = 0x28u;
			break;
		}
		if (lba + cnt <= d->block_count && cnt * d->block_size <= sizeof(d->next_data)) {
			fill_read_data(d, lba, cnt);
			d->data_actual = cnt * d->block_size;
		} else {
			d->csw_status = DTV_MSD_CSW_FAILED;
			d->sense_key = 0x05u;
		}
		break;
	}
	case DTV_SCSI_READ_16: {
		uint64_t lba = get_be64(cdb + 2);
		uint32_t cnt = get_be32(cdb + 10);

		d->read16_calls++;
		if (lba + cnt <= d->block_count && cnt * d->block_size <= sizeof(d->next_data)) {
			fill_read_data(d, lba, cnt);
			d->data_actual = cnt * d->block_size;
		} else {
			d->csw_status = DTV_MSD_CSW_FAILED;
			d->sense_key = 0x05u;
		}
		break;
	}
	default:
		d->csw_status = DTV_MSD_CSW_FAILED;
		d->sense_key = 0x05u;
		break;
	}

	d->phase = xfer_len > 0u ? PHASE_DATA_IN : PHASE_CSW;
}

static int fake_bulk_xfer(void *ctx, bool is_in, uint64_t bus_addr, uint32_t len, uint32_t *actual,
			  uint32_t timeout_us)
{
	struct fake_disk *d = (struct fake_disk *)ctx;

	(void)timeout_us;
	if (!is_in) {
		if (d->phase != PHASE_CBW || bus_addr != d->cbw_bus || len != DTV_MSD_CBW_LEN) {
			return DTV_MSD_EIO;
		}
		handle_cbw(d, d->cbw_buf);
		*actual = len;
		return DTV_MSD_OK;
	}

	if (d->phase == PHASE_DATA_IN) {
		d->phase = PHASE_CSW;
		if (d->stall_next_data_in) {
			d->stall_next_data_in = false;
			return DTV_MSD_ESTALL;
		}
		if (bus_addr != d->data_bus || len > sizeof(d->data_buf)) {
			return DTV_MSD_EIO;
		}
		uint32_t n = d->data_actual < len ? d->data_actual : len;

		if (n > 0u) {
			memcpy(d->data_buf, d->next_data, n);
		}
		*actual = n;
		return DTV_MSD_OK;
	}

	if (d->phase == PHASE_CSW) {
		if (d->stall_next_csw) {
			d->stall_next_csw = false;
			return DTV_MSD_ESTALL;
		}
		if (bus_addr != d->cbw_bus || len != DTV_MSD_CSW_LEN) {
			return DTV_MSD_EIO;
		}
		uint32_t tag = d->corrupt_next_csw_tag ? (d->cur_tag ^ 0x1234u) : d->cur_tag;
		uint8_t status = d->phase_err_next_csw ? DTV_MSD_CSW_PHASE_ERR : d->csw_status;
		uint32_t residue =
		    d->data_expect > d->data_actual ? d->data_expect - d->data_actual : 0u;

		d->corrupt_next_csw_tag = false;
		d->phase_err_next_csw = false;
		put_le32(d->cbw_buf + 0, DTV_MSD_CSW_SIG);
		put_le32(d->cbw_buf + 4, tag);
		put_le32(d->cbw_buf + 8, residue);
		d->cbw_buf[12] = status;
		*actual = DTV_MSD_CSW_LEN;
		d->phase = PHASE_CBW;
		return DTV_MSD_OK;
	}

	return DTV_MSD_EIO;
}

static const struct dtv_usb_msd_ops fake_ops = {
    .bulk_xfer = fake_bulk_xfer,
    .clear_halt = fake_clear_halt,
    .bot_reset = fake_bot_reset,
    .get_max_lun = fake_get_max_lun,
    .dma_to_device = fake_dma_sync,
    .dma_from_device = fake_dma_sync,
    .delay_us = fake_delay,
    .log = fake_log,
};

static void init_fake(struct fake_disk *d, uint64_t blocks, uint32_t blk_size)
{
	memset(d, 0, sizeof(*d));
	d->cbw_bus = 0x100000000ULL;
	d->data_bus = 0x100010000ULL;
	d->pdt = 0x00u;
	d->block_count = blocks;
	d->block_size = blk_size;
}

static void test_basic_512_and_multichunk(void)
{
	struct fake_disk *d = calloc(1, sizeof(*d));
	struct dtv_usb_msd m;
	uint8_t out[40 * 512];
	int rc;

	init_fake(d, 2048, 512u);
	d->stall_get_max_lun = true;
	d->tur_ua_count = 1;
	d->tur_not_ready_count = 2;

	rc = dtv_usb_msd_init(&m, &fake_ops, d, d->cbw_buf, d->cbw_bus, d->data_buf, d->data_bus,
			      sizeof(d->data_buf));
	check(rc == DTV_MSD_OK, "basic: init succeeded (%d)", rc);
	check(m.ready, "basic: ready flag set");
	check(m.block_count == 2048ULL && m.block_size == 512u && m.blocks_512 == 2048ULL,
	      "basic: geometry 2048 x 512 B");
	check(!m.use_read16, "basic: uses READ(10) under 2 TiB");
	check(strcmp(m.vendor, "DarwinTV") == 0 && strcmp(m.product, "FakeUSBSSD") == 0 &&
		  strcmp(m.rev, "1.0") == 0,
	      "basic: INQUIRY trimmed strings (%s/%s/%s)", m.vendor, m.product, m.rev);

	/* 40 sectors = 20 KiB across a 16 KiB DMA buffer -> 2 SCSI READ(10) chunks (32 + 8). */
	rc = dtv_usb_msd_read512(&m, 17, 40, out);
	check(rc == DTV_MSD_OK, "basic: 40-sector multi-chunk read (%d)", rc);
	check(d->read10_calls == 2u, "basic: 2 READ(10) commands issued (%u)", d->read10_calls);

	bool match = true;
	for (uint32_t s = 0; s < 40u; s++) {
		for (uint32_t o = 0; o < 512u; o++) {
			if (out[s * 512u + o] != pattern_byte(17ULL + s, o)) {
				match = false;
			}
		}
	}
	check(match, "basic: all 20480 bytes match deterministic sector pattern");

	/* Out-of-bounds rejected cleanly. */
	rc = dtv_usb_msd_read512(&m, 2040, 16, out);
	check(rc == DTV_MSD_EINVAL, "basic: OOB read returns EINVAL (%d)", rc);
	free(d);
}

static void test_stall_and_error_recovery(void)
{
	struct fake_disk *d = calloc(1, sizeof(*d));
	struct dtv_usb_msd m;
	uint8_t sec[512];
	int rc;

	init_fake(d, 1024, 512u);
	rc = dtv_usb_msd_init(&m, &fake_ops, d, d->cbw_buf, d->cbw_bus, d->data_buf, d->data_bus,
			      sizeof(d->data_buf));
	check(rc == DTV_MSD_OK, "stall: init ok (%d)", rc);

	/* Data-In STALL + transient UNIT ATTENTION -> clear_halt(IN) + REQUEST SENSE + retry. */
	d->stall_next_data_in = true;
	d->ua_next_read = true;
	rc = dtv_usb_msd_read512(&m, 5, 1, sec);
	check(rc == DTV_MSD_OK, "stall: recovered Data-In STALL + UA (%d)", rc);
	check(d->clear_halt_in_calls == 1u, "stall: clear_halt(IN) called once (%u)",
	      d->clear_halt_in_calls);
	check(sec[0] == pattern_byte(5, 0) && sec[511] == pattern_byte(5, 511),
	      "stall: retried sector data valid");

	/* CSW STALL -> clear_halt(IN) + retry CSW succeeds on same command. */
	d->stall_next_csw = true;
	rc = dtv_usb_msd_read512(&m, 9, 1, sec);
	check(rc == DTV_MSD_OK, "stall: recovered CSW STALL (%d)", rc);
	check(d->clear_halt_in_calls == 2u, "stall: clear_halt(IN) called for CSW (%u)",
	      d->clear_halt_in_calls);

	/* Phase Error -> BOT reset + EIO. */
	d->phase_err_next_csw = true;
	rc = dtv_usb_msd_read512(&m, 10, 1, sec);
	check(rc == DTV_MSD_EIO && d->bot_reset_calls == 1u,
	      "stall: phase error triggers BOT reset (%d, resets=%u)", rc, d->bot_reset_calls);

	/* Corrupted CSW tag -> BOT reset + EIO. */
	d->corrupt_next_csw_tag = true;
	rc = dtv_usb_msd_read512(&m, 11, 1, sec);
	check(rc == DTV_MSD_EIO && d->bot_reset_calls == 2u,
	      "stall: bad CSW tag triggers BOT reset (%d, resets=%u)", rc, d->bot_reset_calls);

	/* After BOT reset, subsequent read succeeds cleanly. */
	rc = dtv_usb_msd_read512(&m, 12, 1, sec);
	check(rc == DTV_MSD_OK && sec[0] == pattern_byte(12, 0),
	      "stall: read succeeds cleanly after BOT reset (%d)", rc);
	free(d);
}

static void test_over_2tb_read16(void)
{
	struct fake_disk *d = calloc(1, sizeof(*d));
	struct dtv_usb_msd m;
	uint8_t out[4 * 512];
	uint64_t high_lba = 0x100000100ULL;
	int rc;

	init_fake(d, 0x100001000ULL, 512u);
	d->force_cap16 = true;
	rc = dtv_usb_msd_init(&m, &fake_ops, d, d->cbw_buf, d->cbw_bus, d->data_buf, d->data_bus,
			      sizeof(d->data_buf));
	check(rc == DTV_MSD_OK, "read16: init >2TiB ok (%d)", rc);
	check(m.use_read16 && m.blocks_512 == 0x100001000ULL,
	      "read16: READ CAPACITY (16) decoded 64-bit count");

	rc = dtv_usb_msd_read512(&m, high_lba, 4, out);
	check(rc == DTV_MSD_OK && d->read16_calls == 1u && d->read10_calls == 0u,
	      "read16: issued READ(16) for LBA > 32-bit (%d)", rc);
	check(out[0] == pattern_byte(high_lba, 0) &&
		  out[3 * 512 + 511] == pattern_byte(high_lba + 3, 511),
	      "read16: high-LBA data matches");
	free(d);
}

static void test_4k_native_sector_slicing(void)
{
	struct fake_disk *d = calloc(1, sizeof(*d));
	struct dtv_usb_msd m;
	uint8_t out[10 * 512];
	int rc;

	init_fake(d, 256, 4096u);
	rc = dtv_usb_msd_init(&m, &fake_ops, d, d->cbw_buf, d->cbw_bus, d->data_buf, d->data_bus,
			      sizeof(d->data_buf));
	check(rc == DTV_MSD_OK, "4k: init ok (%d)", rc);
	check(m.block_size == 4096u && m.blocks_512 == 256ULL * 8ULL,
	      "4k: 256 x 4096 B exposed as 2048 x 512 B");

	/* Read 10 x 512 B sectors starting at 512-byte LBA 5 (crosses 4K block 0, 1, 2). */
	rc = dtv_usb_msd_read512(&m, 5, 10, out);
	check(rc == DTV_MSD_OK, "4k: unaligned 10-sector read ok (%d)", rc);
	bool match = true;
	for (uint32_t s = 0; s < 10u; s++) {
		for (uint32_t o = 0; o < 512u; o++) {
			if (out[s * 512u + o] != pattern_byte(5ULL + s, o)) {
				match = false;
			}
		}
	}
	check(match, "4k: all 5120 bytes match across 4 KiB boundaries");
	free(d);
}

static void test_unsupported_devices(void)
{
	struct fake_disk *d = calloc(1, sizeof(*d));
	struct dtv_usb_msd m;
	int rc;

	/* Unsupported peripheral device type (CD-ROM = 0x05). */
	init_fake(d, 1024, 2048u);
	d->pdt = 0x05u;
	rc = dtv_usb_msd_init(&m, &fake_ops, d, d->cbw_buf, d->cbw_bus, d->data_buf, d->data_bus,
			      sizeof(d->data_buf));
	check(rc == DTV_MSD_ENOTSUP, "unsup: CD-ROM PDT 0x05 rejected (%d)", rc);

	/* Unsupported logical block size (256 B). */
	init_fake(d, 1024, 256u);
	rc = dtv_usb_msd_init(&m, &fake_ops, d, d->cbw_buf, d->cbw_bus, d->data_buf, d->data_bus,
			      sizeof(d->data_buf));
	check(rc == DTV_MSD_ENOTSUP, "unsup: 256 B sector rejected (%d)", rc);
	free(d);
}

int main(void)
{
	test_basic_512_and_multichunk();
	test_stall_and_error_recovery();
	test_over_2tb_read16();
	test_4k_native_sector_slicing();
	test_unsupported_devices();
	printf("%d checks, %d failed\n", checks_run, checks_failed);
	return checks_failed == 0 ? 0 : 1;
}
