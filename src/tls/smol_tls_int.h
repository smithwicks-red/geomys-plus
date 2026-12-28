/*
 * smol_tls_int.h - private declarations of the Geomys+ TLS client
 */
#ifndef SMOL_TLS_INT_H
#define SMOL_TLS_INT_H

#include <stddef.h>
#include <stdint.h>
#include "smol_tls.h"
#include "smol_tls_errors.h"
#include "bearssl.h"

/* ---- leaf certificate ---- */

#define LEAF_RSA      1
#define LEAF_RSA_PSS  2     /* id-RSASSA-PSS key */
#define LEAF_EC       3
#define LEAF_ED25519  4

#define LEAF_MAX_RSA  512   /* 4096-bit modulus */

typedef struct {
	int type;               /* LEAF_*, 0 = none yet */
	br_x509_pkey pkey;      /* RSA and EC only; points into key[] */
	unsigned char key[LEAF_MAX_RSA + 8];
	unsigned char sha256[32];
} smol_leaf;

/* Hashes the certificate and extracts its public key. 0 or STLS_ERR_*. */
int smol_leaf_parse(smol_leaf *lf, const unsigned char *der, size_t len);

/* Verifies a TLS 1.3 CertificateVerify signature over msg. 0, or
 * STLS_ERR_PARAMS (scheme does not fit the key) or STLS_ERR_SIGNATURE. */
int smol_leaf_verify(const smol_leaf *lf, unsigned scheme,
	const unsigned char *msg, size_t msg_len,
	const unsigned char *sig, size_t sig_len);

/* ---- primitives ---- */

/* 1 = valid. */
int smol_ed25519_verify(const unsigned char pk[32],
	const void *msg, size_t msg_len,
	const unsigned char *sig, size_t sig_len);

/* 4-bit table GHASH, same contract as br_ghash. */
void smol_ghash(void *y, const void *h, const void *data, size_t len);

/* ChaCha20 that yields every 2 KB; same contract as br_chacha20_run. */
uint32_t smol_chacha20(const void *key, const void *iv, uint32_t cc,
	void *data, size_t len);

/* ---- yielding ---- */

int  br_smol_yield(void);       /* nonzero: cancelled */
int  smol_cancelled(void);

/* ---- wiping ---- */

void smol_wipe(void *p, size_t len);
int  smol_ct_diff(const void *a, const void *b, size_t len);

/* Set around every call that can yield; see br_smol_yield(). */
void smol_enter(STLSYieldProc yield, void *ctx);
void smol_leave(void);

/* ---- identities ---- */

#define SMOL_SIG_MAX  72        /* P-256 signature, DER */

typedef struct {
	unsigned char key[STLS_KEY_LEN];
	unsigned char server[32];       /* SHA-256 of its certificate */
	size_t cert_len;
	unsigned char cert[STLS_CERT_MAX];
} smol_ident;

/* ECDSA, P-256, over a finished hash. 0 on failure or when cancelled. */
size_t smol_ident_sign(const unsigned char key[32], const br_hash_class *hc,
	const void *hash, unsigned char sig[SMOL_SIG_MAX]);

/* ---- TLS 1.3 engine ---- */

typedef struct smol_t13 smol_t13;

struct SmolTLS {
	int state;
	int error;
	int retry_code;         /* why STLS_RETRY_TLS12 was entered */
	STLSYieldProc yield;
	void *yield_ctx;
	char *sni;              /* malloc'd; NULL when not to be sent */
	smol_leaf leaf;
	smol_ident *id;         /* malloc'd; NULL without one */
	int id_state;           /* STLS_ID_* */
	smol_t13 *t13;          /* one of these two is set */
	struct smol_t12 *t12;
};

/* May the identity go to the server that owns t->leaf? */
int    smol_ident_ok(const SmolTLS *t);

int    t13_start(SmolTLS *t, const unsigned char *seed, size_t seed_len);
void   t13_free(SmolTLS *t);
size_t t13_feed(SmolTLS *t, const unsigned char *in, size_t len);
const unsigned char *t13_pending(SmolTLS *t, size_t *len);
void   t13_sent(SmolTLS *t, size_t len);
void   t13_eof(SmolTLS *t);
size_t t13_write(SmolTLS *t, const unsigned char *data, size_t len);
size_t t13_read(SmolTLS *t, unsigned char *buf, size_t max);

/* TLS 1.3 key derivation, exposed for the self-test. */
void t13_expand_label(const unsigned char secret[32], const char *label,
	const void *ctx, size_t ctx_len, void *out, size_t out_len);
void t13_extract(const unsigned char salt[32], const void *ikm,
	size_t ikm_len, unsigned char out[32]);

/* One AEAD record operation; returns 1 on success (always when encrypting). */
int t13_aead(unsigned suite, const unsigned char key[32],
	const unsigned char nonce[12], const unsigned char *aad, size_t aad_len,
	unsigned char *data, size_t len, unsigned char *tag, int encrypt);

#define SUITE_AES128_GCM   0x1301
#define SUITE_CHACHA       0x1303

/* br_ec_all_m15 without the curves' extra glue: X25519, P-256/384/521 */
#define SMOL_EC            (&br_ec_all_m15)

#endif
