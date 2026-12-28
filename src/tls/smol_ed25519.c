/*
 * smol_ed25519.c - Ed25519 signature verification (RFC 8032)
 *
 * Written for Geomys+; MIT licence like the rest of the project. Field
 * arithmetic comes from BearSSL's Curve25519 code for processors with a
 * 16x16 multiplier (ec_c25519_m15.c): 20 limbs of 13 bits.
 *
 * Verification only sees public data, so it does not try to be constant
 * time. It is strict: S must be below the group order, the key must be
 * canonical and not of small order, and R is compared byte for byte
 * (cofactorless equation, as OpenSSL does).
 */
#include <string.h>
#include "inner.h"
#include "smol_tls_int.h"

#define mul(d, a, b)   br_f255_m15_mulgen(d, a, b, 0)
#define sqr(d, a)      br_f255_m15_mulgen(d, a, a, 1)
#define add            br_f255_m15_add
#define sub            br_f255_m15_sub

typedef uint32_t fe[20];

/* Extended coordinates: x = X/Z, y = Y/Z, T = XY/Z */
typedef struct {
	fe X, Y, Z, T;
} ge;

/* Ready to be added: Y+X, Y-X, 2Z, 2dT, packed to 16 bits a limb */
typedef struct {
	uint16_t c[4][20];
} gec;

static const uint16_t ED_D[20] = {
	0x18A3, 0x1ACB, 0x1284, 0x169B, 0x175E, 0x0C55, 0x0507, 0x09A8,
	0x100A, 0x0003, 0x1A26, 0x0EF3, 0x0797, 0x03A0, 0x0E33, 0x1FCE,
	0x0B6F, 0x0771, 0x00DB, 0x00A4
};

static const uint16_t ED_D2[20] = {
	0x1159, 0x1597, 0x0509, 0x0D37, 0x0EBD, 0x18AB, 0x0A0E, 0x1350,
	0x0014, 0x0007, 0x144C, 0x1DE7, 0x0F2E, 0x0740, 0x1C66, 0x1F9C,
	0x16DF, 0x0EE2, 0x01B6, 0x0048
};

static const uint16_t ED_SQRTM1[20] = {
	0x00B0, 0x1075, 0x09D2, 0x1C36, 0x0C4E, 0x123C, 0x14BF, 0x00D5,
	0x0318, 0x197A, 0x15E9, 0x1BF7, 0x0993, 0x0680, 0x0CAD, 0x1BE1,
	0x0FC1, 0x0402, 0x00C9, 0x0057
};

static const uint16_t ED_BX[20] = {
	0x151A, 0x192E, 0x1823, 0x0C5A, 0x0C95, 0x13D9, 0x1496, 0x0C12,
	0x0CC7, 0x0349, 0x1717, 0x1BAD, 0x031F, 0x1271, 0x1B02, 0x0A7F,
	0x0D6E, 0x169E, 0x1A4D, 0x0042
};

static const uint16_t ED_BY[20] = {
	0x0658, 0x1333, 0x1999, 0x0CCC, 0x0666, 0x1333, 0x1999, 0x0CCC,
	0x0666, 0x1333, 0x1999, 0x0CCC, 0x0666, 0x1333, 0x1999, 0x0CCC,
	0x0666, 0x1333, 0x1999, 0x00CC
};

/* Group order L, big-endian */
static const unsigned char ED_L[32] = {
	0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x14, 0xDE, 0xF9, 0xDE, 0xA2, 0xF7, 0x9C, 0xD6,
	0x58, 0x12, 0x63, 0x1A, 0x5C, 0xF5, 0xD3, 0xED
};

static void
unpack(fe d, const uint16_t *s)
{
	int i;

	for (i = 0; i < 20; i ++) {
		d[i] = s[i];
	}
}

static void
pack(uint16_t *d, const fe s)
{
	int i;

	for (i = 0; i < 20; i ++) {
		d[i] = (uint16_t)s[i];
	}
}

static void
fe_small(fe d, uint32_t v)
{
	memset(d, 0, sizeof(fe));
	d[0] = v;
}

static int
fe_is_zero(const fe a)
{
	fe t;
	uint32_t r;
	int i;

	memcpy(t, a, sizeof t);
	br_f255_m15_reduce_final(t);
	r = 0;
	for (i = 0; i < 20; i ++) {
		r |= t[i];
	}
	return r == 0;
}

static int
fe_equal(const fe a, const fe b)
{
	fe t;

	sub(t, a, b);
	return fe_is_zero(t);
}

static void
sqr_n(fe d, int n)
{
	while (n -- > 0) {
		if ((n & 15) == 0 && br_smol_yield()) {
			return;
		}
		sqr(d, d);
	}
}

/* d = z^(2^250 - 1), z11 = z^11 */
static void
pow_2_250(fe d, fe z11, const fe z)
{
	fe t0, t1, t2;

	sqr(t0, z);                             /* 2 */
	sqr(t1, t0);
	sqr(t1, t1);                            /* 8 */
	mul(t1, t1, z);                         /* 9 */
	mul(z11, t1, t0);                       /* 11 */
	sqr(t0, z11);                           /* 22 */
	mul(t0, t0, t1);                        /* 2^5 - 1 */
	memcpy(t1, t0, sizeof t0);
	sqr_n(t1, 5);
	mul(t1, t1, t0);                        /* 2^10 - 1 */
	memcpy(t0, t1, sizeof t0);
	sqr_n(t0, 10);
	mul(t0, t0, t1);                        /* 2^20 - 1 */
	memcpy(t2, t0, sizeof t0);
	sqr_n(t2, 20);
	mul(t0, t0, t2);                        /* 2^40 - 1 */
	sqr_n(t0, 10);
	mul(t1, t1, t0);                        /* 2^50 - 1 */
	memcpy(t0, t1, sizeof t0);
	sqr_n(t0, 50);
	mul(t0, t0, t1);                        /* 2^100 - 1 */
	memcpy(t2, t0, sizeof t0);
	sqr_n(t2, 100);
	mul(t2, t2, t0);                        /* 2^200 - 1 */
	sqr_n(t2, 50);
	mul(d, t2, t1);                         /* 2^250 - 1 */
}

static void
fe_invert(fe d, const fe z)
{
	fe t, z11;

	pow_2_250(t, z11, z);
	sqr_n(t, 5);
	mul(d, t, z11);                         /* 2^255 - 21 */
}

static void
ge_double(ge *p)
{
	fe a, b, c, e, f, g, h;

	sqr(a, p->X);
	sqr(b, p->Y);
	sqr(c, p->Z);
	add(c, c, c);
	add(h, a, b);
	add(e, p->X, p->Y);
	sqr(e, e);
	sub(e, h, e);
	sub(g, a, b);
	add(f, c, g);
	mul(p->X, e, f);
	mul(p->Y, g, h);
	mul(p->Z, f, g);
	mul(p->T, e, h);
}

static void
ge_cache(gec *d, const ge *p)
{
	fe t, k;

	add(t, p->Y, p->X);
	pack(d->c[0], t);
	sub(t, p->Y, p->X);
	pack(d->c[1], t);
	add(t, p->Z, p->Z);
	pack(d->c[2], t);
	unpack(k, ED_D2);
	mul(t, p->T, k);
	pack(d->c[3], t);
}

/* p = p + q, or p - q when neg is set. Complete formulas. */
static void
ge_add(ge *p, const gec *q, int neg)
{
	fe a, b, c, d, t;

	sub(a, p->Y, p->X);
	unpack(t, q->c[neg ? 0 : 1]);
	mul(a, a, t);
	add(b, p->Y, p->X);
	unpack(t, q->c[neg ? 1 : 0]);
	mul(b, b, t);
	unpack(t, q->c[3]);
	mul(c, p->T, t);
	unpack(t, q->c[2]);
	mul(d, p->Z, t);
	sub(t, b, a);                           /* E */
	add(b, b, a);                           /* H */
	if (neg) {
		add(a, d, c);                   /* F */
		sub(d, d, c);                   /* G */
	} else {
		sub(a, d, c);
		add(d, d, c);
	}
	mul(p->X, t, a);
	mul(p->Y, d, b);
	mul(p->T, t, b);
	mul(p->Z, a, d);
}

static void
ge_identity(ge *p)
{
	memset(p, 0, sizeof *p);
	p->Y[0] = 1;
	p->Z[0] = 1;
}

/* Odd multiples P, 3P, 5P .. 15P. Destroys p. */
static void
ge_table(gec *tab, ge *p)
{
	gec two;
	ge q;
	int i;

	q = *p;
	ge_cache(&tab[0], p);
	ge_double(&q);
	ge_cache(&two, &q);
	for (i = 1; i < 8; i ++) {
		ge_add(p, &two, 0);
		ge_cache(&tab[i], p);
	}
}

/* Decode a public key. Rejects non-canonical and off-curve encodings. */
static int
ge_decode(ge *p, const unsigned char src[32])
{
	unsigned char tmp[32];
	fe u, v, v3, t, k;
	int sign;

	memcpy(tmp, src, 32);
	sign = tmp[31] >> 7;
	tmp[31] &= 0x7F;
	p->Y[19] = br_f255_m15_decode(p->Y, tmp, 32);
	if (br_f255_m15_reduce_final(p->Y)) {
		return 0;                       /* y >= p */
	}
	fe_small(p->Z, 1);

	/* x^2 = u/v = (y^2 - 1) / (d*y^2 + 1) */
	sqr(u, p->Y);
	unpack(k, ED_D);
	mul(v, u, k);
	sub(u, u, p->Z);
	add(v, v, p->Z);

	/* x = u*v^3 * (u*v^7)^((p-5)/8) */
	sqr(v3, v);
	mul(v3, v3, v);
	sqr(t, v3);
	mul(t, t, v);
	mul(t, t, u);
	{
		fe z11, w;

		memcpy(w, t, sizeof w);
		pow_2_250(t, z11, w);           /* (p-5)/8 = 2^252 - 3 */
		sqr_n(t, 2);
		mul(t, t, w);
	}
	mul(t, t, v3);
	mul(p->X, t, u);

	sqr(t, p->X);
	mul(t, t, v);
	if (!fe_equal(t, u)) {
		add(t, t, u);
		if (!fe_is_zero(t)) {
			return 0;               /* not on the curve */
		}
		unpack(k, ED_SQRTM1);
		mul(p->X, p->X, k);
	}
	br_f255_m15_reduce_final(p->X);
	if (fe_is_zero(p->X)) {
		if (sign) {
			return 0;
		}
	} else if ((int)(p->X[0] & 1) != sign) {
		memset(t, 0, sizeof t);
		sub(p->X, t, p->X);
	}
	mul(p->T, p->X, p->Y);
	return 1;
}

/* Signed sliding windows of width 5; k is little-endian and below 2^253. */
static void
slide(signed char r[256], const unsigned char k[32])
{
	int i, b, j;

	for (i = 0; i < 256; i ++) {
		r[i] = (signed char)((k[i >> 3] >> (i & 7)) & 1);
	}
	for (i = 0; i < 256; i ++) {
		if (r[i] == 0) {
			continue;
		}
		for (b = 1; b <= 5 && i + b < 256; b ++) {
			int v;

			if (r[i + b] == 0) {
				continue;
			}
			v = r[i + b] * (1 << b);
			if (r[i] + v <= 15) {
				r[i] = (signed char)(r[i] + v);
				r[i + b] = 0;
			} else if (r[i] - v >= -15) {
				r[i] = (signed char)(r[i] - v);
				for (j = i + b; j < 256; j ++) {
					if (r[j] == 0) {
						r[j] = 1;
						break;
					}
					r[j] = 0;
				}
			} else {
				break;
			}
		}
	}
}

static void
reverse32(unsigned char *d, const unsigned char *s)
{
	int i;

	for (i = 0; i < 32; i ++) {
		d[i] = s[31 - i];
	}
}

/* h (64 bytes, little-endian) mod L, result little-endian */
static void
reduce_mod_l(unsigned char d[32], const unsigned char h[64])
{
	unsigned char be[64];
	uint16_t l[20], x[20];
	int i;

	for (i = 0; i < 64; i ++) {
		be[i] = h[63 - i];
	}
	br_i15_decode(l, ED_L, 32);
	br_i15_decode_reduce(x, be, 64, l);
	br_i15_encode(be, 32, x);
	reverse32(d, be);
}

/* see smol_tls_int.h */
int
smol_ed25519_verify(const unsigned char pk[32],
	const void *msg, size_t msg_len,
	const unsigned char *sig, size_t sig_len)
{
	br_sha512_context sc;
	unsigned char h[64], k[32];
	signed char ws[256], wh[256];
	gec ta[8], tb[8];
	ge p;
	fe t, zi;
	int i;

	if (sig_len != 64) {
		return 0;
	}
	reverse32(k, sig + 32);
	if (memcmp(k, ED_L, 32) >= 0) {
		return 0;
	}
	if (!ge_decode(&p, pk)) {
		return 0;
	}

	/* A small-order key would accept a signature on any message. */
	{
		ge q;

		q = p;
		ge_double(&q);
		ge_double(&q);
		ge_double(&q);
		if (fe_is_zero(q.X)) {
			return 0;
		}
	}
	ge_table(ta, &p);

	unpack(p.X, ED_BX);
	unpack(p.Y, ED_BY);
	fe_small(p.Z, 1);
	mul(p.T, p.X, p.Y);
	ge_table(tb, &p);

	br_sha512_init(&sc);
	br_sha512_update(&sc, sig, 32);
	br_sha512_update(&sc, pk, 32);
	br_sha512_update(&sc, msg, msg_len);
	br_sha512_out(&sc, h);
	reduce_mod_l(k, h);
	slide(wh, k);
	slide(ws, sig + 32);

	/* R' = S*B - h*A */
	ge_identity(&p);
	for (i = 255; i >= 0 && ws[i] == 0 && wh[i] == 0; i --);
	for (; i >= 0; i --) {
		if ((i & 3) == 0 && br_smol_yield()) {
			return 0;
		}
		ge_double(&p);
		if (ws[i] != 0) {
			ge_add(&p, &tb[(ws[i] < 0 ? -ws[i] : ws[i]) >> 1],
				ws[i] < 0);
		}
		if (wh[i] != 0) {
			ge_add(&p, &ta[(wh[i] < 0 ? -wh[i] : wh[i]) >> 1],
				wh[i] > 0);
		}
	}

	fe_invert(zi, p.Z);
	mul(t, p.X, zi);
	br_f255_m15_reduce_final(t);
	i = (int)(t[0] & 1);
	mul(t, p.Y, zi);
	br_f255_m15_reduce_final(t);
	br_f255_m15_encode(h, 32, t);
	h[31] |= (unsigned char)(i << 7);
	if (smol_cancelled()) {
		return 0;
	}
	return memcmp(h, sig, 32) == 0;
}
