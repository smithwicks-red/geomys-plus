/*
 * ident.h - identities (client certificates) for Gemini
 *
 * An identity is a key and a certificate with a name in it. A capsule
 * knows a returning visitor by it, without passwords. One is only ever
 * shown where the user said so: a host and port, and a path with all
 * below it. Any other address is told that there is none. So is a server
 * whose certificate isn't the one it had when the user chose.
 */
#ifndef IDENT_H
#define IDENT_H

#include "../tls/smol_tls.h"

#define IDENT_MAX       16
#define IDENT_SITES     48
#define IDENT_NAME_LEN  32
#define IDENT_PATH_LEN  128

typedef struct {
	unsigned long   id;             /* never 0, never used again */
	unsigned short  cert_len;
	unsigned short  spare;
	char            name[IDENT_NAME_LEN];           /* Mac Roman */
	unsigned char   key[STLS_KEY_LEN];
	unsigned char   cert[STLS_CERT_MAX];
} Ident;

typedef struct {
	unsigned long   id;
	unsigned short  port;
	unsigned short  spare;
	char            host[64];
	char            path[IDENT_PATH_LEN];   /* starts and ends with '/' */
	unsigned char   server[32];     /* SHA-256 of its certificate */
} IdentSite;

typedef struct {
	unsigned long   magic;
	unsigned long   check;          /* sum of all after this */
	unsigned long   next_id;
	unsigned short  count;
	unsigned short  sites;
	Ident           e[IDENT_MAX];
	IdentSite       s[IDENT_SITES];
} IdentTable;

/* Results. Anything but IDENT_OK changed nothing. */
#define IDENT_OK        0
#define IDENT_NONE      1       /* no such identity or site */
#define IDENT_FULL      2
#define IDENT_NOMEM     3
#define IDENT_DAMAGED   4       /* the file can't be used; it is left alone */
#define IDENT_UNSAVED   5       /* the disk said no */

/* Pure part. */
void  ident_table_init(IdentTable *t);
void  ident_table_seal(IdentTable *t);
short ident_table_ok(const IdentTable *t, long len);
/* Index into s[] of the closest match, or -1 */
short ident_table_find(const IdentTable *t, const char *host,
    unsigned short port, const char *selector);
const Ident *ident_table_get(const IdentTable *t, unsigned long id);
/* cert_len and the rest of *e filled in, id not. Sets *id. */
short ident_table_add(IdentTable *t, const Ident *e, unsigned long *id);
/* Replaces what was set for that path and everything below it */
short ident_table_bind(IdentTable *t, unsigned long id, const char *host,
    unsigned short port, const char *path, const unsigned char *server);
/* The user trusts a server's new certificate. Returns how many changed. */
short ident_table_trust(IdentTable *t, const char *host,
    unsigned short port, const unsigned char *server);
void  ident_table_unbind(IdentTable *t, short site);
void  ident_table_delete(IdentTable *t, unsigned long id);
/* The part of the capsule a page belongs to: "/~gus/" on a shared host,
 * otherwise the page's folder. "/" if that is the whole capsule. */
void  ident_scope(const char *selector, char *path, short size);

#ifndef SMOL_HOST_TEST
/* Mac part: "Geomys+ Identities" in the Preferences folder. */

/* The identity to show at an address, copied to *e, and the certificate
 * of the server it is meant for. Wipe *e after use.
 * IDENT_NONE costs no disk access as long as there are no identities. */
short ident_lookup(const char *host, unsigned short port,
    const char *selector, Ident *e, unsigned char server[32]);
/* As ident_table_trust, and saves */
void ident_trust(const char *host, unsigned short port,
    const unsigned char *server);
/* The whole table, for dialogs: NewPtr'd, or NULL and *why. */
IdentTable *ident_load(short *why);
short ident_save(IdentTable *t);
void  ident_dispose(IdentTable *t);     /* wipes it */
#endif

#endif
