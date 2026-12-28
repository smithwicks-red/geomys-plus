/* Host tests for src/smolnet/smolnet.c. Every parser is fed whole, byte
 * by byte and in odd chunks. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../src/smolnet/smolnet.h"

static int fails, checks;

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; \
	printf("FAIL %s:%d: ", __FILE__, __LINE__); \
	printf(__VA_ARGS__); printf("\n"); } } while (0)

static void
eq(const char *got, const char *want, const char *what)
{
	CHECK(strcmp(got, want) == 0, "%s: got [%s], want [%s]", what, got,
	    want);
}

static const char *
uri_of(const SmolURL *u)
{
	static char b[400];

	smol_build_uri(b, sizeof(b), u->host, u->port, u->type, u->selector);
	return b;
}

/* in -> canonical, and canonical -> itself */
static void
parse(const char *in, const char *want)
{
	SmolURL u, v;
	char once[400];
	short r = smol_parse(in, &u);

	CHECK(r == SMOL_OK, "parse %s: %d", in, r);
	if (r != SMOL_OK)
		return;
	strcpy(once, uri_of(&u));
	eq(once, want, in);
	CHECK(smol_parse(once, &v) == SMOL_OK, "reparse %s", once);
	CHECK(u.type == v.type && u.port == v.port &&
	    !strcmp(u.host, v.host) && !strcmp(u.selector, v.selector),
	    "round trip %s", in);
}

static void
parse_err(const char *in, short want)
{
	SmolURL u;
	short r = smol_parse(in, &u);

	CHECK(r == want, "parse_err [%.40s]: %d, want %d", in, r, want);
}

static void
test_parse(void)
{
	SmolURL u;
	char b[2000];

	parse("gemini://Example.COM", "gemini://example.com/");
	parse("GEMINI://example.com:1965/", "gemini://example.com/");
	parse("gemini://example.com:1966/a/../b/./c?q=1&x#frag",
	    "gemini://example.com:1966/b/c?q=1&x");
	parse("gemini://example.com?hi there", "gemini://example.com/?hi%20there");
	parse("gemini://example.com/caf\303\251", "gemini://example.com/caf%C3%A9");
	parse("gemini://example.com/a%2Fb%20c", "gemini://example.com/a%2Fb%20c");
	parse("gemini://example.com./", "gemini://example.com/");
	parse("spartan://mozz.us/echo", "spartan://mozz.us/echo");
	parse("spartan://mozz.us:3300", "spartan://mozz.us:3300/");
	parse("geomys://home", "geomys://home");
	parse("Geomys://home/x?y", "geomys://home");
	CHECK(smol_parse("geomys://elsewhere/", &u) != SMOL_OK, "one page");
	parse("nex://nightfall.city/", "nex://nightfall.city/");
	parse("nex://nightfall.city:65535/x", "nex://nightfall.city:65535/x");
	parse("finger://sdf.org", "finger://sdf.org");
	parse("finger://sdf.org/bob", "finger://sdf.org/bob");
	parse("finger://bob@sdf.org", "finger://sdf.org/bob");
	parse("finger://bob@sdf.org:7979", "finger://sdf.org:7979/bob");
	parse("bob@sdf.org", "finger://sdf.org/bob");
	parse("@sdf.org", "finger://sdf.org");
	parse("bob@inner@sdf.org", "finger://sdf.org/bob@inner");
	parse("finger://sdf.org/%2FW%20bob", "finger://sdf.org//W%20bob");
	parse("finger://sdf.org/100%25", "finger://sdf.org/100%25");
	parse("gopher://sdf.org", "gopher://sdf.org");
	parse("sdf.org", "gopher://sdf.org");
	parse("  sdf.org \r\n", "gopher://sdf.org");
	parse("sdf.org:70", "gopher://sdf.org");
	parse("sdf.org:7070/0/a b", "gopher://sdf.org:7070/0/a b");
	parse("gopher://sdf.org/7/s\tquery", "gopher://sdf.org/7/s\tquery");
	parse("gopher://sdf.org/0/50%25", "gopher://sdf.org/0/50%25");
	parse("gopher://sdf.org:99999/1", "gopher://sdf.org");
	parse("gopher://h/0/a@b", "gopher://h/0/a@b");
	parse("h/0/a@b", "gopher://h/0/a@b");

	/* blanks in a gopher selector are part of it */
	parse("gopher://h/1/dir ", "gopher://h/1/dir ");
	parse("h/1/dir \t", "gopher://h/1/dir \t");
	parse("gemini://h/dir ", "gemini://h/dir");
	parse("bob@h ", "finger://h/bob");
	{
		char t[40];

		strcpy(t, " \r gopher://h/1/dir \n");
		smol_trim(t);
		eq(t, "gopher://h/1/dir", "trim");
		strcpy(t, "   ");
		smol_trim(t);
		eq(t, "", "trim blanks");
	}

	/* a private code can't come in through a gopher URL */
	smol_parse("gopher://h/\021x", &u);
	CHECK(u.type == '1', "code smuggled: %d", u.type);

	parse_err("", SMOL_E_BAD);
	parse_err("   ", SMOL_E_BAD);
	parse_err("https://example.com/", SMOL_E_SCHEME);
	parse_err("mailto:bob@example.com", SMOL_E_SCHEME);
	parse_err("gemini://", SMOL_E_BAD);
	parse_err("gemini:///x", SMOL_E_BAD);
	parse_err("gemini://a b/", SMOL_E_BAD);
	parse_err("gemini://user@host/", SMOL_E_BAD);
	parse_err("gemini://[::1]/", SMOL_E_BAD);
	parse_err("gemini://h:0/", SMOL_E_BAD);
	parse_err("gemini://h:65536/", SMOL_E_BAD);
	parse_err("gemini://h:12x/", SMOL_E_BAD);
	parse_err("finger://h/a%0d%0ab", SMOL_E_BAD);
	parse_err("a%0Ab@h", SMOL_E_BAD);
	parse_err("@", SMOL_E_BAD);

	memset(b, 'a', sizeof(b));
	memcpy(b, "gemini://h/", 11);
	b[11 + 254] = 0;
	CHECK(smol_parse(b, &u) != SMOL_OK || strlen(u.selector) == 255,
	    "long selector");
	b[11 + 254] = 'a'; b[11 + 255] = 0;
	parse_err(b, SMOL_E_LONG);
	b[11 + 255] = 'a'; b[1999] = 0;
	parse_err(b, SMOL_E_LONG);
	memcpy(b, "gemini://aaaa", 13); b[100] = 0;
	parse_err(b, SMOL_E_LONG);
	memset(b, ' ', 200); memcpy(b, "finger://h/", 11);
	b[11 + 150] = 'x'; b[11 + 151] = 0;
	parse_err(b, SMOL_E_LONG);
}

static void
res(const char *base, const char *ref, const char *want)
{
	SmolURL b, u;
	short r;

	CHECK(smol_parse(base, &b) == SMOL_OK, "base %s", base);
	r = smol_resolve(&b, ref, &u);
	CHECK(r == SMOL_OK, "resolve %s: %d", ref, r);
	if (r == SMOL_OK)
		eq(uri_of(&u), want, ref);
	r = smol_resolve(&b, ref, &b);          /* out == base */
	if (r == SMOL_OK)
		eq(uri_of(&b), want, "in place");
}

static short
res_err(const char *ref)
{
	SmolURL b, u;

	smol_parse("gemini://a/b/c/d;p?q", &b);
	return smol_resolve(&b, ref, &u);
}

static void
test_resolve(void)
{
#define B "gemini://a/b/c/d;p?q"
#define A "gemini://a"
	/* RFC 3986 5.4.1 (fragments are dropped by design) */
	CHECK(res_err("g:h") == SMOL_E_SCHEME, "g:h");
	res(B, "g", A "/b/c/g");
	res(B, "./g", A "/b/c/g");
	res(B, "g/", A "/b/c/g/");
	res(B, "/g", A "/g");
	res(B, "//g", "gemini://g/");
	res(B, "?y", A "/b/c/d;p?y");
	res(B, "g?y", A "/b/c/g?y");
	res(B, "#s", A "/b/c/d;p?q");
	res(B, "g#s", A "/b/c/g");
	res(B, "g?y#s", A "/b/c/g?y");
	res(B, ";x", A "/b/c/;x");
	res(B, "g;x", A "/b/c/g;x");
	res(B, "g;x?y#s", A "/b/c/g;x?y");
	res(B, "", A "/b/c/d;p?q");
	res(B, ".", A "/b/c/");
	res(B, "./", A "/b/c/");
	res(B, "..", A "/b/");
	res(B, "../", A "/b/");
	res(B, "../g", A "/b/g");
	res(B, "../..", A "/");
	res(B, "../../", A "/");
	res(B, "../../g", A "/g");
	/* 5.4.2 */
	res(B, "../../../g", A "/g");
	res(B, "../../../../g", A "/g");
	res(B, "/./g", A "/g");
	res(B, "/../g", A "/g");
	res(B, "g.", A "/b/c/g.");
	res(B, ".g", A "/b/c/.g");
	res(B, "g..", A "/b/c/g..");
	res(B, "..g", A "/b/c/..g");
	res(B, "./../g", A "/b/g");
	res(B, "./g/.", A "/b/c/g/");
	res(B, "g/./h", A "/b/c/g/h");
	res(B, "g/../h", A "/b/c/h");
	res(B, "g;x=1/./y", A "/b/c/g;x=1/y");
	res(B, "g;x=1/../y", A "/b/c/y");
	res(B, "g?y/./x", A "/b/c/g?y/./x");
	res(B, "g?y/../x", A "/b/c/g?y/../x");
	res(B, "g#s/../x", A "/b/c/g");
	CHECK(res_err("gemini:g") == SMOL_E_BAD, "gemini:g");

	/* ours */
	res("gemini://h", "x", "gemini://h/x");
	res("gemini://h:1966/a/", "../b", "gemini://h:1966/b");
	res("gemini://h:1966/a/", "//h2/x", "gemini://h2/x");
	res("spartan://h/a/b", "../c", "spartan://h/c");
	res("nex://h/a/", "b/", "nex://h/a/b/");
	res("nex://h", "nex://k/z", "nex://k/z");
	res(B, "gopher://s.org/0/a%20b", "gopher://s.org/0/a b");
	res(B, "gopher://s.org:7070", "gopher://s.org:7070/1");
	res(B, "finger://s.org/bob", "finger://s.org/bob");
	res(B, "spartan://s.org", "spartan://s.org/");
	CHECK(res_err("https://x/") == SMOL_E_SCHEME, "https");
	CHECK(res_err("mailto:a@b") == SMOL_E_SCHEME, "mailto");
	CHECK(res_err("gopher://h:25/1HELO%0d%0aMAIL") == SMOL_E_BAD, "crlf");
	CHECK(res_err("//") != SMOL_OK, "//");
	CHECK(res_err("gemini://") != SMOL_OK, "gemini://");
}

static void
test_request(void)
{
	SmolURL u;
	char b[SMOL_REQ_MAX];
	short n;

#define REQ(url, want) do { \
	CHECK(smol_parse(url, &u) == SMOL_OK, "%s", url); \
	n = smol_request(b, sizeof(b), &u); \
	CHECK(n == (short)sizeof(want) - 1 && !memcmp(b, want, n), \
	    "request %s: %d [%.*s]", url, n, n, b); } while (0)
	REQ("gemini://h/a?b", "gemini://h/a?b\015\012");
	REQ("gemini://h:1966", "gemini://h:1966/\015\012");
	REQ("finger://h/bob", "bob\015\012");
	REQ("finger://h", "\015\012");
	REQ("nex://h/a/", "/a/\012");
	REQ("spartan://h/a", "h /a 0\015\012");
	REQ("spartan://h/a?hi%20you", "h /a 6\015\012hi you");
	REQ("spartan://h:3300/", "h / 0\015\012");
	REQ("spartan://h/?%zz%", "h / 4\015\012%zz%");

	strcpy(b, "/ask?old");
	CHECK(smol_set_query(b, 256, "a b&\351", 5), "set_query");
	eq(b, "/ask?a%20b%26%E9", "set_query");
	CHECK(smol_set_query(b, 256, "", 0), "empty query");
	eq(b, "/ask?", "empty query");
	smol_set_query(b, 256, 0, 0);
	eq(b, "/ask", "drop query");
	{
		char big[200];

		memset(big, ' ', sizeof(big));
		CHECK(!smol_set_query(b, 256, big, 200), "query too long");
		eq(b, "/ask", "after too long");
		CHECK(smol_set_query(b, 256, big, 83), "query just fits");
		CHECK(strlen(b) < 256, "len");
	}

	smol_file_name("/a/b%20c.gif?x/y", b, 32);
	eq(b, "b c.gif", "file name");
	smol_file_name("/a/", b, 32);
	eq(b, "", "no file name");
	smol_file_name("/abcdefgh%", b, 5);
	eq(b, "abcd", "short file name");

	/* the longest things we can hold still fit the request */
	memset(&u, 0, sizeof(u));
	memset(u.host, 'h', 63);
	memset(u.selector, 'x', 255);
	u.selector[0] = '/';
	u.port = 65535;
	u.type = SMOL_GEMINI;
	n = smol_request(b, sizeof(b), &u);
	CHECK(n == 9 + 63 + 6 + 255 + 2, "max request %d", n);
	u.selector[1] = '?';
	u.type = SMOL_SPARTAN;
	n = smol_request(b, sizeof(b), &u);
	CHECK(n > 0 && n <= SMOL_REQ_MAX, "max spartan %d", n);
	u.type = '1';
	CHECK(smol_request(b, sizeof(b), &u) == 0, "gopher request");
}

static void
hdr(char type, const char *in, short want, const char *meta)
{
	short chunk;

	for (chunk = 1; chunk <= 3000; chunk = chunk < 7 ? chunk + 1 : chunk * 9) {
		static SmolLine l;
		short used, r = 0, off = 0, n = (short)strlen(in);
		char *m = 0;

		smol_line_init(&l);
		while (off < n && r == 0) {
			short c = n - off < chunk ? n - off : chunk;

			r = smol_line_feed(&l, in + off, c, &used);
			off += used;
		}
		if (want == -2) {
			CHECK(r == -1, "too long: %d", r);
			continue;
		}
		CHECK(r == 1, "line %s", in);
		eq(in + off, "BODY", "rest");
		r = smol_header(type, l.line, &m);
		CHECK(r == want, "header [%s]: %d want %d", in, r, want);
		if (r >= 0)
			eq(m, meta, "meta");
	}
}

static void
test_header(void)
{
	static char big[2000];

	hdr(SMOL_GEMINI, "20 text/gemini\r\nBODY", 20, "text/gemini");
	hdr(SMOL_GEMINI, "20 \r\nBODY", 20, "");
	hdr(SMOL_GEMINI, "51\r\nBODY", 51, "");
	hdr(SMOL_GEMINI, "51\nBODY", 51, "");
	hdr(SMOL_GEMINI, "10  Name\033?\r\nBODY", 10, "Name ?");
	hdr(SMOL_GEMINI, "2 x\r\nBODY", -1, 0);
	hdr(SMOL_GEMINI, "200 OK\r\nBODY", -1, 0);
	hdr(SMOL_GEMINI, "99 x\r\nBODY", -1, 0);
	hdr(SMOL_GEMINI, "05 x\r\nBODY", -1, 0);
	hdr(SMOL_GEMINI, "\r\nBODY", -1, 0);
	hdr(SMOL_GEMINI, "HTTP/1.0 400\r\nBODY", -1, 0);
	hdr(SMOL_SPARTAN, "2 text/plain\r\nBODY", 2, "text/plain");
	hdr(SMOL_SPARTAN, "3 /new\r\nBODY", 3, "/new");
	hdr(SMOL_SPARTAN, "20 x\r\nBODY", -1, 0);
	hdr(SMOL_SPARTAN, "9 x\r\nBODY", -1, 0);
	memset(big, 'x', 1500);
	hdr(SMOL_GEMINI, big, -2, 0);
	memcpy(big, "30 ", 3);
	big[3 + 1024] = '\r'; big[3 + 1025] = '\n';
	strcpy(big + 3 + 1026, "BODY");
	{
		char m[1100];

		memcpy(m, big + 3, 1024);
		m[1024] = 0;
		hdr(SMOL_GEMINI, big, 30, m);
	}

	CHECK(smol_mime_kind("") == SMOL_BODY_GEMTEXT, "mime");
	CHECK(smol_mime_kind("text/gemini; lang=en") == SMOL_BODY_GEMTEXT, "mime");
	CHECK(smol_mime_kind("Text/Plain;charset=x") == SMOL_BODY_TEXT, "mime");
	CHECK(smol_mime_kind("text/html") == SMOL_BODY_HTML, "mime");
	CHECK(smol_mime_kind("text/") == SMOL_BODY_TEXT, "mime");
	CHECK(smol_mime_kind("image/svg+xml") == SMOL_BODY_IMAGE, "mime");
	CHECK(smol_mime_kind("application/atom+xml") == SMOL_BODY_TEXT, "mime");
	CHECK(smol_mime_kind("application/zip") == SMOL_BODY_BINARY, "mime");
	CHECK(smol_mime_kind("bogus") == SMOL_BODY_BINARY, "mime");
	CHECK(smol_nex_kind("/") == SMOL_BODY_LISTING, "nex");
	CHECK(smol_nex_kind("") == SMOL_BODY_LISTING, "nex");
	CHECK(smol_nex_kind("/a.TXT") == SMOL_BODY_TEXT, "nex");
	CHECK(smol_nex_kind("/a.JPG") == SMOL_BODY_IMAGE, "nex");
	CHECK(smol_nex_kind("/a.tar.gz") == SMOL_BODY_BINARY, "nex");
	CHECK(smol_nex_kind("/gz") == SMOL_BODY_TEXT, "nex");
	{
		short s;

		for (s = 0; s < 100; s++) {
			CHECK(smol_status_title(SMOL_GEMINI, s)[0], "title");
			CHECK(smol_status_title(SMOL_SPARTAN, s)[0], "title");
		}
	}
}

/* ---- pages ---- */

static char g_out[400000];
static size_t g_len;

static void
emit(void *ctx, short style, const SmolURL *url, const char *t, short len)
{
	static const char tag[] = "_123>|";
	short i;

	(void)ctx;
	CHECK(len >= 0 && len <= SMOL_ROW_MAX, "row length %d", len);
	for (i = 0; i < len; i++)
		CHECK((unsigned char)t[i] >= 0x20 && t[i] != 0x7F,
		    "control character in row");
	if (len > 0 && ((unsigned char)t[0] & 0xC0) == 0x80)
		strcpy(g_out + g_len, "SPLIT"), g_len += 5;
	if (g_len > sizeof(g_out) - 1000)
		return;
	g_len += (size_t)sprintf(g_out + g_len, "%c", tag[style]);
	if (url)
		g_len += (size_t)sprintf(g_out + g_len, "{%c%s}",
		    smol_is_type(url->type) ? url->type + 0x40 : url->type,
		    url->type == 'h' ? url->selector : uri_of(url));
	g_len += (size_t)sprintf(g_out + g_len, "%.*s\n", len, t);
}

static void
run_doc(const char *base, short width, const char *in, size_t n, size_t chunk)
{
	static SmolDoc d;
	SmolURL b;
	size_t off;
	short kind;

	smol_parse(base, &b);
	kind = b.type == SMOL_NEX ? SMOL_BODY_LISTING : SMOL_BODY_GEMTEXT;
	g_len = 0;
	g_out[0] = 0;
	smol_doc_init(&d, kind, &b, width, 0, emit, 0);
	for (off = 0; off < n; off += chunk) {
		size_t c = n - off < chunk ? n - off : chunk;
		char *copy = malloc(c);         /* so ASan sees overreads */

		memcpy(copy, in + off, c);
		smol_doc_feed(&d, copy, (long)c);
		free(copy);
	}
	smol_doc_finish(&d);
	smol_doc_finish(&d);                    /* harmless twice */
}

static void
doc(const char *base, short width, const char *in, const char *want)
{
	size_t chunk;

	for (chunk = 1; chunk < 5000; chunk = chunk < 5 ? chunk + 1 : chunk * 11) {
		run_doc(base, width, in, strlen(in), chunk);
		eq(g_out, want, in);
	}
}

static void
test_doc(void)
{
	const char *G = "gemini://h/d/p";
	char big[4000];

	doc(G, 40, "", "");
	doc(G, 40, "hello", "_hello\n");
	doc(G, 40, "a", "_a\n");
	doc(G, 40, "a\n\nb\n", "_a\n_\n_b\n");
	doc(G, 40, "a\r\n\r\nb\r\n", "_a\n_\n_b\n");
	doc(G, 40, "\357\273\277# T\n\357\273\277x", "1T\n_\357\273\277x\n");
	doc(G, 40, "# One\n##Two\n### Three\n#### Four\n#\n",
	    "1One\n2Two\n3Three\n3# Four\n1\n");
	doc(G, 40, "* a\n*b\n* \n", "_\342\200\242 a\n_*b\n_\342\200\242\n");
	doc(G, 40, "> q\n>q\n>\n", ">> q\n>> q\n>>\n");
	doc(G, 40, "=> /x X  y\t z\n=>x\n=>\n=>  gemini://k  K\n=",
	    "_{Qgemini://h/x}X y z\n_{Qgemini://h/d/x}x\n"
	    "_{Qgemini://k/}K\n_=\n");
	doc(G, 40, "=> https://w/ Web\n=> mailto:a@b\n",
	    "_{hURL:https://w/}Web\n_{hURL:mailto:a@b}mailto:a@b\n");
	doc(G, 40, "=> telnet://bbs:2323 B\n=> telnet://bbs/ C\n",
	    "_{8gopher://bbs:2323/8}B\n_{8gopher://bbs:23/8}C\n");
	doc(G, 40, "=> gemini://[::1]/ V6\n=> gopher://g/0/a%20b G\n",
	    "_V6 (link not understood)\n_{0gopher://g/0/a b}G\n");
	doc(G, 40, "=: /x X\n", "_=: /x X\n");
	doc("spartan://h/", 40, "=: /x Say it\n=> y\n",
	    "_{Uspartan://h/x}Say it\n_{Sspartan://h/y}y\n");
	doc(G, 40, "```alt\n# no\n=> /x no\n  two  sp\n\ta\tb\n\n```\n# yes\n",
	    "|# no\n|=> /x no\n|  two  sp\n|        a       b\n|\n1yes\n");
	doc(G, 40, "```\nx", "|x\n");
	doc(G, 40, "```", "");
	doc(G, 40, "a\033[1;31mred\033[0m\001b\177c", "_aredbc\n");

	/* wrapping: width 12 */
	doc(G, 12, "one two three four five",
	    "_one two\n_three four\n_five\n");
	doc(G, 12, "abcdefghijkl mno", "_abcdefghijkl\n_mno\n");
	doc(G, 12, "abcdefghijkl\nx", "_abcdefghijkl\n_x\n");
	doc(G, 12, "abcdefghijkl   \nx", "_abcdefghijkl\n_x\n");
	doc(G, 12, "abcdefghijklmnopqrstuvwxyz", 
	    "_abcdefghijkl\n_mnopqrstuvwx\n_yz\n");
	doc(G, 12, "* one two three four",
	    "_\342\200\242 one two\n_  three four\n");
	doc(G, 12, "> one two three four", ">> one two\n>> three four\n");
	doc(G, 12, "* abcdefghijklmnop",
	    "_\342\200\242 abcdefghij\n_  klmnop\n");
	doc(G, 12, "=> /x one two three four",
	    "_{Qgemini://h/x}one two\n_three four\n");
	doc(G, 12, "```\none two three four", "|one two three four\n");
	doc(G, 12, "\303\251\303\251\303\251\303\251\303\251\303\251 "
	    "\303\251\303\251\303\251\303\251\303\251\303\251",
	    "_\303\251\303\251\303\251\303\251\303\251\303\251\n"
	    "_\303\251\303\251\303\251\303\251\303\251\303\251\n");

	doc("nex://h/a/", 12, "# plain\n=> b/ B\n=> ../\n```\n  long line stays\n",
	    "|# plain\n_{Tnex://h/a/b/}B\n_{Tnex://h/}../\n|```\n"
	    "|  long line stays\n");

	/* byte limit: 4-byte characters without spaces, wide window */
	{
		int i;

		for (i = 0; i < 300; i++)
			memcpy(big + i * 4, "\360\237\230\200", 4);
		big[1200] = 0;
		run_doc(G, 500, big, 1200, 1);
		CHECK(!strstr(g_out, "SPLIT"), "character split");
		CHECK(g_len == 1200 + 13 * 2, "emoji rows %d", (int)g_len);
	}
	/* a link too long to keep */
	memset(big, 'u', sizeof(big));
	memcpy(big, "=> /", 4);
	strcpy(big + 400, " Label\n");
	run_doc(G, 60, big, strlen(big), 1);
	eq(g_out, "_Label (address too long)\n", "long link");
	/* a link line past the buffer */
	memset(big + 400, 'v', 3000);
	big[3400] = 0;
	run_doc(G, 60, big, strlen(big), 7);
}

/* Random bytes with a taste for markup: no crash, same result however
 * it is cut up */
static void
test_fuzz(void)
{
	static const char *const bits[] = {
		"=>", "=:", "```", "\n", "\r\n", "#", "* ", ">", " ", "\t",
		"gemini://", "gopher://h/0", "../", "\360\237\230\200",
		"\303", "\200", "\033[", "?", "/", "%0a", "word", "finger://",
		"\357\273\277", "@", ":", "https://"
	};
	static char in[3000], first[sizeof(g_out)];
	int round;

	srand(1965);
	for (round = 0; round < 4000; round++) {
		size_t n = 0;
		int parts = rand() % 200, i;
		const char *base = round % 3 == 0 ? "nex://h/a/" :
		    round % 3 == 1 ? "spartan://h/a" : "gemini://h/a/b";
		short width = (short)(rand() % 130);

		for (i = 0; i < parts && n < sizeof(in) - 20; i++) {
			if (rand() % 4 == 0)
				in[n++] = (char)rand();
			else {
				const char *b = bits[rand() %
				    (int)(sizeof(bits) / sizeof(bits[0]))];
				memcpy(in + n, b, strlen(b));
				n += strlen(b);
			}
		}
		in[n] = 0;
		run_doc(base, width, in, n, 1);
		strcpy(first, g_out);
		run_doc(base, width, in, n, n + 1);
		CHECK(!strcmp(first, g_out), "split differs in round %d", round);
		{
			SmolURL u, b;
			SmolLine l;
			char *m;
			short used;

			smol_parse(base, &b);
			(void)smol_parse(in, &u);
			if (smol_resolve(&b, in, &u) == SMOL_OK) {
				SmolURL v;
				char uri[400];

				strcpy(uri, uri_of(&u));
				CHECK(strlen(uri) < 360, "uri size");
				if (smol_is_type(u.type)) {
					CHECK(smol_parse(uri, &v) == SMOL_OK &&
					    !strcmp(u.selector, v.selector),
					    "round trip [%s]", uri);
				}
			}
			smol_line_init(&l);
			if (smol_line_feed(&l, in, (short)n, &used) == 1)
				(void)smol_header(SMOL_GEMINI, l.line, &m);
		}
	}
}

int
main(void)
{
	test_parse();
	test_resolve();
	test_request();
	test_header();
	test_doc();
	test_fuzz();
	printf("smolnet: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
