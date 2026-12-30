/*
 * smol_tls13.c - TLS 1.3 client engine (RFC 8446) for Geomys+
 *
 * Copyright (c) 2026 Patrick Britton (macTLS)
 * Copyright (c) 2026 Matt Baker (Certainly)
 *
 * MIT, full text in THIRD-PARTY-NOTICES. The outline and the key schedule follow macTLS / Certainly (see
 * README.md); the state machine is new: no transport, one record buffer,
 * decryption in place, no resumption and no early data.
 *
 * Offered: ChaCha20-Poly1305 and AES-128-GCM with SHA-256; X25519 first,
 * P-256 and P-384 through HelloRetryRequest.
 */
#include <stdlib.h>
#include <string.h>
#include "inner.h"
#include "smol_tls_int.h"

/* What we expect next */
#define HS_SERVER_HELLO   0
#define HS_ENC_EXT        1
#define HS_CERT_OR_REQ    2
#define HS_CERT           3
#define HS_CERT_VERIFY    4
#define HS_FINISHED       5
#define HS_DONE           6

#define REC_CCS        20
#define REC_ALERT      21
#define REC_HANDSHAKE  22
#define REC_APPDATA    23

#define MAX_PLAIN      16384
#define IBUF_LEN       (5 + MAX_PLAIN + 256)
#define OBUF_LEN       2048
#define MAX_COOKIE     1024
#define MAX_MSG        32768    /* certificate chains */

#define GROUP_X25519   0x001D
#define GROUP_P256     0x0017
#define GROUP_P384     0x0018

#define SCHEME_ECDSA_P256  0x0403

/* Alerts we send */
#define AL_CLOSE              0
#define AL_UNEXPECTED        10
#define AL_BAD_MAC           20
#define AL_OVERFLOW          22
#define AL_BAD_CERT          42
#define AL_UNSUPPORTED_CERT  43
#define AL_ILLEGAL_PARAM     47
#define AL_DECODE            50
#define AL_DECRYPT           51
#define AL_INTERNAL          80
#define AL_CANCELED          90

typedef struct {
	unsigned char secret[32];
	unsigned char key[32];
	unsigned char iv[12];
	uint32_t seq_hi, seq_lo;
	int on;
} keys13;

struct smol_t13 {
	br_hmac_drbg_context rng;
	br_sha256_context th;           /* transcript */
	unsigned char secret[32];       /* handshake secret */
	unsigned char random[32];
	unsigned char sid[32];
	unsigned char kx[66];           /* our ephemeral private key */
	size_t kx_len;
	unsigned group;                 /* group of kx */
	unsigned suite;                 /* 0 until chosen */
	keys13 rd, wr;
	unsigned char ap_secret[2][32]; /* client, server; until used */

	int hs;                         /* HS_* */
	int hrr;                        /* HelloRetryRequest seen */
	int sh_seen;                    /* any handshake bytes from peer */
	int ccs_sent;
	int cert_req;                   /* certificate asked for */
	int cert_p256;                  /* and ours has a type it takes */
	int key_update_due;

	/* Incoming record; decrypted in place */
	size_t ilen;
	size_t app_off, app_len;        /* unread application data */

	/* Handshake message split over records */
	unsigned char mhdr[4];
	size_t mlen, mneed;
	unsigned char *mbuf;

	size_t ooff, olen;
	unsigned char obuf[OBUF_LEN];
	unsigned char ibuf[IBUF_LEN];
};

/* ------------------------------------------------------------------ */
/* Key schedule */

/* see smol_tls_int.h */
void
t13_extract(const unsigned char salt[32], const void *ikm, size_t ikm_len,
	unsigned char out[32])
{
	br_hmac_key_context kc;
	br_hmac_context hc;

	br_hmac_key_init(&kc, &br_sha256_vtable, salt, 32);
	br_hmac_init(&hc, &kc, 0);
	br_hmac_update(&hc, ikm, ikm_len);
	br_hmac_out(&hc, out);
	smol_wipe(&kc, sizeof kc);
	smol_wipe(&hc, sizeof hc);
}

/* see smol_tls_int.h; out_len is at most 32, so one HMAC block is enough */
void
t13_expand_label(const unsigned char secret[32], const char *label,
	const void *ctx, size_t ctx_len, void *out, size_t out_len)
{
	br_hmac_key_context kc;
	br_hmac_context hc;
	unsigned char info[10], tmp[32];
	size_t llen;

	llen = strlen(label);
	info[0] = 0;
	info[1] = (unsigned char)out_len;
	info[2] = (unsigned char)(6 + llen);
	memcpy(info + 3, "tls13 ", 6);
	br_hmac_key_init(&kc, &br_sha256_vtable, secret, 32);
	br_hmac_init(&hc, &kc, 0);
	br_hmac_update(&hc, info, 9);
	br_hmac_update(&hc, label, llen);
	info[0] = (unsigned char)ctx_len;
	br_hmac_update(&hc, info, 1);
	br_hmac_update(&hc, ctx, ctx_len);
	info[0] = 1;
	br_hmac_update(&hc, info, 1);
	br_hmac_out(&hc, tmp);
	memcpy(out, tmp, out_len);
	smol_wipe(&kc, sizeof kc);
	smol_wipe(&hc, sizeof hc);
	smol_wipe(tmp, sizeof tmp);
}

static void
hash_empty(unsigned char out[32])
{
	br_sha256_context sc;

	br_sha256_init(&sc);
	br_sha256_out(&sc, out);
}

static void
transcript(const smol_t13 *x, unsigned char out[32])
{
	br_sha256_out(&x->th, out);
}

static void
set_keys(smol_t13 *x, keys13 *k, const unsigned char secret[32])
{
	memmove(k->secret, secret, 32);
	t13_expand_label(k->secret, "key", NULL, 0, k->key,
		x->suite == SUITE_CHACHA ? 32 : 16);
	t13_expand_label(k->secret, "iv", NULL, 0, k->iv, 12);
	k->seq_hi = k->seq_lo = 0;
	k->on = 1;
}

static void
finished_mac(const unsigned char secret[32], const unsigned char th[32],
	unsigned char out[32])
{
	unsigned char fk[32];

	t13_expand_label(secret, "finished", NULL, 0, fk, 32);
	t13_extract(fk, th, 32, out);   /* HMAC(fk, th) */
	smol_wipe(fk, sizeof fk);
}

/* ------------------------------------------------------------------ */
/* Records */

/* see smol_tls_int.h */
int
t13_aead(unsigned suite, const unsigned char key[32],
	const unsigned char nonce[12], const unsigned char *aad, size_t aad_len,
	unsigned char *data, size_t len, unsigned char *tag, int encrypt)
{
	unsigned char calc[16];
	int bad;

	if (suite == SUITE_CHACHA) {
		br_poly1305_ctmul32_run(key, nonce, data, len, aad, aad_len,
			calc, smol_chacha20, encrypt);
	} else {
		br_aes_big_ctr_keys ak;
		br_gcm_context gc;

		br_aes_big_ctr_init(&ak, key, 16);
		br_gcm_init(&gc, &ak.vtable, smol_ghash);
		br_gcm_reset(&gc, nonce, 12);
		br_gcm_aad_inject(&gc, aad, aad_len);
		br_gcm_flip(&gc);
		br_gcm_run(&gc, encrypt, data, len);
		br_gcm_get_tag(&gc, calc);
		smol_wipe(&ak, sizeof ak);
		smol_wipe(&gc, sizeof gc);
	}
	if (encrypt) {
		memcpy(tag, calc, 16);
		return 1;
	}
	bad = smol_ct_diff(calc, tag, 16);
	return !bad && !smol_cancelled();
}

static void
next_nonce(keys13 *k, unsigned char nonce[12])
{
	unsigned char seq[8];
	int i;

	br_enc32be(seq, k->seq_hi);
	br_enc32be(seq + 4, k->seq_lo);
	memcpy(nonce, k->iv, 12);
	for (i = 0; i < 8; i ++) {
		nonce[4 + i] ^= seq[i];
	}
	if (++ k->seq_lo == 0) {
		k->seq_hi ++;
	}
}

static size_t
out_room(const smol_t13 *x)
{
	return OBUF_LEN - x->olen;
}

/* Queue one record. False when it does not fit (nothing is queued). */
static int
send_record(smol_t13 *x, int type, const void *data, size_t len)
{
	unsigned char *p;
	size_t rlen;

	if (x->olen == 0) {
		x->ooff = 0;
	}
	rlen = x->wr.on ? len + 17 : len;
	if (rlen + 5 > out_room(x)) {
		return 0;
	}
	if (x->ooff > 0 && x->ooff + x->olen + rlen + 5 > OBUF_LEN) {
		memmove(x->obuf, x->obuf + x->ooff, x->olen);
		x->ooff = 0;
	}
	p = x->obuf + x->ooff + x->olen;
	p[0] = (unsigned char)(x->wr.on ? REC_APPDATA : type);
	p[1] = 3;
	/* RFC 8446 5.1: 0x0301 is advised for the first ClientHello */
	p[2] = (unsigned char)(x->wr.on || x->sh_seen ? 3 : 1);
	br_enc16be(p + 3, (unsigned)rlen);
	memcpy(p + 5, data, len);
	if (x->wr.on) {
		unsigned char nonce[12];

		p[5 + len] = (unsigned char)type;
		next_nonce(&x->wr, nonce);
		t13_aead(x->suite, x->wr.key, nonce, p, 5, p + 5, len + 1,
			p + 5 + len + 1, 1);
	}
	x->olen += rlen + 5;
	return 1;
}

static int
send_ccs(smol_t13 *x)
{
	unsigned char hdr[6];

	if (x->ccs_sent) {
		return 1;
	}
	x->ccs_sent = 1;
	/* Never encrypted, so it does not go through send_record(). */
	if (x->olen + 6 > OBUF_LEN) {
		return 0;
	}
	if (x->olen == 0) {
		x->ooff = 0;
	} else if (x->ooff > 0) {
		memmove(x->obuf, x->obuf + x->ooff, x->olen);
		x->ooff = 0;
	}
	hdr[0] = REC_CCS;
	hdr[1] = 3;
	hdr[2] = 3;
	hdr[3] = 0;
	hdr[4] = 1;
	hdr[5] = 1;
	memcpy(x->obuf + x->ooff + x->olen, hdr, 6);
	x->olen += 6;
	return 1;
}

static void
send_alert(smol_t13 *x, int desc)
{
	unsigned char a[2];

	a[0] = (unsigned char)(desc == AL_CLOSE || desc == AL_CANCELED ? 1 : 2);
	a[1] = (unsigned char)desc;
	send_record(x, REC_ALERT, a, 2);
}

/* Enter the error state; returns 0 for the convenience of callers. */
static int
fail(SmolTLS *t, int err, int alert)
{
	if (t->state == STLS_ERROR) {
		return 0;
	}
	if (smol_cancelled()) {
		err = STLS_ERR_ABORTED;
		alert = -1;
		t->t13->olen = 0;
	}
	t->state = STLS_ERROR;
	t->error = err;
	t->t13->app_len = 0;
	if (alert >= 0) {
		send_alert(t->t13, alert);
	}
	return 0;
}

#define BAD_DECODE(t)      fail(t, STLS_ERR_PROTOCOL, AL_DECODE)
#define BAD_PARAM(t)       fail(t, STLS_ERR_PROTOCOL, AL_ILLEGAL_PARAM)
#define BAD_UNEXPECTED(t)  fail(t, STLS_ERR_PROTOCOL, AL_UNEXPECTED)

static int
retry12(SmolTLS *t, int why)
{
	t->state = STLS_RETRY_TLS12;
	t->retry_code = why;
	t->t13->olen = 0;
	return 0;
}

/* ------------------------------------------------------------------ */
/* ClientHello */

static int
group_curve(unsigned group)
{
	switch (group) {
	case GROUP_X25519: return BR_EC_curve25519;
	case GROUP_P256:   return BR_EC_secp256r1;
	case GROUP_P384:   return BR_EC_secp384r1;
	}
	return 0;
}

static unsigned char *
put16(unsigned char *p, unsigned v)
{
	*p ++ = (unsigned char)(v >> 8);
	*p ++ = (unsigned char)v;
	return p;
}

/* Generates a key pair for x->group and queues a ClientHello. */
static int
send_client_hello(SmolTLS *t, const unsigned char *cookie, size_t cookie_len)
{
	static const unsigned char fixed_ext[] = {
		0x00, 0x0A, 0x00, 0x08, 0x00, 0x06,     /* supported_groups */
			0x00, 0x1D, 0x00, 0x17, 0x00, 0x18,
		0x00, 0x2B, 0x00, 0x03, 0x02,           /* versions: 1.3 */
			0x03, 0x04,
		0x00, 0x0D, 0x00, 0x20, 0x00, 0x1E,     /* signature_algs */
			0x08, 0x07, 0x04, 0x03, 0x05, 0x03, 0x06, 0x03,
			0x08, 0x04, 0x08, 0x05, 0x08, 0x06,
			0x08, 0x09, 0x08, 0x0A, 0x08, 0x0B,
			/* PKCS#1 may only sign certificates, not messages;
			 * without it some servers refuse their own chain. */
			0x04, 0x01, 0x05, 0x01, 0x06, 0x01,
			0x02, 0x01, 0x02, 0x03
	};
	smol_t13 *x;
	unsigned char *buf, *p, *ext;
	unsigned char kbuf[BR_EC_KBUF_PRIV_MAX_SIZE];
	unsigned char pub[BR_EC_KBUF_PUB_MAX_SIZE];
	br_ec_private_key sk;
	size_t publen, snilen;
	int ok;

	x = t->t13;
	x->kx_len = br_ec_keygen(&x->rng.vtable, SMOL_EC, &sk, kbuf,
		group_curve(x->group));
	if (x->kx_len == 0 || x->kx_len > sizeof x->kx) {
		return fail(t, STLS_ERR_INTERNAL, -1);
	}
	memcpy(x->kx, sk.x, x->kx_len);
	publen = br_ec_compute_pub(SMOL_EC, NULL, pub, &sk);
	smol_wipe(kbuf, sizeof kbuf);
	if (smol_cancelled() || publen == 0) {
		return fail(t, STLS_ERR_INTERNAL, -1);
	}

	snilen = t->sni != NULL ? strlen(t->sni) : 0;
	/* Assembled in the record buffer, which is idle at this point. */
	buf = x->ibuf;
	p = buf + 4;
	p = put16(p, 0x0303);
	memcpy(p, x->random, 32);
	p += 32;
	*p ++ = 32;
	memcpy(p, x->sid, 32);
	p += 32;
	p = put16(p, 4);
	p = put16(p, SUITE_CHACHA);
	p = put16(p, SUITE_AES128_GCM);
	*p ++ = 1;
	*p ++ = 0;
	ext = p;
	p += 2;
	if (snilen > 0) {
		p = put16(p, 0);
		p = put16(p, (unsigned)snilen + 5);
		p = put16(p, (unsigned)snilen + 3);
		*p ++ = 0;
		p = put16(p, (unsigned)snilen);
		memcpy(p, t->sni, snilen);
		p += snilen;
	}
	memcpy(p, fixed_ext, sizeof fixed_ext);
	p += sizeof fixed_ext;
	if (cookie_len > 0) {
		p = put16(p, 0x002C);
		p = put16(p, (unsigned)cookie_len + 2);
		p = put16(p, (unsigned)cookie_len);
		memcpy(p, cookie, cookie_len);
		p += cookie_len;
	}
	p = put16(p, 0x0033);
	p = put16(p, (unsigned)publen + 6);
	p = put16(p, (unsigned)publen + 4);
	p = put16(p, x->group);
	p = put16(p, (unsigned)publen);
	memcpy(p, pub, publen);
	p += publen;

	put16(ext, (unsigned)(p - ext) - 2);
	buf[0] = 1;
	buf[1] = 0;
	put16(buf + 2, (unsigned)(p - buf) - 4);
	br_sha256_update(&x->th, buf, (size_t)(p - buf));
	ok = send_record(x, REC_HANDSHAKE, buf, (size_t)(p - buf));
	return ok ? 1 : fail(t, STLS_ERR_INTERNAL, -1);
}

/* ------------------------------------------------------------------ */
/* Handshake messages. These return 1 to go on, 0 after fail()/retry. */

static const unsigned char HRR_RANDOM[32] = {
	0xCF, 0x21, 0xAD, 0x74, 0xE5, 0x9A, 0x61, 0x11,
	0xBE, 0x1D, 0x8C, 0x02, 0x1E, 0x65, 0xB8, 0x91,
	0xC2, 0xA2, 0x11, 0x16, 0x7A, 0xBB, 0x8C, 0x5E,
	0x07, 0x9E, 0x09, 0xE2, 0xC8, 0xA8, 0x33, 0x9C
};

static int
do_key_exchange(SmolTLS *t, const unsigned char *share, size_t len)
{
	smol_t13 *x;
	unsigned char pt[BR_EC_KBUF_PUB_MAX_SIZE], zero[32], eh[32], th[32];
	unsigned char early[32];
	size_t glen, xoff, xlen;
	int curve;
	unsigned acc;
	size_t u;

	x = t->t13;
	curve = group_curve(x->group);
	SMOL_EC->generator(curve, &glen);
	if (len != glen) {
		return BAD_PARAM(t);
	}
	memcpy(pt, share, len);
	if (!SMOL_EC->mul(pt, len, x->kx, x->kx_len, curve)
		|| smol_cancelled())
	{
		return fail(t, STLS_ERR_KEYSHARE, AL_ILLEGAL_PARAM);
	}
	xoff = SMOL_EC->xoff(curve, &xlen);
	acc = 0;
	for (u = 0; u < xlen; u ++) {
		acc |= pt[xoff + u];
	}
	if (acc == 0) {
		return fail(t, STLS_ERR_KEYSHARE, AL_ILLEGAL_PARAM);
	}

	/* early = Extract(0, 0); hs = Extract(Derive(early, "derived"), dh) */
	memset(zero, 0, sizeof zero);
	hash_empty(eh);
	t13_extract(zero, zero, 32, early);
	t13_expand_label(early, "derived", eh, 32, early, 32);
	t13_extract(early, pt + xoff, xlen, x->secret);
	smol_wipe(pt, sizeof pt);
	smol_wipe(x->kx, sizeof x->kx);

	transcript(x, th);
	t13_expand_label(x->secret, "c hs traffic", th, 32, early, 32);
	set_keys(x, &x->wr, early);
	t13_expand_label(x->secret, "s hs traffic", th, 32, early, 32);
	set_keys(x, &x->rd, early);
	smol_wipe(early, sizeof early);
	return 1;
}

static int
on_server_hello(SmolTLS *t, const unsigned char *msg, size_t len, int last)
{
	smol_t13 *x;
	const unsigned char *p, *end, *share, *cookie;
	size_t share_len, cookie_len, elen;
	unsigned suite, version, group;
	int is_hrr, r;

	x = t->t13;
	p = msg + 4;
	end = msg + len;
	if (len < 4 + 2 + 32 + 1) {
		return BAD_DECODE(t);
	}
	version = br_dec16be(p);
	is_hrr = memcmp(p + 2, HRR_RANDOM, 32) == 0;
	p += 34;
	if (version < 0x0303) {
		return retry12(t, 0);   /* 1.2 will report it properly */
	}

	/* Find the extensions first: a 1.2 server echoes no session id. */
	elen = *p;
	if (elen > 32 || (size_t)(end - p) < 1 + elen + 3) {
		return BAD_DECODE(t);
	}
	suite = br_dec16be(p + 1 + elen);
	r = p[1 + elen + 2];
	{
		const unsigned char *sid;
		size_t sid_len;

		sid = p + 1;
		sid_len = elen;
		p += 1 + elen + 3;
		version = 0;
		group = 0;
		share = cookie = NULL;
		share_len = cookie_len = 0;
		if (p != end) {
			if (end - p < 2 || br_dec16be(p)
				!= (unsigned)(end - p) - 2)
			{
				return BAD_DECODE(t);
			}
			p += 2;
		}
		while (p != end) {
			unsigned et;
			const unsigned char *q;

			if (end - p < 4) {
				return BAD_DECODE(t);
			}
			et = br_dec16be(p);
			elen = br_dec16be(p + 2);
			p += 4;
			if ((size_t)(end - p) < elen) {
				return BAD_DECODE(t);
			}
			q = p;
			p += elen;
			switch (et) {
			case 0x002B:
				if (elen != 2) {
					return BAD_DECODE(t);
				}
				version = br_dec16be(q);
				break;
			case 0x0033:
				if (elen < 2) {
					return BAD_DECODE(t);
				}
				group = br_dec16be(q);
				if (is_hrr) {
					if (elen != 2) {
						return BAD_DECODE(t);
					}
					break;
				}
				if (elen < 4 || br_dec16be(q + 2) != elen - 4) {
					return BAD_DECODE(t);
				}
				share = q + 4;
				share_len = elen - 4;
				break;
			case 0x002C:
				if (!is_hrr || elen < 3
					|| br_dec16be(q) != elen - 2)
				{
					return BAD_DECODE(t);
				}
				cookie = q + 2;
				cookie_len = elen - 2;
				break;
			default:
				if (version == 0) {
					/* maybe a 1.2 hello; judged below */
					break;
				}
				return fail(t, STLS_ERR_PROTOCOL, 110);
			}
		}
		if (version == 0) {
			if (is_hrr || x->hrr) {
				return BAD_PARAM(t);
			}
			return retry12(t, 0);
		}
		if (!last) {
			return BAD_UNEXPECTED(t);       /* keys change here */
		}
		if (version != 0x0304 || r != 0 || sid_len != 32
			|| memcmp(sid, x->sid, 32) != 0)
		{
			return BAD_PARAM(t);
		}
	}
	if ((suite != SUITE_CHACHA && suite != SUITE_AES128_GCM)
		|| (x->suite != 0 && suite != x->suite))
	{
		return BAD_PARAM(t);
	}
	x->suite = suite;

	if (is_hrr) {
		unsigned char h[32], mh[4];

		if (x->hrr) {
			return BAD_UNEXPECTED(t);
		}
		x->hrr = 1;
		if ((group == 0 && cookie == NULL)
			|| (group != 0 && (group == x->group
				|| group_curve(group) == 0)))
		{
			return BAD_PARAM(t);
		}
		if (cookie_len > MAX_COOKIE) {
			return fail(t, STLS_ERR_TOOBIG, AL_INTERNAL);
		}
		if (group != 0) {
			x->group = group;
		}
		/* Transcript restarts as message_hash(ClientHello1). */
		transcript(x, h);
		br_sha256_init(&x->th);
		mh[0] = 254;
		mh[1] = 0;
		mh[2] = 0;
		mh[3] = 32;
		br_sha256_update(&x->th, mh, 4);
		br_sha256_update(&x->th, h, 32);
		br_sha256_update(&x->th, msg, len);
		if (!send_ccs(x)) {
			return fail(t, STLS_ERR_INTERNAL, AL_INTERNAL);
		}
		/* The cookie sits in the buffer the hello is built in. */
		if (cookie_len > 0) {
			unsigned char *tmp;

			tmp = malloc(cookie_len);
			if (tmp == NULL) {
				return fail(t, STLS_ERR_NOMEM, AL_INTERNAL);
			}
			memcpy(tmp, cookie, cookie_len);
			r = send_client_hello(t, tmp, cookie_len);
			free(tmp);
			return r;
		}
		return send_client_hello(t, NULL, 0);
	}

	if (share == NULL || group != x->group) {
		return BAD_PARAM(t);
	}
	br_sha256_update(&x->th, msg, len);
	if (!do_key_exchange(t, share, share_len)) {
		return 0;
	}
	x->hs = HS_ENC_EXT;
	return 1;
}

static int
on_encrypted_extensions(SmolTLS *t, const unsigned char *msg, size_t len)
{
	const unsigned char *p, *end;

	p = msg + 4;
	end = msg + len;
	if (end - p < 2 || br_dec16be(p) != (unsigned)(end - p) - 2) {
		return BAD_DECODE(t);
	}
	p += 2;
	while (p != end) {
		unsigned et;
		size_t elen;

		if (end - p < 4) {
			return BAD_DECODE(t);
		}
		et = br_dec16be(p);
		elen = br_dec16be(p + 2);
		p += 4;
		if ((size_t)(end - p) < elen) {
			return BAD_DECODE(t);
		}
		p += elen;
		/* Only answers to server_name and supported_groups can
		 * appear; the others here have no meaning in this message. */
		if (et != 0x0000 && et != 0x000A) {
			return fail(t, STLS_ERR_PROTOCOL, 110);
		}
	}
	return 1;
}

static int
on_certificate_request(SmolTLS *t, const unsigned char *msg, size_t len)
{
	const unsigned char *p, *end;

	/* During the handshake the context must be empty. */
	if (len < 7 || msg[4] != 0 || br_dec16be(msg + 5) != len - 7) {
		return BAD_DECODE(t);
	}
	p = msg + 7;
	end = msg + len;
	while (p != end) {
		unsigned et;
		size_t elen, u;

		if (end - p < 4) {
			return BAD_DECODE(t);
		}
		et = br_dec16be(p);
		elen = br_dec16be(p + 2);
		p += 4;
		if ((size_t)(end - p) < elen) {
			return BAD_DECODE(t);
		}
		if (et == 0x000D) {     /* signature_algorithms */
			if (elen < 2 || (elen & 1) != 0
				|| br_dec16be(p) != elen - 2)
			{
				return BAD_DECODE(t);
			}
			for (u = 2; u < elen; u += 2) {
				if (br_dec16be(p + u) == SCHEME_ECDSA_P256) {
					t->t13->cert_p256 = 1;
				}
			}
		}
		p += elen;
	}
	t->t13->cert_req = 1;
	return 1;
}

static int
on_certificate(SmolTLS *t, const unsigned char *msg, size_t len)
{
	const unsigned char *p, *end, *leaf;
	size_t clen, elen, leaf_len;
	int r;

	p = msg + 4;
	end = msg + len;
	if (end - p < 4 || p[0] != 0
		|| (((uint32_t)p[1] << 16) | br_dec16be(p + 2))
			!= (uint32_t)(end - p) - 4)
	{
		return BAD_DECODE(t);
	}
	p += 4;
	leaf = NULL;
	leaf_len = 0;
	while (p != end) {
		if (end - p < 3) {
			return BAD_DECODE(t);
		}
		clen = ((size_t)p[0] << 16) | br_dec16be(p + 1);
		p += 3;
		if (clen == 0 || (size_t)(end - p) < clen + 2) {
			return BAD_DECODE(t);
		}
		if (leaf == NULL) {
			leaf = p;
			leaf_len = clen;
		}
		p += clen;
		elen = br_dec16be(p);
		p += 2;
		if ((size_t)(end - p) < elen) {
			return BAD_DECODE(t);
		}
		p += elen;
	}
	if (leaf == NULL) {
		return fail(t, STLS_ERR_CERT, AL_DECODE);
	}
	r = smol_leaf_parse(&t->leaf, leaf, leaf_len);
	if (r != 0) {
		return fail(t, r, r == STLS_ERR_KEYTYPE
			? AL_UNSUPPORTED_CERT : AL_BAD_CERT);
	}
	return 1;
}

static int
on_certificate_verify(SmolTLS *t, const unsigned char *msg, size_t len)
{
	static const char label[] = "TLS 1.3, server CertificateVerify";
	unsigned char content[64 + sizeof label + 32];
	size_t slen;
	int r;

	if (len < 8) {
		return BAD_DECODE(t);
	}
	slen = br_dec16be(msg + 6);
	if (slen != len - 8) {
		return BAD_DECODE(t);
	}
	memset(content, 0x20, 64);
	memcpy(content + 64, label, sizeof label);
	transcript(t->t13, content + 64 + sizeof label);
	r = smol_leaf_verify(&t->leaf, br_dec16be(msg + 4),
		content, sizeof content, msg + 8, slen);
	if (r == STLS_ERR_PARAMS) {
		return BAD_PARAM(t);
	}
	if (r != 0 || smol_cancelled()) {
		return fail(t, r != 0 ? r : STLS_ERR_SIGNATURE, AL_DECRYPT);
	}
	return 1;
}

/* Queue one handshake message of ours and add it to the transcript. */
static int
send_message(smol_t13 *x, const unsigned char *msg, size_t len)
{
	br_sha256_update(&x->th, msg, len);
	return send_record(x, REC_HANDSHAKE, msg, len);
}

/* Our Certificate, empty or not, and the proof that it is ours. */
static int
send_identity(SmolTLS *t)
{
	static const char label[] = "TLS 1.3, client CertificateVerify";
	smol_t13 *x;
	unsigned char msg[13 + STLS_CERT_MAX + 2], th[32], pad[64];
	br_sha256_context sc;
	size_t n;

	x = t->t13;
	n = 0;
	t->id_state = STLS_ID_WITHHELD;
	if (x->cert_p256 && smol_ident_ok(t)) {
		n = t->id->cert_len;
		t->id_state = STLS_ID_SHOWN;
	}
	memset(msg, 0, 13);
	msg[0] = 11;
	if (n == 0) {
		msg[3] = 4;
		return send_message(x, msg, 8);
	}
	put16(msg + 2, (unsigned)n + 9);        /* message */
	put16(msg + 6, (unsigned)n + 5);        /* list */
	put16(msg + 9, (unsigned)n);            /* certificate */
	memcpy(msg + 11, t->id->cert, n);
	put16(msg + 11 + n, 0);                 /* its extensions */
	if (!send_message(x, msg, n + 13)) {
		return 0;
	}

	transcript(x, th);
	memset(pad, 0x20, sizeof pad);
	br_sha256_init(&sc);
	br_sha256_update(&sc, pad, sizeof pad);
	br_sha256_update(&sc, label, sizeof label);     /* with its NUL */
	br_sha256_update(&sc, th, sizeof th);
	br_sha256_out(&sc, th);
	n = smol_ident_sign(t->id->key, &br_sha256_vtable, th, msg + 8);
	if (n == 0) {
		return 0;
	}
	msg[0] = 15;
	msg[1] = 0;
	put16(msg + 2, (unsigned)n + 4);
	put16(msg + 4, SCHEME_ECDSA_P256);
	put16(msg + 6, (unsigned)n);
	return send_message(x, msg, n + 8);
}

static int
on_finished(SmolTLS *t, const unsigned char *msg, size_t len)
{
	smol_t13 *x;
	unsigned char h[32], mac[32], zero[32], master[32];
	unsigned char out[36];

	x = t->t13;
	transcript(x, h);
	finished_mac(x->rd.secret, h, mac);
	if (len != 36) {
		return BAD_DECODE(t);
	}
	if (smol_ct_diff(mac, msg + 4, 32)) {
		return fail(t, STLS_ERR_FINISHED, AL_DECRYPT);
	}
	br_sha256_update(&x->th, msg, len);

	/* Application traffic secrets */
	transcript(x, h);
	{
		unsigned char eh[32];

		hash_empty(eh);
		t13_expand_label(x->secret, "derived", eh, 32, master, 32);
	}
	memset(zero, 0, sizeof zero);
	t13_extract(master, zero, 32, master);
	t13_expand_label(master, "c ap traffic", h, 32, x->ap_secret[0], 32);
	t13_expand_label(master, "s ap traffic", h, 32, x->ap_secret[1], 32);
	smol_wipe(master, sizeof master);
	smol_wipe(x->secret, sizeof x->secret);

	/* Our flight: Certificate if one was asked for, Finished */
	if (!send_ccs(x)) {
		return fail(t, STLS_ERR_INTERNAL, -1);
	}
	if (x->cert_req) {
		if (!send_identity(t)) {
			return fail(t, STLS_ERR_INTERNAL, AL_INTERNAL);
		}
		transcript(x, h);
	}
	out[0] = 20;
	out[1] = 0;
	out[2] = 0;
	out[3] = 32;
	finished_mac(x->wr.secret, h, out + 4);
	if (!send_record(x, REC_HANDSHAKE, out, sizeof out)) {
		return fail(t, STLS_ERR_INTERNAL, -1);
	}
	set_keys(x, &x->wr, x->ap_secret[0]);
	set_keys(x, &x->rd, x->ap_secret[1]);
	smol_wipe(x->ap_secret, sizeof x->ap_secret);
	x->hs = HS_DONE;
	t->state = STLS_READY;
	return 1;
}

static void
flush_key_update(smol_t13 *x)
{
	static const unsigned char ku[5] = { 24, 0, 0, 1, 0 };
	unsigned char s[32];

	if (x->key_update_due && send_record(x, REC_HANDSHAKE, ku, 5)) {
		x->key_update_due = 0;
		t13_expand_label(x->wr.secret, "traffic upd", NULL, 0, s, 32);
		set_keys(x, &x->wr, s);
		smol_wipe(s, sizeof s);
	}
}

/* One complete handshake message. 'last' tells that it ends its record. */
static int
on_message(SmolTLS *t, const unsigned char *msg, size_t len, int last)
{
	smol_t13 *x;
	int type, r;

	x = t->t13;
	type = msg[0];
	switch (x->hs) {
	case HS_SERVER_HELLO:
		if (type != 2) {
			return BAD_UNEXPECTED(t);
		}
		return on_server_hello(t, msg, len, last);
	case HS_ENC_EXT:
		if (type != 8) {
			return BAD_UNEXPECTED(t);
		}
		r = on_encrypted_extensions(t, msg, len);
		x->hs = HS_CERT_OR_REQ;
		break;
	case HS_CERT_OR_REQ:
		if (type == 13) {
			r = on_certificate_request(t, msg, len);
			x->hs = HS_CERT;
			break;
		}
		/* fall through */
	case HS_CERT:
		if (type != 11) {
			return BAD_UNEXPECTED(t);
		}
		r = on_certificate(t, msg, len);
		x->hs = HS_CERT_VERIFY;
		break;
	case HS_CERT_VERIFY:
		if (type != 15) {
			return BAD_UNEXPECTED(t);
		}
		r = on_certificate_verify(t, msg, len);
		x->hs = HS_FINISHED;
		break;
	case HS_FINISHED:
		if (type != 20 || !last) {
			return BAD_UNEXPECTED(t);
		}
		return on_finished(t, msg, len);
	default:
		if (type == 4) {
			return 1;               /* NewSessionTicket */
		}
		if (type == 24) {
			unsigned char s[32];

			if (len != 5 || msg[4] > 1 || !last) {
				return BAD_DECODE(t);
			}
			t13_expand_label(x->rd.secret, "traffic upd",
				NULL, 0, s, 32);
			set_keys(x, &x->rd, s);
			smol_wipe(s, sizeof s);
			if (msg[4] == 1) {
				x->key_update_due = 1;
				flush_key_update(x);
			}
			return 1;
		}
		return BAD_UNEXPECTED(t);
	}
	if (r) {
		br_sha256_update(&x->th, msg, len);
	}
	return r;
}

static size_t
msg_size(const unsigned char *hdr)
{
	return 4 + (((size_t)hdr[1] << 16) | br_dec16be(hdr + 2));
}

/* Split handshake data into messages, joining those that span records. */
static void
on_handshake_data(SmolTLS *t, const unsigned char *p, size_t len)
{
	smol_t13 *x;
	size_t n;

	x = t->t13;
	if (len == 0) {
		BAD_UNEXPECTED(t);
		return;
	}
	while (len > 0) {
		if (x->mlen == 0 && len >= 4 && (n = msg_size(p)) <= len) {
			if (!on_message(t, p, n, n == len)) {
				return;
			}
			p += n;
			len -= n;
			continue;
		}
		if (x->mlen < 4) {
			x->mhdr[x->mlen ++] = *p ++;
			len --;
			if (x->mlen < 4) {
				continue;
			}
			x->mneed = msg_size(x->mhdr);
			if (x->mneed > MAX_MSG) {
				fail(t, STLS_ERR_TOOBIG, AL_ILLEGAL_PARAM);
				return;
			}
			x->mbuf = malloc(x->mneed);
			if (x->mbuf == NULL) {
				fail(t, STLS_ERR_NOMEM, AL_INTERNAL);
				return;
			}
			memcpy(x->mbuf, x->mhdr, 4);
		}
		n = x->mneed - x->mlen;
		if (n > len) {
			n = len;
		}
		memcpy(x->mbuf + x->mlen, p, n);
		x->mlen += n;
		p += n;
		len -= n;
		if (x->mlen == x->mneed) {
			unsigned char *m;
			int r;

			m = x->mbuf;
			n = x->mneed;
			x->mbuf = NULL;
			x->mlen = 0;
			r = on_message(t, m, n, len == 0);
			free(m);
			if (!r) {
				return;
			}
		}
	}
}

static void
on_alert(SmolTLS *t, const unsigned char *p, size_t len)
{
	smol_t13 *x;
	int desc;

	x = t->t13;
	if (len != 2) {
		BAD_DECODE(t);
		return;
	}
	desc = p[1];
	if (x->hs == HS_SERVER_HELLO && !x->hrr) {
		switch (desc) {
		case 0:         /* close_notify */
		case 10:        /* unexpected_message */
		case 40:        /* handshake_failure */
		case 47:        /* illegal_parameter */
		case 50:        /* decode_error */
		case 70:        /* protocol_version */
		case 71:        /* insufficient_security */
		case 80:        /* internal_error */
		case 109:       /* missing_extension */
			retry12(t, desc);
			return;
		}
	}
	if (desc == AL_CANCELED) {
		return;                 /* a close_notify follows */
	}
	if (desc == 0 && t->state == STLS_READY) {
		send_alert(x, AL_CLOSE);
		t->state = STLS_CLOSED;
		return;
	}
	fail(t, desc == 0 ? STLS_ERR_EOF : STLS_ERR_ALERT + desc, -1);
}

/* A whole record is in ibuf. */
static void
on_record(SmolTLS *t)
{
	smol_t13 *x;
	unsigned char *p;
	size_t len;
	int type;

	x = t->t13;
	type = x->ibuf[0];
	p = x->ibuf + 5;
	len = x->ilen - 5;
	x->ilen = 0;

	if (type == REC_CCS) {
		if (x->hs == HS_DONE || len != 1 || p[0] != 1) {
			BAD_UNEXPECTED(t);
		}
		return;
	}
	if (x->rd.on && type == REC_APPDATA) {
		unsigned char nonce[12];

		if (len < 17) {
			BAD_DECODE(t);
			return;
		}
		len -= 16;
		next_nonce(&x->rd, nonce);
		if (!t13_aead(x->suite, x->rd.key, nonce, x->ibuf, 5,
			p, len, p + len, 0))
		{
			fail(t, STLS_ERR_MAC, AL_BAD_MAC);
			return;
		}
		while (len > 0 && p[len - 1] == 0) {
			len --;
		}
		if (len == 0) {
			BAD_UNEXPECTED(t);
			return;
		}
		type = p[-- len];
		if (len > MAX_PLAIN) {
			fail(t, STLS_ERR_TOOBIG, AL_OVERFLOW);
			return;
		}
	} else if (x->rd.on) {
		/* The server may be unable to encrypt an alert that answers
		 * our second flight. It ends the handshake either way. */
		if (type == REC_ALERT && len == 2 && x->hs != HS_DONE) {
			fail(t, STLS_ERR_ALERT + p[1], -1);
		} else {
			BAD_UNEXPECTED(t);
		}
		return;
	}
	if (x->mlen > 0 && type != REC_HANDSHAKE) {
		BAD_UNEXPECTED(t);
		return;
	}
	switch (type) {
	case REC_ALERT:
		on_alert(t, p, len);
		break;
	case REC_HANDSHAKE:
		x->sh_seen = 1;
		on_handshake_data(t, p, len);
		break;
	case REC_APPDATA:
		if (x->hs != HS_DONE) {
			BAD_UNEXPECTED(t);
			break;
		}
		x->app_off = 5;
		x->app_len = len;
		break;
	default:
		BAD_UNEXPECTED(t);
		break;
	}
}

/* ------------------------------------------------------------------ */
/* Interface to smol_tls.c */

int
t13_start(SmolTLS *t, const unsigned char *seed, size_t seed_len)
{
	smol_t13 *x;

	x = malloc(sizeof *x);
	if (x == NULL) {
		return 0;
	}
	memset(x, 0, offsetof(smol_t13, obuf));
	t->t13 = x;
	br_hmac_drbg_init(&x->rng, &br_sha256_vtable, seed, seed_len);
	br_hmac_drbg_generate(&x->rng, x->random, 32);
	br_hmac_drbg_generate(&x->rng, x->sid, 32);
	br_sha256_init(&x->th);
	x->group = GROUP_X25519;
	x->hs = HS_SERVER_HELLO;
	send_client_hello(t, NULL, 0);
	return 1;
}

void
t13_free(SmolTLS *t)
{
	smol_t13 *x;

	x = t->t13;
	if (x->mbuf != NULL) {
		free(x->mbuf);
	}
	smol_wipe(x, sizeof *x);
	free(x);
}

size_t
t13_feed(SmolTLS *t, const unsigned char *in, size_t len)
{
	smol_t13 *x;
	size_t done, need, n;

	x = t->t13;
	done = 0;
	while (done < len
		&& (t->state == STLS_HANDSHAKE || t->state == STLS_READY)
		&& x->app_len == 0)
	{
		if (x->ilen < 5) {
			x->ibuf[x->ilen ++] = in[done ++];
			if (x->ilen < 5) {
				continue;
			}
			if (x->ibuf[0] < REC_CCS || x->ibuf[0] > REC_APPDATA
				|| x->ibuf[1] != 3)
			{
				/* Not TLS at all, or something very old. */
				BAD_DECODE(t);
				break;
			}
		}
		need = 5 + (size_t)br_dec16be(x->ibuf + 3);
		if (need > IBUF_LEN || (!x->rd.on && need > 5 + MAX_PLAIN)) {
			fail(t, STLS_ERR_TOOBIG, AL_OVERFLOW);
			break;
		}
		n = need - x->ilen;
		if (n > len - done) {
			n = len - done;
		}
		memcpy(x->ibuf + x->ilen, in + done, n);
		x->ilen += n;
		done += n;
		if (x->ilen == need) {
			on_record(t);
			if (t->state != STLS_ERROR && smol_cancelled()) {
				fail(t, STLS_ERR_ABORTED, -1);
			}
		}
	}
	return done;
}

const unsigned char *
t13_pending(SmolTLS *t, size_t *len)
{
	*len = t->t13->olen;
	return t->t13->obuf + t->t13->ooff;
}

void
t13_sent(SmolTLS *t, size_t len)
{
	smol_t13 *x;

	x = t->t13;
	if (len > x->olen) {
		len = x->olen;
	}
	x->ooff += len;
	x->olen -= len;
	if (x->key_update_due && t->state == STLS_READY) {
		flush_key_update(x);
	}
}

void
t13_eof(SmolTLS *t)
{
	smol_t13 *x;
	size_t off, len;

	x = t->t13;
	if (t->state == STLS_HANDSHAKE) {
		if (x->hs == HS_SERVER_HELLO && !x->sh_seen) {
			/* Some old servers just hang up on TLS 1.3. */
			retry12(t, 0);
		} else {
			fail(t, STLS_ERR_EOF, -1);
		}
	} else if (t->state == STLS_READY) {
		off = x->app_off;
		len = x->app_len;
		fail(t, STLS_ERR_TRUNCATED, -1);
		x->app_off = off;       /* still authentic: let it be read */
		x->app_len = len;
	}
}

size_t
t13_write(SmolTLS *t, const unsigned char *data, size_t len)
{
	smol_t13 *x;
	size_t room;

	x = t->t13;
	if (t->state != STLS_READY || x->key_update_due) {
		return 0;
	}
	room = out_room(x);
	if (room <= 5 + 17) {
		return 0;
	}
	room -= 5 + 17;
	if (len > room) {
		len = room;
	}
	if (len == 0 || !send_record(x, REC_APPDATA, data, len)) {
		return 0;
	}
	if (smol_cancelled()) {
		fail(t, STLS_ERR_ABORTED, -1);
		return 0;
	}
	return len;
}

size_t
t13_read(SmolTLS *t, unsigned char *buf, size_t max)
{
	smol_t13 *x;

	x = t->t13;
	if (max > x->app_len) {
		max = x->app_len;
	}
	memcpy(buf, x->ibuf + x->app_off, max);
	x->app_off += max;
	x->app_len -= max;
	return max;
}
