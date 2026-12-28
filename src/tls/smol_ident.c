/*
 * smol_ident.c - identities (client certificates) for the Geomys+ TLS
 * client: makes a P-256 key with a self-signed certificate, and signs.
 *
 * The certificate never expires (RFC 5280 4.1.2.5) and starts in 2000,
 * so the clock of an old Mac doesn't matter. Its only content is the
 * name the user typed.
 */
#include <stdlib.h>
#include <string.h>
#include "inner.h"
#include "smol_tls_int.h"

/* ecdsa-with-SHA256 */
static const unsigned char sig_alg[] = {
	0x30, 0x0A, 0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x04, 0x03, 0x02
};
static const unsigned char validity[] = {
	0x30, 0x20,
	0x17, 0x0D, '0', '0', '0', '1', '0', '1',
		'0', '0', '0', '0', '0', '0', 'Z',
	0x18, 0x0F, '9', '9', '9', '9', '1', '2', '3', '1',
		'2', '3', '5', '9', '5', '9', 'Z'
};
/* SubjectPublicKeyInfo up to the uncompressed point */
static const unsigned char spki[] = {
	0x30, 0x59, 0x30, 0x13,
	0x06, 0x07, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x02, 0x01,
	0x06, 0x08, 0x2A, 0x86, 0x48, 0xCE, 0x3D, 0x03, 0x01, 0x07,
	0x03, 0x42, 0x00
};
/* [3] extensions: basicConstraints, not a CA */
static const unsigned char exts[] = {
	0xA3, 0x0D, 0x30, 0x0B, 0x30, 0x09,
	0x06, 0x03, 0x55, 0x1D, 0x13, 0x04, 0x02, 0x30, 0x00
};
static const unsigned char version3[] = { 0xA0, 0x03, 0x02, 0x01, 0x02 };

static unsigned char *
put(unsigned char *p, const void *data, size_t len)
{
	memcpy(p, data, len);
	return p + len;
}

/* Tag and length for len bytes of content; len < 65536 */
static unsigned char *
put_tag(unsigned char *p, int tag, size_t len)
{
	*p ++ = (unsigned char)tag;
	if (len >= 256) {
		*p ++ = 0x82;
		*p ++ = (unsigned char)(len >> 8);
	} else if (len >= 128) {
		*p ++ = 0x81;
	}
	*p ++ = (unsigned char)len;
	return p;
}

/* Name with one commonName; name_len <= STLS_NAME_MAX (so < 128 in all) */
static unsigned char *
put_name(unsigned char *p, const char *name, size_t len)
{
	static const unsigned char oid_cn[] = { 0x06, 0x03, 0x55, 0x04, 0x03 };

	p = put_tag(p, 0x30, len + 11);
	p = put_tag(p, 0x31, len + 9);
	p = put_tag(p, 0x30, len + 7);
	p = put(p, oid_cn, sizeof oid_cn);
	p = put_tag(p, 0x0C, len);
	return put(p, name, len);
}

/* see smol_tls_int.h */
size_t
smol_ident_sign(const unsigned char key[32], const br_hash_class *hc,
	const void *hash, unsigned char sig[SMOL_SIG_MAX])
{
	br_ec_private_key sk;
	unsigned char k[32], tmp[160];
	size_t len;

	memcpy(k, key, 32);
	sk.curve = BR_EC_secp256r1;
	sk.x = k;
	sk.xlen = 32;
	len = br_ecdsa_i15_sign_asn1(SMOL_EC, hc, hash, &sk, tmp);
	smol_wipe(k, sizeof k);
	/* A calculation cut short leaves numbers that could give the key
	 * away: they must never leave this function. */
	if (smol_cancelled() || len > SMOL_SIG_MAX) {
		len = 0;
	}
	if (len > 0) {
		memcpy(sig, tmp, len);
	}
	smol_wipe(tmp, sizeof tmp);
	return len;
}

/* see smol_tls.h */
int
stls_make_identity(const char *name, const unsigned char *seed,
	size_t seed_len, STLSYieldProc yield, void *yield_ctx,
	unsigned char key[STLS_KEY_LEN], unsigned char cert[STLS_CERT_MAX],
	size_t *cert_len)
{
	br_hmac_drbg_context rng;
	br_ec_private_key sk;
	br_sha256_context sc;
	unsigned char kbuf[BR_EC_KBUF_PRIV_MAX_SIZE];
	unsigned char pub[BR_EC_KBUF_PUB_MAX_SIZE];
	unsigned char tbs[STLS_CERT_MAX], sig[SMOL_SIG_MAX], serial[16], h[32];
	unsigned char *p;
	size_t n, slen;
	int err;

	n = strlen(name);
	*cert_len = 0;
	if (n == 0 || n > STLS_NAME_MAX) {
		return STLS_ERR_PARAMS;
	}
	if (seed == NULL || seed_len < 32) {
		return STLS_ERR_SEED;
	}
	smol_enter(yield, yield_ctx);
	err = STLS_ERR_INTERNAL;
	br_hmac_drbg_init(&rng, &br_sha256_vtable, seed, seed_len);
	if (br_ec_keygen(&rng.vtable, SMOL_EC, &sk, kbuf,
		BR_EC_secp256r1) != 32
		|| br_ec_compute_pub(SMOL_EC, NULL, pub, &sk) != 65)
	{
		goto done;
	}
	br_hmac_drbg_generate(&rng, serial, sizeof serial);
	serial[0] = (unsigned char)((serial[0] & 0x3F) | 0x40);

	/* TBSCertificate, content first, then its header is known */
	p = put(tbs, version3, sizeof version3);
	p = put_tag(p, 0x02, sizeof serial);
	p = put(p, serial, sizeof serial);
	p = put(p, sig_alg, sizeof sig_alg);
	p = put_name(p, name, n);
	p = put(p, validity, sizeof validity);
	p = put_name(p, name, n);
	p = put(p, spki, sizeof spki);
	p = put(p, pub, 65);
	p = put(p, exts, sizeof exts);
	n = (size_t)(p - tbs);
	p = put_tag(cert, 0x30, n);
	slen = (size_t)(p - cert);
	memmove(tbs + slen, tbs, n);
	memcpy(tbs, cert, slen);
	n += slen;

	br_sha256_init(&sc);
	br_sha256_update(&sc, tbs, n);
	br_sha256_out(&sc, h);
	slen = smol_ident_sign(sk.x, &br_sha256_vtable, h, sig);
	if (slen == 0) {
		goto done;
	}
	p = put_tag(cert, 0x30, n + sizeof sig_alg + 3 + slen);
	p = put(p, tbs, n);
	p = put(p, sig_alg, sizeof sig_alg);
	p = put_tag(p, 0x03, slen + 1);
	*p ++ = 0;
	p = put(p, sig, slen);
	*cert_len = (size_t)(p - cert);
	memcpy(key, sk.x, STLS_KEY_LEN);
	err = 0;
done:
	if (smol_cancelled()) {
		err = STLS_ERR_ABORTED;
	}
	smol_leave();
	if (err != 0) {
		*cert_len = 0;
		smol_wipe(key, STLS_KEY_LEN);
	}
	smol_wipe(&rng, sizeof rng);
	smol_wipe(kbuf, sizeof kbuf);
	return err;
}
