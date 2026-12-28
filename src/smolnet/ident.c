/*
 * ident.c - identities (client certificates) for Gemini. See ident.h.
 *
 * The keys are in the file as they are: a classic Mac has no keychain we
 * could count on, and everyone at this Mac can read its Preferences.
 */

#include <string.h>
#include "ident.h"

#define IDENT_MAGIC  0x47494431UL       /* 'GID1' */

static unsigned long
table_check(const IdentTable *t)
{
	const unsigned char *p = (const unsigned char *)&t->next_id;
	const unsigned char *end = (const unsigned char *)(t + 1);
	unsigned long a = 1, b = 0;

	while (p < end)
		b += (a += *p++);
	return b ^ (a << 16);
}

void
ident_table_init(IdentTable *t)
{
	memset(t, 0, sizeof(*t));
	t->magic = IDENT_MAGIC;
	t->next_id = 1;
}

void
ident_table_seal(IdentTable *t)
{
	t->check = table_check(t) & 0xFFFFFFFFUL;
}

short
ident_table_ok(const IdentTable *t, long len)
{
	short i;

	if (len != (long)sizeof(*t) || t->magic != IDENT_MAGIC ||
	    t->check != (table_check(t) & 0xFFFFFFFFUL) ||
	    t->count > IDENT_MAX || t->sites > IDENT_SITES)
		return 0;
	for (i = 0; i < (short)t->count; i++)
		if (t->e[i].cert_len == 0 ||
		    t->e[i].cert_len > STLS_CERT_MAX ||
		    t->e[i].name[IDENT_NAME_LEN - 1])
			return 0;
	for (i = 0; i < (short)t->sites; i++)
		if (t->s[i].host[sizeof(t->s[i].host) - 1] ||
		    t->s[i].path[IDENT_PATH_LEN - 1] ||
		    t->s[i].path[0] != '/' ||
		    !ident_table_get(t, t->s[i].id))
			return 0;
	return 1;
}

/*
 * Does the path hide a dot or a slash behind %2E or %2F? A server might
 * decode "/~gus/%2e%2e/~eve/" and end up in another folder.
 */
static short
devious(const char *s)
{
	for (; *s && *s != '?'; s++)
		if (s[0] == '%' && s[1] == '2' && s[2] &&
		    strchr("eEfF", s[2]))
			return 1;
	return 0;
}

/* Is selector (path and maybe ?query) at or below path? */
static short
below(const char *path, const char *selector)
{
	size_t n = strlen(path);

	if (n > 1 && devious(selector))
		return 0;
	if (strncmp(selector, path, n) == 0)
		return 1;
	/* "/app" is the front door of "/app/" */
	return n > 1 && strncmp(selector, path, n - 1) == 0 &&
	    (selector[n - 1] == '\0' || selector[n - 1] == '?');
}

short
ident_table_find(const IdentTable *t, const char *host,
    unsigned short port, const char *selector)
{
	size_t best_len = 0;
	short i, best = -1;

	if (!selector[0])
		selector = "/";
	for (i = 0; i < (short)t->sites; i++) {
		const IdentSite *s = &t->s[i];

		if (s->port == port && strcmp(s->host, host) == 0 &&
		    strlen(s->path) > best_len && below(s->path, selector)) {
			best = i;
			best_len = strlen(s->path);
		}
	}
	return best;
}

const Ident *
ident_table_get(const IdentTable *t, unsigned long id)
{
	short i;

	for (i = 0; i < (short)t->count; i++)
		if (t->e[i].id == id)
			return &t->e[i];
	return 0;
}

short
ident_table_add(IdentTable *t, const Ident *e, unsigned long *id)
{
	Ident *n;

	if (t->count >= IDENT_MAX)
		return IDENT_FULL;
	n = &t->e[t->count++];
	*n = *e;
	*id = n->id = t->next_id++;
	return IDENT_OK;
}

void
ident_table_unbind(IdentTable *t, short site)
{
	if (site < 0 || site >= (short)t->sites)
		return;
	t->sites--;
	memmove(&t->s[site], &t->s[site + 1],
	    (t->sites - site) * sizeof(IdentSite));
	memset(&t->s[t->sites], 0, sizeof(IdentSite));
}

short
ident_table_bind(IdentTable *t, unsigned long id, const char *host,
    unsigned short port, const char *path, const unsigned char *server)
{
	IdentSite *s;
	size_t n = strlen(path);
	short i, gone = 0;

	if (!ident_table_get(t, id))
		return IDENT_NONE;
	if (n == 0 || n >= IDENT_PATH_LEN || path[0] != '/' ||
	    path[n - 1] != '/' || strlen(host) >= sizeof(s->host))
		return IDENT_FULL;
#define SAME(i)  (t->s[i].port == port && !strcmp(t->s[i].host, host) && \
	    !strncmp(t->s[i].path, path, n))
	for (i = 0; i < (short)t->sites; i++)
		if (SAME(i))
			gone++;
	if (t->sites - gone >= IDENT_SITES)
		return IDENT_FULL;
	for (i = (short)t->sites - 1; i >= 0; i--)
		if (SAME(i))
			ident_table_unbind(t, i);
#undef SAME
	s = &t->s[t->sites++];
	memset(s, 0, sizeof(*s));
	s->id = id;
	s->port = port;
	strcpy(s->host, host);
	strcpy(s->path, path);
	memcpy(s->server, server, sizeof(s->server));
	return IDENT_OK;
}

short
ident_table_trust(IdentTable *t, const char *host, unsigned short port,
    const unsigned char *server)
{
	short i, n = 0;

	for (i = 0; i < (short)t->sites; i++) {
		IdentSite *s = &t->s[i];

		if (s->port != port || strcmp(s->host, host) != 0 ||
		    memcmp(s->server, server, sizeof(s->server)) == 0)
			continue;
		memcpy(s->server, server, sizeof(s->server));
		n++;
	}
	return n;
}

void
ident_table_delete(IdentTable *t, unsigned long id)
{
	short i;

	for (i = (short)t->sites - 1; i >= 0; i--)
		if (t->s[i].id == id)
			ident_table_unbind(t, i);
	for (i = 0; i < (short)t->count; i++) {
		if (t->e[i].id != id)
			continue;
		t->count--;
		memmove(&t->e[i], &t->e[i + 1],
		    (t->count - i) * sizeof(Ident));
		memset(&t->e[t->count], 0, sizeof(Ident));
		return;
	}
}

void
ident_scope(const char *selector, char *path, short size)
{
	const char *q = strchr(selector, '?');
	short len = (short)(q ? q - selector : (long)strlen(selector));
	short n = 0, i;

	if (len > 2 && selector[0] == '/' && selector[1] == '~') {
		for (n = 2; n < len && selector[n] != '/'; n++)
			;
	} else
		for (i = 0; i < len; i++)
			if (selector[i] == '/')
				n = i;
	/* n: length without the closing slash */
	if (n == 0 || selector[0] != '/' || n > size - 2 ||
	    devious(selector)) {
		strcpy(path, "/");
		return;
	}
	memcpy(path, selector, n);
	path[n] = '/';
	path[n + 1] = '\0';
}

#ifndef SMOL_HOST_TEST

#include <Memory.h>
#include <Multiverse.h>
#include "preffile.h"

#define IDENT_FILE  ((ConstStr255Param)"\pGeomys+ Identities")

static short g_none = -1;       /* 1: there are none, don't look */

void
ident_dispose(IdentTable *t)
{
	if (!t)
		return;
	memset(t, 0, sizeof(*t));
	/* the compiler must not think nobody looks */
	__asm__ volatile("" : : "r" (t) : "memory");
	DisposePtr((Ptr)t);
}

IdentTable *
ident_load(short *why)
{
	IdentTable *t = (IdentTable *)NewPtr(sizeof(IdentTable));
	long len = sizeof(IdentTable);
	OSErr err;

	if (!t) {
		*why = IDENT_NOMEM;
		return 0L;
	}
	*why = IDENT_OK;
	err = preffile_read(IDENT_FILE, t, &len);
	if (err == fnfErr)
		ident_table_init(t);
	else if (err != noErr || !ident_table_ok(t, len)) {
		*why = IDENT_DAMAGED;
		ident_dispose(t);
		return 0L;
	}
	g_none = t->sites == 0;
	return t;
}

short
ident_save(IdentTable *t)
{
	g_none = -1;
	ident_table_seal(t);
	return preffile_write(IDENT_FILE, t, sizeof(*t)) == noErr ?
	    IDENT_OK : IDENT_UNSAVED;
}

short
ident_lookup(const char *host, unsigned short port, const char *selector,
    Ident *e, unsigned char server[32])
{
	IdentTable *t;
	const Ident *found;
	short why, i;

	if (g_none == 1)
		return IDENT_NONE;
	t = ident_load(&why);
	if (!t)
		return why;
	i = ident_table_find(t, host, port, selector);
	found = i < 0 ? 0L : ident_table_get(t, t->s[i].id);
	if (found) {
		*e = *found;
		memcpy(server, t->s[i].server, 32);
	}
	ident_dispose(t);
	return found ? IDENT_OK : IDENT_NONE;
}

void
ident_trust(const char *host, unsigned short port,
    const unsigned char *server)
{
	IdentTable *t;
	short why;

	if (g_none == 1)
		return;
	t = ident_load(&why);
	if (t && ident_table_trust(t, host, port, server) > 0)
		(void)ident_save(t);    /* else we ask again next time */
	ident_dispose(t);
}

#endif /* SMOL_HOST_TEST */
