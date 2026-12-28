/*
 * tofu.h - trust on first use for Gemini certificates
 *
 * The first certificate a server shows is remembered (SHA-256, by host
 * and port). A different one later is reported, so the user can decide
 * before anything is sent.
 */
#ifndef TOFU_H
#define TOFU_H

#define TOFU_MAX      200     /* the least recently used goes first */
#define TOFU_FP_LEN   32

#define TOFU_SAME     0       /* known, or accepted this session */
#define TOFU_NEW      1       /* now remembered */
#define TOFU_CHANGED  2
#define TOFU_UNSAVED  3       /* new, but the file could not be written */
#define TOFU_NOMEM    4       /* could not check */
#define TOFU_UNSURE   5       /* not found, but the list is damaged or
                               * can't be read: ask before trusting */

typedef struct {
	char            host[64];
	unsigned short  port;
	unsigned short  check;          /* sum of the rest */
	unsigned char   fp[TOFU_FP_LEN];
	unsigned long   used;           /* seconds, for eviction */
} TofuEntry;

typedef struct {
	unsigned long   magic;
	unsigned short  count;
	unsigned short  entry_size;
	TofuEntry       e[TOFU_MAX];
} TofuTable;

/* Pure part. fix makes any file contents (len bytes) usable: intact
 * entries stay. Returns 1 if all was well, 0 if something was damaged. */
short tofu_table_fix(TofuTable *t, long len);
short tofu_table_check(const TofuTable *t, const char *host,
    unsigned short port, const unsigned char *fp, short *index);
void tofu_table_put(TofuTable *t, const char *host, unsigned short port,
    const unsigned char *fp, unsigned long now);
#define tofu_table_size(t) \
    ((long)(sizeof(TofuTable) - sizeof((t)->e)) + \
    (long)(t)->count * (long)sizeof(TofuEntry))

#ifndef SMOL_HOST_TEST
/* Mac part: "Geomys+ Known Hosts" in the Preferences folder. A damaged
 * file is renamed "Geomys+ Known Hosts (bad)" and what is intact goes in
 * a new one; a file that can't be read is left alone. Either way hosts
 * that aren't found are TOFU_UNSURE until Geomys+ quits. */
short tofu_check(const char *host, unsigned short port,
    const unsigned char *fp);
/* The certificate we remember for a server. 0 = none. */
short tofu_known(const char *host, unsigned short port,
    unsigned char fp[TOFU_FP_LEN]);
/* The user accepted a certificate. Returns TOFU_SAME, or
 * TOFU_UNSAVED if it will be asked again next time. */
short tofu_trust(const char *host, unsigned short port,
    const unsigned char *fp);
#endif

#endif
