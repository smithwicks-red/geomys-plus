/*
 * tofu.c - trust on first use for Gemini certificates. See tofu.h.
 */

#include <string.h>
#include "tofu.h"

#define TOFU_MAGIC  0x47544632UL        /* 'GTF2' */

static unsigned short
entry_check(const TofuEntry *e)
{
	unsigned short a = 1, b = 0;
	short i;

	for (i = 0; i < (short)sizeof(e->host); i++)
		b = (unsigned short)(b + (a = (unsigned short)(a +
		    (unsigned char)e->host[i])));
	for (i = 0; i < TOFU_FP_LEN; i++)
		b = (unsigned short)(b + (a = (unsigned short)(a +
		    e->fp[i])));
	b = (unsigned short)(b + (a = (unsigned short)(a + e->port)));
	b = (unsigned short)(b + (a = (unsigned short)(a +
	    (e->used & 0xFFFF))));
	b = (unsigned short)(b + (unsigned short)(a + (e->used >> 16)));
	return b;
}

short
tofu_table_fix(TofuTable *t, long len)
{
	long head = (long)(sizeof(TofuTable) - sizeof(t->e));
	short ok = 1, i, n = 0, kept = 0;

	if (len < head)
		ok = 0;
	else {
		n = (short)((len - head) / (long)sizeof(TofuEntry));
		if (n > TOFU_MAX)
			n = TOFU_MAX;
		if (t->magic != TOFU_MAGIC || t->count != n ||
		    t->entry_size != sizeof(TofuEntry) ||
		    len != head + n * (long)sizeof(TofuEntry))
			ok = 0;
	}
	for (i = 0; i < n; i++) {
		TofuEntry *e = &t->e[i];

		if (e->host[0] == '\0' || e->host[sizeof(e->host) - 1] ||
		    e->check != entry_check(e)) {
			ok = 0;
			continue;
		}
		if (kept != i)
			t->e[kept] = *e;
		kept++;
	}
	t->magic = TOFU_MAGIC;
	t->entry_size = sizeof(TofuEntry);
	t->count = (unsigned short)kept;
	return ok;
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
	e->check = entry_check(e);
}

#ifndef SMOL_HOST_TEST

#include <Memory.h>
#include <OSUtils.h>
#include <Multiverse.h>
#include "preffile.h"

#define KNOWN_HOSTS  ((ConstStr255Param)"\pGeomys+ Known Hosts")
#define BAD_HOSTS    ((ConstStr255Param)"\pGeomys+ Known Hosts (bad)")
#define ONE_DAY      86400UL

/* What we think of the file, for as long as Geomys+ runs */
static Boolean g_doubt;         /* damaged or unreadable: ask */
static Boolean g_hands_off;     /* and never write over it */

/* Certificates that could not be saved. Remembered until we quit, so a
 * change is still noticed and an accepted one isn't asked about again */
#define SESSION_MAX  8
static TofuEntry g_session[SESSION_MAX];
static short g_session_next;

static TofuEntry *
session_find(const char *host, unsigned short port)
{
	short i;

	for (i = 0; i < SESSION_MAX; i++)
		if (g_session[i].port == port && g_session[i].host[0] &&
		    strcmp(g_session[i].host, host) == 0)
			return &g_session[i];
	return 0L;
}

static void
session_add(const char *host, unsigned short port, const unsigned char *fp)
{
	TofuEntry *s = session_find(host, port);

	if (!s) {
		s = &g_session[g_session_next];
		g_session_next = (g_session_next + 1) % SESSION_MAX;
	}
	memset(s, 0, sizeof(*s));
	strncpy(s->host, host, sizeof(s->host) - 1);
	s->port = port;
	memcpy(s->fp, fp, TOFU_FP_LEN);
}

static TofuTable *
load_table(void)
{
	TofuTable *t = (TofuTable *)NewPtr(sizeof(TofuTable));
	long len = sizeof(TofuTable);
	OSErr err;

	if (!t)
		return 0L;
	err = preffile_read(KNOWN_HOSTS, t, &len);
	if (err == fnfErr) {
		(void)tofu_table_fix(t, 0);     /* first launch: empty */
		return t;
	}
	if (err != noErr) {
		g_doubt = g_hands_off = true;
		(void)tofu_table_fix(t, 0);
		return t;
	}
	if (!tofu_table_fix(t, len)) {
		g_doubt = true;
		if (preffile_set_aside(KNOWN_HOSTS, BAD_HOSTS) != noErr)
			g_hands_off = true;
		else if (preffile_write(KNOWN_HOSTS, t,
		    tofu_table_size(t)) != noErr) {
			/* Without a file the next launch would trust
			 * everyone: put the damaged one back */
			(void)preffile_set_aside(BAD_HOSTS, KNOWN_HOSTS);
			g_hands_off = true;
		}
	}
	return t;
}

static OSErr
save_table(const TofuTable *t)
{
	if (g_hands_off)
		return wrPermErr;
	return preffile_write(KNOWN_HOSTS, t, tofu_table_size(t));
}

short
tofu_check(const char *host, unsigned short port, const unsigned char *fp)
{
	TofuEntry *s = session_find(host, port);
	TofuTable *t;
	unsigned long now;
	short r, i;

	if (s)
		return memcmp(s->fp, fp, TOFU_FP_LEN) == 0 ? TOFU_SAME :
		    TOFU_CHANGED;
	t = load_table();
	if (!t)
		return TOFU_NOMEM;
	GetDateTime(&now);
	r = tofu_table_check(t, host, port, fp, &i);
	if (r == TOFU_NEW && g_doubt)
		r = TOFU_UNSURE;
	else if (r == TOFU_NEW) {
		tofu_table_put(t, host, port, fp, now);
		if (save_table(t) != noErr) {
			session_add(host, port, fp);
			r = TOFU_UNSAVED;
		}
	} else if (r == TOFU_SAME && now - t->e[i].used > ONE_DAY) {
		/* Note the visit, but don't write a file per page */
		tofu_table_put(t, host, port, fp, now);
		(void)save_table(t);
	}
	DisposePtr((Ptr)t);
	return r;
}

short
tofu_known(const char *host, unsigned short port,
    unsigned char fp[TOFU_FP_LEN])
{
	static const unsigned char none[TOFU_FP_LEN];
	const TofuEntry *e = session_find(host, port);
	TofuTable *t = 0L;
	short i;

	if (!e) {
		t = load_table();
		if (!t)
			return 0;
		(void)tofu_table_check(t, host, port, none, &i);
		if (i >= 0)
			e = &t->e[i];
	}
	if (e)
		memcpy(fp, e->fp, TOFU_FP_LEN);
	i = (e != 0L);
	if (t)
		DisposePtr((Ptr)t);
	return i;
}

short
tofu_trust(const char *host, unsigned short port, const unsigned char *fp)
{
	TofuTable *t = load_table();
	TofuEntry *s;
	unsigned long now;
	OSErr err = memFullErr;

	GetDateTime(&now);
	if (t) {
		tofu_table_put(t, host, port, fp, now);
		err = save_table(t);
		DisposePtr((Ptr)t);
	}
	s = session_find(host, port);
	if (err == noErr) {
		if (s)
			s->host[0] = '\0';      /* the file knows better */
		return TOFU_SAME;
	}
	session_add(host, port, fp);
	return TOFU_UNSAVED;
}

#endif /* SMOL_HOST_TEST */
