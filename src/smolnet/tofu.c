/*
 * tofu.c - trust on first use for Gemini certificates. See tofu.h.
 */

#include <string.h>
#include "tofu.h"

#define TOFU_MAGIC  0x47544631UL        /* 'GTF1' */

void
tofu_table_fix(TofuTable *t, long len)
{
	long head = (long)(sizeof(TofuTable) - sizeof(t->e));
	short i;

	if (len < head || t->magic != TOFU_MAGIC ||
	    t->entry_size != sizeof(TofuEntry) || t->count > TOFU_MAX)
		t->count = 0;
	t->magic = TOFU_MAGIC;
	t->entry_size = sizeof(TofuEntry);
	if (t->count > (len - head) / (long)sizeof(TofuEntry))
		t->count = (unsigned short)(len > head ?
		    (len - head) / (long)sizeof(TofuEntry) : 0);
	for (i = 0; i < (short)t->count; i++)
		t->e[i].host[sizeof(t->e[i].host) - 1] = '\0';
}

short
tofu_table_check(const TofuTable *t, const char *host,
    unsigned short port, const unsigned char *fp, short *index)
{
	short i;

	*index = -1;
	for (i = 0; i < (short)t->count; i++) {
		if (t->e[i].port != port || strcmp(t->e[i].host, host) != 0)
			continue;
		*index = i;
		return memcmp(t->e[i].fp, fp, TOFU_FP_LEN) == 0 ?
		    TOFU_SAME : TOFU_CHANGED;
	}
	return TOFU_NEW;
}

void
tofu_table_put(TofuTable *t, const char *host, unsigned short port,
    const unsigned char *fp, unsigned long now)
{
	TofuEntry *e;
	short i, slot;

	if (tofu_table_check(t, host, port, fp, &slot) == TOFU_NEW) {
		if (t->count < TOFU_MAX)
			slot = (short)t->count++;
		else {
			slot = 0;
			for (i = 1; i < TOFU_MAX; i++)
				if (t->e[i].used < t->e[slot].used)
					slot = i;
		}
	}
	e = &t->e[slot];
	memset(e, 0, sizeof(*e));
	strncpy(e->host, host, sizeof(e->host) - 1);
	e->port = port;
	memcpy(e->fp, fp, TOFU_FP_LEN);
	e->used = now;
}

#ifndef SMOL_HOST_TEST

#include <Memory.h>
#include <OSUtils.h>
#include <Multiverse.h>
#include "preffile.h"

#define KNOWN_HOSTS  ((ConstStr255Param)"\pGeomys+ Known Hosts")
#define ONE_DAY      86400UL

static TofuTable *
load_table(void)
{
	TofuTable *t = (TofuTable *)NewPtr(sizeof(TofuTable));

	if (t)
		tofu_table_fix(t, preffile_read(KNOWN_HOSTS, t,
		    sizeof(TofuTable)));
	return t;
}

short
tofu_check(const char *host, unsigned short port, const unsigned char *fp)
{
	TofuTable *t = load_table();
	unsigned long now;
	short r, i;

	if (!t)
		return TOFU_NOMEM;
	GetDateTime(&now);
	r = tofu_table_check(t, host, port, fp, &i);
	if (r == TOFU_NEW) {
		tofu_table_put(t, host, port, fp, now);
		if (preffile_write(KNOWN_HOSTS, t, tofu_table_size(t)) !=
		    noErr)
			r = TOFU_UNSAVED;
	} else if (r == TOFU_SAME && now - t->e[i].used > ONE_DAY) {
		/* Note the visit, but don't write a file per page */
		t->e[i].used = now;
		(void)preffile_write(KNOWN_HOSTS, t, tofu_table_size(t));
	}
	DisposePtr((Ptr)t);
	return r;
}

short
tofu_trust(const char *host, unsigned short port, const unsigned char *fp)
{
	TofuTable *t = load_table();
	unsigned long now;
	OSErr err;

	if (!t)
		return TOFU_UNSAVED;
	GetDateTime(&now);
	tofu_table_put(t, host, port, fp, now);
	err = preffile_write(KNOWN_HOSTS, t, tofu_table_size(t));
	DisposePtr((Ptr)t);
	return err == noErr ? TOFU_SAME : TOFU_UNSAVED;
}

#endif /* SMOL_HOST_TEST */
