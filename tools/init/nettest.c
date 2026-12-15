/*
 * nettest.c (dtv-nettest): freestanding TCP SHA-256 sink for gate G3c network proof.
 *
 * Binds TCP 0.0.0.0:7777, accepts connections, hashes every received byte with FIPS 180-4
 * SHA-256 until EOF, writes "OK <bytes> <sha256>\n" back to the peer AND logs it to the
 * serial console.  Runs in a loop (or exits after one transfer if invoked with "--once").
 */

#include "dtv.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

#define AF_INET 2
#define SOCK_STREAM 1
#define SOL_SOCKET 0xffff
#define SO_REUSEADDR 0x0004
#define NETTEST_PORT 7777u

struct dtv_sockaddr_in {
	u8 sin_len;
	u8 sin_family;
	u16 sin_port;
	u32 sin_addr;
	u8 sin_zero[8];
};

static u16 htons16(u16 v)
{
	return (u16)((v >> 8) | (v << 8));
}

/* ---- Minimal FIPS 180-4 SHA-256 ------------------------------------------------------- */

struct sha256_ctx {
	u32 h[8];
	u64 total;
	u8 buf[64];
	u32 used;
};

static const u32 K256[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
    0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
    0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
    0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
    0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
    0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
    0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
    0xc67178f2u,
};

static inline u32 rotr32(u32 x, u32 n)
{
	return (x >> n) | (x << (32u - n));
}

static void sha256_init(struct sha256_ctx *c)
{
	c->h[0] = 0x6a09e667u;
	c->h[1] = 0xbb67ae85u;
	c->h[2] = 0x3c6ef372u;
	c->h[3] = 0xa54ff53au;
	c->h[4] = 0x510e527fu;
	c->h[5] = 0x9b05688cu;
	c->h[6] = 0x1f83d9abu;
	c->h[7] = 0x5be0cd19u;
	c->total = 0u;
	c->used = 0u;
}

static void sha256_block(struct sha256_ctx *c, const u8 b[64])
{
	u32 w[64];
	u32 a, bb, cc, d, e, f, g, hh;
	u32 i;

	for (i = 0u; i < 16u; i++) {
		w[i] = ((u32)b[4u * i] << 24) | ((u32)b[4u * i + 1u] << 16) |
		       ((u32)b[4u * i + 2u] << 8) | (u32)b[4u * i + 3u];
	}
	for (i = 16u; i < 64u; i++) {
		u32 s0 = rotr32(w[i - 15u], 7u) ^ rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3);
		u32 s1 = rotr32(w[i - 2u], 17u) ^ rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10);
		w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
	}

	a = c->h[0];
	bb = c->h[1];
	cc = c->h[2];
	d = c->h[3];
	e = c->h[4];
	f = c->h[5];
	g = c->h[6];
	hh = c->h[7];

	for (i = 0u; i < 64u; i++) {
		u32 S1 = rotr32(e, 6u) ^ rotr32(e, 11u) ^ rotr32(e, 25u);
		u32 ch = (e & f) ^ ((~e) & g);
		u32 t1 = hh + S1 + ch + K256[i] + w[i];
		u32 S0 = rotr32(a, 2u) ^ rotr32(a, 13u) ^ rotr32(a, 22u);
		u32 maj = (a & bb) ^ (a & cc) ^ (bb & cc);
		u32 t2 = S0 + maj;
		hh = g;
		g = f;
		f = e;
		e = d + t1;
		d = cc;
		cc = bb;
		bb = a;
		a = t1 + t2;
	}

	c->h[0] += a;
	c->h[1] += bb;
	c->h[2] += cc;
	c->h[3] += d;
	c->h[4] += e;
	c->h[5] += f;
	c->h[6] += g;
	c->h[7] += hh;
}

static void sha256_update(struct sha256_ctx *c, const u8 *data, usize len)
{
	usize off = 0u;

	c->total += (u64)len;
	while (off < len) {
		u32 space = 64u - c->used;
		usize take = len - off;
		if (take > space) {
			take = space;
		}
		memcpy(c->buf + c->used, data + off, take);
		c->used += (u32)take;
		off += take;
		if (c->used == 64u) {
			sha256_block(c, c->buf);
			c->used = 0u;
		}
	}
}

static void sha256_final(struct sha256_ctx *c, u8 out[32])
{
	u64 bits = c->total * 8u;
	u8 pad = 0x80u;
	u8 zero = 0x00u;
	u8 len_be[8];
	u32 i;

	sha256_update(c, &pad, 1u);
	while (c->used != 56u) {
		sha256_update(c, &zero, 1u);
	}
	for (i = 0u; i < 8u; i++) {
		len_be[i] = (u8)(bits >> (56u - 8u * i));
	}
	sha256_update(c, len_be, 8u);
	for (i = 0u; i < 8u; i++) {
		out[4u * i] = (u8)(c->h[i] >> 24);
		out[4u * i + 1u] = (u8)(c->h[i] >> 16);
		out[4u * i + 2u] = (u8)(c->h[i] >> 8);
		out[4u * i + 3u] = (u8)(c->h[i]);
	}
}

static void hex_encode(const u8 *in, usize len, char *out)
{
	static const char hex[] = "0123456789abcdef";
	usize i;

	for (i = 0u; i < len; i++) {
		out[2u * i] = hex[in[i] >> 4];
		out[2u * i + 1u] = hex[in[i] & 0xfu];
	}
	out[2u * len] = '\0';
}

static u8 g_rxbuf[4096];

int main(int argc, char **argv)
{
	struct dtv_sockaddr_in addr;
	int once = (argc > 1 && strcmp(argv[1], "--once") == 0);
	int one = 1;
	long sfd;

	sfd = scall(SYS_SOCKET, AF_INET, SOCK_STREAM, 0, 0, 0, 0);
	if (sfd < 0) {
		dtv_printf("dtv-nettest: socket failed (%ld)\n", dtv_err);
		return 1;
	}
	(void)scall(SYS_SETSOCKOPT, sfd, SOL_SOCKET, SO_REUSEADDR, (long)&one, sizeof(one), 0);

	memset(&addr, 0, sizeof(addr));
	addr.sin_len = sizeof(addr);
	addr.sin_family = AF_INET;
	addr.sin_port = htons16(NETTEST_PORT);
	addr.sin_addr = 0u;

	if (scall(SYS_BIND, sfd, (long)&addr, sizeof(addr), 0, 0, 0) < 0) {
		dtv_printf("dtv-nettest: bind failed (%ld)\n", dtv_err);
		scall(SYS_CLOSE, sfd, 0, 0, 0, 0, 0);
		return 1;
	}
	if (scall(SYS_LISTEN, sfd, 4, 0, 0, 0, 0) < 0) {
		dtv_printf("dtv-nettest: listen failed (%ld)\n", dtv_err);
		scall(SYS_CLOSE, sfd, 0, 0, 0, 0, 0);
		return 1;
	}
	dtv_printf("dtv-nettest: listening on TCP port %u\n", NETTEST_PORT);

	for (;;) {
		struct sha256_ctx ctx;
		u8 digest[32];
		char hex[65];
		char reply[128];
		u64 total = 0u;
		long cfd = scall(SYS_ACCEPT, sfd, 0, 0, 0, 0, 0);

		if (cfd < 0) {
			dtv_printf("dtv-nettest: accept failed (%ld)\n", dtv_err);
			break;
		}
		sha256_init(&ctx);
		for (;;) {
			long n = scall(SYS_READ, cfd, (long)g_rxbuf, sizeof(g_rxbuf), 0, 0, 0);
			if (n <= 0) {
				break;
			}
			sha256_update(&ctx, g_rxbuf, (usize)n);
			total += (u64)n;
		}
		sha256_final(&ctx, digest);
		hex_encode(digest, 32u, hex);
		dtv_sprintf(reply, "OK %llu %s\n", total, hex);
		(void)scall(SYS_WRITE, cfd, (long)reply, (long)strlen(reply), 0, 0, 0);
		scall(SYS_CLOSE, cfd, 0, 0, 0, 0, 0);
		dtv_printf("dtv-nettest: %s", reply);
		if (once) {
			break;
		}
	}

	scall(SYS_CLOSE, sfd, 0, 0, 0, 0, 0);
	return 0;
}
