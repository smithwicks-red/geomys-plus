/*
 * smol_cert.c - just enough X.509 for trust on first use (Geomys+, MIT)
 *
 * Walks to the subject public key of the leaf certificate and nothing
 * else: version, names, dates and extensions are skipped unread, so v1
 * and odd certificates work. Every length is checked against its parent.
 */
#include <string.h>
#include "inner.h"
#include "smol_tls_int.h"

typedef struct {
	const unsigned char *p;
	size_t len;
} span;

/* Take one TLV off the front of s. Returns the tag, or -1. */
static int
der_next(span *s, span *val)
{
	const unsigned char *p;
	size_t left, len;
	int tag, n;

	p = s->p;
	left = s->len;
	if (left < 2) {
		return -1;
	}
	tag = *p ++;
	len = *p ++;
	left -= 2;
	if ((tag & 0x1F) == 0x1F) {
		return -1;
	}
	if (len >= 0x80) {
		n = (int)(len & 0x7F);
		if (n == 0 || n > 4 || left < (size_t)n) {
			return -1;
		}
		len = 0;
		left -= (size_t)n;
		while (n -- > 0) {
			if (len >> 16) {
				return -1;
			}
			len = (len << 8) | *p ++;
		}
	}
	if (len > left) {
		return -1;
	}
	val->p = p;
	val->len = len;
	s->p = p + len;
	s->len = left - len;
	return tag;
}

static int
der_expect(span *s, int tag, span *val)
{
	return der_next(s, val) == tag;
}

static int
oid_is(const span *s, const unsigned char *oid, size_t len)
{
	return s->len == len && memcmp(s->p, oid, len) == 0;
}

static const unsigned char OID_RSA[] = {
	0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x01, 0x01 };
static const unsigned char OID_RSA_PSS[] = {
	0x2A, 0x86, 0x48, 0x86, 0xF7, 0x0D, 0x01, 0x01, 0x0A };
static const unsigned char OID_EC[] = {
	0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01 };
static const unsigned char OID_P256[] = {
	0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07 };
static const unsigned char OID_P384[] = { 0x2B, 0x81, 0x04, 0x00, 0x22 };
static const unsigned char OID_P521[] = { 0x2B, 0x81, 0x04, 0x00, 0x23 };
static const unsigned char OID_ED25519[] = { 0x2B, 0x65, 0x70 };

static void
strip_zeros(span *s)
{
	while (s->len > 0 && s->p[0] == 0) {
		s->p ++;
		s->len --;
	}
}

/* see smol_tls_int.h */
int
smol_leaf_parse(smol_leaf *lf, const unsigned char *der, size_t len)
{
	br_sha256_context sc;
	span s, tbs, v, alg, oid, par;
	int i, tag;

	lf->type = 0;
	br_sha256_init(&sc);
	br_sha256_update(&sc, der, len);
	br_sha256_out(&sc, lf->sha256);

	s.p = der;
	s.len = len;
	if (!der_expect(&s, 0x30, &v) || !der_expect(&v, 0x30, &tbs)) {
		return STLS_ERR_CERT;
	}
	tag = der_next(&tbs, &v);
	if (tag == 0xA0) {
		tag = der_next(&tbs, &v);       /* explicit version was there */
	}
	if (tag != 0x02) {
		return STLS_ERR_CERT;
	}
	/* signature algorithm, issuer, validity, subject */
	for (i = 0; i < 4; i ++) {
		if (!der_expect(&tbs, 0x30, &v)) {
			return STLS_ERR_CERT;
		}
	}
	if (!der_expect(&tbs, 0x30, &s)
		|| !der_expect(&s, 0x30, &alg)
		|| !der_expect(&alg, 0x06, &oid)
		|| !der_expect(&s, 0x03, &v)
		|| v.len < 2 || v.p[0] != 0)
	{
		return STLS_ERR_CERT;
	}
	v.p ++;
	v.len --;

	if (oid_is(&oid, OID_ED25519, sizeof OID_ED25519)) {
		if (v.len != 32) {
			return STLS_ERR_CERT;
		}
		memcpy(lf->key, v.p, 32);
		lf->type = LEAF_ED25519;
		return 0;
	}
	if (oid_is(&oid, OID_EC, sizeof OID_EC)) {
		size_t plen;
		int curve;

		if (!der_expect(&alg, 0x06, &par)) {
			return STLS_ERR_KEYTYPE;
		}
		if (oid_is(&par, OID_P256, sizeof OID_P256)) {
			curve = BR_EC_secp256r1;
			plen = 65;
		} else if (oid_is(&par, OID_P384, sizeof OID_P384)) {
			curve = BR_EC_secp384r1;
			plen = 97;
		} else if (oid_is(&par, OID_P521, sizeof OID_P521)) {
			curve = BR_EC_secp521r1;
			plen = 133;
		} else {
			return STLS_ERR_KEYTYPE;
		}
		if (v.len != plen || v.p[0] != 0x04) {
			return STLS_ERR_KEYTYPE;
		}
		memcpy(lf->key, v.p, plen);
		lf->pkey.key_type = BR_KEYTYPE_EC;
		lf->pkey.key.ec.curve = curve;
		lf->pkey.key.ec.q = lf->key;
		lf->pkey.key.ec.qlen = plen;
		lf->type = LEAF_EC;
		return 0;
	}
	if (oid_is(&oid, OID_RSA, sizeof OID_RSA)
		|| oid_is(&oid, OID_RSA_PSS, sizeof OID_RSA_PSS))
	{
		span n, e;

		if (!der_expect(&v, 0x30, &s)
			|| !der_expect(&s, 0x02, &n)
			|| !der_expect(&s, 0x02, &e))
		{
			return STLS_ERR_CERT;
		}
		strip_zeros(&n);
		strip_zeros(&e);

		/* 1024 to 4096 bits, odd; exponent at most 64 bits so a
		 * hostile key cannot make us compute for hours. */
		if (n.len < 128 || n.len > LEAF_MAX_RSA
			|| (n.p[n.len - 1] & 1) == 0
			|| e.len == 0 || e.len > 8
			|| (e.p[e.len - 1] & 1) == 0
			|| (e.len == 1 && e.p[0] == 1))
		{
			return STLS_ERR_KEYTYPE;
		}
		memcpy(lf->key, n.p, n.len);
		memcpy(lf->key + n.len, e.p, e.len);
		lf->pkey.key_type = BR_KEYTYPE_RSA;
		lf->pkey.key.rsa.n = lf->key;
		lf->pkey.key.rsa.nlen = n.len;
		lf->pkey.key.rsa.e = lf->key + n.len;
		lf->pkey.key.rsa.elen = e.len;
		lf->type = oid.p[8] == 0x01 ? LEAF_RSA : LEAF_RSA_PSS;
		return 0;
	}
	return STLS_ERR_KEYTYPE;
}

/* Hash msg with SHA-256 (0), SHA-384 (1) or SHA-512 (2). */
static const br_hash_class *
hash_msg(unsigned which, const unsigned char *msg, size_t len,
	unsigned char *out, size_t *out_len)
{
	br_hash_compat_context hc;
	const br_hash_class *hf;

	hf = which == 0 ? &br_sha256_vtable
		: which == 1 ? &br_sha384_vtable : &br_sha512_vtable;
	*out_len = which == 0 ? 32 : which == 1 ? 48 : 64;
	hf->init(&hc.vtable);
	hf->update(&hc.vtable, msg, len);
	hf->out(&hc.vtable, out);
	return hf;
}

/* see smol_tls_int.h */
int
smol_leaf_verify(const smol_leaf *lf, unsigned scheme,
	const unsigned char *msg, size_t msg_len,
	const unsigned char *sig, size_t sig_len)
{
	unsigned char hv[64];
	const br_hash_class *hf;
	size_t hlen;
	uint32_t ok;

	ok = 0;
	switch (lf->type) {
	case LEAF_ED25519:
		if (scheme != 0x0807) {
			return STLS_ERR_PARAMS;
		}
		ok = (uint32_t)smol_ed25519_verify(lf->key, msg, msg_len,
			sig, sig_len);
		break;
	case LEAF_EC:
		/* 0403, 0503, 0603: P-256/SHA-256, P-384/384, P-521/512 */
		if ((scheme & 0xFF) != 0x03 || scheme < 0x0403
			|| scheme > 0x0603
			|| (int)(scheme >> 8) - 4
				!= lf->pkey.key.ec.curve - BR_EC_secp256r1)
		{
			return STLS_ERR_PARAMS;
		}
		hash_msg((scheme >> 8) - 4, msg, msg_len, hv, &hlen);
		ok = br_ecdsa_i15_vrfy_asn1(SMOL_EC, hv, hlen,
			&lf->pkey.key.ec, sig, sig_len);
		break;
	case LEAF_RSA:
	case LEAF_RSA_PSS:
		/* 0804..0806 for ordinary keys, 0809..080B for PSS keys */
		scheme -= lf->type == LEAF_RSA ? 0x0804 : 0x0809;
		if (scheme > 2) {
			return STLS_ERR_PARAMS;
		}
		hf = hash_msg(scheme, msg, msg_len, hv, &hlen);
		ok = br_rsa_i15_pss_vrfy(sig, sig_len, hf, hf, hv, hlen,
			&lf->pkey.key.rsa);
		break;
	default:
		return STLS_ERR_INTERNAL;
	}
	return ok ? 0 : STLS_ERR_SIGNATURE;
}
