/*
 * smol_tls_errors.h - values returned by stls_error()
 *
 * STLS_ERR_TRUNCATED is the one a caller will want to test for: the
 * peer closed TCP after the handshake without a close_notify. All data
 * already returned by stls_read is authentic, but the end is unproven.
 */
#ifndef SMOL_TLS_ERRORS_H
#define SMOL_TLS_ERRORS_H

#define STLS_ERR_NONE         0
#define STLS_ERR_TRUNCATED    1   /* TCP closed without close_notify */
#define STLS_ERR_ABORTED      2   /* yield callback asked to stop */
#define STLS_ERR_NOMEM        3
#define STLS_ERR_SEED         4   /* fewer than 32 bytes of seed */
#define STLS_ERR_EOF          5   /* TCP closed during the handshake */
#define STLS_ERR_PROTOCOL     6   /* malformed or unexpected message */
#define STLS_ERR_MAC          7   /* record failed authentication */
#define STLS_ERR_CERT         8   /* certificate cannot be parsed */
#define STLS_ERR_KEYTYPE      9   /* key type or size not supported */
#define STLS_ERR_SIGNATURE   10   /* peer does not hold the cert's key */
#define STLS_ERR_FINISHED    11   /* handshake transcript mismatch */
#define STLS_ERR_PARAMS      12   /* no common version/cipher/group */
#define STLS_ERR_KEYSHARE    13   /* invalid key-exchange value */
#define STLS_ERR_TOOBIG      14   /* message larger than we accept */
#define STLS_ERR_INTERNAL    15
#define STLS_ERR_ALERT      256   /* + TLS alert number sent by peer */
#define STLS_ERR_BEARSSL   1024   /* + BearSSL error (TLS 1.2 only) */

#endif
