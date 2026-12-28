/*
 * smol_tls.c - public interface of the Geomys+ TLS client, and the
 * TLS 1.2 side, which is BearSSL's own client engine (MIT)
 */
#include <stdlib.h>
#include <string.h>
#include "inner.h"
#include "smol_tls_int.h"

#define T12_IBUF   (16384 + 325)
#define T12_OBUF   (1200 + 85)
#define MAX_LEAF   16384

struct cc12 {
	const br_ssl_client_certificate_class *vtable;  /* first */
	SmolTLS *owner;
	br_x509_certificate chain;
};

struct smol_t12 {
	br_ssl_client_context cc;
	struct cc12 auth;               /* shows our identity */
	const br_x509_class *xvt;       /* our certificate engine */
	SmolTLS *owner;
	unsigned char *leaf;
	size_t leaf_len, leaf_max;
	int cert_no;
	int cert_err;
	unsigned char obuf[T12_OBUF];
	unsigned char ibuf[T12_IBUF];
};

/* ------------------------------------------------------------------ */
/* Yielding. The callback may not re-enter the module, so one set of
 * globals is enough. */

static STLSYieldProc cur_yield;
static void *cur_ctx;
static int cur_cancelled;

int
br_smol_yield(void)
{
	if (cur_cancelled) {
		return 1;
	}
	if (cur_yield != NULL && cur_yield(cur_ctx)) {
		cur_cancelled = 1;
	}
	return cur_cancelled;
}

int
smol_cancelled(void)
{
	return cur_cancelled;
}

void
smol_enter(STLSYieldProc yield, void *ctx)
{
	cur_yield = yield;
	cur_ctx = ctx;
	cur_cancelled = 0;
}

void
smol_leave(void)
{
	cur_yield = NULL;
	cur_cancelled = 0;
}

#define enter(t)  smol_enter((t)->yield, (t)->yield_ctx)
#define leave()   smol_leave()

/* ------------------------------------------------------------------ */

void
smol_wipe(void *p, size_t len)
{
	memset(p, 0, len);
	__asm__ __volatile__ ("" : : "r" (p) : "memory");
}

int
smol_ct_diff(const void *a, const void *b, size_t len)
{
	const unsigned char *x, *y;
	unsigned d;

	x = a;
	y = b;
	d = 0;
	while (len -- > 0) {
		d |= (unsigned)(*x ++ ^ *y ++);
	}
	return d != 0;
}

/* Host name to send as SNI, or NULL for address literals. */
static char *
copy_sni(const char *host)
{
	size_t len, u;
	int alpha;
	char *s;

	if (host == NULL) {
		return NULL;
	}
	len = strlen(host);
	if (len > 0 && host[len - 1] == '.') {
		len --;
	}
	if (len == 0 || len > 253) {
		return NULL;
	}
	alpha = 0;
	for (u = 0; u < len; u ++) {
		if (host[u] == ':' || host[u] == '[') {
			return NULL;
		}
		if ((host[u] < '0' || host[u] > '9') && host[u] != '.') {
			alpha = 1;
		}
	}
	if (!alpha) {
		return NULL;
	}
	s = malloc(len + 1);
	if (s != NULL) {
		memcpy(s, host, len);
		s[len] = 0;
	}
	return s;
}

/* ------------------------------------------------------------------ */
/* TLS 1.2: certificate engine that keeps the leaf and asks nothing */

#define T12_OF(c) \
	((struct smol_t12 *)(void *)((unsigned char *)(c) \
		- offsetof(struct smol_t12, xvt)))

static void
xc_start_chain(const br_x509_class **ctx, const char *server_name)
{
	struct smol_t12 *x;

	(void)server_name;
	x = T12_OF(ctx);
	x->cert_no = 0;
	x->cert_err = 0;
}

static void
xc_start_cert(const br_x509_class **ctx, uint32_t length)
{
	struct smol_t12 *x;

	x = T12_OF(ctx);
	if (x->cert_no ++ == 0) {
		x->leaf_len = 0;
		if (length > MAX_LEAF) {
			x->cert_err = STLS_ERR_TOOBIG;
			return;
		}
		x->leaf_max = (size_t)length;
		x->leaf = malloc(x->leaf_max + 1);
		if (x->leaf == NULL) {
			x->cert_err = STLS_ERR_NOMEM;
		}
	}
}

static void
xc_append(const br_x509_class **ctx, const unsigned char *buf, size_t len)
{
	struct smol_t12 *x;

	x = T12_OF(ctx);
	if (x->cert_no == 1 && x->leaf != NULL
		&& len <= x->leaf_max - x->leaf_len)
	{
		memcpy(x->leaf + x->leaf_len, buf, len);
		x->leaf_len += len;
	}
}

static void
xc_end_cert(const br_x509_class **ctx)
{
	struct smol_t12 *x;

	x = T12_OF(ctx);
	if (x->cert_no == 1 && x->leaf != NULL) {
		if (x->cert_err == 0) {
			x->cert_err = smol_leaf_parse(&x->owner->leaf,
				x->leaf, x->leaf_len);
		}
		free(x->leaf);
		x->leaf = NULL;
	}
}

static unsigned
xc_end_chain(const br_x509_class **ctx)
{
	struct smol_t12 *x;

	x = T12_OF(ctx);
	if (x->cert_no == 0) {
		x->cert_err = STLS_ERR_CERT;
	}
	/* BearSSL's 1.2 engine cannot check these signatures. */
	if (x->cert_err == 0 && (x->owner->leaf.type == LEAF_ED25519
		|| x->owner->leaf.type == LEAF_RSA_PSS))
	{
		x->cert_err = STLS_ERR_KEYTYPE;
	}
	return x->cert_err != 0 ? BR_ERR_X509_UNSUPPORTED : 0;
}

static const br_x509_pkey *
xc_get_pkey(const br_x509_class *const *ctx, unsigned *usages)
{
	if (usages != NULL) {
		*usages = BR_KEYTYPE_SIGN | BR_KEYTYPE_KEYX;
	}
	return &T12_OF(ctx)->owner->leaf.pkey;
}

static const br_x509_class leaf_class = {
	sizeof(const br_x509_class *),
	xc_start_chain,
	xc_start_cert,
	xc_append,
	xc_end_cert,
	xc_end_chain,
	xc_get_pkey
};

/* TLS 1.2: shows our identity. BearSSL calls these after the server's
 * certificate has been read. */

static void
cc_none(const br_ssl_client_certificate_class **ctx)
{
	(void)ctx;
}

static void
cc_none_len(const br_ssl_client_certificate_class **ctx, size_t len)
{
	(void)ctx;
	(void)len;
}

static void
cc_none_data(const br_ssl_client_certificate_class **ctx,
	const unsigned char *data, size_t len)
{
	(void)ctx;
	(void)data;
	(void)len;
}

static void
cc_choose(const br_ssl_client_certificate_class **ctx,
	const br_ssl_client_context *cc, uint32_t auth_types,
	br_ssl_client_certificate *choices)
{
	struct cc12 *c;
	int hash;

	(void)cc;
	c = (struct cc12 *)(void *)ctx;
	memset(choices, 0, sizeof *choices);
	c->owner->id_state = STLS_ID_WITHHELD;
	/* bits 8 up: hashes the server takes with ECDSA, SHA-1 is 2 */
	auth_types >>= 8;
	hash = (auth_types >> br_sha256_ID) & 1 ? br_sha256_ID
		: (auth_types >> br_sha384_ID) & 1 ? br_sha384_ID
		: (auth_types >> br_sha512_ID) & 1 ? br_sha512_ID : 0;
	if (hash == 0 || !smol_ident_ok(c->owner)) {
		return;
	}
	c->chain.data = c->owner->id->cert;
	c->chain.data_len = c->owner->id->cert_len;
	choices->auth_type = BR_AUTH_ECDSA;
	choices->hash_id = hash;
	choices->chain = &c->chain;
	choices->chain_len = 1;
	c->owner->id_state = STLS_ID_SHOWN;
}

static uint32_t
cc_do_keyx(const br_ssl_client_certificate_class **ctx,
	unsigned char *data, size_t *len)
{
	(void)ctx;
	(void)data;
	(void)len;
	return 0;               /* static ECDH is never chosen */
}

static size_t
cc_do_sign(const br_ssl_client_certificate_class **ctx,
	int hash_id, size_t hv_len, unsigned char *data, size_t len)
{
	struct cc12 *c;
	const br_hash_class *hc;
	unsigned char hv[64];

	c = (struct cc12 *)(void *)ctx;
	hc = br_multihash_getimpl(&c->owner->t12->cc.eng.mhash, hash_id);
	if (hc == NULL || hv_len > sizeof hv || len < SMOL_SIG_MAX) {
		return 0;
	}
	memcpy(hv, data, hv_len);
	return smol_ident_sign(c->owner->id->key, hc, hv, data);
}

static const br_ssl_client_certificate_class cc_class = {
	sizeof(struct cc12),
	cc_none,
	cc_none_len,
	cc_none_data,
	cc_none,
	cc_none,
	cc_choose,
	cc_do_keyx,
	cc_do_sign
};

static const uint16_t suites12[] = {
	BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
	BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
	BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
	BR_TLS_ECDHE_ECDSA_WITH_AES_256_GCM_SHA384,
	BR_TLS_ECDHE_RSA_WITH_AES_256_GCM_SHA384
};

static int
t12_start(SmolTLS *t, const unsigned char *seed, size_t seed_len)
{
	struct smol_t12 *x;
	br_ssl_engine_context *eng;

	x = malloc(sizeof *x);
	if (x == NULL) {
		return 0;
	}
	memset(x, 0, offsetof(struct smol_t12, obuf));
	t->t12 = x;
	x->owner = t;
	x->xvt = &leaf_class;
	br_ssl_client_zero(&x->cc);
	eng = &x->cc.eng;
	br_ssl_engine_set_versions(eng, BR_TLS12, BR_TLS12);
	br_ssl_engine_add_flags(eng, BR_OPT_NO_RENEGOTIATION);
	br_ssl_engine_set_suites(eng, suites12,
		sizeof suites12 / sizeof suites12[0]);
	br_ssl_engine_set_hash(eng, br_sha256_ID, &br_sha256_vtable);
	br_ssl_engine_set_hash(eng, br_sha384_ID, &br_sha384_vtable);
	br_ssl_engine_set_hash(eng, br_sha512_ID, &br_sha512_vtable);
	br_ssl_engine_set_prf_sha256(eng, br_tls12_sha256_prf);
	br_ssl_engine_set_prf_sha384(eng, br_tls12_sha384_prf);
	br_ssl_engine_set_ec(eng, SMOL_EC);
	br_ssl_engine_set_ecdsa(eng, br_ecdsa_i15_vrfy_asn1);
	br_ssl_engine_set_rsavrfy(eng, br_rsa_i15_pkcs1_vrfy);
	br_ssl_engine_set_gcm(eng,
		&br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);
	br_ssl_engine_set_aes_ctr(eng, &br_aes_big_ctr_vtable);
	br_ssl_engine_set_ghash(eng, smol_ghash);
	br_ssl_engine_set_chapol(eng,
		&br_sslrec_in_chapol_vtable, &br_sslrec_out_chapol_vtable);
	br_ssl_engine_set_chacha20(eng, smol_chacha20);
	br_ssl_engine_set_poly1305(eng, br_poly1305_ctmul32_run);
	br_ssl_engine_set_x509(eng, &x->xvt);
	br_ssl_engine_set_buffers_bidi(eng, x->ibuf, sizeof x->ibuf,
		x->obuf, sizeof x->obuf);
	/* Without an identity this answers with an empty list */
	x->auth.vtable = &cc_class;
	x->auth.owner = t;
	br_ssl_client_set_client_certificate(&x->cc, &x->auth.vtable);
	/* The small output buffer would make BearSSL ask the server for
	 * small records too. Our input buffer takes full ones. */
	eng->log_max_frag_len = 14;
	br_ssl_engine_inject_entropy(eng, seed, seed_len);
	if (!br_ssl_client_reset(&x->cc, t->sni, 0)) {
		t->state = STLS_ERROR;
		t->error = STLS_ERR_BEARSSL + br_ssl_engine_last_error(eng);
	}
	return 1;
}

/* Bring t->state in line with the BearSSL engine. */
static void
t12_update(SmolTLS *t)
{
	br_ssl_engine_context *eng;
	unsigned st;
	int err;

	if (t->state == STLS_ERROR) {
		return;
	}
	eng = &t->t12->cc.eng;
	if (smol_cancelled()) {
		t->state = STLS_ERROR;
		t->error = STLS_ERR_ABORTED;
		return;
	}
	st = br_ssl_engine_current_state(eng);
	err = br_ssl_engine_last_error(eng);
	if (err != 0) {
		t->state = STLS_ERROR;
		if (t->t12->cert_err != 0) {
			t->error = t->t12->cert_err;
		} else if (err == BR_ERR_BAD_SIGNATURE) {
			t->error = STLS_ERR_SIGNATURE;
		} else if (err == BR_ERR_BAD_FINISHED) {
			t->error = STLS_ERR_FINISHED;
		} else if (err == BR_ERR_BAD_MAC) {
			t->error = STLS_ERR_MAC;
		} else if (err >= BR_ERR_RECV_FATAL_ALERT
			&& err < BR_ERR_RECV_FATAL_ALERT + 256)
		{
			t->error = STLS_ERR_ALERT
				+ err - BR_ERR_RECV_FATAL_ALERT;
		} else {
			t->error = STLS_ERR_BEARSSL + err;
		}
	} else if (st == BR_SSL_CLOSED) {
		if (t->state == STLS_HANDSHAKE) {
			t->state = STLS_ERROR;
			t->error = STLS_ERR_EOF;
		} else {
			t->state = STLS_CLOSED;
		}
	} else if (eng->shutdown_recv && t->state == STLS_READY) {
		t->state = STLS_CLOSED;
	} else if (st & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) {
		t->state = STLS_READY;
	}
}

/* ------------------------------------------------------------------ */
/* Public interface; see smol_tls.h */

SmolTLS *
stls_new(const char *host, const unsigned char *seed, size_t seed_len,
	int flags, STLSYieldProc yield, void *yield_ctx)
{
	SmolTLS *t;
	int ok;

	t = malloc(sizeof *t);
	if (t == NULL) {
		return NULL;
	}
	memset(t, 0, sizeof *t);
	t->yield = yield;
	t->yield_ctx = yield_ctx;
	if (seed == NULL || seed_len < 32) {
		t->state = STLS_ERROR;
		t->error = STLS_ERR_SEED;
		return t;
	}
	t->sni = copy_sni(host);
	enter(t);
	if (flags & STLS_FLAG_TLS12) {
		ok = t12_start(t, seed, seed_len);
	} else {
		ok = t13_start(t, seed, seed_len);
	}
	leave();
	if (!ok) {
		stls_free(t);
		return NULL;
	}
	return t;
}

void
stls_free(SmolTLS *t)
{
	if (t == NULL) {
		return;
	}
	if (t->t13 != NULL) {
		t13_free(t);
	}
	if (t->t12 != NULL) {
		if (t->t12->leaf != NULL) {
			free(t->t12->leaf);
		}
		smol_wipe(t->t12, sizeof *t->t12);
		free(t->t12);
	}
	if (t->sni != NULL) {
		free(t->sni);
	}
	if (t->id != NULL) {
		smol_wipe(t->id, sizeof *t->id);
		free(t->id);
	}
	free(t);
}

int
stls_set_identity(SmolTLS *t, const unsigned char key[STLS_KEY_LEN],
	const unsigned char *cert, size_t cert_len,
	const unsigned char server_sha256[32])
{
	if (cert_len == 0 || cert_len > STLS_CERT_MAX) {
		return 0;
	}
	if (t->id == NULL) {
		t->id = malloc(sizeof *t->id);
		if (t->id == NULL) {
			return 0;
		}
	}
	memcpy(t->id->key, key, STLS_KEY_LEN);
	memcpy(t->id->server, server_sha256, 32);
	memcpy(t->id->cert, cert, cert_len);
	t->id->cert_len = cert_len;
	return 1;
}

int
smol_ident_ok(const SmolTLS *t)
{
	return t->id != NULL && t->leaf.type != 0
		&& memcmp(t->id->server, t->leaf.sha256, 32) == 0;
}

int
stls_identity_state(const SmolTLS *t)
{
	return t->id_state;
}

int
stls_state(const SmolTLS *t)
{
	return t->state;
}

int
stls_error(const SmolTLS *t)
{
	return t->error;
}

const char *
stls_error_text(const SmolTLS *t)
{
	static const char *const txt[] = {
		"no error",
		"connection closed early; the page may be incomplete",
		"cancelled",
		"not enough memory for a secure connection",
		"not enough randomness for a secure connection",
		"server hung up during the TLS handshake",
		"server broke the TLS protocol",
		"encrypted data was damaged or altered",
		"server certificate cannot be read",
		"server key type or size is not supported",
		"server could not prove it owns its certificate",
		"TLS handshake was altered on the way",
		"no TLS settings in common with the server",
		"server sent an invalid key exchange",
		"server sent too large a TLS message",
		"internal TLS error"
	};
	int e;

	e = t->error;
	if (e >= 0 && e < (int)(sizeof txt / sizeof txt[0])) {
		return txt[e];
	}
	if (e >= STLS_ERR_BEARSSL) {
		return "TLS 1.2 handshake or record error";
	}
	switch (e - STLS_ERR_ALERT) {
	case 40:
	case 71:
		return "server refused: no TLS settings in common";
	case 42: case 43: case 44: case 45: case 46: case 48:
		return "server refused our certificate";
	case 70:
		return "server refused this TLS version";
	case 80:
		return "server reported an internal TLS error";
	case 112:
		return "server does not know this host name";
	case 116:
		return "server requires a client certificate";
	}
	return "server ended the TLS connection with an error";
}

size_t
stls_feed(SmolTLS *t, const unsigned char *in, size_t len)
{
	size_t done;

	/* Nothing after the end matters: swallow it. */
	if (t->state != STLS_HANDSHAKE && t->state != STLS_READY) {
		return len;
	}
	enter(t);
	if (t->t13 != NULL) {
		done = t13_feed(t, in, len);
		if (t->state != STLS_HANDSHAKE && t->state != STLS_READY) {
			done = len;
		}
	} else {
		br_ssl_engine_context *eng;

		eng = &t->t12->cc.eng;
		done = 0;
		while (done < len && (t->state == STLS_HANDSHAKE
			|| t->state == STLS_READY))
		{
			unsigned char *b;
			size_t n;

			b = br_ssl_engine_recvrec_buf(eng, &n);
			if (b == NULL) {
				break;
			}
			if (n > len - done) {
				n = len - done;
			}
			memcpy(b, in + done, n);
			br_ssl_engine_recvrec_ack(eng, n);
			done += n;
			t12_update(t);
		}
	}
	leave();
	return done;
}

const unsigned char *
stls_pending(SmolTLS *t, size_t *len)
{
	const unsigned char *b;

	*len = 0;
	if (t->t13 != NULL) {
		return t13_pending(t, len);
	}
	if (t->t12 == NULL || t->error == STLS_ERR_ABORTED) {
		return NULL;
	}
	b = br_ssl_engine_sendrec_buf(&t->t12->cc.eng, len);
	if (b == NULL) {
		*len = 0;
	}
	return b;
}

void
stls_sent(SmolTLS *t, size_t len)
{
	size_t n;

	if (len == 0) {
		return;
	}
	enter(t);
	if (t->t13 != NULL) {
		t13_sent(t, len);
	} else if (stls_pending(t, &n) != NULL) {
		br_ssl_engine_sendrec_ack(&t->t12->cc.eng, len < n ? len : n);
		t12_update(t);
	}
	leave();
}

void
stls_eof(SmolTLS *t)
{
	if (t->t13 != NULL) {
		t13_eof(t);
	} else if (t->state == STLS_HANDSHAKE) {
		t->state = STLS_ERROR;
		t->error = STLS_ERR_EOF;
	} else if (t->state == STLS_READY) {
		t->state = STLS_ERROR;
		t->error = STLS_ERR_TRUNCATED;
	}
}

size_t
stls_write(SmolTLS *t, const void *data, size_t len)
{
	size_t n;

	if (t->state != STLS_READY || len == 0) {
		return 0;
	}
	enter(t);
	if (t->t13 != NULL) {
		n = t13_write(t, data, len);
	} else {
		br_ssl_engine_context *eng;
		unsigned char *b;

		eng = &t->t12->cc.eng;
		b = br_ssl_engine_sendapp_buf(eng, &n);
		if (b == NULL) {
			n = 0;
		} else {
			if (n > len) {
				n = len;
			}
			memcpy(b, data, n);
			br_ssl_engine_sendapp_ack(eng, n);
			br_ssl_engine_flush(eng, 0);
			t12_update(t);
		}
	}
	leave();
	return n;
}

size_t
stls_read(SmolTLS *t, void *buf, size_t max)
{
	br_ssl_engine_context *eng;
	unsigned char *b;
	size_t n;

	if (t->t13 != NULL) {
		return t13_read(t, buf, max);
	}
	if (t->t12 == NULL || max == 0 || (t->state == STLS_ERROR
		&& t->error != STLS_ERR_TRUNCATED))
	{
		return 0;
	}
	eng = &t->t12->cc.eng;
	b = br_ssl_engine_recvapp_buf(eng, &n);
	if (b == NULL) {
		return 0;
	}
	if (n > max) {
		n = max;
	}
	memcpy(buf, b, n);
	br_ssl_engine_recvapp_ack(eng, n);
	if (t->state != STLS_ERROR) {
		t12_update(t);
	}
	return n;
}

const unsigned char *
stls_cert_sha256(const SmolTLS *t)
{
	return t->leaf.sha256;
}

const char *
stls_version_text(const SmolTLS *t)
{
	return t->t12 != NULL ? "TLS 1.2" : "TLS 1.3";
}
