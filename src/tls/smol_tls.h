/*
 * smol_tls.h - transport-agnostic TLS client for Geomys+ (Gemini)
 *
 * No Toolbox or MacTCP calls in here: the caller moves bytes. TLS 1.3
 * first, TLS 1.2 as a fallback on a new connection. Plain C, any
 * endianness, no unaligned access (68000).
 */
#ifndef SMOL_TLS_H
#define SMOL_TLS_H

#include <stddef.h>

typedef struct SmolTLS SmolTLS;

/* stls_state() */
#define STLS_HANDSHAKE   0
#define STLS_READY       1   /* app data may flow */
#define STLS_CLOSED      2   /* clean close_notify; stls_read may still drain */
#define STLS_ERROR       3   /* see stls_error() */
#define STLS_RETRY_TLS12 4   /* reconnect and pass STLS_FLAG_TLS12 */

#define STLS_FLAG_TLS12  1

/* Called often during long public-key operations (aim: at least every
 * 50 ms of G3-emulated 68k time) so the UI can animate. Must not call
 * back into this module. Return nonzero to abort (state -> ERROR). */
typedef int (*STLSYieldProc)(void *ctx);

/* seed: at least 32 bytes of caller-gathered entropy. NULL on no memory. */
SmolTLS *stls_new(const char *host, const unsigned char *seed,
    size_t seed_len, int flags, STLSYieldProc yield, void *yield_ctx);
void stls_free(SmolTLS *t);

/* ---- Identities (client certificates) ---- */

#define STLS_KEY_LEN    32      /* P-256 private key */
#define STLS_CERT_MAX   640     /* certificate we make, DER */
#define STLS_NAME_MAX   96      /* bytes of UTF-8 */

/* Makes a key and a self-signed certificate that says only the name.
 * seed as for stls_new. Returns 0 or STLS_ERR_*. */
int stls_make_identity(const char *name, const unsigned char *seed,
    size_t seed_len, STLSYieldProc yield, void *yield_ctx,
    unsigned char key[STLS_KEY_LEN], unsigned char cert[STLS_CERT_MAX],
    size_t *cert_len);

/* Right after stls_new: the identity to show if the server asks for one
 * and its own certificate has this SHA-256. Any other server is told we
 * have none, so an impostor doesn't learn who is calling. All is copied.
 * Returns 0 on no memory. */
int stls_set_identity(SmolTLS *t, const unsigned char key[STLS_KEY_LEN],
    const unsigned char *cert, size_t cert_len,
    const unsigned char server_sha256[32]);

/* After READY: what became of it */
#define STLS_ID_NOT_ASKED  0
#define STLS_ID_WITHHELD   1    /* asked, but we showed none */
#define STLS_ID_SHOWN      2
int stls_identity_state(const SmolTLS *t);

int  stls_state(const SmolTLS *t);
int  stls_error(const SmolTLS *t);            /* 0 = none */
const char *stls_error_text(const SmolTLS *t);

/* Network side. feed returns bytes consumed (may be < len; call
 * again). pending returns a pointer to ciphertext to send. */
size_t stls_feed(SmolTLS *t, const unsigned char *in, size_t len);
const unsigned char *stls_pending(SmolTLS *t, size_t *len);
void   stls_sent(SmolTLS *t, size_t len);
/* TCP peer closed. Tells apart a clean end from truncation. */
void   stls_eof(SmolTLS *t);

/* App side. Return bytes moved, 0 = nothing now. */
size_t stls_write(SmolTLS *t, const void *data, size_t len);
size_t stls_read(SmolTLS *t, void *buf, size_t max);

/* After READY: SHA-256 of the leaf certificate DER, for trust on first
 * use. The module proves the peer holds the key for this certificate
 * but does NOT check chains, names or dates. */
const unsigned char *stls_cert_sha256(const SmolTLS *t);
const char *stls_version_text(const SmolTLS *t);   /* "TLS 1.3" */

/* Runs known-answer tests; 0 = all passed, else a failing test number. */
int stls_selftest(void);

#endif
