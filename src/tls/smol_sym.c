/*
 * smol_sym.c - symmetric helpers tuned for the 68k (Geomys+, MIT)
 *
 * smol_ghash uses Shoup's 4-bit tables. BearSSL's constant-time versions
 * need dozens of 32x32 multiplications for each block, which the 68000
 * does not have. Table lookups can leak through a data cache to other
 * code on the same machine; that is not a concern on a classic Mac.
 */
#include <string.h>
#include "inner.h"
#include "smol_tls_int.h"

/* Reduction of the 4 bits shifted out, to be placed in the top 16 bits */
static const uint16_t RED[16] = {
	0x0000, 0x1C20, 0x3840, 0x2460, 0x7080, 0x6CA0, 0x48C0, 0x54E0,
	0xE100, 0xFD20, 0xD940, 0xC560, 0x9180, 0x8DA0, 0xA9C0, 0xB5E0
};

/* see smol_tls_int.h */
void
smol_ghash(void *y, const void *h, const void *data, size_t len)
{
	uint32_t tab[16][4];
	const unsigned char *buf;
	unsigned char yb[16];
	unsigned count;
	int i, j;

	/* tab[8] = H, tab[4] = H*x, tab[2] = H*x^2, tab[1] = H*x^3 */
	br_range_dec32be(tab[8], 4, h);
	for (i = 4; i > 0; i >>= 1) {
		const uint32_t *s;
		uint32_t *d;

		s = tab[i << 1];
		d = tab[i];
		d[3] = (s[3] >> 1) | (s[2] << 31);
		d[2] = (s[2] >> 1) | (s[1] << 31);
		d[1] = (s[1] >> 1) | (s[0] << 31);
		d[0] = (s[0] >> 1) ^ ((s[3] & 1) ? (uint32_t)0xE1000000 : 0);
	}
	memset(tab[0], 0, sizeof tab[0]);
	for (i = 2; i < 16; i <<= 1) {
		for (j = 1; j < i; j ++) {
			tab[i + j][0] = tab[i][0] ^ tab[j][0];
			tab[i + j][1] = tab[i][1] ^ tab[j][1];
			tab[i + j][2] = tab[i][2] ^ tab[j][2];
			tab[i + j][3] = tab[i][3] ^ tab[j][3];
		}
	}

	memcpy(yb, y, 16);
	buf = data;
	count = 0;
	while (len > 0) {
		uint32_t z0, z1, z2, z3;
		size_t clen;

		if ((++ count & 63) == 0 && br_smol_yield()) {
			return;
		}
		clen = len < 16 ? len : 16;
		for (i = 0; i < (int)clen; i ++) {
			yb[i] ^= buf[i];
		}
		buf += clen;
		len -= clen;

		z0 = z1 = z2 = z3 = 0;
#define STEP(n)   do { \
		const uint32_t *e; \
		unsigned r; \
		r = (unsigned)z3 & 15; \
		e = tab[n]; \
		z3 = ((z3 >> 4) | (z2 << 28)) ^ e[3]; \
		z2 = ((z2 >> 4) | (z1 << 28)) ^ e[2]; \
		z1 = ((z1 >> 4) | (z0 << 28)) ^ e[1]; \
		z0 = (z0 >> 4) ^ e[0] ^ ((uint32_t)RED[r] << 16); \
	} while (0)
		for (i = 15; i >= 0; i --) {
			unsigned b;

			b = yb[i];
			STEP(b & 15);
			STEP(b >> 4);
		}
#undef STEP
		br_enc32be(yb, z0);
		br_enc32be(yb + 4, z1);
		br_enc32be(yb + 8, z2);
		br_enc32be(yb + 12, z3);
	}
	memcpy(y, yb, 16);
}

/* see smol_tls_int.h */
uint32_t
smol_chacha20(const void *key, const void *iv, uint32_t cc,
	void *data, size_t len)
{
	unsigned char *buf;

	buf = data;
	while (len > 2048) {
		if (br_smol_yield()) {
			return cc;
		}
		cc = br_chacha20_ct_run(key, iv, cc, buf, 2048);
		buf += 2048;
		len -= 2048;
	}
	return br_chacha20_ct_run(key, iv, cc, buf, len);
}
