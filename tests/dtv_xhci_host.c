/*
 * Host harness for iokit/Kernel/arm/dtv_xhci.c: a fake xHCI controller and a fake USB HID boot
 * keyboard behind one of its root ports.
 *
 * The fake gives the registers the semantics the driver depends on, after the xHCI
 * specification 1.2: the RW1C bits of PORTSC and USBSTS, HCRST and CNR that take time to clear,
 * Run/Stop and HCHalted, doorbells trapped in wr32, the command ring and the transfer rings
 * walked with their cycle bits and Link TRBs, an event ring that honours ERSTSZ and ERDP and
 * refuses to overrun it, an output device context written on Address Device, and port power,
 * reset and connect changes that raise Port Status Change events.  Its DMA memory is an arena
 * above 4 GiB, and the controller touches nothing outside the allocations the driver holds.
 * The arena has two views, as memory behind a cache that does not snoop: the CPU's, which the
 * driver writes, and the controller's, which only dma_to_device (CPU to controller) and
 * dma_from_device (controller to CPU) bring in step, range by range.  Time moves only through
 * delay_us.
 *
 * The keyboard is shaped like QEMU's usb-kbd (a full-speed boot keyboard, bMaxPacketSize0 8,
 * interrupt IN endpoint 0x81, 8-byte reports); it keeps its reports in a FIFO until a Normal
 * TRB is there to take them, as a device NAKs until the host polls.
 *
 * A composite device may hold a boot mouse beside the keyboard (an interface 3/1/2 and its
 * interrupt IN endpoint): the slot then has a second interrupt ring, the mouse its own FIFO of
 * reports of three or four bytes, taken by the TRBs of that ring.
 *
 * One line per check, and last "N checks, F failed".
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dtv_xhci.h"

/* ---- Checks ---------------------------------------------------------------------------- */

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

/* ---- The fake devices ------------------------------------------------------------------ */

#define FIFO_LEN 1024u
#define MREPORT_MAX 16u /* the longest mouse report the FIFO takes */

struct fake_dev {
	uint32_t speed; /* xHCI speed ID */
	uint8_t dev_desc[18];
	uint8_t cfg[256];
	size_t cfg_len;
	uint8_t kbd_iface;
	uint8_t ep_addr;
	bool stall_set_idle;
	/* Its boot mouse, when it holds one: the interface and its interrupt IN endpoint. */
	uint8_t mouse_iface;
	uint8_t mouse_ep_addr; /* 0: no mouse */
	bool mouse_stall_set_idle;
	/* State. */
	uint32_t slot;
	bool addressed; /* Address Device succeeded since the last reset of its port (U/§9.1.1) */
	uint8_t configuration;
	int protocol;
	int idle;
	uint32_t set_idle_count;
	uint32_t set_protocol_count;
	int mouse_protocol;
	int mouse_idle;
	uint32_t mouse_set_idle_count;
	uint32_t mouse_set_protocol_count;
	uint8_t fifo[FIFO_LEN][8];
	uint32_t head;
	uint32_t tail;
	/* The mouse's reports, each with its length: three or four bytes (H/App. B.2). */
	uint8_t mfifo[FIFO_LEN][MREPORT_MAX];
	uint8_t mlen[FIFO_LEN];
	uint32_t mhead;
	uint32_t mtail;
};

static uint32_t dev_mps0(const struct fake_dev *d)
{
	return d->speed >= DTV_XHCI_SPEED_SUPER ? 1u << d->dev_desc[7] : d->dev_desc[7];
}

/* The DCI of a device's boot mouse endpoint (xHCI 1.2, section 4.5.1: an IN endpoint n is 2n+1). */
static uint32_t mouse_dci(const struct fake_dev *d)
{
	return 2u * (d->mouse_ep_addr & 0x0fu) + 1u;
}

static void put_desc(struct fake_dev *d, const uint8_t *bytes, size_t len)
{
	memcpy(d->cfg + d->cfg_len, bytes, len);
	d->cfg_len += len;
	d->cfg[2] = (uint8_t)(d->cfg_len & 0xffu);
	d->cfg[3] = (uint8_t)(d->cfg_len >> 8);
}

/* A device: its device descriptor, then a configuration descriptor with nothing in it yet. */
static struct fake_dev *dev_new(uint32_t speed, uint8_t mps0, uint16_t vid, uint16_t pid)
{
	struct fake_dev *d = calloc(1, sizeof(*d));
	const uint8_t config[9] = {9, 2, 0, 0, 1, 1, 0, 0xa0, 50};

	d->speed = speed;
	d->protocol = -1;
	d->idle = -1;
	d->mouse_protocol = -1;
	d->mouse_idle = -1;
	d->dev_desc[0] = 18;
	d->dev_desc[1] = 1;
	d->dev_desc[2] = 0x00;
	d->dev_desc[3] = speed == DTV_XHCI_SPEED_HIGH ? 0x02 : 0x01; /* bcdUSB */
	d->dev_desc[7] = mps0;
	d->dev_desc[8] = (uint8_t)(vid & 0xffu);
	d->dev_desc[9] = (uint8_t)(vid >> 8);
	d->dev_desc[10] = (uint8_t)(pid & 0xffu);
	d->dev_desc[11] = (uint8_t)(pid >> 8);
	d->dev_desc[17] = 1; /* bNumConfigurations */
	put_desc(d, config, sizeof(config));
	return d;
}

static void add_interface(struct fake_dev *d, uint8_t number, uint8_t alt, uint8_t cls,
			  uint8_t subclass, uint8_t protocol)
{
	const uint8_t iface[9] = {9, 4, number, alt, 1, cls, subclass, protocol, 0};
	const uint8_t hid[9] = {9, 0x21, 0x11, 0x01, 0, 1, 0x22, 63, 0};

	put_desc(d, iface, sizeof(iface));
	if (cls == 3) {
		put_desc(d, hid, sizeof(hid));
	}
}

static void add_endpoint(struct fake_dev *d, uint8_t addr, uint8_t attr, uint16_t mps,
			 uint8_t interval)
{
	const uint8_t ep[7] = {7,	5, addr, attr, (uint8_t)(mps & 0xffu), (uint8_t)(mps >> 8),
			       interval};

	put_desc(d, ep, sizeof(ep));
}

/* A boot keyboard: one interface 3/1/1 and its interrupt IN endpoint 0x81 of 8 bytes. */
static struct fake_dev *kbd_new(uint32_t speed, uint8_t mps0, uint8_t interval)
{
	struct fake_dev *d = dev_new(speed, mps0, 0x0627, 0x0001);

	add_interface(d, 0, 0, 3, 1, 1);
	add_endpoint(d, 0x81, 0x03, 8, interval);
	d->kbd_iface = 0;
	d->ep_addr = 0x81;
	return d;
}

/* Give a device a boot mouse: an interface 3/1/2 and its interrupt IN endpoint. */
static void add_mouse(struct fake_dev *d, uint8_t number, uint8_t addr, uint16_t mps,
		      uint8_t interval)
{
	add_interface(d, number, 0, 3, 1, 2);
	add_endpoint(d, addr, 0x03, mps, interval);
	d->mouse_iface = number;
	d->mouse_ep_addr = addr;
}

/* A boot mouse: an interface 3/1/2, which is not a keyboard. */
static struct fake_dev *mouse_new(void)
{
	struct fake_dev *d = dev_new(DTV_XHCI_SPEED_FULL, 8, 0x0627, 0x0002);

	add_mouse(d, 0, 0x81, 4, 10);
	return d;
}

/*
 * A wireless transceiver as the board met one on 2026-12-14 (045e:0745, full speed), as the
 * kernel read its configuration (logs/uart_20261214-104013.log, +57.1 s): a boot keyboard on
 * its interface 0, a boot mouse on its interface 1, an HID interface of no subclass on its
 * interface 2.
 */
static struct fake_dev *receiver_new(void)
{
	struct fake_dev *d = dev_new(DTV_XHCI_SPEED_FULL, 8, 0x045e, 0x0745);

	add_interface(d, 0, 0, 3, 1, 1);
	add_endpoint(d, 0x81, 0x03, 8, 4);
	add_mouse(d, 1, 0x82, 10, 1);
	add_interface(d, 2, 0, 3, 0, 0);
	add_endpoint(d, 0x83, 0x03, 32, 1);
	d->kbd_iface = 0;
	d->ep_addr = 0x81;
	return d;
}

/* ---- The fake controller --------------------------------------------------------------- */

#define ARENA_SIZE (2u << 20)
#define ARENA_BUS 0x123400000ull /* above 4 GiB, so that the high halves are used */
#define MAX_ALLOCS 64u
#define MAX_PORTS 8u
#define MAX_SLOTS 64u
#define MAX_REQS 256u
#define MAX_KEYS 4096u
#define MAX_MOUSE 4096u
#define READ_LIMIT 20000000ull

struct fake_alloc {
	uint64_t bus;
	size_t size;
	bool live;
};

struct fake_ep {
	bool enabled;
	bool halted;
	uint64_t deq;
	uint32_t ccs;
	uint32_t mps;
	uint32_t wraps;
};

struct fake_slot {
	bool enabled;
	bool addressed;
	bool configured;
	uint32_t port;
	struct fake_ep ep[32];
	uint32_t doorbells; /* the targets rung, bit n for DCI n */
};

struct fake_port {
	bool usb3;
	struct fake_dev *dev;
	uint32_t sc;
	bool resetting;
	uint64_t reset_done_at;
};

struct fake_req {
	uint8_t type;
	uint8_t request;
	uint16_t value;
	uint16_t index;
	uint16_t length;
};

struct key_event {
	uint32_t page;
	uint32_t usage;
	int down;
};

/* What the driver told the host of a boot mouse report. */
struct mouse_event {
	int dx;
	int dy;
	int wheel;
	uint32_t buttons;
};

struct fake {
	/* What the controller is. */
	uint32_t caplength;
	uint32_t rtsoff;
	uint32_t dboff;
	uint32_t hciversion;
	uint32_t max_slots;
	uint32_t nports;
	uint32_t n_usb2;
	uint32_t scratchpads;
	bool csz;
	bool ppc;
	bool ac64;
	bool psc_on_run;
	bool commands_stuck;
	bool absent;
	uint32_t hcrst_us;
	uint32_t cnr_us;
	uint32_t halt_us;
	uint32_t port_reset_us;
	int alloc_fail_at;
	uint32_t next_slot;

	/* Time and memory. */
	uint64_t now;
	uint64_t delay_calls;
	uint64_t reads;
	uint8_t *arena;	   /* the CPU's view */
	uint8_t *dev_view; /* the controller's view */
	size_t arena_used;
	uint32_t bad_sync;
	struct fake_alloc allocs[MAX_ALLOCS];
	uint32_t nallocs;
	uint32_t bad_free;
	uint32_t bad_align;
	uint32_t bad_dma;
	uint32_t flushes_since_db;
	uint32_t db_without_flush;

	/* Registers. */
	uint32_t usbcmd;
	bool hcrst;
	uint32_t usbsts;
	uint32_t config;
	uint32_t crcr_lo;
	uint32_t crcr_hi;
	uint32_t dcbaap_lo;
	uint32_t dcbaap_hi;
	uint32_t iman;
	uint32_t imod;
	uint32_t erstsz;
	uint32_t erstba_lo;
	uint32_t erstba_hi;
	uint32_t erdp_lo;
	uint32_t erdp_hi;
	uint64_t hcrst_done_at;
	uint64_t cnr_done_at;
	uint64_t hch_at; /* when HCHalted changes as Run/Stop asked; 0: nothing pending */
	bool hch_target;
	bool running;
	bool erstsz_set;
	bool erdp_set;
	bool crcr_set;
	uint32_t erstba_early;
	uint32_t resets;
	uint32_t reset_while_running;
	uint32_t writes_during_cnr;
	uint32_t cap_writes;
	uint32_t config_while_running;

	/* What Run/Stop found. */
	uint32_t runs;
	bool run_ok;
	bool scratch_ok;
	uint32_t scratch_seen;

	/* Command ring. */
	uint64_t cr_deq;
	uint32_t cr_ccs;
	uint32_t cr_wraps;
	uint32_t commands;

	/* Event ring. */
	bool er_valid;
	uint64_t er_base[4];
	uint32_t er_size[4];
	uint32_t er_nseg;
	uint32_t er_seg;
	uint32_t er_idx;
	uint32_t er_pcs;
	uint32_t er_wraps;
	uint32_t er_bad;
	uint32_t events;
	uint32_t events_dropped;
	uint32_t ring_full;
	uint32_t irq_edges;

	/* Ports and slots. */
	struct fake_port port[MAX_PORTS + 1];
	struct fake_slot slot[MAX_SLOTS + 1];
	uint32_t ped_writes;
	uint32_t accidental_acks;
	uint32_t stale_acks;
	uint32_t power_offs;
	uint32_t powered_ports;
	uint32_t port_resets;

	/* What the commands carried. */
	struct {
		uint32_t count;
		uint32_t drop, add, entries, speed, port, ep_type, cerr, mps, dcs, avg;
		uint64_t deq;
		bool bsr;
		bool out_ok;
	} addr;
	struct {
		uint32_t count;
		uint32_t drop, add, mps;
	} eval;
	struct {
		uint32_t count;
		uint32_t drop, add, entries, dci, ep_type, cerr, mps, interval, dcs, avg, esit,
		    burst;
		uint64_t deq;
		bool dc;
	} cfgep;
	/* The endpoint above the first that the last Configure Endpoint added, if any. */
	struct {
		uint32_t n;
		uint32_t dci, ep_type, cerr, mps, interval, dcs, avg, esit, burst;
		uint64_t deq;
	} cfgep2;
	uint32_t enables;
	uint32_t disables;
	uint32_t bad_commands;
	uint32_t seq;
	uint32_t cfgep_seq;
	uint32_t setconf_seq;
	uint32_t
	    setconf_eps;    /* the DCIs enabled in the device's slot when SET_CONFIGURATION came */
	uint32_t ep_resets; /* Reset Endpoint commands */
	uint32_t tr_deqs;   /* Set TR Dequeue Pointer commands */

	/* Control transfers. */
	struct fake_req reqs[MAX_REQS];
	uint32_t nreqs;
	uint32_t ctl_bad;
	uint32_t req_before_address;
	uint32_t set_address_by_driver;
	uint32_t babbles;
	uint32_t stalls;

	/* Interrupt transfers. */
	uint32_t reports_delivered;
	uint32_t intr_bad;
	uint32_t db_bad;

	/* The mouse's interrupt transfers. */
	uint32_t mouse_delivered;
	uint32_t mouse_fail_at; /* the report the bus fails (0: none): a Babble, the endpoint Halted
				 */
	uint32_t mouse_over;	/* a report longer than the buffer of its TRB */

	/* What the driver told the host. */
	char log[32768];
	size_t log_len;
	uint32_t log_lines;
	uint32_t log_unprefixed;
	struct key_event keys[MAX_KEYS];
	uint32_t nkeys;
	struct mouse_event mev[MAX_MOUSE];
	uint32_t nmev;
};

static struct fake *fake_new(void)
{
	struct fake *f = calloc(1, sizeof(*f));
	uint32_t p;

	f->arena = calloc(1, ARENA_SIZE);
	f->dev_view = calloc(1, ARENA_SIZE);
	/* QEMU's qemu-xhci, as far as the driver can tell: xHCI 1.0, CAPLENGTH 0x40, runtime
	 * registers at 0x1000, doorbells at 0x2000, 64 slots, 4 USB2 ports then 4 USB3 ports. */
	f->caplength = 0x40;
	f->rtsoff = 0x1000;
	f->dboff = 0x2000;
	f->hciversion = 0x0100;
	f->max_slots = 64;
	f->nports = 8;
	f->n_usb2 = 4;
	f->ac64 = true;
	f->hcrst_us = 300;
	f->cnr_us = 700;
	f->halt_us = 1000;
	f->port_reset_us = 10000;
	f->alloc_fail_at = -1;
	f->next_slot = 1;
	/* Left running by whatever ran before. */
	f->usbcmd = DTV_XHCI_CMD_RS;
	f->running = true;
	for (p = 1; p <= MAX_PORTS; p++) {
		f->port[p].usb3 = p > f->n_usb2;
		f->port[p].sc = DTV_XHCI_PORTSC_PP;
	}
	return f;
}

static void fake_free(struct fake *f)
{
	uint32_t p;

	for (p = 1; p <= MAX_PORTS; p++) {
		free(f->port[p].dev);
	}
	free(f->arena);
	free(f->dev_view);
	free(f);
}

static struct fake_alloc *find_alloc(struct fake *f, uint64_t bus, size_t len)
{
	uint32_t i;

	for (i = 0; i < f->nallocs; i++) {
		struct fake_alloc *a = &f->allocs[i];

		if (a->live && bus >= a->bus && bus + len <= a->bus + a->size) {
			return a;
		}
	}
	return NULL;
}

/* What the controller reads or writes: only inside a live allocation of the driver. */
static void *bus_ptr(struct fake *f, uint64_t bus, size_t len)
{
	if (find_alloc(f, bus, len) == NULL) {
		f->bad_dma++;
		return NULL;
	}
	return f->dev_view + (bus - ARENA_BUS);
}

static uint64_t rd64(const uint32_t *w)
{
	return (uint64_t)w[0] | ((uint64_t)w[1] << 32);
}

/* ---- Ports ----------------------------------------------------------------------------- */

static void event(struct fake *f, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3);

static void port_notify(struct fake *f, uint32_t n, uint32_t bits)
{
	struct fake_port *p = &f->port[n];
	uint32_t newly = bits & ~p->sc;

	if (newly == 0) {
		return; /* events come on a change bit that goes from 0 to 1 */
	}
	p->sc |= bits;
	f->usbsts |= DTV_XHCI_STS_PCD;
	if (f->running) {
		event(f, n << 24, 0, DTV_XHCI_CC_SUCCESS << 24,
		      DTV_XHCI_TRB_TYPE(DTV_XHCI_TRB_PORT_EVT));
	}
}

static void port_connect(struct fake *f, uint32_t n)
{
	struct fake_port *p = &f->port[n];

	if (p->dev == NULL || (p->sc & DTV_XHCI_PORTSC_PP) == 0) {
		return;
	}
	p->sc &= ~DTV_XHCI_PORTSC_SPEED_MASK;
	/* A USB2 port sees a high-speed device as full speed until the reset's chirp. */
	p->sc |=
	    DTV_XHCI_PORTSC_CCS |
	    ((p->dev->speed == DTV_XHCI_SPEED_HIGH ? DTV_XHCI_SPEED_FULL : p->dev->speed) << 10);
	if (p->usb3) {
		p->sc |= DTV_XHCI_PORTSC_PED; /* a USB3 port enables itself (U0) */
	}
	port_notify(f, n, DTV_XHCI_PORTSC_CSC);
}

static void plug(struct fake *f, uint32_t n, struct fake_dev *d)
{
	f->port[n].dev = d;
	port_connect(f, n);
}

static struct fake_dev *unplug(struct fake *f, uint32_t n)
{
	struct fake_port *p = &f->port[n];
	struct fake_dev *d = p->dev;

	p->dev = NULL;
	p->resetting = false;
	p->sc &= ~(DTV_XHCI_PORTSC_CCS | DTV_XHCI_PORTSC_PED | DTV_XHCI_PORTSC_PR |
		   DTV_XHCI_PORTSC_SPEED_MASK);
	port_notify(f, n, DTV_XHCI_PORTSC_CSC);
	if (d != NULL) {
		d->slot = 0;
		d->addressed = false;
		d->head = d->tail = 0;
		d->mhead = d->mtail = 0;
		d->configuration = 0;
	}
	return d;
}

static void port_tick(struct fake *f, uint32_t n)
{
	struct fake_port *p = &f->port[n];

	if (!p->resetting || f->now < p->reset_done_at) {
		return;
	}
	p->resetting = false;
	p->sc &= ~DTV_XHCI_PORTSC_PR;
	if (p->dev != NULL) {
		p->sc &= ~DTV_XHCI_PORTSC_SPEED_MASK;
		p->sc |= DTV_XHCI_PORTSC_PED | (p->dev->speed << 10);
		p->dev->addressed = false; /* the reset puts the device back in its default state */
	}
	port_notify(f, n, DTV_XHCI_PORTSC_PRC);
}

static void port_write(struct fake *f, uint32_t n, uint32_t val)
{
	struct fake_port *p = &f->port[n];
	uint32_t change = val & DTV_XHCI_PORTSC_CHANGE;
	bool action =
	    (val & (DTV_XHCI_PORTSC_PR | DTV_XHCI_PORTSC_WPR)) != 0 ||
	    (f->ppc && (val & DTV_XHCI_PORTSC_PP) != 0 && (p->sc & DTV_XHCI_PORTSC_PP) == 0);

	if ((val & DTV_XHCI_PORTSC_PED) != 0) {
		f->ped_writes++; /* PED is RW1CS: a 1 disables the port */
		p->sc &= ~DTV_XHCI_PORTSC_PED;
	}
	if (change != 0 && action) {
		f->accidental_acks++; /* an action and an acknowledgement in one write */
	}
	if ((change & ~p->sc) != 0) {
		f->stale_acks++; /* a 1 written to a change bit that is not set */
	}
	p->sc &= ~change;
	if (f->ppc) {
		if ((val & DTV_XHCI_PORTSC_PP) == 0 && (p->sc & DTV_XHCI_PORTSC_PP) != 0) {
			f->power_offs++;
			p->sc = 0;
			return;
		}
		if ((val & DTV_XHCI_PORTSC_PP) != 0 && (p->sc & DTV_XHCI_PORTSC_PP) == 0) {
			p->sc |= DTV_XHCI_PORTSC_PP;
			f->powered_ports++;
			port_connect(f, n);
		}
	}
	if ((val & DTV_XHCI_PORTSC_PR) != 0 && (p->sc & DTV_XHCI_PORTSC_PP) != 0) {
		f->port_resets++;
		p->sc &= ~DTV_XHCI_PORTSC_PED;
		p->sc |= DTV_XHCI_PORTSC_PR;
		p->resetting = true;
		p->reset_done_at = f->now + f->port_reset_us;
	}
}

/* ---- Events ---------------------------------------------------------------------------- */

static void event(struct fake *f, uint32_t d0, uint32_t d1, uint32_t d2, uint32_t d3)
{
	uint64_t at;
	uint64_t next;
	uint64_t erdp;
	uint32_t seg;
	uint32_t idx;
	uint32_t *t;
	bool was_pending;
	bool wrapped = false;

	if (!f->running || !f->er_valid) {
		f->events_dropped++;
		return;
	}
	at = f->er_base[f->er_seg] + 16u * f->er_idx;
	seg = f->er_seg;
	idx = f->er_idx + 1;
	if (idx == f->er_size[seg]) {
		idx = 0;
		seg++;
		if (seg == f->er_nseg) {
			seg = 0;
			wrapped = true; /* past the last segment: the producer cycle toggles */
		}
	}
	next = f->er_base[seg] + 16u * idx;
	erdp = (((uint64_t)f->erdp_hi << 32) | f->erdp_lo) & ~0xfull;
	if (next == erdp) {
		f->ring_full++; /* the ring is full: the event is not written */
		return;
	}
	t = bus_ptr(f, at, 16);
	if (t == NULL) {
		f->er_bad++;
		return;
	}
	t[0] = d0;
	t[1] = d1;
	t[2] = d2;
	t[3] = (d3 & ~DTV_XHCI_TRB_CYCLE) | f->er_pcs;
	f->er_idx = idx;
	f->er_seg = seg;
	if (wrapped) {
		f->er_pcs ^= 1;
		f->er_wraps++;
	}
	f->events++;
	was_pending = (f->iman & DTV_XHCI_IMAN_IP) != 0;
	f->iman |= DTV_XHCI_IMAN_IP;
	f->usbsts |= DTV_XHCI_STS_EINT;
	f->erdp_lo |= DTV_XHCI_ERDP_EHB;
	if (!was_pending && (f->iman & DTV_XHCI_IMAN_IE) != 0 &&
	    (f->usbcmd & DTV_XHCI_CMD_INTE) != 0) {
		f->irq_edges++;
	}
}

static void transfer_event(struct fake *f, uint64_t at, uint32_t cc, uint32_t residual,
			   uint32_t dci, uint32_t slot)
{
	event(f, (uint32_t)at, (uint32_t)(at >> 32), (cc << 24) | (residual & 0xffffffu),
	      DTV_XHCI_TRB_TYPE(DTV_XHCI_TRB_TRANSFER_EVT) | (dci << 16) | (slot << 24));
}

static void command_event(struct fake *f, uint64_t at, uint32_t cc, uint32_t slot)
{
	event(f, (uint32_t)at, (uint32_t)(at >> 32), cc << 24,
	      DTV_XHCI_TRB_TYPE(DTV_XHCI_TRB_COMMAND_EVT) | (slot << 24));
}

/* The event ring segment table, read when ERSTBA's high half is written (as QEMU does). */
static void er_reset(struct fake *f)
{
	uint64_t base = (((uint64_t)f->erstba_hi << 32) | f->erstba_lo) & ~0x3full;
	uint32_t n = f->erstsz & 0xffff;
	uint32_t i;
	const uint32_t *e;

	f->er_valid = false;
	if (!f->erstsz_set || !f->erdp_set) {
		f->erstba_early++;
	}
	if (n == 0 || n > 4) {
		f->er_bad++;
		return;
	}
	e = bus_ptr(f, base, 16u * n);
	if (e == NULL) {
		f->er_bad++;
		return;
	}
	for (i = 0; i < n; i++) {
		f->er_base[i] = rd64(&e[4 * i]) & ~0x3full;
		f->er_size[i] = e[4 * i + 2] & 0xffff;
		if (f->er_size[i] < 16 || f->er_size[i] > 4096 ||
		    bus_ptr(f, f->er_base[i], 16u * f->er_size[i]) == NULL) {
			f->er_bad++;
			return;
		}
	}
	f->er_nseg = n;
	f->er_seg = 0;
	f->er_idx = 0;
	f->er_pcs = 1;
	f->er_valid = true;
}

/* ---- Reset and run --------------------------------------------------------------------- */

static void do_reset(struct fake *f)
{
	uint32_t p;

	f->resets++;
	f->hcrst = true;
	f->hcrst_done_at = f->now + f->hcrst_us;
	f->cnr_done_at = f->now + f->cnr_us;
	f->usbcmd = 0;
	f->usbsts = DTV_XHCI_STS_HCH | DTV_XHCI_STS_CNR;
	f->hch_at = 0;
	f->running = false;
	f->config = 0;
	f->crcr_lo = f->crcr_hi = 0;
	f->dcbaap_lo = f->dcbaap_hi = 0;
	f->iman = 0;
	f->imod = 4000;
	f->erstsz = 0;
	f->erstba_lo = f->erstba_hi = 0;
	f->erdp_lo = f->erdp_hi = 0;
	f->er_valid = false;
	f->erstsz_set = f->erdp_set = f->crcr_set = false;
	memset(f->slot, 0, sizeof(f->slot));
	for (p = 1; p <= f->nports; p++) {
		struct fake_port *port = &f->port[p];

		port->resetting = false;
		port->sc = f->ppc ? 0 : DTV_XHCI_PORTSC_PP;
		if (port->dev != NULL) {
			port->dev->slot = 0;
			port_connect(f, p); /* CSC set; no event: the controller is halted */
		}
	}
}

static void tick(struct fake *f)
{
	uint32_t p;

	if (f->hcrst && f->now >= f->hcrst_done_at) {
		f->hcrst = false;
	}
	if ((f->usbsts & DTV_XHCI_STS_CNR) != 0 && f->now >= f->cnr_done_at) {
		f->usbsts &= ~DTV_XHCI_STS_CNR;
	}
	if (f->hch_at != 0 && f->now >= f->hch_at) {
		f->hch_at = 0;
		if (f->hch_target) {
			f->usbsts |= DTV_XHCI_STS_HCH;
		} else {
			f->usbsts &= ~DTV_XHCI_STS_HCH;
		}
	}
	for (p = 1; p <= f->nports; p++) {
		port_tick(f, p);
	}
}

/* Run/Stop set: what the controller needs to have been given (xHCI 1.2, section 4.2). */
static void start_run(struct fake *f)
{
	uint64_t dcbaap = ((uint64_t)f->dcbaap_hi << 32) | f->dcbaap_lo;
	uint32_t slots_en = f->config & 0xff;
	const uint32_t *dcbaa;
	uint32_t p;

	f->runs++;
	dcbaa = bus_ptr(f, dcbaap, 8u * (slots_en + 1u));
	f->run_ok = dcbaa != NULL && (dcbaap & 0x3f) == 0 && f->crcr_set && f->er_valid &&
		    slots_en >= 1 && slots_en <= f->max_slots;
	f->scratch_ok = f->scratchpads == 0;
	f->scratch_seen = 0;
	if (dcbaa != NULL && f->scratchpads != 0) {
		const uint32_t *array = bus_ptr(f, rd64(dcbaa) & ~0x3full, 8u * f->scratchpads);
		uint32_t i;
		uint32_t j;

		f->scratch_ok = array != NULL && (rd64(dcbaa) & 0x3f) == 0;
		for (i = 0; array != NULL && i < f->scratchpads; i++) {
			uint64_t buf = rd64(&array[2 * i]);

			if ((buf & 0xfff) != 0 || bus_ptr(f, buf, 4096) == NULL) {
				f->scratch_ok = false;
			}
			for (j = 0; j < i; j++) {
				if (rd64(&array[2 * j]) == buf) {
					f->scratch_ok = false;
				}
			}
			f->scratch_seen++;
		}
	}
	f->running = true;
	f->hch_target = false;
	f->hch_at = f->now + 500;
	if (f->psc_on_run) {
		for (p = 1; p <= f->nports; p++) {
			if ((f->port[p].sc & DTV_XHCI_PORTSC_CHANGE) != 0) {
				event(f, p << 24, 0, DTV_XHCI_CC_SUCCESS << 24,
				      DTV_XHCI_TRB_TYPE(DTV_XHCI_TRB_PORT_EVT));
			}
		}
	}
}

/* ---- Rings ----------------------------------------------------------------------------- */

/* The TRB at *deq when the controller owns it, Link TRBs followed (and their cycle toggled). */
static uint32_t *ring_next(struct fake *f, uint64_t *deq, uint32_t *ccs, uint32_t *wraps)
{
	int hops;

	for (hops = 0; hops < 4; hops++) {
		uint32_t *t = bus_ptr(f, *deq, 16);

		if (t == NULL || (t[3] & DTV_XHCI_TRB_CYCLE) != *ccs) {
			return NULL;
		}
		if (DTV_XHCI_TRB_GET_TYPE(t[3]) != DTV_XHCI_TRB_LINK) {
			return t;
		}
		*deq = rd64(t) & ~0xfull;
		if ((t[3] & DTV_XHCI_TRB_TC) != 0) {
			*ccs ^= 1;
			if (wraps != NULL) {
				(*wraps)++;
			}
		}
	}
	return NULL;
}

/* How many Normal TRBs of `len` bytes with IOC the controller owns on a ring. */
static uint32_t count_owned_len(struct fake *f, const struct fake_ep *ep, uint32_t len,
				uint32_t *bad)
{
	uint64_t deq = ep->deq;
	uint32_t ccs = ep->ccs;
	uint32_t n = 0;
	uint32_t *t;

	while (n < 64 && (t = ring_next(f, &deq, &ccs, NULL)) != NULL) {
		if (DTV_XHCI_TRB_GET_TYPE(t[3]) != DTV_XHCI_TRB_NORMAL ||
		    (t[3] & DTV_XHCI_TRB_IOC) == 0 || (t[2] & 0x1ffff) != len) {
			(*bad)++;
		}
		n++;
		deq += 16;
	}
	return n;
}

static uint32_t count_owned(struct fake *f, const struct fake_ep *ep, uint32_t *bad)
{
	return count_owned_len(f, ep, DTV_XHCI_REPORT_LEN, bad);
}

/* ---- Commands -------------------------------------------------------------------------- */

static uint32_t expected_interval(uint32_t speed, uint8_t binterval)
{
	if (speed == DTV_XHCI_SPEED_FULL || speed == DTV_XHCI_SPEED_LOW) {
		/* floor(log2(bInterval * 8)) by the highest bit set, within 3..10. */
		uint32_t v = (uint32_t)binterval * 8u;
		uint32_t e = 31u - (uint32_t)__builtin_clz(v);

		return e < 3 ? 3 : (e > 10 ? 10 : e);
	}
	return binterval - 1u;
}

static uint32_t *ctx(struct fake *f, uint32_t *base, uint32_t index)
{
	return base + (f->csz ? 16u : 8u) * index;
}

static uint32_t cmd_address(struct fake *f, const uint32_t *t, uint32_t s)
{
	struct fake_slot *sl = &f->slot[s];
	uint32_t csz = f->csz ? 64u : 32u;
	uint32_t *in;
	uint32_t *dcbaa;
	uint32_t *out;
	uint32_t *sc;
	uint32_t *ep0;
	uint64_t out_bus;
	struct fake_dev *d;

	if (s == 0 || s > f->max_slots || !sl->enabled) {
		return DTV_XHCI_CC_SLOT_NOT_ENABLED;
	}
	in = bus_ptr(f, rd64(t) & ~0xfull, 33u * csz);
	if (in == NULL || (rd64(t) & 0xf) != 0) {
		return DTV_XHCI_CC_TRB;
	}
	sc = ctx(f, in, 1);
	ep0 = ctx(f, in, 2);
	f->addr.count++;
	f->addr.bsr = (t[3] & DTV_XHCI_TRB_BSR) != 0;
	f->addr.drop = in[0];
	f->addr.add = in[1];
	f->addr.entries = sc[0] >> 27;
	f->addr.speed = (sc[0] >> 20) & 0xf;
	f->addr.port = (sc[1] >> 16) & 0xff;
	f->addr.ep_type = (ep0[1] >> 3) & 7;
	f->addr.cerr = (ep0[1] >> 1) & 3;
	f->addr.mps = ep0[1] >> 16;
	f->addr.dcs = ep0[2] & 1;
	f->addr.deq = rd64(&ep0[2]) & ~0xfull;
	f->addr.avg = ep0[4] & 0xffff;
	/* QEMU refuses any other flags for Address Device: A0 and A1, nothing dropped. */
	if (f->addr.drop != 0 || f->addr.add != 3 || f->addr.port == 0 ||
	    f->addr.port > f->nports) {
		return DTV_XHCI_CC_PARAMETER;
	}
	d = f->port[f->addr.port].dev;
	if (d == NULL || (f->port[f->addr.port].sc & DTV_XHCI_PORTSC_PED) == 0) {
		return DTV_XHCI_CC_CONTEXT_STATE;
	}
	/*
	 * A device takes SET_ADDRESS only in its default state. One that a probe addressed stays
	 * addressed after its slot is disabled, and answers nothing to the request at address 0:
	 * the board ends the second Address Device with a USB Transaction Error (2026-12-14).
	 */
	if (d->addressed && (t[3] & DTV_XHCI_TRB_BSR) == 0) {
		return DTV_XHCI_CC_TRANSACTION;
	}
	dcbaa = bus_ptr(f, (((uint64_t)f->dcbaap_hi << 32) | f->dcbaap_lo) + 8u * s, 8);
	out_bus = dcbaa != NULL ? rd64(dcbaa) : 0;
	out = out_bus != 0 && (out_bus & 0x3f) == 0 ? bus_ptr(f, out_bus, 32u * csz) : NULL;
	f->addr.out_ok = out != NULL;
	if (out == NULL) {
		return DTV_XHCI_CC_PARAMETER;
	}
	/* The output device context: the slot Addressed (2) at the slot number as address, the
	 * default control endpoint Running (1). */
	memset(out, 0, 32u * csz);
	memcpy(ctx(f, out, 0), sc, csz);
	memcpy(ctx(f, out, 1), ep0, csz);
	ctx(f, out, 0)[3] = (2u << 27) | s;
	ctx(f, out, 1)[0] = (ctx(f, out, 1)[0] & ~7u) | 1u;
	sl->addressed = true;
	sl->port = f->addr.port;
	sl->ep[1].enabled = true;
	sl->ep[1].halted = false;
	sl->ep[1].deq = f->addr.deq;
	sl->ep[1].ccs = f->addr.dcs;
	sl->ep[1].mps = f->addr.mps;
	d->slot = s;
	d->addressed = true;
	return DTV_XHCI_CC_SUCCESS;
}

static uint32_t cmd_evaluate(struct fake *f, const uint32_t *t, uint32_t s)
{
	struct fake_slot *sl = &f->slot[s];
	uint32_t csz = f->csz ? 64u : 32u;
	uint32_t *in;

	if (s == 0 || s > f->max_slots || !sl->enabled || !sl->addressed) {
		return DTV_XHCI_CC_SLOT_NOT_ENABLED;
	}
	in = bus_ptr(f, rd64(t) & ~0xfull, 33u * csz);
	if (in == NULL) {
		return DTV_XHCI_CC_TRB;
	}
	f->eval.count++;
	f->eval.drop = in[0];
	f->eval.add = in[1];
	f->eval.mps = ctx(f, in, 2)[1] >> 16;
	if (f->eval.drop != 0 || (f->eval.add & ~3u) != 0) {
		return DTV_XHCI_CC_PARAMETER;
	}
	if ((f->eval.add & 2u) != 0) {
		sl->ep[1].mps = f->eval.mps; /* the dequeue pointer is not evaluated */
	}
	return DTV_XHCI_CC_SUCCESS;
}

static uint32_t cmd_configure(struct fake *f, const uint32_t *t, uint32_t s)
{
	struct fake_slot *sl = &f->slot[s];
	uint32_t csz = f->csz ? 64u : 32u;
	uint32_t *in;
	uint32_t *e;
	uint32_t dci;
	struct fake_dev *d;

	if (s == 0 || s > f->max_slots || !sl->enabled || !sl->addressed) {
		return DTV_XHCI_CC_SLOT_NOT_ENABLED;
	}
	in = bus_ptr(f, rd64(t) & ~0xfull, 33u * csz);
	if (in == NULL) {
		return DTV_XHCI_CC_TRB;
	}
	f->cfgep.count++;
	f->cfgep.dc = (t[3] & (1u << 9)) != 0;
	f->cfgep.drop = in[0];
	f->cfgep.add = in[1];
	f->cfgep.entries = ctx(f, in, 1)[0] >> 27;
	/* QEMU wants A0 and not A1, nothing of A0 and A1 dropped. */
	if ((f->cfgep.drop & 3u) != 0 || (f->cfgep.add & 3u) != 1u || f->cfgep.dc) {
		return DTV_XHCI_CC_PARAMETER;
	}
	for (dci = 2; dci < 32; dci++) {
		if ((f->cfgep.add & (1u << dci)) != 0) {
			break;
		}
	}
	if (dci == 32) {
		return DTV_XHCI_CC_PARAMETER;
	}
	e = ctx(f, in, dci + 1);
	f->cfgep.dci = dci;
	f->cfgep.interval = (e[0] >> 16) & 0xff;
	f->cfgep.cerr = (e[1] >> 1) & 3;
	f->cfgep.ep_type = (e[1] >> 3) & 7;
	f->cfgep.burst = (e[1] >> 8) & 0xff;
	f->cfgep.mps = e[1] >> 16;
	f->cfgep.dcs = e[2] & 1;
	f->cfgep.deq = rd64(&e[2]) & ~0xfull;
	f->cfgep.avg = e[4] & 0xffff;
	f->cfgep.esit = e[4] >> 16;
	d = f->port[sl->port].dev;
	if (d == NULL || bus_ptr(f, f->cfgep.deq, 16) == NULL) {
		return DTV_XHCI_CC_PARAMETER;
	}
	sl->ep[dci].enabled = true;
	sl->ep[dci].halted = false;
	sl->ep[dci].deq = f->cfgep.deq;
	sl->ep[dci].ccs = f->cfgep.dcs;
	sl->ep[dci].mps = f->cfgep.mps;
	sl->ep[dci].wraps = 0;
	/*
	 * Each endpoint above the first that the Add flags name (xHCI 1.2, section 4.3.5: one
	 * command adds as many as it names), with its own ring: what a device that holds a boot
	 * mouse beside its keyboard adds.
	 */
	f->cfgep2.n = 0;
	for (dci++; dci < 32; dci++) {
		if ((f->cfgep.add & (1u << dci)) == 0) {
			continue;
		}
		e = ctx(f, in, dci + 1);
		f->cfgep2.n++;
		f->cfgep2.dci = dci;
		f->cfgep2.interval = (e[0] >> 16) & 0xff;
		f->cfgep2.cerr = (e[1] >> 1) & 3;
		f->cfgep2.ep_type = (e[1] >> 3) & 7;
		f->cfgep2.burst = (e[1] >> 8) & 0xff;
		f->cfgep2.mps = e[1] >> 16;
		f->cfgep2.dcs = e[2] & 1;
		f->cfgep2.deq = rd64(&e[2]) & ~0xfull;
		f->cfgep2.avg = e[4] & 0xffff;
		f->cfgep2.esit = e[4] >> 16;
		if (bus_ptr(f, f->cfgep2.deq, 16) == NULL) {
			return DTV_XHCI_CC_PARAMETER;
		}
		sl->ep[dci].enabled = true;
		sl->ep[dci].halted = false;
		sl->ep[dci].deq = f->cfgep2.deq;
		sl->ep[dci].ccs = f->cfgep2.dcs;
		sl->ep[dci].mps = f->cfgep2.mps;
		sl->ep[dci].wraps = 0;
	}
	sl->configured = true;
	f->cfgep_seq = ++f->seq;
	return DTV_XHCI_CC_SUCCESS;
}

static void commands(struct fake *f)
{
	int n;

	if (f->commands_stuck) {
		return;
	}
	for (n = 0; n < 256; n++) {
		uint32_t *t = ring_next(f, &f->cr_deq, &f->cr_ccs, &f->cr_wraps);
		uint64_t at = f->cr_deq;
		uint32_t s;
		uint32_t cc = DTV_XHCI_CC_TRB;
		uint32_t slot_out;

		if (t == NULL) {
			return;
		}
		f->cr_deq += 16;
		f->commands++;
		s = DTV_XHCI_TRB_GET_SLOT(t[3]);
		slot_out = s;
		switch (DTV_XHCI_TRB_GET_TYPE(t[3])) {
		case DTV_XHCI_TRB_ENABLE_SLOT: {
			uint32_t slots_en = f->config & 0xff;
			uint32_t i;

			f->enables++;
			cc = DTV_XHCI_CC_NO_SLOTS;
			slot_out = 0;
			for (i = 0; i < slots_en; i++) {
				uint32_t c = (f->next_slot - 1 + i) % slots_en + 1;

				if (!f->slot[c].enabled) {
					memset(&f->slot[c], 0, sizeof(f->slot[c]));
					f->slot[c].enabled = true;
					cc = DTV_XHCI_CC_SUCCESS;
					slot_out = c;
					break;
				}
			}
			break;
		}
		case DTV_XHCI_TRB_DISABLE_SLOT:
			if (s == 0 || s > f->max_slots || !f->slot[s].enabled) {
				cc = DTV_XHCI_CC_SLOT_NOT_ENABLED;
				break;
			}
			if (f->slot[s].port != 0 && f->port[f->slot[s].port].dev != NULL &&
			    f->port[f->slot[s].port].dev->slot == s) {
				f->port[f->slot[s].port].dev->slot = 0;
			}
			memset(&f->slot[s], 0, sizeof(f->slot[s]));
			f->disables++;
			cc = DTV_XHCI_CC_SUCCESS;
			break;
		case DTV_XHCI_TRB_ADDRESS_DEVICE:
			cc = cmd_address(f, t, s);
			break;
		case DTV_XHCI_TRB_EVALUATE_CTX:
			cc = cmd_evaluate(f, t, s);
			break;
		case DTV_XHCI_TRB_NOOP_CMD:
			cc = DTV_XHCI_CC_SUCCESS;
			break;
		case DTV_XHCI_TRB_CONFIGURE_EP:
			cc = cmd_configure(f, t, s);
			break;
		case DTV_XHCI_TRB_RESET_EP: {
			/* xHCI 1.2, section 4.6.8: a Halted endpoint becomes Stopped. */
			uint32_t dci = DTV_XHCI_TRB_GET_EP(t[3]);

			f->ep_resets++;
			cc = s == 0 || s > f->max_slots || dci == 0 || dci > 31
				 ? DTV_XHCI_CC_SLOT_NOT_ENABLED
				 : DTV_XHCI_CC_SUCCESS;
			if (cc == DTV_XHCI_CC_SUCCESS) {
				f->slot[s].ep[dci].halted = false;
			}
			break;
		}
		case DTV_XHCI_TRB_SET_TR_DEQ: {
			uint32_t dci = DTV_XHCI_TRB_GET_EP(t[3]);
			uint64_t deq = rd64(t) & ~0xfull;

			f->tr_deqs++;
			cc = s == 0 || s > f->max_slots || dci == 0 || dci > 31 ||
				     bus_ptr(f, deq, 16) == NULL
				 ? DTV_XHCI_CC_TRB
				 : DTV_XHCI_CC_SUCCESS;
			if (cc == DTV_XHCI_CC_SUCCESS) {
				f->slot[s].ep[dci].deq = deq;
				f->slot[s].ep[dci].ccs = (uint32_t)(t[0] & 1u);
			}
			break;
		}
		default:
			f->bad_commands++;
			break;
		}
		command_event(f, at, cc, slot_out);
	}
}

/* ---- Control and interrupt transfers --------------------------------------------------- */

/* The device's answer to a request: bytes for an IN data stage, 0, or -1 for a STALL. */
static int dev_request(struct fake *f, struct fake_dev *d, const struct fake_req *r, uint8_t *buf)
{
	uint32_t i;

	if (f->nreqs < MAX_REQS) {
		f->reqs[f->nreqs++] = *r;
	}
	if (d->slot == 0) {
		f->req_before_address++;
	}
	if (r->type == 0x80 && r->request == DTV_USB_REQ_GET_DESCRIPTOR) {
		const uint8_t *src = NULL;
		size_t len = 0;

		if ((r->value >> 8) == DTV_USB_DT_DEVICE) {
			src = d->dev_desc;
			len = sizeof(d->dev_desc);
		} else if ((r->value >> 8) == DTV_USB_DT_CONFIG && (r->value & 0xff) == 0) {
			src = d->cfg;
			len = d->cfg_len;
		}
		if (src == NULL) {
			return -1;
		}
		len = len < r->length ? len : r->length;
		if (buf != NULL) {
			memcpy(buf, src, len);
		}
		return (int)len;
	}
	if (r->type == 0x00 && r->request == DTV_USB_REQ_SET_CONFIGURATION) {
		if (r->value != d->cfg[5] && r->value != 0) {
			return -1;
		}
		d->configuration = (uint8_t)r->value;
		f->setconf_seq = ++f->seq;
		f->setconf_eps = 0;
		for (i = 1; i < 32; i++) {
			f->setconf_eps |= f->slot[d->slot].ep[i].enabled ? 1u << i : 0u;
		}
		return 0;
	}
	if (r->type == 0x00 && r->request == DTV_USB_REQ_SET_ADDRESS) {
		f->set_address_by_driver++; /* the controller does this on Address Device */
		return -1;
	}
	if (r->type == 0x21 && r->request == DTV_HID_REQ_SET_PROTOCOL && r->index == d->kbd_iface &&
	    r->value <= 1) {
		d->protocol = r->value;
		d->set_protocol_count++;
		return 0;
	}
	if (r->type == 0x21 && r->request == DTV_HID_REQ_SET_IDLE && r->index == d->kbd_iface &&
	    !d->stall_set_idle) {
		d->idle = r->value >> 8;
		d->set_idle_count++;
		return 0;
	}
	/* The same requests to the interface of its boot mouse. */
	if (r->type == 0x21 && r->request == DTV_HID_REQ_SET_PROTOCOL &&
	    r->index == d->mouse_iface && d->mouse_ep_addr != 0 && r->value <= 1) {
		d->mouse_protocol = r->value;
		d->mouse_set_protocol_count++;
		return 0;
	}
	if (r->type == 0x21 && r->request == DTV_HID_REQ_SET_IDLE && r->index == d->mouse_iface &&
	    d->mouse_ep_addr != 0 && !d->mouse_stall_set_idle) {
		d->mouse_idle = r->value >> 8;
		d->mouse_set_idle_count++;
		return 0;
	}
	return -1;
}

static void ep0_doorbell(struct fake *f, uint32_t s)
{
	struct fake_slot *sl = &f->slot[s];
	struct fake_ep *ep = &sl->ep[1];
	int guard;

	for (guard = 0; guard < 16; guard++) {
		uint64_t start_deq = ep->deq;
		uint32_t start_ccs = ep->ccs;
		uint32_t *setup;
		uint32_t *data = NULL;
		uint32_t *status;
		uint64_t data_at = 0;
		uint64_t status_at;
		struct fake_req r;
		struct fake_dev *d;
		bool in;
		uint32_t trt;
		uint8_t *buf = NULL;
		int n;

		if (ep->halted) {
			f->db_bad++;
			return;
		}
		setup = ring_next(f, &ep->deq, &ep->ccs, NULL);
		if (setup == NULL) {
			return;
		}
		if (DTV_XHCI_TRB_GET_TYPE(setup[3]) != DTV_XHCI_TRB_SETUP) {
			f->ctl_bad++;
			ep->deq += 16;
			continue;
		}
		r.type = (uint8_t)(setup[0] & 0xff);
		r.request = (uint8_t)((setup[0] >> 8) & 0xff);
		r.value = (uint16_t)(setup[0] >> 16);
		r.index = (uint16_t)(setup[1] & 0xffff);
		r.length = (uint16_t)(setup[1] >> 16);
		in = (r.type & 0x80) != 0;
		trt = r.length == 0 ? DTV_XHCI_TRT_NO_DATA
				    : (in ? DTV_XHCI_TRT_IN : DTV_XHCI_TRT_OUT);
		if ((setup[3] & DTV_XHCI_TRB_IDT) == 0 || (setup[2] & 0x1ffff) != 8 ||
		    ((setup[3] >> 16) & 3) != trt) {
			f->ctl_bad++;
		}
		ep->deq += 16;
		if (r.length != 0) {
			data = ring_next(f, &ep->deq, &ep->ccs, NULL);
			data_at = ep->deq;
			if (data == NULL || DTV_XHCI_TRB_GET_TYPE(data[3]) != DTV_XHCI_TRB_DATA) {
				f->ctl_bad++; /* a TD rung before it was whole */
				ep->deq = start_deq;
				ep->ccs = start_ccs;
				return;
			}
			if (((data[3] & DTV_XHCI_TRB_DIR_IN) != 0) != in ||
			    (data[2] & 0x1ffff) != r.length) {
				f->ctl_bad++;
			}
			buf = bus_ptr(f, rd64(data), r.length);
			ep->deq += 16;
		}
		status = ring_next(f, &ep->deq, &ep->ccs, NULL);
		status_at = ep->deq;
		if (status == NULL || DTV_XHCI_TRB_GET_TYPE(status[3]) != DTV_XHCI_TRB_STATUS) {
			f->ctl_bad++;
			ep->deq = start_deq;
			ep->ccs = start_ccs;
			return;
		}
		if (((status[3] & DTV_XHCI_TRB_DIR_IN) != 0) != !(r.length != 0 && in) ||
		    (status[3] & DTV_XHCI_TRB_IOC) == 0) {
			f->ctl_bad++;
		}
		ep->deq += 16;
		d = f->port[sl->port].dev;
		if (d == NULL || d->slot != s) {
			transfer_event(f, data != NULL ? data_at : status_at,
				       DTV_XHCI_CC_TRANSACTION, r.length, 1, s);
			ep->halted = true;
			return;
		}
		n = dev_request(f, d, &r, in ? buf : NULL);
		if (n < 0) {
			f->stalls++;
			transfer_event(f, data != NULL ? data_at : status_at, DTV_XHCI_CC_STALL,
				       r.length, 1, s);
			ep->halted = true;
			return;
		}
		/* A packet longer than the max packet size the endpoint was given: babble. */
		if (in && (uint32_t)n > ep->mps && dev_mps0(d) > ep->mps) {
			f->babbles++;
			transfer_event(f, data_at, DTV_XHCI_CC_BABBLE, r.length, 1, s);
			ep->halted = true;
			return;
		}
		if (data != NULL && (uint32_t)n < r.length &&
		    (data[3] & (DTV_XHCI_TRB_ISP | DTV_XHCI_TRB_IOC)) != 0) {
			transfer_event(f, data_at, DTV_XHCI_CC_SHORT_PACKET, r.length - (uint32_t)n,
				       1, s);
		} else if (data != NULL && (data[3] & DTV_XHCI_TRB_IOC) != 0) {
			transfer_event(f, data_at, DTV_XHCI_CC_SUCCESS, 0, 1, s);
		}
		if ((status[3] & DTV_XHCI_TRB_IOC) != 0) {
			transfer_event(f, status_at, DTV_XHCI_CC_SUCCESS, 0, 1, s);
		}
	}
}

/* Give the keyboard's FIFO to the Normal TRBs the driver queued. */
static void pump(struct fake *f, struct fake_dev *d)
{
	struct fake_slot *sl;
	struct fake_ep *ep;
	uint32_t dci = 2u * (d->ep_addr & 0x0fu) + 1u;

	if (d->slot == 0 || !f->running) {
		return;
	}
	sl = &f->slot[d->slot];
	ep = &sl->ep[dci];
	if (!sl->enabled || !ep->enabled || ep->halted || d->configuration == 0) {
		return;
	}
	while (d->head != d->tail) {
		uint32_t *t = ring_next(f, &ep->deq, &ep->ccs, &ep->wraps);
		uint64_t at = ep->deq;
		uint32_t len;
		uint32_t n;
		uint8_t *buf;

		if (t == NULL) {
			return;
		}
		ep->deq += 16;
		if (DTV_XHCI_TRB_GET_TYPE(t[3]) != DTV_XHCI_TRB_NORMAL) {
			f->intr_bad++;
			continue;
		}
		len = t[2] & 0x1ffff;
		n = len < 8 ? len : 8;
		buf = bus_ptr(f, rd64(t), n);
		if (buf != NULL) {
			memcpy(buf, d->fifo[d->head % FIFO_LEN], n);
		}
		d->head++;
		f->reports_delivered++;
		if ((t[3] & DTV_XHCI_TRB_IOC) != 0) {
			transfer_event(f, at,
				       n < len ? DTV_XHCI_CC_SHORT_PACKET : DTV_XHCI_CC_SUCCESS,
				       len - n, dci, d->slot);
		} else {
			f->intr_bad++;
		}
	}
}

static bool send_report(struct fake *f, struct fake_dev *d, const uint8_t r[8])
{
	if (d->tail - d->head >= FIFO_LEN) {
		return false;
	}
	memcpy(d->fifo[d->tail % FIFO_LEN], r, 8);
	d->tail++;
	pump(f, d);
	return true;
}

/* Give the mouse's FIFO to the Normal TRBs queued on its endpoint. */
static void pump_mouse(struct fake *f, struct fake_dev *d)
{
	struct fake_slot *sl;
	struct fake_ep *ep;
	uint32_t dci = mouse_dci(d);

	if (d->slot == 0 || !f->running) {
		return;
	}
	sl = &f->slot[d->slot];
	ep = &sl->ep[dci];
	if (!sl->enabled || !ep->enabled || ep->halted || d->configuration == 0) {
		return;
	}
	while (d->mhead != d->mtail) {
		uint32_t *t = ring_next(f, &ep->deq, &ep->ccs, &ep->wraps);
		uint64_t at = ep->deq;
		const uint8_t *report = d->mfifo[d->mhead % FIFO_LEN];
		uint32_t n = d->mlen[d->mhead % FIFO_LEN];
		uint32_t len;
		uint8_t *buf;

		if (t == NULL) {
			return;
		}
		ep->deq += 16;
		if (DTV_XHCI_TRB_GET_TYPE(t[3]) != DTV_XHCI_TRB_NORMAL) {
			f->intr_bad++;
			continue;
		}
		len = t[2] & 0x1ffff;
		if (f->mouse_fail_at != 0u && f->mouse_fail_at == f->mouse_delivered + 1u) {
			/* The bus fails the transfer: a Babble, and the endpoint is Halted
			 * (xHCI 1.2, section 4.10.2). */
			transfer_event(f, at, DTV_XHCI_CC_BABBLE, len, dci, d->slot);
			ep->halted = true;
			return;
		}
		buf = bus_ptr(f, rd64(t), len);
		if (n > len) {
			/* More than the buffer of the TRB holds: the controller would not write it.
			 */
			f->mouse_over++;
			n = len;
		}
		if (buf != NULL) {
			memcpy(buf, report, n);
		}
		d->mhead++;
		f->mouse_delivered++;
		if ((t[3] & DTV_XHCI_TRB_IOC) != 0) {
			transfer_event(f, at,
				       n < len ? DTV_XHCI_CC_SHORT_PACKET : DTV_XHCI_CC_SUCCESS,
				       len - n, dci, d->slot);
		} else {
			f->intr_bad++;
		}
	}
}

/* The mouse sends one report of len bytes, taken by the TRBs the driver queued. */
static bool send_mouse_report(struct fake *f, struct fake_dev *d, const uint8_t *report,
			      uint32_t len)
{
	if (d->mtail - d->mhead >= FIFO_LEN || len > MREPORT_MAX) {
		return false;
	}
	memcpy(d->mfifo[d->mtail % FIFO_LEN], report, len);
	d->mlen[d->mtail % FIFO_LEN] = (uint8_t)len;
	d->mtail++;
	pump_mouse(f, d);
	return true;
}

static void doorbell_write(struct fake *f, uint32_t s, uint32_t target)
{
	struct fake_slot *sl;

	if (f->flushes_since_db == 0) {
		f->db_without_flush++;
	}
	f->flushes_since_db = 0;
	if (!f->running) {
		f->db_bad++;
		return;
	}
	if (s == 0) {
		if (target != 0) {
			f->db_bad++;
		}
		commands(f);
		return;
	}
	sl = &f->slot[s];
	if (s > f->max_slots || !sl->enabled || target == 0 || target > 31 ||
	    !sl->ep[target].enabled) {
		f->db_bad++;
		return;
	}
	sl->doorbells |= 1u << target;
	if (target == 1) {
		ep0_doorbell(f, s);
	} else if (f->port[sl->port].dev != NULL && f->port[sl->port].dev->slot == s) {
		struct fake_dev *d = f->port[sl->port].dev;

		if (d->mouse_ep_addr != 0 && target == mouse_dci(d)) {
			pump_mouse(f, d);
		} else {
			pump(f, d);
		}
	}
}

/* ---- Registers ------------------------------------------------------------------------- */

static uint32_t f_rd32(void *c, uint32_t off)
{
	struct fake *f = c;
	uint32_t o;

	if (++f->reads > READ_LIMIT) {
		printf("FAIL: more than %llu register reads: the driver does not stop\n",
		       (unsigned long long)READ_LIMIT);
		exit(1);
	}
	if (f->absent) {
		return 0xffffffffu;
	}
	tick(f);
	if (off < f->caplength) {
		switch (off) {
		case DTV_XHCI_CAPLENGTH:
			return f->caplength | (f->hciversion << 16);
		case DTV_XHCI_HCSPARAMS1:
			return f->max_slots | (1u << 8) | (f->nports << 24);
		case DTV_XHCI_HCSPARAMS2:
			return 0xfu | ((f->scratchpads >> 5) << 21) |
			       ((f->scratchpads & 0x1f) << 27);
		case DTV_XHCI_HCCPARAMS1:
			return (f->ac64 ? DTV_XHCI_HCC1_AC64 : 0) |
			       (f->csz ? DTV_XHCI_HCC1_CSZ : 0) | (f->ppc ? DTV_XHCI_HCC1_PPC : 0);
		case DTV_XHCI_DBOFF:
			return f->dboff;
		case DTV_XHCI_RTSOFF:
			return f->rtsoff;
		default:
			return 0;
		}
	}
	if (off >= f->rtsoff && off < f->rtsoff + 0x40) {
		switch (off - f->rtsoff) {
		case DTV_XHCI_IR0 + DTV_XHCI_IMAN:
			return f->iman;
		case DTV_XHCI_IR0 + 0x04:
			return f->imod;
		case DTV_XHCI_IR0 + DTV_XHCI_ERSTSZ:
			return f->erstsz;
		case DTV_XHCI_IR0 + DTV_XHCI_ERSTBA_LO:
			return f->erstba_lo;
		case DTV_XHCI_IR0 + DTV_XHCI_ERSTBA_HI:
			return f->erstba_hi;
		case DTV_XHCI_IR0 + DTV_XHCI_ERDP_LO:
			return f->erdp_lo;
		case DTV_XHCI_IR0 + DTV_XHCI_ERDP_HI:
			return f->erdp_hi;
		default:
			return 0;
		}
	}
	if (off >= f->dboff) {
		return 0;
	}
	o = off - f->caplength;
	if (o >= 0x400 && o < 0x400 + 0x10 * f->nports) {
		return (o & 0xf) == 0 ? f->port[(o - 0x400) / 0x10 + 1].sc : 0;
	}
	switch (o) {
	case DTV_XHCI_USBCMD:
		return f->usbcmd | (f->hcrst ? DTV_XHCI_CMD_HCRST : 0);
	case DTV_XHCI_USBSTS:
		return f->usbsts;
	case DTV_XHCI_PAGESIZE:
		return 1; /* 4 KiB pages */
	case DTV_XHCI_CRCR_LO:
		return f->crcr_set ? (1u << 3) : 0; /* the pointer reads 0 (xHCI 1.2, 5.4.5) */
	case DTV_XHCI_DCBAAP_LO:
		return f->dcbaap_lo;
	case DTV_XHCI_DCBAAP_HI:
		return f->dcbaap_hi;
	case DTV_XHCI_CONFIG:
		return f->config;
	default:
		return 0;
	}
}

static void f_wr32(void *c, uint32_t off, uint32_t val)
{
	struct fake *f = c;
	uint32_t o;

	if (f->absent) {
		return;
	}
	tick(f);
	if (off < f->caplength) {
		f->cap_writes++;
		return;
	}
	if ((f->usbsts & DTV_XHCI_STS_CNR) != 0) {
		f->writes_during_cnr++;
	}
	if (off >= f->rtsoff && off < f->rtsoff + 0x40) {
		switch (off - f->rtsoff) {
		case DTV_XHCI_IR0 + DTV_XHCI_IMAN:
			f->iman = (f->iman & DTV_XHCI_IMAN_IP & ~(val & DTV_XHCI_IMAN_IP)) |
				  (val & DTV_XHCI_IMAN_IE);
			break;
		case DTV_XHCI_IR0 + 0x04:
			f->imod = val;
			break;
		case DTV_XHCI_IR0 + DTV_XHCI_ERSTSZ:
			f->erstsz = val & 0xffff;
			f->erstsz_set = true;
			break;
		case DTV_XHCI_IR0 + DTV_XHCI_ERSTBA_LO:
			f->erstba_lo = val;
			break;
		case DTV_XHCI_IR0 + DTV_XHCI_ERSTBA_HI:
			f->erstba_hi = val;
			er_reset(f);
			break;
		case DTV_XHCI_IR0 + DTV_XHCI_ERDP_LO:
			f->erdp_lo = (val & ~0xfu) | (val & 7u) |
				     (f->erdp_lo & DTV_XHCI_ERDP_EHB & ~(val & DTV_XHCI_ERDP_EHB));
			break;
		case DTV_XHCI_IR0 + DTV_XHCI_ERDP_HI:
			f->erdp_hi = val;
			f->erdp_set = true;
			break;
		default:
			break;
		}
		return;
	}
	if (off >= f->dboff) {
		if (off < f->dboff + 4u * (f->max_slots + 1u)) {
			doorbell_write(f, (off - f->dboff) / 4u, val & 0xff);
		}
		return;
	}
	o = off - f->caplength;
	if (o >= 0x400 && o < 0x400 + 0x10 * f->nports) {
		if ((o & 0xf) == 0) {
			port_write(f, (o - 0x400) / 0x10 + 1, val);
		}
		return;
	}
	switch (o) {
	case DTV_XHCI_USBCMD:
		if ((val & DTV_XHCI_CMD_HCRST) != 0) {
			if ((f->usbsts & DTV_XHCI_STS_HCH) == 0) {
				f->reset_while_running++;
			}
			do_reset(f);
			return;
		}
		if ((val & DTV_XHCI_CMD_RS) != 0 && (f->usbcmd & DTV_XHCI_CMD_RS) == 0) {
			f->usbcmd = val & (DTV_XHCI_CMD_RS | DTV_XHCI_CMD_INTE);
			start_run(f);
		} else if ((val & DTV_XHCI_CMD_RS) == 0 && (f->usbcmd & DTV_XHCI_CMD_RS) != 0) {
			f->usbcmd = val & DTV_XHCI_CMD_INTE;
			f->running = false;
			f->hch_target = true;
			f->hch_at = f->now + f->halt_us;
		} else {
			f->usbcmd = val & (DTV_XHCI_CMD_RS | DTV_XHCI_CMD_INTE);
		}
		break;
	case DTV_XHCI_USBSTS:
		f->usbsts &= ~(val & (DTV_XHCI_STS_HSE | DTV_XHCI_STS_EINT | DTV_XHCI_STS_PCD |
				      DTV_XHCI_STS_SRE));
		break;
	case DTV_XHCI_CRCR_LO:
		f->crcr_lo = val;
		break;
	case DTV_XHCI_CRCR_HI:
		f->crcr_hi = val;
		f->cr_deq = (((uint64_t)val << 32) | f->crcr_lo) & ~0x3full;
		f->cr_ccs = f->crcr_lo & DTV_XHCI_CRCR_RCS;
		f->crcr_set = true;
		break;
	case DTV_XHCI_DCBAAP_LO:
		f->dcbaap_lo = val;
		break;
	case DTV_XHCI_DCBAAP_HI:
		f->dcbaap_hi = val;
		break;
	case DTV_XHCI_CONFIG:
		if (f->running) {
			f->config_while_running++;
		}
		f->config = val & 0x3ff;
		break;
	default:
		break;
	}
}

/* ---- The other ops --------------------------------------------------------------------- */

static void *f_alloc(void *c, size_t size, size_t align, uint64_t *bus)
{
	struct fake *f = c;
	size_t off;
	struct fake_alloc *a;

	if (align == 0 || (align & (align - 1)) != 0) {
		f->bad_align++;
		return NULL;
	}
	if (f->alloc_fail_at >= 0 && (uint32_t)f->alloc_fail_at == f->nallocs) {
		f->alloc_fail_at = -1;
		return NULL;
	}
	off = (f->arena_used + align - 1) & ~(align - 1);
	if (off + size > ARENA_SIZE || f->nallocs == MAX_ALLOCS) {
		return NULL;
	}
	f->arena_used = off + size;
	a = &f->allocs[f->nallocs++];
	a->bus = ARENA_BUS + off;
	a->size = size;
	a->live = true;
	memset(f->arena + off, 0, size);
	memset(f->dev_view + off, 0, size);
	*bus = a->bus;
	return f->arena + off;
}

static void f_free(void *c, void *va, size_t size)
{
	struct fake *f = c;
	uint64_t bus = ARENA_BUS + (uint64_t)((uint8_t *)va - f->arena);
	uint32_t i;

	for (i = 0; i < f->nallocs; i++) {
		if (f->allocs[i].live && f->allocs[i].bus == bus && f->allocs[i].size == size) {
			f->allocs[i].live = false;
			memset(va, 0x5a, size);
			memset(f->dev_view + (bus - ARENA_BUS), 0x5a, size);
			return;
		}
	}
	f->bad_free++;
}

static uint32_t live_allocs(const struct fake *f)
{
	uint32_t i;
	uint32_t n = 0;

	for (i = 0; i < f->nallocs; i++) {
		n += f->allocs[i].live ? 1u : 0u;
	}
	return n;
}

/* The offset in the arena of a range the driver syncs, or SIZE_MAX outside a live allocation. */
static size_t sync_offset(struct fake *f, const void *va, size_t len)
{
	const uint8_t *p = va;
	uint64_t bus;

	if (p < f->arena || p + len > f->arena + ARENA_SIZE) {
		f->bad_sync++;
		return SIZE_MAX;
	}
	bus = ARENA_BUS + (uint64_t)(p - f->arena);
	if (find_alloc(f, bus, len) == NULL) {
		f->bad_sync++;
		return SIZE_MAX;
	}
	return (size_t)(p - f->arena);
}

static void f_to_device(void *c, const void *va, size_t len)
{
	struct fake *f = c;
	size_t off = sync_offset(f, va, len);

	if (off != SIZE_MAX) {
		memcpy(f->dev_view + off, f->arena + off, len);
	}
	f->flushes_since_db++;
}

static void f_from_device(void *c, const void *va, size_t len)
{
	struct fake *f = c;
	size_t off = sync_offset(f, va, len);

	if (off != SIZE_MAX) {
		memcpy(f->arena + off, f->dev_view + off, len);
	}
}

static void f_delay(void *c, uint32_t us)
{
	struct fake *f = c;

	f->now += us;
	f->delay_calls++;
}

static uint64_t f_now(void *c)
{
	return ((struct fake *)c)->now;
}

__attribute__((format(printf, 2, 3))) static void f_log(void *c, const char *fmt, ...)
{
	struct fake *f = c;
	char line[512];
	va_list ap;
	size_t n;

	va_start(ap, fmt);
	vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (strncmp(line, "dtv xhci: ", 10) != 0) {
		f->log_unprefixed++;
	}
	f->log_lines++;
	n = strlen(line);
	if (f->log_len + n < sizeof(f->log)) {
		memcpy(f->log + f->log_len, line, n + 1);
		f->log_len += n;
	}
}

static void f_key(void *c, uint32_t page, uint32_t usage, int down)
{
	struct fake *f = c;

	if (f->nkeys < MAX_KEYS) {
		f->keys[f->nkeys].page = page;
		f->keys[f->nkeys].usage = usage;
		f->keys[f->nkeys].down = down;
		f->nkeys++;
	}
}

static void f_mouse(void *c, int dx, int dy, int wheel, uint32_t buttons)
{
	struct fake *f = c;

	if (f->nmev < MAX_MOUSE) {
		f->mev[f->nmev].dx = dx;
		f->mev[f->nmev].dy = dy;
		f->mev[f->nmev].wheel = wheel;
		f->mev[f->nmev].buttons = buttons;
		f->nmev++;
	}
}

static const struct dtv_xhci_ops g_ops = {
    .rd32 = f_rd32,
    .wr32 = f_wr32,
    .dma_alloc = f_alloc,
    .dma_free = f_free,
    .dma_to_device = f_to_device,
    .dma_from_device = f_from_device,
    .delay_us = f_delay,
    .now_us = f_now,
    .log = f_log,
    .key = f_key,
    .mouse = f_mouse,
};

/* ---- Helpers of the tests -------------------------------------------------------------- */

static int poll_all(struct dtv_xhci *x)
{
	int total = 0;
	int i;

	for (i = 0; i < 1000; i++) {
		int n = dtv_xhci_poll(x);

		if (n <= 0) {
			return n < 0 ? n : total;
		}
		total += n;
	}
	return total;
}

/* Whether the keys from index `from` are exactly the n triples (usage, down) given, page 7. */
static bool keys_are(const struct fake *f, uint32_t from, const uint32_t (*want)[2], uint32_t n)
{
	uint32_t i;

	if (f->nkeys - from != n) {
		return false;
	}
	for (i = 0; i < n; i++) {
		const struct key_event *k = &f->keys[from + i];

		if (k->page != DTV_HID_PAGE_KEYBOARD || k->usage != want[i][0] ||
		    (uint32_t)k->down != want[i][1]) {
			return false;
		}
	}
	return true;
}

static uint64_t dcbaa_entry(struct fake *f, uint32_t slot)
{
	const uint32_t *e =
	    bus_ptr(f, (((uint64_t)f->dcbaap_hi << 32) | f->dcbaap_lo) + 8u * slot, 8);

	return e != NULL ? rd64(e) : ~0ull;
}

static uint32_t count_reqs(const struct fake *f, uint8_t type, uint8_t request)
{
	uint32_t i;
	uint32_t n = 0;

	for (i = 0; i < f->nreqs; i++) {
		n += f->reqs[i].type == type && f->reqs[i].request == request ? 1u : 0u;
	}
	return n;
}

static void report_of(uint8_t r[8], uint8_t mods, uint8_t k0, uint8_t k1)
{
	memset(r, 0, 8);
	r[0] = mods;
	r[2] = k0;
	r[3] = k1;
}

/* A boot mouse report: buttons, X, Y (H/App. B.2), then the wheel byte; the length says. */
static void mouse_report_of(uint8_t r[10], uint8_t buttons, int dx, int dy, int wheel)
{
	memset(r, 0, 10);
	r[0] = buttons;
	r[1] = (uint8_t)dx;
	r[2] = (uint8_t)dy;
	r[3] = (uint8_t)wheel;
}

/* Whether the mouse events from index `from` are exactly the n (dx, dy, wheel, buttons) given. */
static bool mice_are(const struct fake *f, uint32_t from, const int32_t (*want)[4], uint32_t n)
{
	uint32_t i;

	if (f->nmev - from != n) {
		return false;
	}
	for (i = 0; i < n; i++) {
		const struct mouse_event *m = &f->mev[from + i];

		if (m->dx != want[i][0] || m->dy != want[i][1] || m->wheel != want[i][2] ||
		    m->buttons != (uint32_t)want[i][3]) {
			return false;
		}
	}
	return true;
}

/* The index of the first recorded request of that type, request, value and index, or
 * MAX_REQS when there is none. */
static uint32_t find_req(const struct fake *f, uint8_t type, uint8_t request, uint16_t value,
			 uint16_t index)
{
	uint32_t i;

	for (i = 0; i < f->nreqs; i++) {
		if (f->reqs[i].type == type && f->reqs[i].request == request &&
		    f->reqs[i].value == value && f->reqs[i].index == index) {
			return i;
		}
	}
	return MAX_REQS;
}

/* ---- The pure functions ---------------------------------------------------------------- */

static struct fake g_pure; /* a sink for key events */

static void test_report_diff(void)
{
	static const uint8_t none[8] = {0};
	uint8_t a[8], b[8], six[8], over[8], dup[8], err[8];
	uint32_t base;
	int n;

	report_of(a, 0, 0x04, 0);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(none, a, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{0x04, 1}};
		check(n == 1 && keys_are(&g_pure, base, want, 1),
		      "diff: 'a' pressed is (7, 0x04, down)");
	}
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(a, none, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{0x04, 0}};
		check(n == 1 && keys_are(&g_pure, base, want, 1),
		      "diff: 'a' released is (7, 0x04, up)");
	}
	report_of(b, 0x02, 0, 0);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(none, b, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{0xe1, 1}};
		check(n == 1 && keys_are(&g_pure, base, want, 1),
		      "diff: modifier bit 1 is usage 0xE1 (left shift)");
	}
	report_of(b, 0x22, 0x04, 0);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(none, b, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{0xe1, 1}, {0xe5, 1}, {0x04, 1}};
		check(n == 3 && keys_are(&g_pure, base, want, 3),
		      "diff: presses give the modifiers first, by bit, then the keys");
	}
	memcpy(six, (const uint8_t[8]){0, 0, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09}, 8);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(none, six, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{4, 1}, {5, 1}, {6, 1}, {7, 1}, {8, 1}, {9, 1}};
		check(n == 6 && keys_are(&g_pure, base, want, 6),
		      "diff: six keys, six presses in order");
	}
	memcpy(over, (const uint8_t[8]){0x02, 0, 1, 1, 1, 1, 1, 1}, 8);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(six, over, f_key, &g_pure);
	check(n == -1 && g_pure.nkeys == base, "diff: an ErrorRollOver report is ignored entirely");
	memcpy(over, (const uint8_t[8]){0, 0, 0x04, 0x01, 0, 0, 0, 0}, 8);
	n = dtv_xhci_boot_report_diff(none, over, f_key, &g_pure);
	check(n == -1 && g_pure.nkeys == base,
	      "diff: one ErrorRollOver slot is enough to ignore it");
	report_of(b, 0x01, 0x05, 0x0a);
	memcpy(a, (const uint8_t[8]){0x02, 0, 0x04, 0x05, 0, 0, 0, 0}, 8);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(a, b, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{0xe1, 0}, {0x04, 0}, {0xe0, 1}, {0x0a, 1}};
		check(n == 4 && keys_are(&g_pure, base, want, 4),
		      "diff: releases (modifiers, keys) come before presses; a held key gives "
		      "nothing");
	}
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(six, none, f_key, &g_pure);
	{
		static const uint32_t want[][2] = {{4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
		check(n == 6 && keys_are(&g_pure, base, want, 6), "diff: six releases in order");
	}
	memcpy(dup, (const uint8_t[8]){0, 0, 0x04, 0x04, 0, 0, 0, 0}, 8);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(none, dup, f_key, &g_pure);
	check(n == 1 && g_pure.nkeys == base + 1, "diff: a key in two slots is pressed once");
	memcpy(err, (const uint8_t[8]){0, 0, 0x02, 0x03, 0x00, 0, 0, 0}, 8);
	base = g_pure.nkeys;
	n = dtv_xhci_boot_report_diff(none, err, f_key, &g_pure);
	check(n == 0 && g_pure.nkeys == base, "diff: POSTFail and ErrorUndefined are not keys");
	n = dtv_xhci_boot_report_diff(none, a, NULL, NULL);
	check(n == 3, "diff: a NULL callback still counts the changes (shift and two keys)");
}

static void test_find_keyboard(void)
{
	struct fake_dev *kbd = kbd_new(DTV_XHCI_SPEED_FULL, 8, 10);
	struct fake_dev *mouse = mouse_new();
	struct fake_dev *combo = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 2);
	struct fake_dev *outfirst = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 3);
	struct fake_dev *alt = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 4);
	struct dtv_xhci_kbd_desc k;
	uint8_t bad[64];
	int rc;

	memset(&k, 0xee, sizeof(k));
	rc = dtv_xhci_find_boot_keyboard(kbd->cfg, kbd->cfg_len, &k);
	check(
	    rc == DTV_XHCI_OK && k.config_value == 1 && k.interface == 0 && k.alt_setting == 0 &&
		k.ep_addr == 0x81 && k.max_packet == 8 && k.mult == 0 && k.interval == 10,
	    "find: QEMU-shaped usb-kbd: configuration 1, interface 0, endpoint 0x81, 8 bytes, 10");
	check(kbd->cfg_len == 34, "find: that configuration is 34 bytes (9 + 9 + 9 + 7)");
	rc = dtv_xhci_find_boot_keyboard(mouse->cfg, mouse->cfg_len, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: a boot mouse (protocol 2) is not a keyboard");

	/* A composite device: a mouse on interface 0, the keyboard on interface 1. */
	add_interface(combo, 0, 0, 3, 1, 2);
	add_endpoint(combo, 0x81, 0x03, 4, 10);
	add_interface(combo, 1, 0, 3, 1, 1);
	add_endpoint(combo, 0x82, 0x03, 8, 8);
	rc = dtv_xhci_find_boot_keyboard(combo->cfg, combo->cfg_len, &k);
	check(rc == DTV_XHCI_OK && k.interface == 1 && k.ep_addr == 0x82 && k.interval == 8,
	      "find: composite device: the keyboard's interface 1 and its endpoint 0x82");

	/* An OUT endpoint, then a bulk IN, then the interrupt IN. */
	add_interface(outfirst, 0, 0, 3, 1, 1);
	add_endpoint(outfirst, 0x01, 0x03, 8, 10);
	add_endpoint(outfirst, 0x83, 0x02, 64, 0);
	add_endpoint(outfirst, 0x84, 0x03, 8, 4);
	outfirst->cfg[9 + 4] = 3;
	rc = dtv_xhci_find_boot_keyboard(outfirst->cfg, outfirst->cfg_len, &k);
	check(rc == DTV_XHCI_OK && k.ep_addr == 0x84,
	      "find: OUT and bulk endpoints are passed over for the interrupt IN");

	/* A keyboard only at alternate setting 1. */
	add_interface(alt, 0, 1, 3, 1, 1);
	add_endpoint(alt, 0x81, 0x03, 8, 10);
	rc = dtv_xhci_find_boot_keyboard(alt->cfg, alt->cfg_len, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: an interface at alternate setting 1 is not taken");

	rc = dtv_xhci_find_boot_keyboard(kbd->cfg, kbd->cfg_len - 1, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: an endpoint descriptor cut short is not read");
	memcpy(bad, kbd->cfg, kbd->cfg_len);
	bad[9] = 0; /* bLength 0 on the interface descriptor */
	rc = dtv_xhci_find_boot_keyboard(bad, kbd->cfg_len, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: bLength 0 stops the walk (no endless loop)");
	memcpy(bad, kbd->cfg, kbd->cfg_len);
	bad[9] = 60; /* bLength beyond the end */
	rc = dtv_xhci_find_boot_keyboard(bad, kbd->cfg_len, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: a bLength past the end stops the walk");
	memcpy(bad, kbd->cfg, kbd->cfg_len);
	bad[1] = 1;
	rc = dtv_xhci_find_boot_keyboard(bad, kbd->cfg_len, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: not a configuration descriptor");
	rc = dtv_xhci_find_boot_keyboard(NULL, 34, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: NULL descriptor");
	memcpy(bad, kbd->cfg, kbd->cfg_len);
	bad[9 + 9 + 9 + 4] = 0;
	bad[9 + 9 + 9 + 5] = 0;
	rc = dtv_xhci_find_boot_keyboard(bad, kbd->cfg_len, &k);
	check(rc == DTV_XHCI_ENOTSUP, "find: an endpoint of max packet 0 is not taken");
	free(kbd);
	free(mouse);
	free(combo);
	free(outfirst);
	free(alt);
}

/* The boot mouse report (H/App. B.2), as the core reads it. */
static void test_mouse_parse(void)
{
	static const uint8_t none[] = {0x00, 0x00, 0x00};
	int dx, dy, wheel;
	uint32_t buttons;

#define PARSE(r, n) dtv_xhci_boot_mouse_parse((r), (n), &dx, &dy, &wheel, &buttons)

	/* H/App. B.2: byte 0 the buttons (bit 0 is button 1), byte 1 X and byte 2 Y, each an
	 * 8-bit two's complement count of the steps since the report before. */
	dx = dy = wheel = 99;
	buttons = 99;
	check(PARSE(((const uint8_t[3]){0x01, 0x05, 0xFE}), 3) == DTV_XHCI_OK && dx == 5 &&
		  dy == -2 && wheel == 0 && buttons == 0x1,
	      "mouse parse: {01 05 fe}: button 1 down, dx 5, dy -2, no wheel in three bytes");
	check(PARSE(((const uint8_t[3]){0x00, 0xFF, 0x01}), 3) == DTV_XHCI_OK && dx == -1 &&
		  dy == 1 && buttons == 0,
	      "mouse parse: {00 ff 01}: dx -1, dy 1, the two directions");
	check(PARSE(((const uint8_t[3]){0x00, 0x80, 0x80}), 3) == DTV_XHCI_OK && dx == -128 &&
		  dy == -128,
	      "mouse parse: 0x80 is -128, the lowest delta");
	check(PARSE(((const uint8_t[3]){0x00, 0x7F, 0x7F}), 3) == DTV_XHCI_OK && dx == 127 &&
		  dy == 127,
	      "mouse parse: 0x7f is 127, the highest delta");
	check(PARSE(((const uint8_t[3]){0x00, 0x00, 0x00}), 3) == DTV_XHCI_OK && dx == 0 &&
		  dy == 0 && wheel == 0 && buttons == 0,
	      "mouse parse: a report of zeroes is a report: all released, no step");
	check(PARSE(((const uint8_t[3]){0x02, 0x00, 0x00}), 3) == DTV_XHCI_OK && buttons == 0x2 &&
		  PARSE(((const uint8_t[3]){0x04, 0x00, 0x00}), 3) == DTV_XHCI_OK &&
		  buttons == 0x4 &&
		  PARSE(((const uint8_t[3]){0x07, 0x00, 0x00}), 3) == DTV_XHCI_OK && buttons == 0x7,
	      "mouse parse: bit 1 is button 2 (0x2), bit 2 button 3 (0x4)");
	check(PARSE(((const uint8_t[3]){0x0B, 0x00, 0x00}), 3) == DTV_XHCI_OK && buttons == 0x3 &&
		  PARSE(((const uint8_t[3]){0xF8, 0x00, 0x00}), 3) == DTV_XHCI_OK && buttons == 0,
	      "mouse parse: the three buttons only: 0x0b reads 0x3, bits past bit 2 read nothing");
	dx = dy = 99;
	check(PARSE(((const uint8_t[4]){0x04, 0x01, 0x02, 0x01}), 4) == DTV_XHCI_OK && dx == 1 &&
		  dy == 2 && wheel == 1 && buttons == 0x4,
	      "mouse parse: four bytes: the fourth is the wheel");
	check(PARSE(((const uint8_t[4]){0x00, 0x00, 0x00, 0xFF}), 4) == DTV_XHCI_OK && wheel == -1,
	      "mouse parse: a wheel byte of 0xff is -1");
	check(PARSE(((const uint8_t[4]){0x00, 0x00, 0x00, 0x80}), 4) == DTV_XHCI_OK &&
		  wheel == -128 &&
		  PARSE(((const uint8_t[4]){0x00, 0x00, 0x00, 0x7F}), 4) == DTV_XHCI_OK &&
		  wheel == 127,
	      "mouse parse: the wheel runs from -128 to 127");
	check(PARSE(((const uint8_t[8]){0x03, 0x01, 0x02, 0x03, 0x7F, 0x7F, 0x7F, 0x7F}), 8) ==
		      DTV_XHCI_OK &&
		  dx == 1 && dy == 2 && wheel == 3 && buttons == 0x3,
	      "mouse parse: eight bytes: nothing past the fourth is read");

	/* Under three bytes there is no report: refused, and nothing written. */
	dx = dy = wheel = 99;
	buttons = 99;
	check(PARSE(((const uint8_t[2]){0x01, 0x05}), 2) == DTV_XHCI_EINVAL &&
		  PARSE(none, 1) == DTV_XHCI_EINVAL && PARSE(none, 0) == DTV_XHCI_EINVAL &&
		  dx == 99 && dy == 99 && wheel == 99 && buttons == 99,
	      "mouse parse: lengths 2, 1 and 0 are refused (EINVAL), nothing is written");
	dx = 99;
	check(dtv_xhci_boot_mouse_parse(NULL, 3, &dx, &dy, &wheel, &buttons) == DTV_XHCI_EINVAL &&
		  dx == 99 &&
		  dtv_xhci_boot_mouse_parse(none, 3, NULL, &dy, &wheel, &buttons) ==
		      DTV_XHCI_EINVAL &&
		  dtv_xhci_boot_mouse_parse(none, 3, &dx, &dy, &wheel, NULL) == DTV_XHCI_EINVAL,
	      "mouse parse: a NULL report or output is refused (EINVAL)");

#undef PARSE
}

/* dtv_xhci_find_boot_mouse(): the interface 3/1/2 at alternate setting 0 and its endpoint. */
static void test_find_mouse(void)
{
	struct fake_dev *kbd = kbd_new(DTV_XHCI_SPEED_FULL, 8, 10);
	struct fake_dev *mouse = mouse_new();
	struct fake_dev *rcv = receiver_new();
	struct fake_dev *combo = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 2);
	struct fake_dev *outfirst = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 3);
	struct fake_dev *noalt = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 4);
	struct fake_dev *bare = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 5);
	struct fake_dev *other;
	struct dtv_xhci_mouse_desc m;
	uint8_t bad[256];
	int rc;

	memset(&m, 0xee, sizeof(m));
	rc = dtv_xhci_find_boot_mouse(rcv->cfg, rcv->cfg_len, &m);
	check(rc == DTV_XHCI_OK && m.config_value == 1 && m.interface == 1 && m.alt_setting == 0 &&
		  m.ep_addr == 0x82 && m.max_packet == 10 && m.mult == 0 && m.interval == 1,
	      "mouse find: the receiver: configuration 1, interface 1, endpoint 0x82, 10 bytes, "
	      "bInterval 1");
	check(rcv->cfg_len == 84,
	      "mouse find: that configuration is 84 bytes (9 + 3 x (9 + 9 + 7))");
	rc = dtv_xhci_find_boot_mouse(kbd->cfg, kbd->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: QEMU's usb-kbd holds no boot mouse");
	rc = dtv_xhci_find_boot_mouse(mouse->cfg, mouse->cfg_len, &m);
	check(rc == DTV_XHCI_OK && m.interface == 0 && m.ep_addr == 0x81 && m.max_packet == 4 &&
		  m.interval == 10,
	      "mouse find: a mouse alone: interface 0, endpoint 0x81, 4 bytes");

	/* A composite device the other way round: the mouse on interface 0, the keyboard on 1. */
	add_interface(combo, 0, 0, 3, 1, 2);
	add_endpoint(combo, 0x81, 0x03, 4, 10);
	add_interface(combo, 1, 0, 3, 1, 1);
	add_endpoint(combo, 0x82, 0x03, 8, 8);
	rc = dtv_xhci_find_boot_mouse(combo->cfg, combo->cfg_len, &m);
	check(rc == DTV_XHCI_OK && m.interface == 0 && m.ep_addr == 0x81 && m.interval == 10,
	      "mouse find: composite device: the mouse's interface 0 and its endpoint 0x81");

	/* An OUT endpoint, then a bulk IN, then the interrupt IN. */
	add_interface(outfirst, 0, 0, 3, 1, 2);
	add_endpoint(outfirst, 0x01, 0x03, 8, 10);
	add_endpoint(outfirst, 0x82, 0x02, 64, 0);
	add_endpoint(outfirst, 0x83, 0x03, 8, 4);
	outfirst->cfg[9 + 4] = 3;
	rc = dtv_xhci_find_boot_mouse(outfirst->cfg, outfirst->cfg_len, &m);
	check(rc == DTV_XHCI_OK && m.ep_addr == 0x83 && m.interval == 4,
	      "mouse find: OUT and bulk endpoints are passed over for the interrupt IN");

	/* A mouse only at alternate setting 1 is not taken. */
	add_interface(noalt, 0, 1, 3, 1, 2);
	add_endpoint(noalt, 0x81, 0x03, 8, 10);
	rc = dtv_xhci_find_boot_mouse(noalt->cfg, noalt->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP,
	      "mouse find: an interface at alternate setting 1 is not taken");

	/* The protocol without the boot subclass (the third interface of the receiver), and the
	 * subclass without the protocol. */
	other = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 6);
	add_interface(other, 0, 0, 3, 0, 2); /* U/§9.6.5: subclass at byte 6, protocol at byte 7 */
	add_endpoint(other, 0x81, 0x03, 8, 4);
	rc = dtv_xhci_find_boot_mouse(other->cfg, other->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP,
	      "mouse find: protocol 2 without the boot subclass is not taken");
	other->cfg[9 + 6] = 1; /* the boot subclass again */
	other->cfg[9 + 7] = 0; /* and no protocol */
	rc = dtv_xhci_find_boot_mouse(other->cfg, other->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP,
	      "mouse find: the boot subclass without protocol 2 is not taken");

	/* No endpoint, then one of max packet 0, then one of more than the buffer holds. */
	add_interface(bare, 0, 0, 3, 1, 2);
	rc = dtv_xhci_find_boot_mouse(bare->cfg, bare->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP,
	      "mouse find: a mouse interface without an endpoint is not taken");
	add_endpoint(bare, 0x81, 0x03, 0, 10);
	rc = dtv_xhci_find_boot_mouse(bare->cfg, bare->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: an endpoint of max packet 0 is not taken");
	add_endpoint(bare, 0x82, 0x03, DTV_XHCI_MOUSE_BUF + 1u, 10);
	rc = dtv_xhci_find_boot_mouse(bare->cfg, bare->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP,
	      "mouse find: an endpoint of %u bytes is not taken: more than the report buffers",
	      DTV_XHCI_MOUSE_BUF + 1u);
	add_endpoint(bare, 0x83, 0x03, DTV_XHCI_MOUSE_BUF, 2);
	rc = dtv_xhci_find_boot_mouse(bare->cfg, bare->cfg_len, &m);
	check(rc == DTV_XHCI_OK && m.interface == 0 && m.ep_addr == 0x83 &&
		  m.max_packet == DTV_XHCI_MOUSE_BUF && m.interval == 2,
	      "mouse find: an endpoint of %u bytes is taken, the most", DTV_XHCI_MOUSE_BUF);

	rc = dtv_xhci_find_boot_mouse(mouse->cfg, mouse->cfg_len - 1, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: an endpoint descriptor cut short is not read");
	memcpy(bad, mouse->cfg, mouse->cfg_len);
	bad[9] = 0; /* bLength 0 on the interface descriptor */
	rc = dtv_xhci_find_boot_mouse(bad, mouse->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: bLength 0 stops the walk (no endless loop)");
	bad[9] = 60; /* bLength beyond the end */
	rc = dtv_xhci_find_boot_mouse(bad, mouse->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: a bLength past the end stops the walk");
	bad[9] = 9;
	bad[1] = 1; /* not a configuration descriptor */
	rc = dtv_xhci_find_boot_mouse(bad, mouse->cfg_len, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: not a configuration descriptor");
	rc = dtv_xhci_find_boot_mouse(NULL, 34, &m);
	check(rc == DTV_XHCI_ENOTSUP, "mouse find: NULL descriptor");

	free(kbd);
	free(mouse);
	free(rcv);
	free(combo);
	free(outfirst);
	free(noalt);
	free(bare);
	free(other);
}

static void test_interval(void)
{
	uint32_t b;
	bool same = true;

	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_FULL, 10) == 6,
	      "interval: full speed, bInterval 10 (QEMU's usb-kbd) is 6 (8 ms)");
	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_FULL, 1) == 3, "interval: full speed 1 ms is 3");
	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_LOW, 255) == 10, "interval: low speed 255 is 10");
	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_FULL, 8) == 6, "interval: full speed 8 ms is 6");
	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_HIGH, 1) == 0, "interval: high speed 1 is 0");
	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_HIGH, 4) == 3, "interval: high speed 4 is 3");
	check(dtv_xhci_ep_interval(DTV_XHCI_SPEED_SUPER, 16) == 15,
	      "interval: SuperSpeed 16 is 15");
	for (b = 1; b <= 255; b++) {
		same = same && dtv_xhci_ep_interval(DTV_XHCI_SPEED_FULL, (uint8_t)b) ==
				   expected_interval(DTV_XHCI_SPEED_FULL, (uint8_t)b);
	}
	check(same, "interval: full speed matches the highest-bit reference for bInterval 1..255");
}

/* ---- Scenarios ------------------------------------------------------------------------- */

/* Start, the programming of the rings, and the reset handshake. */
static void check_started(struct fake *f, struct dtv_xhci *x, bool irq, const char *name)
{
	uint64_t crcr = (((uint64_t)f->crcr_hi << 32) | f->crcr_lo) & ~0x3full;
	const uint32_t *ring;
	struct fake_alloc *a = find_alloc(f, crcr, 16);
	bool link_ok = false;
	uint32_t i;

	check(f->resets == 1 && f->reset_while_running == 0,
	      "%s: one HCRST, written only once the controller had halted", name);
	check(f->writes_during_cnr == 0 && f->cap_writes == 0 && f->config_while_running == 0,
	      "%s: no register written while CNR was set, no capability register written", name);
	check(f->runs == 1 && f->run_ok,
	      "%s: Run/Stop set once, with DCBAAP, CRCR, the event ring and MaxSlotsEn programmed",
	      name);
	check((f->config & 0xff) == f->max_slots, "%s: MaxSlotsEn %u is MaxSlots", name,
	      f->config & 0xff);
	check((f->crcr_lo & DTV_XHCI_CRCR_RCS) != 0 && f->cr_ccs == 1,
	      "%s: the command ring starts with RCS 1", name);
	/* The command ring ends in a Link TRB back to its start, with Toggle Cycle. */
	ring = a != NULL ? bus_ptr(f, a->bus, a->size) : NULL;
	for (i = 0; ring != NULL && i < a->size / 16; i++) {
		if (DTV_XHCI_TRB_GET_TYPE(ring[4 * i + 3]) == DTV_XHCI_TRB_LINK) {
			link_ok = i == a->size / 16 - 1 && (rd64(&ring[4 * i]) & ~0xfull) == crcr &&
				  (ring[4 * i + 3] & DTV_XHCI_TRB_TC) != 0;
			break;
		}
	}
	check(a != NULL && a->bus == crcr && link_ok,
	      "%s: the command ring's last TRB is a Link TRB to its start with Toggle Cycle", name);
	check(f->er_valid && f->er_nseg == 1 && f->er_size[0] == DTV_XHCI_EVENT_TRBS &&
		  f->erstba_early == 0 && f->er_bad == 0,
	      "%s: one event ring segment of %u TRBs, ERSTBA written after ERSTSZ and ERDP", name,
	      f->er_size[0]);
	check(((((uint64_t)f->erdp_hi << 32) | f->erdp_lo) & ~0xfull) == f->er_base[0],
	      "%s: ERDP at the start of the segment", name);
	check(((f->iman & DTV_XHCI_IMAN_IE) != 0) == irq &&
		  ((f->usbcmd & DTV_XHCI_CMD_INTE) != 0) == irq && (!irq || f->imod == 0),
	      "%s: IMAN.IE and USBCMD.INTE are %s (IMOD=0 when irq)", name, irq ? "set" : "clear");
	check((f->usbcmd & DTV_XHCI_CMD_RS) != 0 && (f->usbsts & DTV_XHCI_STS_HCH) == 0 &&
		  x->started,
	      "%s: running: R/S set and HCHalted clear", name);
	check(f->now >= f->cnr_us, "%s: the driver waited for HCRST and CNR (%llu us)", name,
	      (unsigned long long)f->now);
	check(f->bad_align == 0, "%s: every DMA alignment asked is a power of two", name);
}

/* The QEMU bench: start, attach on a USB2 port that needs a reset, keys, 600 reports through
 * both rings, disconnect and re-attach, the command ring wrapping, stop. */
static void scenario_qemu(void)
{
	struct fake *f = fake_new();
	struct fake_dev *kbd = kbd_new(DTV_XHCI_SPEED_FULL, 8, 10);
	struct dtv_xhci x;
	uint8_t r[8];
	uint32_t base, lines, i, bad = 0, sent, delays, slot1;
	int rc;

	plug(f, 2, kbd); /* port 1 empty, the keyboard on the second USB2 port */
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_OK, "qemu: start returns OK (%d)", rc);
	check_started(f, &x, false, "qemu");
	check(f->log_lines == 1 && strstr(f->log, "xHCI 1.00, 8 ports, 64 slots, 32-byte") != NULL,
	      "qemu: one log line for the controller: version, ports, slots, contexts");

	lines = f->log_lines;
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.keyboard_present, "qemu: attach returns OK (%d)", rc);
	check(x.port == 2 && x.speed == DTV_XHCI_SPEED_FULL && x.slot == 1,
	      "qemu: port 2, full speed, slot 1 (port %u speed %u slot %u)", x.port, x.speed,
	      x.slot);
	check(f->port_resets == 1 && (f->port[2].sc & DTV_XHCI_PORTSC_PED) != 0,
	      "qemu: the USB2 port was reset once and is enabled");
	check(f->ped_writes == 0, "qemu: no PORTSC write had PED set (it would disable the port)");
	check(f->accidental_acks == 0 && f->stale_acks == 0,
	      "qemu: no change bit acknowledged by accident or without being set");
	check((f->port[2].sc & DTV_XHCI_PORTSC_CHANGE) == 0,
	      "qemu: CSC and PRC acknowledged on the port taken");
	check(f->addr.count == 1 && !f->addr.bsr && f->addr.drop == 0 && f->addr.add == 3,
	      "qemu: Address Device with BSR 0, A0|A1, nothing dropped");
	check(f->addr.entries == 1 && f->addr.port == 2 && f->addr.speed == DTV_XHCI_SPEED_FULL,
	      "qemu: slot context: context entries 1, root hub port 2, full speed");
	check(f->addr.ep_type == 4 && f->addr.cerr == 3 && f->addr.mps == 8 && f->addr.dcs == 1 &&
		  f->addr.avg == 8 && f->addr.deq != 0,
	      "qemu: EP0 context: control, CErr 3, max packet 8, DCS 1, average TRB length 8");
	check(f->addr.out_ok, "qemu: DCBAA[slot] names the output device context the fake wrote");
	check(f->eval.count == 0, "qemu: no Evaluate Context: bMaxPacketSize0 is 8");
	check(f->nreqs >= 4 && f->reqs[0].request == 6 && f->reqs[0].value == 0x0100 &&
		  f->reqs[0].length == 8 && f->reqs[1].value == 0x0100 && f->reqs[1].length == 18 &&
		  f->reqs[2].value == 0x0200 && f->reqs[2].length == 9 &&
		  f->reqs[3].value == 0x0200 && f->reqs[3].length == 34,
	      "qemu: GET_DESCRIPTOR device 8, device 18, configuration 9, configuration 34");
	check(f->cfgep.count == 1 && f->cfgep.add == ((1u << 0) | (1u << 3)) &&
		  f->cfgep.entries == 3 && f->cfgep.dci == 3,
	      "qemu: Configure Endpoint: A0|A3, context entries 3 (DCI of endpoint 0x81)");
	check(
	    f->cfgep.ep_type == 7 && f->cfgep.mps == 8 && f->cfgep.cerr == 3 &&
		f->cfgep.interval == 6 && f->cfgep.esit == 8 && f->cfgep.dcs == 1 &&
		f->cfgep.avg == 8 && f->cfgep.burst == 0,
	    "qemu: interrupt IN context: type 7, max packet 8, CErr 3, Interval 6, ESIT 8, DCS 1");
	check(f->cfgep_seq != 0 && f->setconf_seq > f->cfgep_seq && kbd->configuration == 1,
	      "qemu: Configure Endpoint, then SET_CONFIGURATION(1)");
	check(kbd->protocol == 0 && kbd->set_protocol_count == 1,
	      "qemu: SET_PROTOCOL(boot) on interface 0");
	check(kbd->idle == 0 && kbd->set_idle_count == 1, "qemu: SET_IDLE(0) on interface 0");
	check(f->set_address_by_driver == 0 && f->req_before_address == 0 && f->ctl_bad == 0 &&
		  f->stalls == 0 && f->babbles == 0,
	      "qemu: control transfers well formed (Setup IDT/TRT, Data, Status), no SET_ADDRESS");
	check(count_owned(f, &f->slot[x.slot].ep[3], &bad) == DTV_XHCI_INT_QUEUED && bad == 0,
	      "qemu: %u Normal TRBs of 8 bytes with IOC queued on the interrupt ring",
	      DTV_XHCI_INT_QUEUED);
	check(f->db_without_flush == 0 && f->db_bad == 0 && f->bad_dma == 0 && f->bad_sync == 0,
	      "qemu: every doorbell follows dma_to_device; no stray doorbell, DMA or sync");
	/* The device, its interface, its endpoint, the keyboard, the slot: five lines, one to
	 * spare. */
	check(f->log_lines - lines <= 6 && f->log_unprefixed == 0 &&
		  strstr(f->log, "0627:0001") != NULL && strstr(f->log, "boot keyboard") != NULL,
	      "qemu: attach logs %u lines, all 'dtv xhci: ', with VID:PID and the keyboard",
	      f->log_lines - lines);
	/* A device without a boot mouse is driven as it always was. */
	check(!x.mouse_present && f->cfgep2.n == 0 &&
		  count_reqs(f, 0x21, DTV_HID_REQ_SET_PROTOCOL) == 1 &&
		  count_reqs(f, 0x21, DTV_HID_REQ_SET_IDLE) == 1,
	      "qemu: a keyboard without a boot mouse: one endpoint, the two requests of "
	      "interface 0");
	check(strstr(f->log, "mouse") == NULL,
	      "qemu: a keyboard without a boot mouse: no mouse line");

	/* A change on the enabled port (a link state change): acknowledged without writing PED. */
	port_notify(f, 2, DTV_XHCI_PORTSC_PLC);
	poll_all(&x);
	check(x.keyboard_present && (f->port[2].sc & DTV_XHCI_PORTSC_PED) != 0 &&
		  (f->port[2].sc & DTV_XHCI_PORTSC_PLC) == 0 && f->ped_writes == 0 &&
		  f->stale_acks == 0,
	      "qemu: PLC on the enabled port acknowledged, the port still enabled");

	/* Keys. */
	base = f->nkeys;
	report_of(r, 0, 0x04, 0);
	send_report(f, kbd, r);
	rc = poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x04, 1}};
		check(rc > 0 && keys_are(f, base, want, 1), "qemu: 'a' through the rings: down");
	}
	base = f->nkeys;
	report_of(r, 0, 0, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x04, 0}};
		check(keys_are(f, base, want, 1), "qemu: 'a' through the rings: up");
	}
	base = f->nkeys;
	report_of(r, 0x02, 0, 0);
	send_report(f, kbd, r);
	report_of(r, 0x02, 0x04, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0xe1, 1}, {0x04, 1}};
		check(keys_are(f, base, want, 2), "qemu: left shift, then 'a' with it held");
	}
	base = f->nkeys;
	memcpy(r, (const uint8_t[8]){0, 0, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09}, 8);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0xe1, 0}, {5, 1}, {6, 1},
						   {7, 1},    {8, 1}, {9, 1}};
		check(keys_are(f, base, want, 6), "qemu: six keys: shift up, five more presses");
	}
	base = f->nkeys;
	memcpy(r, (const uint8_t[8]){0, 0, 1, 1, 1, 1, 1, 1}, 8);
	send_report(f, kbd, r);
	poll_all(&x);
	check(f->nkeys == base, "qemu: a rollover report gives no key event");
	base = f->nkeys;
	report_of(r, 0, 0, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
		check(keys_are(f, base, want, 6), "qemu: the six keys released after the rollover");
	}

	/* 600 reports, in batches of 1 to 13 between polls: more than the queued TRBs, so the
	 * keyboard's FIFO waits for the TRBs queued again. */
	{
		uint32_t want_n = 0;
		bool order_ok = true;
		uint32_t wraps0 = f->slot[x.slot].ep[3].wraps;
		uint32_t er_wraps0 = f->er_wraps;
		uint32_t delivered0 = f->reports_delivered;
		uint64_t seen0 = x.reports_seen;
		static uint32_t want[1200][2];

		lines = f->log_lines;
		delays = (uint32_t)f->delay_calls;
		base = f->nkeys;
		sent = 0;
		for (i = 0; i < 600; i++) {
			uint8_t letter = (uint8_t)(0x04 + (i / 2) % 26);
			bool shift = (i / 2) % 10 == 0;

			if (i % 2 == 0) {
				report_of(r, shift ? 0x02 : 0, letter, 0);
				if (shift) {
					want[want_n][0] = 0xe1;
					want[want_n++][1] = 1;
				}
				want[want_n][0] = letter;
				want[want_n++][1] = 1;
			} else {
				report_of(r, 0, 0, 0);
				if (shift) {
					want[want_n][0] = 0xe1;
					want[want_n++][1] = 0;
				}
				want[want_n][0] = letter;
				want[want_n++][1] = 0;
			}
			send_report(f, kbd, r);
			sent++;
			if (sent == (i % 13) + 1 || i == 599) {
				poll_all(&x);
				sent = 0;
			}
		}
		poll_all(&x);
		order_ok = keys_are(f, base, (const uint32_t (*)[2])want, want_n);
		check(f->reports_delivered - delivered0 == 600 && x.reports_seen - seen0 == 600,
		      "600: all 600 reports went through the interrupt ring (%u)",
		      f->reports_delivered - delivered0);
		check(order_ok, "600: every key event delivered, in order (%u expected, %u got)",
		      want_n, f->nkeys - base);
		check(f->slot[x.slot].ep[3].wraps - wraps0 >= 2,
		      "600: the interrupt ring wrapped through its Link TRB (%u times)",
		      f->slot[x.slot].ep[3].wraps - wraps0);
		check(f->er_wraps - er_wraps0 >= 2, "600: the event ring wrapped (%u times)",
		      f->er_wraps - er_wraps0);
		check(f->ring_full == 0 && f->er_bad == 0,
		      "600: the event ring never overran ERDP (full %u, bad %u)", f->ring_full,
		      f->er_bad);
		check((f->erdp_lo & DTV_XHCI_ERDP_EHB) == 0,
		      "600: EHB cleared by the last ERDP write");
		check(f->log_lines == lines, "600: no log line per report");
		check((uint32_t)f->delay_calls == delays, "600: dtv_xhci_poll never waits");
		check(f->intr_bad == 0 && f->bad_dma == 0 && f->db_without_flush == 0,
		      "600: the TRBs queued again are Normal, IOC, within the driver's memory");
	}

	/* Disconnect with keys held, then re-attach. */
	report_of(r, 0x02, 0x05, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	base = f->nkeys;
	slot1 = x.slot;
	kbd = unplug(f, 2);
	rc = poll_all(&x);
	{
		static const uint32_t want[][2] = {{0xe1, 0}, {0x05, 0}};
		check(keys_are(f, base, want, 2), "disconnect: the keys held are released");
	}
	check(!x.keyboard_present && x.slot == 0, "disconnect: keyboard_present is false");
	check(f->disables == 1 && !f->slot[slot1].enabled && dcbaa_entry(f, slot1) == 0,
	      "disconnect: the slot is disabled and its DCBAA entry cleared");
	check((f->port[2].sc & DTV_XHCI_PORTSC_CHANGE) == 0 && f->accidental_acks == 0 &&
		  f->stale_acks == 0 && f->ped_writes == 0,
	      "disconnect: CSC acknowledged on purpose, nothing by accident");
	check(x.port_events >= 1 && (x.port_changed[0] & (1u << 1)) != 0,
	      "disconnect: the Port Status Change event of port 2 is recorded");
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_ENODEVICE, "disconnect: attach with nothing connected: ENODEVICE");
	f->next_slot = 5;
	plug(f, 2, kbd);
	poll_all(&x);
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.keyboard_present && x.slot == 5,
	      "re-attach: OK, on slot 5 (%d, slot %u)", rc, x.slot);
	base = f->nkeys;
	report_of(r, 0, 0x06, 0);
	send_report(f, kbd, r);
	report_of(r, 0, 0, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x06, 1}, {0x06, 0}};
		check(keys_are(f, base, want, 2), "re-attach: 'c' goes through");
	}

	/* Eight more cycles: the command ring (32 TRBs) wraps through its Link TRB. */
	{
		bool all_ok = true;

		for (i = 0; i < 8; i++) {
			kbd = unplug(f, 2);
			poll_all(&x);
			plug(f, 2, kbd);
			poll_all(&x);
			all_ok = all_ok && dtv_xhci_attach_keyboard(&x) == DTV_XHCI_OK;
		}
		base = f->nkeys;
		report_of(r, 0, 0x07, 0);
		send_report(f, kbd, r);
		poll_all(&x);
		check(
		    all_ok && f->cr_wraps >= 1 && f->nkeys == base + 1,
		    "cycles: 8 more attaches, the command ring wrapped (%u), keys still go through",
		    f->cr_wraps);
		check(f->accidental_acks == 0 && f->stale_acks == 0 && f->ped_writes == 0 &&
			  f->bad_dma == 0 && f->db_bad == 0 && f->bad_commands == 0,
		      "cycles: no PORTSC accident, no stray DMA, doorbell or command");
	}

	base = f->nkeys;
	check(f->nmev == 0 && f->mouse_delivered == 0 && x.mouse_dci == 0,
	      "qemu: a keyboard without a boot mouse: no mouse callback in the whole run");
	dtv_xhci_stop(&x);
	{
		static const uint32_t want[][2] = {{0x07, 0}};
		check(keys_are(f, base, want, 1), "stop: the key still down is released");
	}
	check(live_allocs(f) == 0 && f->bad_free == 0, "stop: every DMA allocation freed (%u live)",
	      live_allocs(f));
	check((f->usbsts & DTV_XHCI_STS_HCH) != 0 && !x.started, "stop: the controller is halted");
	check(dtv_xhci_poll(&x) == DTV_XHCI_ENODEV &&
		  dtv_xhci_attach_keyboard(&x) == DTV_XHCI_ENODEV,
	      "stop: poll and attach on a stopped controller: ENODEV");
	fake_free(f);
}

/* 64-byte contexts, other register offsets, port power control, a keyboard whose
 * bMaxPacketSize0 is 32 (Evaluate Context), on a USB2 port with Port Status Change events
 * raised when the ports are powered. */
static void scenario_csz(void)
{
	struct fake *f = fake_new();
	struct fake_dev *kbd = kbd_new(DTV_XHCI_SPEED_FULL, 32, 1);
	struct dtv_xhci x;
	uint8_t r[8];
	uint32_t base;
	int rc;

	f->csz = true;
	f->ppc = true;
	f->caplength = 0x20;
	f->rtsoff = 0x600;
	f->dboff = 0x800;
	f->hciversion = 0x0110;
	f->max_slots = 32;
	plug(f, 3, kbd);
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_OK && x.ctx_size == 64, "csz: start OK with 64-byte contexts");
	check_started(f, &x, false, "csz");
	check(f->powered_ports == 8 && f->power_offs == 0 && f->accidental_acks == 0,
	      "csz: port power control: the 8 ports powered, none powered off");
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.port == 3, "csz: attach OK on port 3 (%d)", rc);
	check(f->addr.count == 1 && f->addr.add == 3 && f->addr.entries == 1 && f->addr.port == 3 &&
		  f->addr.ep_type == 4 && f->addr.mps == 8 && f->addr.avg == 8,
	      "csz: Address Device contexts read at 64-byte strides");
	check(f->eval.count == 1 && f->eval.add == 2 && f->eval.drop == 0 && f->eval.mps == 32 &&
		  f->slot[x.slot].ep[1].mps == 32 && x.ep0_mps == 32,
	      "csz: Evaluate Context with A1 alone sets EP0's max packet size to 32");
	check(f->babbles == 0 && f->nreqs >= 2 && f->reqs[1].length == 18,
	      "csz: the 18-byte device descriptor read after the Evaluate Context, no babble");
	check(f->cfgep.count == 1 && f->cfgep.dci == 3 && f->cfgep.ep_type == 7 &&
		  f->cfgep.mps == 8 && f->cfgep.interval == 3 && f->cfgep.esit == 8,
	      "csz: Configure Endpoint read at 64-byte strides (Interval 3 for bInterval 1)");
	check(x.port_events >= 1 && f->ped_writes == 0 && f->stale_acks == 0,
	      "csz: the connect events after power-on handled without a PORTSC accident");
	base = f->nkeys;
	report_of(r, 0, 0x1d, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x1d, 1}};
		check(keys_are(f, base, want, 1), "csz: 'z' goes through");
	}
	base = f->nkeys;
	dtv_xhci_stop(&x);
	{
		static const uint32_t want[][2] = {{0x1d, 0}};
		check(keys_are(f, base, want, 1) && live_allocs(f) == 0,
		      "csz: stop releases 'z' and frees everything");
	}
	fake_free(f);
}

/* Scratchpad buffers (35: both halves of the HCSPARAMS2 field), interrupts on, a high-speed
 * keyboard, Port Status Change events already pending at Run. */
static void scenario_scratchpad(void)
{
	struct fake *f = fake_new();
	struct fake_dev *kbd = kbd_new(DTV_XHCI_SPEED_HIGH, 64, 4);
	struct dtv_xhci x;
	uint8_t r[8];
	uint32_t base, edges;
	int rc;

	f->scratchpads = 35;
	f->psc_on_run = true;
	plug(f, 1, kbd);
	rc = dtv_xhci_start(&x, &g_ops, f, true);
	check(rc == DTV_XHCI_OK && x.scratchpads == 35, "scratchpad: start OK, 35 buffers read");
	check_started(f, &x, true, "scratchpad");
	check(f->scratch_ok && f->scratch_seen == 35,
	      "scratchpad: DCBAA[0] names 35 distinct page-aligned buffers in the driver's memory");
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.speed == DTV_XHCI_SPEED_HIGH,
	      "scratchpad: high-speed keyboard attached (%d)", rc);
	check(x.port_events >= 1, "scratchpad: the event pending at Run was handled");
	check(f->addr.mps == 64 && f->addr.speed == DTV_XHCI_SPEED_HIGH && f->eval.count == 0,
	      "scratchpad: high speed: EP0 max packet 64, no Evaluate Context");
	check(f->cfgep.interval == 3, "scratchpad: high speed bInterval 4 gives Interval 3");
	f->iman &= ~DTV_XHCI_IMAN_IP;
	f->usbsts &= ~DTV_XHCI_STS_EINT;
	edges = f->irq_edges;
	report_of(r, 0, 0x04, 0);
	send_report(f, kbd, r);
	check(f->irq_edges == edges + 1 && (f->iman & DTV_XHCI_IMAN_IP) != 0 &&
		  (f->usbsts & DTV_XHCI_STS_EINT) != 0,
	      "irq: a report raises the interrupt (IMAN.IP, USBSTS.EINT)");
	dtv_xhci_ack_irq(&x);
	check((f->iman & DTV_XHCI_IMAN_IP) == 0 && (f->usbsts & DTV_XHCI_STS_EINT) == 0 &&
		  (f->iman & DTV_XHCI_IMAN_IE) != 0,
	      "irq: dtv_xhci_ack_irq clears IMAN.IP and USBSTS.EINT and keeps IE");
	base = f->nkeys;
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x04, 1}};
		check(keys_are(f, base, want, 1), "irq: the key of that interrupt is read by poll");
	}
	dtv_xhci_stop(&x);
	check(live_allocs(f) == 0 && f->bad_free == 0 && (f->iman & DTV_XHCI_IMAN_IE) == 0,
	      "scratchpad: stop frees the scratchpad buffers too, and turns the interrupter off");
	fake_free(f);
}

/* A boot mouse: ENOTSUP, its slot disabled. */
static void scenario_not_keyboard(void)
{
	struct fake *f = fake_new();
	struct dtv_xhci x;
	int rc;

	plug(f, 1, mouse_new());
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_OK, "mouse: start OK");
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_ENOTSUP, "mouse: attach gives ENOTSUP (%d)", rc);
	check(f->enables == 1 && f->disables == 1 && !f->slot[1].enabled && dcbaa_entry(f, 1) == 0,
	      "mouse: the slot enabled for it is disabled again, its DCBAA entry cleared");
	check(!x.keyboard_present && x.slot == 0 && f->cfgep.count == 0 &&
		  count_reqs(f, 0x00, DTV_USB_REQ_SET_CONFIGURATION) == 0,
	      "mouse: not configured, no keyboard");
	check(!x.mouse_present && f->nmev == 0 && strstr(f->log, "boot mouse") == NULL,
	      "mouse: a boot mouse without a keyboard is not bound either: no mouse "
	      "callback");
	check(strstr(f->log, "0627:0002 is not a boot keyboard") != NULL,
	      "mouse: the log says it is not a boot keyboard");
	dtv_xhci_stop(&x);
	check(live_allocs(f) == 0, "mouse: stop frees everything");
	fake_free(f);
}

/*
 * A keyboard on a port the probe of the mass storage looked at first, as the receiver of the
 * board on 2026-12-14: the probe addresses the device, reads it, finds no mass storage and
 * disables its slot; the device stays addressed.  The keyboard attach resets the port before
 * it addresses the device again.
 */
static void scenario_probe_then_keyboard(void)
{
	struct fake *f = fake_new();
	struct fake_dev *rcv = receiver_new();
	struct dtv_xhci x;
	uint32_t base;
	uint8_t r[8];
	int rc;

	plug(f, 2, rcv);
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_OK, "probe: start OK");
	rc = rc == DTV_XHCI_OK ? dtv_xhci_attach_msd(&x) : rc;
	check(rc == DTV_XHCI_ENOTSUP && !x.msd_present && f->enables == 1 && f->disables == 1,
	      "probe: the receiver is not mass storage: ENOTSUP, its slot disabled (%d)", rc);
	check(rcv->addressed && f->port_resets == 1,
	      "probe: the device stays addressed once its slot is disabled");
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.keyboard_present && x.kbd.interface == 0 &&
		  x.kbd.ep_addr == 0x81 && x.kbd.max_packet == 8,
	      "probe: its keyboard is attached after the probe (%d)", rc);
	check(x.mouse_present && x.mouse.interface == 1 && x.mouse_dci == 5,
	      "probe: and its boot mouse with it: interface 1, endpoint 5");
	check(f->port_resets == 2 && f->addr.count == 2 &&
		  strstr(f->log, "completion code") == NULL,
	      "probe: the port is reset before the device is addressed again, no command fails");
	check(strstr(f->log, "keyboard configured, slot") != NULL,
	      "probe: the log says the keyboard is configured");
	check(
	    strstr(f->log,
		   "interface 1: class 0x03 (HID), subclass 0x01, protocol 0x02, 1 endpoint(s)") !=
		NULL,
	    "probe: the log says what the device holds");
	check(strstr(f->log, "interface 1: endpoint 0x82: interrupt IN, wMaxPacketSize 0x000a, "
			     "bInterval 1") != NULL,
	      "probe: the log says the endpoint of its second interface");
	check(strstr(f->log, "interface 2: class 0x03 (HID), subclass 0x00, protocol 0x00") != NULL,
	      "probe: the log says the third interface, which nothing binds");
	base = f->nkeys;
	report_of(r, 0, 0x2c, 0);
	send_report(f, rcv, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x2c, 1}};
		check(keys_are(f, base, want, 1), "probe: space goes through");
	}
	dtv_xhci_stop(&x);
	check(live_allocs(f) == 0, "probe: stop frees everything");
	fake_free(f);
}

/* A keyboard that STALLs SET_IDLE still works. */
static void scenario_set_idle_stall(void)
{
	struct fake *f = fake_new();
	struct fake_dev *kbd = kbd_new(DTV_XHCI_SPEED_LOW, 8, 10);
	struct dtv_xhci x;
	uint8_t r[8];
	uint32_t base;
	int rc;

	kbd->stall_set_idle = true;
	plug(f, 4, kbd);
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	rc = rc == DTV_XHCI_OK ? dtv_xhci_attach_keyboard(&x) : rc;
	check(rc == DTV_XHCI_OK && x.speed == DTV_XHCI_SPEED_LOW && f->stalls == 1,
	      "set_idle: a low-speed keyboard that STALLs SET_IDLE is attached (%d)", rc);
	check(strstr(f->log, "SET_IDLE refused") != NULL, "set_idle: the refusal is logged");
	base = f->nkeys;
	report_of(r, 0, 0x2c, 0);
	send_report(f, kbd, r);
	poll_all(&x);
	{
		static const uint32_t want[][2] = {{0x2c, 1}};
		check(keys_are(f, base, want, 1), "set_idle: space goes through");
	}
	dtv_xhci_stop(&x);
	fake_free(f);
}

/*
 * The receiver of the board (045e:0745): its boot keyboard and its boot mouse in one slot, each
 * on its own interrupt ring; the reports of each through its own.
 */
static void scenario_receiver(void)
{
	struct fake *f = fake_new();
	struct fake_dev *rcv = receiver_new();
	struct dtv_xhci x;
	uint8_t r[10];
	uint32_t base, mbase, lines, i, bad = 0, edges, slot1;
	int rc;

	plug(f, 2, rcv);
	rc = dtv_xhci_start(&x, &g_ops, f, true);
	check(rc == DTV_XHCI_OK, "receiver: start OK");

	lines = f->log_lines;
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.keyboard_present && x.mouse_present,
	      "receiver: attach returns OK, with the keyboard and the mouse of the device (%d)",
	      rc);
	check(x.slot == 1 && x.kbd_dci == 3 && x.mouse_dci == 5,
	      "receiver: slot 1; endpoint 3 for 0x81 and endpoint 5 for 0x82 (xHCI 1.2, 4.5.1)");
	check(x.kbd.interface == 0 && x.kbd.ep_addr == 0x81 && x.kbd.max_packet == 8 &&
		  x.kbd.interval == 4,
	      "receiver: the keyboard as the board showed it: interface 0, endpoint 0x81, 8 bytes, "
	      "bInterval 4");
	check(x.mouse.config_value == 1 && x.mouse.interface == 1 && x.mouse.alt_setting == 0 &&
		  x.mouse.ep_addr == 0x82 && x.mouse.max_packet == 10 && x.mouse.mult == 0 &&
		  x.mouse.interval == 1,
	      "receiver: the mouse as the board showed it: interface 1, endpoint 0x82, 10 bytes, "
	      "bInterval 1");

	/* One Configure Endpoint for the two endpoints: the slot's context entries reach the last.
	 */
	check(f->cfgep.count == 1 && f->cfgep.drop == 0 &&
		  f->cfgep.add == ((1u << 0) | (1u << 3) | (1u << 5)) && f->cfgep.entries == 5,
	      "receiver: one Configure Endpoint: A0|A3|A5, context entries 5");
	check(f->cfgep.dci == 3 && f->cfgep.ep_type == 7 && f->cfgep.cerr == 3 &&
		  f->cfgep.mps == 8 && f->cfgep.interval == 5 && f->cfgep.esit == 8 &&
		  f->cfgep.dcs == 1 && f->cfgep.avg == 8 && f->cfgep.burst == 0,
	      "receiver: the keyboard's endpoint context: interrupt IN, CErr 3, 8 bytes, "
	      "Interval 5 (4 ms), ESIT 8, DCS 1");
	check(f->cfgep2.n == 1 && f->cfgep2.dci == 5 && f->cfgep2.ep_type == 7 &&
		  f->cfgep2.cerr == 3 && f->cfgep2.mps == 10 && f->cfgep2.interval == 3 &&
		  f->cfgep2.esit == 10 && f->cfgep2.dcs == 1 && f->cfgep2.avg == 10 &&
		  f->cfgep2.burst == 0,
	      "receiver: the mouse's endpoint context: interrupt IN, CErr 3, 10 bytes, Interval 3 "
	      "(1 ms), ESIT 10, DCS 1");
	check(f->cfgep.deq != 0 && f->cfgep2.deq != 0 && f->cfgep2.deq != f->cfgep.deq &&
		  f->slot[x.slot].ep[3].enabled && f->slot[x.slot].ep[5].enabled,
	      "receiver: two rings: endpoint 3 and endpoint 5 enabled in the slot");
	check(f->cfgep_seq != 0 && f->setconf_seq > f->cfgep_seq && rcv->configuration == 1 &&
		  f->setconf_eps == ((1u << 1) | (1u << 3) | (1u << 5)),
	      "receiver: both endpoints configured before SET_CONFIGURATION(1)");
	check(count_owned(f, &f->slot[x.slot].ep[3], &bad) == DTV_XHCI_INT_QUEUED && bad == 0,
	      "receiver: %u Normal TRBs of 8 bytes with IOC queued on the keyboard's ring",
	      DTV_XHCI_INT_QUEUED);
	check(count_owned_len(f, &f->slot[x.slot].ep[5], 10, &bad) == DTV_XHCI_INT_QUEUED &&
		  bad == 0,
	      "receiver: %u Normal TRBs of 10 bytes with IOC queued on the mouse's ring: the "
	      "endpoint's max packet size",
	      DTV_XHCI_INT_QUEUED);
	check((f->slot[x.slot].doorbells & ((1u << 3) | (1u << 5))) == ((1u << 3) | (1u << 5)),
	      "receiver: the doorbell rung on endpoint 3 and on endpoint 5");

	check(
	    rcv->protocol == 0 && rcv->set_protocol_count == 1 && rcv->idle == 0 &&
		rcv->set_idle_count == 1,
	    "receiver: the keyboard's SET_PROTOCOL(boot) and SET_IDLE(0) still go to interface 0");
	check(rcv->mouse_protocol == 0 && rcv->mouse_set_protocol_count == 1,
	      "receiver: SET_PROTOCOL(boot) goes to interface 1, the mouse's");
	check(rcv->mouse_idle == 0 && rcv->mouse_set_idle_count == 1,
	      "receiver: SET_IDLE(0) goes to interface 1, the mouse's");
	{
		uint32_t setconf = find_req(f, 0x00, DTV_USB_REQ_SET_CONFIGURATION, 1, 0);
		uint32_t kbd_protocol = find_req(f, 0x21, DTV_HID_REQ_SET_PROTOCOL, 0, 0);
		uint32_t kbd_idle = find_req(f, 0x21, DTV_HID_REQ_SET_IDLE, 0, 0);
		uint32_t protocol = find_req(f, 0x21, DTV_HID_REQ_SET_PROTOCOL, 0, 1);
		uint32_t idle = find_req(f, 0x21, DTV_HID_REQ_SET_IDLE, 0, 1);

		check(setconf < kbd_protocol && kbd_protocol < kbd_idle && kbd_idle < protocol &&
			  protocol < idle && idle < MAX_REQS,
		      "receiver: SET_CONFIGURATION, then the keyboard's two requests, then the "
		      "mouse's "
		      "two");
		check(count_reqs(f, 0x00, DTV_USB_REQ_SET_CONFIGURATION) == 1 &&
			  count_reqs(f, 0x21, DTV_HID_REQ_SET_PROTOCOL) == 2 &&
			  count_reqs(f, 0x21, DTV_HID_REQ_SET_IDLE) == 2,
		      "receiver: one SET_CONFIGURATION, two SET_PROTOCOL, two SET_IDLE");
	}
	check(f->stalls == 0 && f->babbles == 0 && f->ctl_bad == 0 && f->bad_commands == 0 &&
		  f->req_before_address == 0,
	      "receiver: control transfers well formed, nothing refused, no bad command");
	check(f->db_without_flush == 0 && f->db_bad == 0 && f->bad_dma == 0 && f->bad_sync == 0,
	      "receiver: every doorbell follows dma_to_device; no stray doorbell, DMA or sync");
	check(strstr(f->log,
		     "dtv xhci: boot keyboard: configuration 1, interface 0, endpoint 0x81, 8 "
		     "bytes, bInterval 4\n") != NULL &&
		  strstr(f->log,
			 "dtv xhci: boot mouse: configuration 1, interface 1, endpoint 0x82, 10 "
			 "bytes, bInterval 1\n") != NULL,
	      "receiver: the log says what it binds: the keyboard, then the mouse");
	check(strstr(f->log, "dtv xhci: keyboard configured, slot 1, endpoint 3\n") != NULL &&
		  strstr(f->log, "dtv xhci: mouse configured, slot 1, endpoint 5\n") != NULL,
	      "receiver: the log says the keyboard configured on endpoint 3 and the mouse on "
	      "endpoint 5");
	/* The device, its three interfaces and their endpoints, the keyboard, the mouse, the two
	 * configured: eleven lines, one to spare. */
	check(f->log_lines - lines <= 12 && f->log_unprefixed == 0,
	      "receiver: attach logs %u lines, all 'dtv xhci: '", f->log_lines - lines);

	/* The reports (H/App. B.2): three bytes, the fourth when the wheel turned. */
	base = f->nkeys;
	mbase = f->nmev;
	mouse_report_of(r, 0x01, 5, -2, 0);
	send_mouse_report(f, rcv, r, 3);
	rc = poll_all(&x);
	{
		static const int32_t want[][4] = {{5, -2, 0, 0x1}};
		check(rc > 0 && mice_are(f, mbase, want, 1) && f->nkeys == base,
		      "receiver: {01 05 fe}: dx 5, dy -2, button 1 down, no key");
	}
	mbase = f->nmev;
	mouse_report_of(r, 0x00, 0, 0, 0);
	send_mouse_report(f, rcv, r, 3);
	poll_all(&x);
	{
		static const int32_t want[][4] = {{0, 0, 0, 0}};
		check(mice_are(f, mbase, want, 1), "receiver: the release: buttons 0");
	}
	mbase = f->nmev;
	mouse_report_of(r, 0x02, 1, 0, 5);
	send_mouse_report(f, rcv, r, 4);
	mouse_report_of(r, 0x02, 0, 0, -1);
	send_mouse_report(f, rcv, r, 4);
	poll_all(&x);
	{
		static const int32_t want[][4] = {{1, 0, 5, 0x2}, {0, 0, -1, 0x2}};
		check(mice_are(f, mbase, want, 2),
		      "receiver: four bytes: the wheel, up 5 then down 1");
	}
	mbase = f->nmev;
	memcpy(r, (const uint8_t[10]){0x05, 0x7F, 0x80, 0x02, 0xDE, 0xAD, 0xBE, 0xEF, 0, 0}, 10);
	send_mouse_report(f, rcv, r, 10);
	poll_all(&x);
	{
		static const int32_t want[][4] = {{127, -128, 2, 0x5}};
		check(mice_are(f, mbase, want, 1) && f->mouse_over == 0,
		      "receiver: the endpoint's whole packet of 10 bytes: the first four are the "
		      "report");
	}

	/* Under three bytes there is no report: refused, said once, and the ring goes on. */
	lines = f->log_lines;
	mbase = f->nmev;
	mouse_report_of(r, 0x03, 1, 0, 0);
	send_mouse_report(f, rcv, r, 2);
	send_mouse_report(f, rcv, r, 1);
	mouse_report_of(r, 0x03, 2, 3, 0);
	send_mouse_report(f, rcv, r, 3);
	poll_all(&x);
	{
		static const int32_t want[][4] = {{2, 3, 0, 0x3}};
		check(mice_are(f, mbase, want, 1) && x.mouse_short == 2,
		      "receiver: reports of 2 and 1 bytes are refused: no callback; the one after "
		      "goes "
		      "through");
	}
	check(f->log_lines == lines + 1 &&
		  strstr(f->log, "dtv xhci: mouse report of 2 bytes, refused\n") != NULL,
	      "receiver: the refusal is said once, not per report");

	/* A key and a mouse report, each through its own ring, read by one poll. */
	base = f->nkeys;
	mbase = f->nmev;
	mouse_report_of(r, 0x01, 0, 0, 0);
	send_mouse_report(f, rcv, r, 3);
	report_of(r, 0, 0x04, 0);
	send_report(f, rcv, r);
	mouse_report_of(r, 0x00, 1, 1, 0);
	send_mouse_report(f, rcv, r, 3);
	report_of(r, 0, 0, 0);
	send_report(f, rcv, r);
	poll_all(&x);
	{
		static const uint32_t keys[][2] = {{0x04, 1}, {0x04, 0}};
		static const int32_t mice[][4] = {{0, 0, 0, 0x1}, {1, 1, 0, 0}};
		check(keys_are(f, base, keys, 2) && mice_are(f, mbase, mice, 2),
		      "receiver: keys and mouse reports interleaved, each in its own order");
	}

	f->iman &= ~DTV_XHCI_IMAN_IP;
	f->usbsts &= ~DTV_XHCI_STS_EINT;
	edges = f->irq_edges;
	mbase = f->nmev;
	mouse_report_of(r, 0, 0, 0, 1);
	send_mouse_report(f, rcv, r, 4);
	check(f->irq_edges == edges + 1 && (f->iman & DTV_XHCI_IMAN_IP) != 0,
	      "receiver: a mouse report raises the interrupt (IMAN.IP)");
	dtv_xhci_ack_irq(&x);
	poll_all(&x);
	{
		static const int32_t want[][4] = {{0, 0, 1, 0}};
		check(mice_are(f, mbase, want, 1),
		      "receiver: the report of that interrupt is read by poll");
	}

	/* 100 reports, in batches between polls: more than the TRBs queued, so the FIFO waits for
	 * the TRBs queued again; only the four-byte ones carry a wheel. */
	{
		static int32_t want[100][4];
		uint32_t wraps0 = f->slot[x.slot].ep[5].wraps;
		uint32_t delivered0 = f->mouse_delivered;
		uint32_t sent = 0;

		lines = f->log_lines;
		mbase = f->nmev;
		for (i = 0; i < 100; i++) {
			int dx = (int)(i % 100) - 50;
			int dy = (i & 1u) != 0u ? (int)(i % 17) - 17 : (int)(i % 17);
			int wheel = (int)(i % 7) - 3;
			uint32_t len = i % 3 == 0u ? 4u : 3u;

			mouse_report_of(r, (uint8_t)(i % 8), dx, dy, wheel);
			send_mouse_report(f, rcv, r, len);
			want[i][0] = dx;
			want[i][1] = dy;
			want[i][2] = len == 4u ? wheel : 0;
			want[i][3] = i % 8;
			sent++;
			if (sent == (i % 20) + 1u || i == 99u) {
				poll_all(&x);
				sent = 0;
			}
		}
		poll_all(&x);
		check(f->mouse_delivered - delivered0 == 100 && mice_are(f, mbase, want, 100),
		      "100: all 100 mouse reports went through, in order, the wheel only of the "
		      "four-byte ones");
		check(f->slot[x.slot].ep[5].wraps - wraps0 >= 1,
		      "100: the mouse's ring wrapped through its Link TRB (%u times)",
		      f->slot[x.slot].ep[5].wraps - wraps0);
		check(f->log_lines == lines && f->intr_bad == 0 && f->ring_full == 0 &&
			  f->mouse_over == 0 && f->bad_dma == 0 && f->db_bad == 0,
		      "100: no log line per report; the TRBs queued again are Normal, IOC, within "
		      "the "
		      "driver's memory");
	}

	/* Unplugged with a key and a button held: both released, the slot of the two endpoints
	 * disabled once. */
	mouse_report_of(r, 0x01, 0, 0, 0);
	send_mouse_report(f, rcv, r, 3);
	report_of(r, 0x02, 0x05, 0);
	send_report(f, rcv, r);
	poll_all(&x);
	mbase = f->nmev;
	base = f->nkeys;
	slot1 = x.slot;
	rcv = unplug(f, 2);
	poll_all(&x);
	{
		static const uint32_t keys[][2] = {{0xe1, 0}, {0x05, 0}};
		static const int32_t mice[][4] = {{0, 0, 0, 0}};
		check(keys_are(f, base, keys, 2), "unplug: the keys held are released");
		check(mice_are(f, mbase, mice, 1),
		      "unplug: the button held is released: one report, "
		      "buttons 0");
		check(!x.keyboard_present && !x.mouse_present && x.slot == 0 && f->disables == 1 &&
			  !f->slot[slot1].enabled && dcbaa_entry(f, slot1) == 0,
		      "unplug: the slot of the two endpoints is disabled once");
	}

	plug(f, 2, rcv);
	poll_all(&x);
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_OK && x.keyboard_present && x.mouse_present && x.mouse_buttons == 0,
	      "re-attach: OK, with the keyboard and the mouse again (%d)", rc);
	mbase = f->nmev;
	mouse_report_of(r, 0x04, 0, 0, 0);
	send_mouse_report(f, rcv, r, 3);
	poll_all(&x);
	{
		static const int32_t want[][4] = {{0, 0, 0, 0x4}};
		check(mice_are(f, mbase, want, 1), "re-attach: a mouse report goes through again");
	}

	/* The mouse's endpoint fails: said once, the mouse stops, the keyboard goes on. */
	f->mouse_fail_at = f->mouse_delivered + 1;
	lines = f->log_lines;
	mbase = f->nmev;
	mouse_report_of(r, 0x00, 1, 0, 0);
	send_mouse_report(f, rcv, r, 3);
	poll_all(&x);
	check(f->nmev == mbase && x.mouse_halted && x.mouse_present && x.keyboard_present,
	      "halt: a failed transfer halts the mouse's endpoint; the keyboard stays");
	check(f->log_lines == lines + 1 &&
		  strstr(f->log, "dtv xhci: mouse endpoint halted, completion code 3\n") != NULL,
	      "halt: said on the log, once");
	base = f->nkeys;
	report_of(r, 0, 0x06, 0);
	send_report(f, rcv, r);
	poll_all(&x);
	{
		static const uint32_t keys[][2] = {{0x06, 1}};
		check(keys_are(f, base, keys, 1),
		      "halt: the keyboard goes on through its endpoint");
	}

	/* Stop: the key and the button still held are released, the two rings and their buffers
	 * freed, and a second stop frees nothing twice. */
	mbase = f->nmev;
	dtv_xhci_stop(&x);
	{
		static const int32_t mice[][4] = {{0, 0, 0, 0}};
		check(mice_are(f, mbase, mice, 1) && live_allocs(f) == 0 && f->bad_free == 0 &&
			  f->nmev == mbase + 1,
		      "stop: the button the device still held is released; everything is freed (%u "
		      "live)",
		      live_allocs(f));
	}
	dtv_xhci_stop(&x);
	check(live_allocs(f) == 0 && f->bad_free == 0 && !x.started && !x.mouse_present,
	      "stop: a second stop frees nothing twice");
	fake_free(f);
}

/*
 * The receiver refuses SET_IDLE (H/§7.2.4: optional): on its mouse's interface alone, or on
 * both, where the mouse's requests follow the keyboard's refused one.
 */
static void scenario_receiver_set_idle_stall(bool keyboard_stalls)
{
	const char *name = keyboard_stalls ? "both stall" : "mouse stall";
	struct fake *f = fake_new();
	struct fake_dev *rcv = receiver_new();
	struct dtv_xhci x;
	uint8_t r[10];
	uint32_t base, mbase;
	int rc;

	rcv->mouse_stall_set_idle = true;
	rcv->stall_set_idle = keyboard_stalls;
	plug(f, 2, rcv);
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	rc = rc == DTV_XHCI_OK ? dtv_xhci_attach_keyboard(&x) : rc;
	check(rc == DTV_XHCI_OK && x.keyboard_present && x.mouse_present,
	      "%s: attached although SET_IDLE is refused (%d)", name, rc);
	check(f->stalls == (keyboard_stalls ? 2u : 1u) && rcv->protocol == 0 &&
		  rcv->set_protocol_count == 1 && rcv->mouse_protocol == 0 &&
		  rcv->mouse_set_protocol_count == 1 &&
		  rcv->set_idle_count == (keyboard_stalls ? 0u : 1u) &&
		  rcv->mouse_set_idle_count == 0,
	      "%s: SET_PROTOCOL(boot) accepted on both interfaces, SET_IDLE refused on %s", name,
	      keyboard_stalls ? "both" : "the mouse's");
	check(strstr(f->log, "SET_IDLE refused") != NULL &&
		  strstr(f->log, "dtv xhci: mouse configured, slot") != NULL,
	      "%s: the refusal is logged, the log says the mouse is configured", name);
	if (keyboard_stalls) {
		check(f->ep_resets == 2 && f->tr_deqs == 2 && f->bad_commands == 0,
		      "both stall: EP0 reset after each refusal: two Reset Endpoint, two Set TR "
		      "Dequeue Pointer");
	}
	base = f->nkeys;
	mbase = f->nmev;
	mouse_report_of(r, 0x01, 1, 0, 0);
	send_mouse_report(f, rcv, r, 3);
	report_of(r, 0, 0x04, 0);
	send_report(f, rcv, r);
	poll_all(&x);
	{
		static const uint32_t keys[][2] = {{0x04, 1}};
		static const int32_t mice[][4] = {{1, 0, 0, 0x1}};
		check(keys_are(f, base, keys, 1) && mice_are(f, mbase, mice, 1),
		      "%s: a key and a mouse report still go through", name);
	}
	dtv_xhci_stop(&x);
	check(live_allocs(f) == 0 && f->bad_free == 0, "%s: stop frees everything", name);
	fake_free(f);
}

/* What a walk says, in the order it says it: one letter by descriptor, its fields after. */
struct walk_log {
	char text[512];
	size_t len;
};

static void walk_note(struct walk_log *w, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(w->text + w->len, sizeof(w->text) - w->len, fmt, ap);
	va_end(ap);
	if (n > 0 && (size_t)n < sizeof(w->text) - w->len) {
		w->len += (size_t)n;
	}
}

static void walk_iface(void *ctx, const struct dtv_xhci_iface_desc *d)
{
	struct walk_log *w = ctx;

	walk_note(w, "I%u/%u:%02x.%02x.%02x:%u;", d->number, d->alt_setting, d->class_code,
		  d->subclass, d->protocol, d->endpoints);
}

static void walk_ep(void *ctx, const struct dtv_xhci_ep_desc *d)
{
	struct walk_log *w = ctx;

	walk_note(w, "E%u:%02x.%02x.%u.%u;", d->interface, d->address, d->attributes, d->max_packet,
		  d->interval);
}

/* The walk says each interface and each endpoint of a configuration, in order, and refuses
 * what holds no interface. */
static void test_walk_config(void)
{
	struct fake_dev *rcv = receiver_new();
	struct fake_dev *none = dev_new(DTV_XHCI_SPEED_FULL, 8, 1, 5);
	struct walk_log w;
	int rc;

	memset(&w, 0, sizeof(w));
	rc = dtv_xhci_walk_config(rcv->cfg, rcv->cfg_len, walk_iface, walk_ep, &w);
	check(rc == 3, "walk: the receiver has three interfaces (%d)", rc);
	check(strcmp(w.text, "I0/0:03.01.01:1;E0:81.03.8.4;I1/0:03.01.02:1;E1:82.03.10.1;"
			     "I2/0:03.00.00:1;E2:83.03.32.1;") == 0,
	      "walk: each interface, then its endpoint: %s", w.text);
	rc = dtv_xhci_walk_config(NULL, 40, walk_iface, walk_ep, &w);
	check(rc == DTV_XHCI_EIO, "walk: no descriptor is an error (%d)", rc);
	rc = dtv_xhci_walk_config(rcv->cfg, 8, walk_iface, walk_ep, &w);
	check(rc == DTV_XHCI_EIO, "walk: a descriptor shorter than its header is an error (%d)",
	      rc);
	rc = dtv_xhci_walk_config(none->cfg, none->cfg_len, walk_iface, walk_ep, &w);
	check(rc == DTV_XHCI_EIO, "walk: a configuration without an interface is an error (%d)",
	      rc);
	rc = dtv_xhci_walk_config(rcv->cfg, rcv->cfg_len, NULL, NULL, NULL);
	check(rc == 3, "walk: a NULL callback is skipped (%d)", rc);
	memset(&w, 0, sizeof(w));
	rc = dtv_xhci_walk_config(rcv->cfg, rcv->cfg_len - 1, walk_iface, walk_ep, &w);
	check(rc == 3 && strstr(w.text, "E2:") == NULL,
	      "walk: a descriptor cut at the end stops the walk, what came before is said (%d: %s)",
	      rc, w.text);
}

/* A controller that never completes a command: ETIMEDOUT, in bounded time. */
static void scenario_stuck(void)
{
	struct fake *f = fake_new();
	struct dtv_xhci x;
	uint64_t t0, reads0;
	int rc;

	f->commands_stuck = true;
	plug(f, 1, kbd_new(DTV_XHCI_SPEED_FULL, 8, 10));
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_OK, "stuck: start OK (it issues no command)");
	t0 = f->now;
	reads0 = f->reads;
	rc = dtv_xhci_attach_keyboard(&x);
	check(rc == DTV_XHCI_ETIMEDOUT, "stuck: attach gives ETIMEDOUT (%d)", rc);
	check(f->now - t0 >= 5000000 && f->now - t0 <= 6000000,
	      "stuck: after %llu us of fake time (5 s bound for the command)",
	      (unsigned long long)(f->now - t0));
	check(f->reads - reads0 < 100000, "stuck: %llu register reads",
	      (unsigned long long)(f->reads - reads0));
	check(strstr(f->log, "enable slot: no completion") != NULL,
	      "stuck: the log names the command");
	check(dtv_xhci_poll(&x) == 0, "stuck: poll after it returns 0 events");
	dtv_xhci_stop(&x);
	check(live_allocs(f) == 0, "stuck: stop still halts and frees");
	fake_free(f);
}

/* Errors of start: no controller, no memory, memory out of reach. */
static void scenario_errors(void)
{
	struct fake *f;
	struct dtv_xhci x;
	struct dtv_xhci_ops partial = g_ops;
	int rc;

	f = fake_new();
	f->absent = true;
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_ENODEV, "errors: no controller (all ones): ENODEV");
	fake_free(f);

	f = fake_new();
	f->hciversion = 0;
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_ENODEV && f->resets == 0, "errors: HCIVERSION 0: ENODEV before reset");
	fake_free(f);

	f = fake_new();
	f->alloc_fail_at = 3;
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_ENOMEM && live_allocs(f) == 0 && f->runs == 0,
	      "errors: the fourth allocation fails: ENOMEM, nothing kept, never run");
	fake_free(f);

	f = fake_new();
	f->ac64 = false;
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_ENOMEM && live_allocs(f) == 0,
	      "errors: no AC64 and memory above 4 GiB: ENOMEM, nothing kept");
	fake_free(f);

	f = fake_new();
	partial.key = NULL;
	rc = dtv_xhci_start(&x, &partial, f, false);
	check(rc == DTV_XHCI_ENODEV && f->reads == 0, "errors: an op missing: ENODEV, no access");
	fake_free(f);

	f = fake_new();
	partial = g_ops;
	partial.mouse = NULL;
	rc = dtv_xhci_start(&x, &partial, f, false);
	check(rc == DTV_XHCI_ENODEV && f->reads == 0,
	      "errors: the mouse op missing: ENODEV, no access");
	fake_free(f);

	f = fake_new();
	rc = dtv_xhci_start(&x, &g_ops, f, false);
	check(rc == DTV_XHCI_OK && dtv_xhci_noop(&x) == DTV_XHCI_OK,
	      "noop: No Op command completes with no device attached");
	rc = rc == DTV_XHCI_OK ? dtv_xhci_attach_keyboard(&x) : rc;
	check(rc == DTV_XHCI_ENODEVICE && f->enables == 0,
	      "errors: nothing on any port: ENODEVICE, no slot enabled");
	dtv_xhci_stop(&x);
	check(dtv_xhci_noop(&x) == DTV_XHCI_ENODEV, "noop: ENODEV after stop");
	fake_free(f);
}

static void test_find_msd(void)
{
	/* USB 3.0 BOT config: cfg(9) + iface(9) + ep_in(7) + ss_comp(6) + ep_out(7) + ss_comp(6) =
	 * 44 B. */
	static const uint8_t ss_bot[] = {
	    9, 2,    44,   0,	 1,    1,    0, 0x80, 50,   9,	  4,	0, 0,
	    2, 0x08, 0x06, 0x50, 0,    7,    5, 0x81, 0x02, 0x00, 0x04, 0, /* Bulk IN ep 1, 1024 B
									    */
	    6, 0x30, 15,   0,	 0,    0,	/* SS companion: bMaxBurst = 15 */
	    7, 5,    0x02, 0x02, 0x00, 0x04, 0, /* Bulk OUT ep 2, 1024 B */
	    6, 0x30, 7,	   0,	 0,    0,	/* SS companion: bMaxBurst = 7 */
	};
	/* UAS (protocol 0x62) must be rejected; only BOT (0x50) is accepted. */
	static const uint8_t uas_only[] = {
	    9,	  2, 32, 0, 1,	  1,	0,    0x80, 50, 9, 4, 0,    0,	  2,	0x08, 0x06,
	    0x62, 0, 7,	 5, 0x81, 0x02, 0x00, 0x02, 0,	7, 5, 0x02, 0x02, 0x00, 0x02, 0,
	};
	/* Missing Bulk OUT endpoint must be rejected. */
	static const uint8_t missing_out[] = {
	    9, 2,    25,   0,	 1, 1, 0, 0x80, 50,   9,    4,	  0, 0,
	    1, 0x08, 0x06, 0x50, 0, 7, 5, 0x81, 0x02, 0x00, 0x02, 0,
	};
	struct dtv_xhci_msd_desc d;
	int rc;

	rc = dtv_xhci_find_msd(ss_bot, sizeof(ss_bot), &d);
	check(rc == DTV_XHCI_OK && d.config_value == 1 && d.interface == 0 &&
		  d.ep_in_addr == 0x81 && d.ep_in_mps == 1024 && d.ep_in_burst == 15 &&
		  d.ep_out_addr == 0x02 && d.ep_out_mps == 1024 && d.ep_out_burst == 7,
	      "msd: SuperSpeed BOT + SS companion parsed cleanly");

	rc = dtv_xhci_find_msd(uas_only, sizeof(uas_only), &d);
	check(rc == DTV_XHCI_ENOTSUP, "msd: UAS (proto 0x62) rejected with ENOTSUP");

	rc = dtv_xhci_find_msd(missing_out, sizeof(missing_out), &d);
	check(rc == DTV_XHCI_ENOTSUP, "msd: missing Bulk OUT rejected with ENOTSUP");

	rc = dtv_xhci_find_msd(ss_bot, 20, &d);
	check(rc == DTV_XHCI_ENOTSUP, "msd: truncated descriptor rejected safely");
}

int main(void)
{
	test_report_diff();
	test_find_keyboard();
	test_mouse_parse();
	test_find_mouse();
	test_find_msd();
	test_walk_config();
	test_interval();
	scenario_qemu();
	scenario_csz();
	scenario_scratchpad();
	scenario_not_keyboard();
	scenario_probe_then_keyboard();
	scenario_set_idle_stall();
	scenario_receiver();
	scenario_receiver_set_idle_stall(false);
	scenario_receiver_set_idle_stall(true);
	scenario_stuck();
	scenario_errors();
	printf("%d checks, %d failed\n", g_checks, g_failed);
	return g_failed == 0 ? 0 : 1;
}
