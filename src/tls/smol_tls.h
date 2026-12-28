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
