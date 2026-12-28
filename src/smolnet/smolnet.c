/*
 * smolnet.c - Gemini, Finger, Spartan and Nex for Geomys+
 * See smolnet.h. Pure C, tested on the host (tests/smolnet/core).
 */

#include <string.h>
#include <stdio.h>
#include "smolnet.h"

#define UC(c)  ((unsigned char)(c))

/* Scratch for URL work. Static: the Mac stack is small, and nothing
 * here calls out while using it. */
#define WORK_MAX  1400
static char s_work[WORK_MAX];

/* ---- Small helpers ---- */

static char
lower(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static short
is_alpha(char c)
{
	c = lower(c);
	return c >= 'a' && c <= 'z';
}

static short
is_digit(char c)
{
	return c >= '0' && c <= '9';
}

/* s (n bytes) equals the lower-case word w, ignoring case */
static short
same_word(const char *s, short n, const char *w)
{
	short i;

	for (i = 0; i < n; i++)
		if (w[i] == '\0' || lower(s[i]) != w[i])
			return 0;
	return w[n] == '\0';
}

static short
starts_word(const char *s, const char *w)
{
	while (*w)
		if (lower(*s++) != *w++)
			return 0;
	return 1;
}

static short
ends_word(const char *s, short n, const char *w)
{
	short wl = (short)strlen(w);

	return n >= wl && same_word(s + n - wl, wl, w);
}

static short
hexval(char c)
{
	if (is_digit(c))
		return c - '0';
	c = lower(c);
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	return -1;
}

/* The byte at s[*i], %-decoded; moves *i to its last input byte */
static char
decoded_byte(const char *s, short n, short *i)
{
	if (s[*i] == '%' && *i + 2 < n && hexval(s[*i + 1]) >= 0 &&
	    hexval(s[*i + 2]) >= 0) {
		*i += 2;
		return (char)(hexval(s[*i - 1]) * 16 + hexval(s[*i]));
	}
	return s[*i];
}

/* %-decode n bytes into dst as a C string. Control characters are
 * refused: a CR LF would let a link add lines to the request. */
static short
decode(char *dst, short size, const char *s, short n)
{
	short i, o = 0;

	for (i = 0; i < n; i++) {
		char c = decoded_byte(s, n, &i);

		if ((UC(c) < 0x20 && c != '\011') || UC(c) == 0x7F)
			return SMOL_E_BAD;
		if (o >= size - 1)
			return SMOL_E_LONG;
		dst[o++] = c;
	}
	dst[o] = '\0';
	return SMOL_OK;
}

static short
put_hex(char *dst, char c)
{
	static const char hex[] = "0123456789ABCDEF";

	dst[0] = '%';
	dst[1] = hex[UC(c) >> 4];
	dst[2] = hex[UC(c) & 15];
	return 3;
}

/* Characters a URL can't carry as they are */
static short
must_encode(char c)
{
	return UC(c) <= 0x20 || UC(c) >= 0x7F || c == '"' || c == '<' ||
	    c == '>' || c == '\\' || c == '^' || c == '`' || c == '{' ||
	    c == '|' || c == '}';
}

/* ---- Schemes ---- */

typedef struct {
	const char     *name;
	char            type;
	unsigned short  port;
} SchemeInfo;

static const SchemeInfo schemes[] = {
	{ "gopher",  '1',          70 },
	{ "gemini",  SMOL_GEMINI,  1965 },
	{ "finger",  SMOL_FINGER,  79 },
	{ "spartan", SMOL_SPARTAN, 300 },
	{ "nex",     SMOL_NEX,     1900 },
	{ "geomys",  SMOL_HOME,    0 },
	{ 0, 0, 0 }
};

static const SchemeInfo *
scheme_by_name(const char *s, short n)
{
	const SchemeInfo *si;

	for (si = schemes; si->name; si++)
		if (same_word(s, n, si->name))
			return si;
	return 0;
}

/* Every gopher item type maps to the gopher row */
static const SchemeInfo *
scheme_by_type(char type)
{
	const SchemeInfo *si;

	if (type == SMOL_SPARTAN_ASK)
		type = SMOL_SPARTAN;
	for (si = schemes; si->name; si++)
		if (si->type == type)
			return si;
	return &schemes[0];
}

const char *
smol_scheme(char type)
{
	return scheme_by_type(type)->name;
}

/* Length of a leading "scheme" before ':', or 0 */
static short
scheme_len(const char *s)
{
	short n;

	if (!is_alpha(s[0]))
		return 0;
	for (n = 1; is_alpha(s[n]) || is_digit(s[n]) || s[n] == '+' ||
	    s[n] == '-' || s[n] == '.'; n++)
		;
	return s[n] == ':' ? n : 0;
}

/* ---- Paths ---- */

/* RFC 3986 5.2.4, in place, on a path that starts with '/' */
static void
remove_dots(char *path)
{
	char *in = path, *out = path;

	while (*in) {
		/* in is at a '/': look at the segment after it */
		if (in[1] == '.' && (in[2] == '/' || in[2] == '\0')) {
			if (in[2] == '\0') {
				*out++ = '/';
				break;
			}
			in += 2;
		} else if (in[1] == '.' && in[2] == '.' &&
		    (in[3] == '/' || in[3] == '\0')) {
			while (out > path && *--out != '/')
				;
			if (in[3] == '\0') {
				*out++ = '/';
				break;
			}
			in += 3;
		} else {
			do
				*out++ = *in++;
			while (*in && *in != '/');
		}
	}
	*out = '\0';
}

/* Add s to a selector, encoding what a URL can't hold. 0 = full. */
static short
append_url(char *sel, short *o, const char *s, short n)
{
	for (; n > 0; n--, s++) {
		short enc = must_encode(*s);

		if (*o + (enc ? 3 : 1) > SMOL_SEL_MAX - 1)
			return 0;
		if (enc)
			*o += put_hex(sel + *o, *s);
		else
			sel[(*o)++] = *s;
	}
	return 1;
}

/*
 * Build a selector from dir + path + query (the query with its '?';
 * any of them may be empty). Removes dot segments from the path and
 * encodes what a URL can't hold.
 */
static short
make_selector(char *sel, const char *dir, short dir_len,
    const char *path, short path_len, const char *query, short query_len)
{
	short o = 0;

	if (dir_len + path_len + 2 > WORK_MAX)
		return SMOL_E_LONG;
	if (dir_len == 0 && (path_len == 0 || path[0] != '/'))
		s_work[o++] = '/';
	memcpy(s_work + o, dir, dir_len);
	o += dir_len;
	memcpy(s_work + o, path, path_len);
	o += path_len;
	s_work[o] = '\0';
	remove_dots(s_work);

	o = 0;
	if (!append_url(sel, &o, s_work, (short)strlen(s_work)) ||
	    !append_url(sel, &o, query, query_len))
		return SMOL_E_LONG;
	sel[o] = '\0';
	return SMOL_OK;
}

/* Bytes before the '?' */
static short
path_length(const char *s, short n)
{
	short i;

	for (i = 0; i < n && s[i] != '?'; i++)
		;
	return i;
}

static short
cut_fragment(const char *s, short n)
{
	short i;

	for (i = 0; i < n && s[i] != '#'; i++)
		;
	return i;
}

/* ---- Parsing ---- */

/* Copy a host, lower case. strict refuses what no host name has. */
static short
copy_host(char *dst, const char *s, short n, short strict)
{
	short i;

	if (strict && n > 1 && s[n - 1] == '.')
		n--;
	if (n <= 0)
		return SMOL_E_BAD;
	if (n >= SMOL_HOST_MAX)
		return SMOL_E_LONG;
	for (i = 0; i < n; i++) {
		char c = strict ? lower(s[i]) : s[i];

		if (strict && !is_alpha(c) && !is_digit(c) && c != '.' &&
		    c != '-')
			return SMOL_E_BAD;
		dst[i] = c;
	}
	dst[n] = '\0';
	return SMOL_OK;
}

/* "host[:port]" in n bytes; u->port keeps its value without a port */
static short
parse_hostport(const char *s, short n, SmolURL *u, short strict)
{
	short i, h;
	long port = 0;

	for (h = 0; h < n && s[h] != ':'; h++)
		;
	i = copy_host(u->host, s, h, strict);
	if (i != SMOL_OK)
		return i;
	if (h + 1 >= n)
		return SMOL_OK;
	for (i = h + 1; i < n && is_digit(s[i]) && port < 100000L; i++)
		port = port * 10 + (s[i] - '0');
	if (port >= 1 && port <= 65535L && (i == n || !strict))
		u->port = (unsigned short)port;
	else if (strict)
		return SMOL_E_BAD;
	/* gopher: keep the default port, as Geomys always has */
	return SMOL_OK;
}

static short
finger_must_encode(char c)
{
	return must_encode(c) || c == '%' || c == '#';
}

static short
parse_finger(const char *s, short n, SmolURL *u)
{
	short auth, at, i, r, enc;

	n = cut_fragment(s, n);
	at = -1;
	for (auth = 0; auth < n && s[auth] != '/'; auth++)
		if (s[auth] == '@')
			at = auth;
	r = parse_hostport(s + at + 1, auth - at - 1, u, 1);
	if (r != SMOL_OK)
		return r;
	if (auth + 1 < n)
		r = decode(u->selector, SMOL_SEL_MAX, s + auth + 1,
		    n - auth - 1);
	else if (at > 0)
		r = decode(u->selector, SMOL_SEL_MAX, s, at);
	if (r != SMOL_OK)
		return r;
	/* It has to fit when written back as a URL */
	enc = 0;
	for (i = 0; u->selector[i]; i++)
		enc += finger_must_encode(u->selector[i]) ? 3 : 1;
	return enc >= SMOL_SEL_MAX ? SMOL_E_LONG : SMOL_OK;
}

/* host[:port][/type[selector]] */
static short
parse_gopher(const char *s, short n, SmolURL *u, short is_link)
{
	short h, r;

	for (h = 0; h < n && s[h] != '/'; h++)
		;
	if (h == n)             /* just a host: blanks mean nothing */
		while (h > 0 && UC(s[h - 1]) <= 0x20)
			n = --h;
	r = parse_hostport(s, h, u, 0);
	if (r != SMOL_OK)
		return r;
	if (h + 1 >= n)
		return SMOL_OK;
	if (UC(s[h + 1]) > 0x20)
		u->type = s[h + 1];
	s += h + 2;
	n -= h + 2;
	if (is_link)
		return decode(u->selector, SMOL_SEL_MAX, s, n);
	/* Typed or stored: taken literally, cut if too long (upstream) */
	if (n > SMOL_SEL_MAX - 1)
		n = SMOL_SEL_MAX - 1;
	memcpy(u->selector, s, n);
	u->selector[n] = '\0';
	return SMOL_OK;
}

/* Everything after "scheme://" */
static short
parse_rest(const SchemeInfo *si, const char *s, short n, SmolURL *u,
    short is_link)
{
	short h, p, r;

	memset(u, 0, sizeof(*u));
	u->type = si->type;
	u->port = si->port;

	if (si->type == '1')
		return parse_gopher(s, n, u, is_link);
	if (si->type == SMOL_FINGER)
		return parse_finger(s, n, u);

	n = cut_fragment(s, n);
	for (h = 0; h < n && s[h] != '/' && s[h] != '?'; h++)
		;
	r = parse_hostport(s, h, u, 1);
	if (r != SMOL_OK)
		return r;
	if (si->type == SMOL_HOME)      /* there is one page, no path */
		return strcmp(u->host, "home") == 0 ? SMOL_OK : SMOL_E_BAD;
	s += h;
	n -= h;
	p = path_length(s, n);
	return make_selector(u->selector, "", 0, s, p, s + p, n - p);
}

/* Trim blanks at both ends. Returns the length, or -1 if absurd. */
static short
trim(const char **s)
{
	size_t n;

	while (**s && UC(**s) <= 0x20)
		(*s)++;
	n = strlen(*s);
	while (n > 0 && UC((*s)[n - 1]) <= 0x20)
		n--;
	return n > SMOL_LINE_MAX ? -1 : (short)n;
}

void
smol_trim(char *s)
{
	const char *p = s;
	short n = trim(&p);

	if (n < 0)
		return;         /* smol_parse will refuse it */
	memmove(s, p, n);
	s[n] = '\0';
}

short
smol_parse(const char *uri, SmolURL *out)
{
	const SchemeInfo *si;
	short n, full, sl, i;

	n = trim(&uri);
	if (n < 0 || strlen(uri) > SMOL_LINE_MAX)
		return SMOL_E_LONG;
	if (n == 0)
		return SMOL_E_BAD;
	full = (short)strlen(uri);

	sl = scheme_len(uri);
	if (sl > 0 && uri[sl + 1] == '/' && uri[sl + 2] == '/') {
		si = scheme_by_name(uri, sl);
		if (!si)
			return SMOL_E_SCHEME;
		if (si->type == '1')
			n = full;
		return parse_rest(si, uri + sl + 3, n - sl - 3, out, 0);
	}
	/* "mailto:x@y", but not "host:70" */
	if (sl > 0 && sl + 1 < n && !is_digit(uri[sl + 1]))
		return SMOL_E_SCHEME;

	for (i = 0; i < n && uri[i] != '/'; i++)
		if (uri[i] == '@')
			return parse_rest(scheme_by_type(SMOL_FINGER),
			    uri, n, out, 0);
	return parse_rest(&schemes[0], uri, full, out, 0);
}

short
smol_resolve(const SmolURL *base, const char *ref, SmolURL *out)
{
	static char base_sel[SMOL_SEL_MAX];
	const SchemeInfo *si;
	short n, sl, p, bp, dir;

	n = trim(&ref);
	if (n < 0)
		return SMOL_E_LONG;

	sl = scheme_len(ref);
	if (sl > 0) {
		si = scheme_by_name(ref, sl);
		if (!si)
			return SMOL_E_SCHEME;
		if (sl + 3 >= n || ref[sl + 1] != '/' || ref[sl + 2] != '/')
			return SMOL_E_BAD;
		return parse_rest(si, ref + sl + 3, n - sl - 3, out, 1);
	}

	si = scheme_by_type(base->type);
	if (n >= 2 && ref[0] == '/' && ref[1] == '/')
		return parse_rest(si, ref + 2, n - 2, out, 1);

	/* Same host. out may be base. */
	strcpy(base_sel, base->selector);
	if (out != base)
		*out = *base;
	out->type = si->type;
	n = cut_fragment(ref, n);
	p = path_length(ref, n);
	bp = path_length(base_sel, (short)strlen(base_sel));

	if (n == 0)
		return SMOL_OK;                 /* this page */
	if (p == 0)                             /* "?query" */
		return make_selector(out->selector, "", 0, base_sel, bp,
		    ref, n);
	if (ref[0] == '/')
		return make_selector(out->selector, "", 0, ref, p,
		    ref + p, n - p);
	for (dir = bp; dir > 0 && base_sel[dir - 1] != '/'; dir--)
		;
	return make_selector(out->selector, base_sel, dir, ref, p,
	    ref + p, n - p);
}

/* ---- Building ---- */

void
smol_build_uri(char *uri, short uri_size, const char *host,
    unsigned short port, char type, const char *selector)
{
	const SchemeInfo *si = scheme_by_type(type);
	char ps[8];
	short n;

	ps[0] = '\0';
	if (port != si->port)
		snprintf(ps, sizeof(ps), ":%u", (unsigned int)port);

	if (si->type == '1') {
		if (ps[0] || selector[0] || type != '1')
			snprintf(uri, uri_size, "gopher://%s%s/%c%s",
			    host, ps, type, selector);
		else
			snprintf(uri, uri_size, "gopher://%s", host);
		return;
	}
	snprintf(uri, uri_size, "%s://%s%s%s", si->name, host, ps,
	    si->type == SMOL_FINGER ? (selector[0] ? "/" : "") : selector);
	if (si->type != SMOL_FINGER)
		return;
	for (n = (short)strlen(uri); *selector && n < uri_size - 4;
	    selector++) {
		if (finger_must_encode(*selector))
			n += put_hex(uri + n, *selector);
		else
			uri[n++] = *selector;
	}
	uri[n] = '\0';
}

short
smol_set_query(char *selector, short size, const char *text, short len)
{
	short o, i, start;

	o = start = path_length(selector, (short)strlen(selector));
	if (text) {
		if (o >= size - 1)
			return 0;
		selector[o++] = '?';
		for (i = 0; i < len; i++) {
			char c = text[i];

			if (o > size - 4) {
				selector[start] = '\0';
				return 0;
			}
			if (is_alpha(c) || is_digit(c) || c == '-' ||
			    c == '.' || c == '_' || c == '~')
				selector[o++] = c;
			else
				o += put_hex(selector + o, c);
		}
	}
	selector[o] = '\0';
	return 1;
}

void
smol_file_name(const char *selector, char *name, short size)
{
	short n = path_length(selector, (short)strlen(selector)), i, o = 0;

	for (i = n; i > 0 && selector[i - 1] != '/'; i--)
		;
	for (; i < n && o < size - 1; i++) {
		char c = decoded_byte(selector, n, &i);

		if (UC(c) >= 0x20 && c != '/')
			name[o++] = c;
	}
	name[o] = '\0';
}

short
smol_request(char *buf, short size, const SmolURL *u)
{
	short n, p, i, data;
	short sl = (short)strlen(u->selector);

	if (size < SMOL_REQ_MAX)
		return 0;
	switch (u->type) {
	case SMOL_GEMINI:
		smol_build_uri(buf, size - 2, u->host, u->port, u->type,
		    u->selector);
		n = (short)strlen(buf);
		break;
	case SMOL_FINGER:
		memcpy(buf, u->selector, sl);
		n = sl;
		break;
	case SMOL_NEX:
		memcpy(buf, u->selector, sl);
		buf[sl] = '\012';
		return sl + 1;
	case SMOL_SPARTAN:
	case SMOL_SPARTAN_ASK:
		/* The query, decoded, is the data block */
		p = path_length(u->selector, sl);
		for (data = 0, i = p + 1; i < sl; i++, data++)
			(void)decoded_byte(u->selector, sl, &i);
		n = (short)snprintf(buf, size, "%s %.*s %d\015\012",
		    u->host, (int)p, u->selector, (int)data);
		for (i = p + 1; i < sl; i++)
			buf[n++] = decoded_byte(u->selector, sl, &i);
		return n;
	default:
		return 0;
	}
	buf[n++] = '\015';
	buf[n++] = '\012';
	return n;
}

/* ---- Reply header ---- */

void
smol_line_init(SmolLine *l)
{
	l->len = 0;
	l->done = 0;
	l->line[0] = '\0';
}

short
smol_line_feed(SmolLine *l, const char *p, short n, short *used)
{
	short i;

	*used = 0;
	if (l->done)
		return 1;
	for (i = 0; i < n; i++) {
		if (p[i] == '\012') {
			if (l->len > 0 && l->line[l->len - 1] == '\015')
				l->len--;
			l->line[l->len] = '\0';
			l->done = 1;
			*used = i + 1;
			return 1;
		}
		if (l->len >= SMOL_LINE_MAX - 1) {
			*used = i;
			return -1;
		}
		l->line[l->len++] = p[i];
	}
	*used = n;
	return 0;
}

short
smol_header(char type, char *line, char **meta)
{
	short status, digits = (type == SMOL_GEMINI) ? 2 : 1;
	char *p;

	if (!is_digit(line[0]))
		return -1;
	status = line[0] - '0';
	if (digits == 2) {
		if (!is_digit(line[1]))
			return -1;
		status = status * 10 + (line[1] - '0');
	}
	p = line + digits;
	if (*p != ' ' && *p != '\011' && *p != '\0')
		return -1;
	while (*p == ' ' || *p == '\011')
		p++;
	*meta = p;
	if (status < (digits == 2 ? 10 : 2) ||
	    status >= (digits == 2 ? 70 : 6))
		return -1;
	/* It gets shown or parsed further: no stray control characters */
	for (; *p; p++)
		if (UC(*p) < 0x20 || UC(*p) == 0x7F)
			*p = ' ';
	return status;
}

short
smol_mime_kind(const char *m)
{
	short n;

	while (*m == ' ')
		m++;
	for (n = 0; m[n] && m[n] != ';' && m[n] != ' '; n++)
		;
	if (n == 0 || same_word(m, n, "text/gemini"))
		return SMOL_BODY_GEMTEXT;
	if (starts_word(m, "image/"))
		return SMOL_BODY_IMAGE;
	if (same_word(m, n, "text/html") ||
	    same_word(m, n, "application/xhtml+xml"))
		return SMOL_BODY_HTML;
	if (starts_word(m, "text/") ||
	    same_word(m, n, "application/json") ||
	    same_word(m, n, "application/xml") ||
	    ends_word(m, n, "+xml") || ends_word(m, n, "+json"))
		return SMOL_BODY_TEXT;
	return SMOL_BODY_BINARY;
}

short
smol_nex_kind(const char *path)
{
	static const char *const image[] = {
		".gif", ".png", ".jpg", ".jpeg", ".webp", ".bmp", ".tiff", 0
	};
	static const char *const binary[] = {
		".zip", ".gz", ".tgz", ".tar", ".bz2", ".xz", ".7z", ".sit",
		".hqx", ".cpt", ".sea", ".bin", ".dsk", ".img", ".iso",
		".exe", ".jar", ".pdf", ".epub", ".mp3", ".ogg", ".opus",
		".wav", ".aiff", ".mid", ".mod", ".mp4", ".mov", ".avi", 0
	};
	short n, i;

	n = path_length(path, (short)strlen(path));
	if (n == 0 || path[n - 1] == '/')
		return SMOL_BODY_LISTING;
	for (i = 0; image[i]; i++)
		if (ends_word(path, n, image[i]))
			return SMOL_BODY_IMAGE;
	for (i = 0; binary[i]; i++)
		if (ends_word(path, n, binary[i]))
			return SMOL_BODY_BINARY;
	return SMOL_BODY_TEXT;
}

const char *
smol_status_title(char type, short status)
{
	if (type != SMOL_GEMINI)
		return status == 4 ? "The server didn't accept the request" :
		    "The server had a problem";
	switch (status) {
	case 41: return "The server is busy right now";
	case 42: return "The page's program failed";
	case 43: return "The server couldn't fetch this page";
	case 44: return "Too many requests: please wait a little";
	case 51: return "Page not found";
	case 52: return "This page is gone";
	case 53: return "This server doesn't have that site";
	case 59: return "The server didn't understand the request";
	default: break;
	}
	if (status >= 60)
		return "This page needs a client certificate";
	return status >= 50 ? "This page can't be shown" :
	    "The server had a problem";
}

/* ---- Page parser ---- */

#define ST_START  0   /* collecting enough of a line to know its kind */
#define ST_TEXT   1
#define ST_LINK   2   /* buffering a "=>" line */
#define ST_ASK    3   /* the same for spartan "=:" */
#define ST_SKIP   4

void
smol_doc_init(SmolDoc *d, short kind, const SmolURL *base, short width,
    const unsigned char *cw, SmolEmitProc emit, void *ctx)
{
	memset(d, 0, sizeof(*d));
	d->emit = emit;
	d->ctx = ctx;
	d->base = base;
	d->kind = kind;
	d->first = 1;
	if (cw)
		memcpy(d->cw, cw, sizeof(d->cw));
	else
		memset(d->cw, 1, sizeof(d->cw));
	/* Never narrower than a dozen characters */
	d->width = width < 12 * d->cw['n'] ? 12 * d->cw['n'] : width;
}

/* Width of a byte: UTF-8 characters count once, as an 'n' */
static short
byte_width(const SmolDoc *d, char c)
{
	short w;

	if (UC(c) >= 0x80 && UC(c) < 0xC0)
		return 0;
	w = d->cw[UC(c) < 0x80 ? UC(c) : 'n'];
	if (d->style >= SMOL_STYLE_H1 && d->style <= SMOL_STYLE_H3)
		w += d->bold;
	return w;
}

/* Bytes in the character that c starts; 1 for a stray byte */
static short
char_len(char c)
{
	if (UC(c) < 0xC0)
		return 1;
	return UC(c) < 0xE0 ? 2 : UC(c) < 0xF0 ? 3 : 4;
}

/* Hand over the first len bytes of the row */
static void
emit_row(SmolDoc *d, short len)
{
	const SmolURL *url = 0;

	while (len > 0 && d->out[len - 1] == ' ')
		len--;
	if (d->link_due) {
		d->link_due = 0;
		url = &d->link_url;
	}
	d->emit(d->ctx, d->style, url, d->out, len);
}

/* Start the row after a wrap: its indent, then what follows out[from] */
static void
next_row(SmolDoc *d, short from)
{
	short i, tail = d->out_len - from;

	memmove(d->out + d->ind_len, d->out + from, tail);
	memcpy(d->out, d->indent, d->ind_len);
	d->out_len = d->ind_len + tail;
	d->out_w = 0;
	for (i = 0; i < d->out_len; i++)
		d->out_w += byte_width(d, d->out[i]);
	d->brk = 0;
	d->contin = 1;
}

static void
put_char(SmolDoc *d, char c)
{
	short w, need;

	/* ANSI escapes: ESC [ ... letter */
	if (d->esc) {
		if (d->esc == 1)
			d->esc = (c == '[') ? 2 : 0;
		else if (UC(c) >= 0x40 && UC(c) < 0x80)
			d->esc = 0;
		return;
	}
	if (c == '\033') {
		d->esc = 1;
		return;
	}
	if (c == '\011') {
		if (d->nowrap) {
			do
				put_char(d, ' ');
			while (d->col & 7);
			return;
		}
		c = ' ';
	}
	if (UC(c) < 0x20 || UC(c) == 0x7F)
		return;
	if (d->skip_sp && c == ' ')
		return;
	d->skip_sp = 0;
	if (UC(c) < 0x80 || UC(c) >= 0xC0)
		d->col++;

	w = byte_width(d, c);
	need = char_len(c);
	while (d->out_len + need > SMOL_ROW_MAX ||
	    (!d->nowrap && d->out_w + w > d->width)) {
		short brk = d->out_len;

		if (d->contin && d->out_len <= d->ind_len)
			break;          /* can't get emptier than this */
		if (!d->nowrap && c != ' ' && d->brk > d->ind_len)
			brk = d->brk;
		emit_row(d, brk);
		next_row(d, brk);
		if (!d->nowrap && c == ' ') {
			d->skip_sp = 1;
			return;
		}
	}
	d->out[d->out_len++] = c;
	d->out_w += w;
	if (c == ' ')
		d->brk = d->out_len;
}

static void
put_str(SmolDoc *d, const char *s, short n)
{
	while (n-- > 0)
		put_char(d, *s++);
}

static void
begin_row(SmolDoc *d)
{
	d->style = SMOL_STYLE_PLAIN;
	d->out_len = 0;
	d->out_w = 0;
	d->brk = 0;
	d->ind_len = 0;
	d->col = 0;
	d->esc = 0;
	d->contin = 0;
	d->skip_sp = 0;
	d->nowrap = 0;
	d->link_due = 0;
}

/* Start the row with pfx; rows it wraps to start with indent */
static void
set_prefix(SmolDoc *d, const char *pfx, const char *indent)
{
	put_str(d, pfx, (short)strlen(pfx));
	d->brk = 0;     /* don't leave the prefix alone on a row */
	d->ind_len = (short)strlen(indent);
	memcpy(d->indent, indent, d->ind_len);
	d->skip_sp = 1;
}

/* d->buf holds everything after "=>" or "=:" */
static void
do_link(SmolDoc *d, short ask)
{
	char *p = d->buf, *url, *label;
	short r, n;

	d->buf[d->buf_len] = '\0';
	while (*p == ' ' || *p == '\011')
		p++;
	url = p;
	while (*p && *p != ' ' && *p != '\011')
		p++;
	if (*p)
		*p++ = '\0';
	while (*p == ' ' || *p == '\011')
		p++;
	label = *p ? p : url;
	if (*url == '\0')
		return;

	r = smol_resolve(d->base, url, &d->link_url);
	if (r == SMOL_E_SCHEME) {
		n = (short)strlen(url);
		d->link_url = *d->base;
		d->link_url.port = 23;
		if (starts_word(url, "telnet://") &&
		    parse_hostport(url + 9, (short)strcspn(url + 9, "/"),
		    &d->link_url, 1) == SMOL_OK) {
			d->link_url.type = '8';
			d->link_url.selector[0] = '\0';
			r = SMOL_OK;
		} else if (n + 5 <= SMOL_SEL_MAX) {
			/* Web, mail and so on: Geomys's "URL:" item */
			d->link_url.type = 'h';
			d->link_url.port = d->base->port;
			memcpy(d->link_url.selector, "URL:", 4);
			memcpy(d->link_url.selector + 4, url, n + 1);
			r = SMOL_OK;
		} else
			r = SMOL_E_LONG;
	} else if (r == SMOL_OK && ask && d->link_url.type == SMOL_SPARTAN)
		d->link_url.type = SMOL_SPARTAN_ASK;

	begin_row(d);
	if (r == SMOL_OK)
		d->link_due = 1;
	/* One space at a time: Geomys reads two as "details follow" */
	for (; *label; label++) {
		put_char(d, *label);
		if (*label == ' ' || *label == '\011')
			d->skip_sp = 1;
	}
	d->skip_sp = 0;
	if (r == SMOL_E_LONG)
		put_str(d, " (address too long)", 19);
	else if (r != SMOL_OK)
		put_str(d, " (link not understood)", 22);
	if (d->link_due || d->out_len > d->ind_len)
		emit_row(d, d->out_len);
}

/* Enough of the line is known (or it ended): what is it? */
static void
begin_line(SmolDoc *d)
{
	const char *p = d->pfx;
	short n = d->pfx_len, h = 0;
	short gem = (d->kind == SMOL_BODY_GEMTEXT);

	begin_row(d);
	d->state = ST_TEXT;

	if (gem && n >= 3 && memcmp(p, "```", 3) == 0) {
		d->pre = !d->pre;
		d->state = ST_SKIP;
		return;
	}
	if (!d->pre && n >= 2 && p[0] == '=' && (p[1] == '>' ||
	    (p[1] == ':' && d->base->type == SMOL_SPARTAN))) {
		d->state = p[1] == '>' ? ST_LINK : ST_ASK;
		d->buf_len = 0;
		if (n > 2)
			d->buf[d->buf_len++] = p[2];
		return;
	}
	if (d->pre || !gem) {
		d->nowrap = 1;
		d->style = SMOL_STYLE_PRE;
	} else if (n >= 1 && p[0] == '#') {
		while (h < n && p[h] == '#')
			h++;
		d->style = (char)(SMOL_STYLE_H1 + h - 1);
		d->skip_sp = 1;
	} else if (n >= 2 && p[0] == '*' && p[1] == ' ') {
		h = 2;
#if defined(GEOMYS_UTF8) || !defined(__m68k__)
		set_prefix(d, "\342\200\242 ", "  ");   /* bullet */
#else
		set_prefix(d, "* ", "  ");
#endif
	} else if (n >= 1 && p[0] == '>') {
		h = 1;
		d->style = SMOL_STYLE_QUOTE;
		set_prefix(d, "> ", "> ");
	}
	put_str(d, p + h, n - h);
}

static void
end_line(SmolDoc *d)
{
	if (d->state == ST_START)
		begin_line(d);
	if (d->state == ST_LINK || d->state == ST_ASK)
		do_link(d, d->state == ST_ASK);
	else if (d->state == ST_TEXT &&
	    !(d->contin && d->out_len <= d->ind_len))
		emit_row(d, d->out_len);
	/* (else: it ended exactly at a wrap, nothing is left) */
	d->state = ST_START;
	d->pfx_len = 0;
}

void
smol_doc_feed(SmolDoc *d, const char *p, long n)
{
	while (n-- > 0) {
		char c = *p++;

		if (c == '\012') {
			d->first = 0;
			end_line(d);
			continue;
		}
		if (c == '\015')
			continue;
		switch (d->state) {
		case ST_START:
			d->pfx[d->pfx_len++] = c;
			if (d->pfx_len < 3)
				break;
			if (d->first) {
				d->first = 0;
				if (memcmp(d->pfx, "\357\273\277", 3) == 0) {
					d->pfx_len = 0;     /* BOM */
					break;
				}
			}
			begin_line(d);
			break;
		case ST_TEXT:
			put_char(d, c);
			break;
		case ST_LINK:
		case ST_ASK:
			if (d->buf_len < SMOL_LINE_MAX - 1)
				d->buf[d->buf_len++] = c;
			break;
		}
	}
}

void
smol_doc_finish(SmolDoc *d)
{
	if (d->state != ST_START || d->pfx_len > 0)
		end_line(d);
}
