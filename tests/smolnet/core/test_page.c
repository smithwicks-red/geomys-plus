/*
 * Runs the real gopher.c and smolpage.c (and the TLS engine, when it is
 * in the tree) against the test servers, with POSIX sockets standing in
 * for MacTCP. Started by run_tests.sh with servers.py running.
 */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "macstub.h"
#include "../../../src/main.h"
#include "../../../src/settings.h"
#include "../../../src/smolnet/smolpage.h"
#include "../../../src/smolnet/loadanim.h"
#include "../../../src/smolnet/tofu.h"
#include "../../../src/smolnet/ident.h"

GeomysPrefs g_prefs;
BrowserSession *active_session;
static BrowserSession g_s;
static GrafPort g_port = { { 0, 0, 342, 512 }, 4, 9 };
OSErr stub_memerr = -108;
static int fails, checks, g_chunk, g_abort, g_ticks_per_call;
static unsigned long g_skew;

#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; \
	printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); \
	printf("\n"); } } while (0)

/* ---- Toolbox ---- */
unsigned long TickCount(void)
{
	struct timespec t;

	g_skew += (unsigned long)g_ticks_per_call;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned long)(t.tv_sec * 60 + t.tv_nsec / 16666667) + g_skew;
}
WindowPtr FrontWindow(void) { return &g_port; }
Boolean EventAvail(short m, EventRecord *e)
{
	(void)m;
	e->modifiers = 0;
	e->message = 'a';       /* the first key only */
	return true;
}
static char g_file[100000];
static long g_file_len;
OSErr FSWrite(short ref, long *n, const void *b)
{
	(void)ref;
	memcpy(g_file + g_file_len, b, (size_t)*n);
	g_file_len += *n;
	return 0;
}
OSErr FSClose(short ref) { (void)ref; return 0; }
static int g_deleted;
OSErr HDelete(short v, long d, ConstStr255Param n)
{ (void)v; (void)d; (void)n; g_deleted++; return 0; }
OSErr FSDelete(ConstStr255Param n, short v)
{ (void)n; (void)v; g_deleted++; return 0; }
OSErr FlushVol(void *n, short v) { (void)n; (void)v; return 0; }

/* The event queue: Cmd-. behind another key when g_abort is set */
static EvQEl g_q[3];
QHdrPtr GetEvQHdr(void)
{
	static QHdr h;

	g_q[0].evtQWhat = keyDown;
	g_q[0].evtQMessage = 'a';
	g_q[0].qLink = (QElemPtr)&g_q[1];
	g_q[1].evtQWhat = keyDown;
	g_q[1].evtQMessage = '.';
	g_q[1].evtQModifiers = 0;
	g_q[1].qLink = g_abort ? (QElemPtr)&g_q[2] : 0;
	g_q[2].evtQWhat = keyDown;
	g_q[2].evtQMessage = '.';
	g_q[2].evtQModifiers = cmdKey;
	g_q[2].qLink = 0;
	h.qHead = (QElemPtr)&g_q[0];
	return &h;
}
void content_get_rect(WindowPtr w, Rect *r) { *r = w->portRect; }
static int g_anim_ticks;
void loadanim_tick(WindowPtr w) { (void)w; g_anim_ticks++; }

/* ---- Trust ---- */
static int g_tofu = TOFU_NEW;
static unsigned char g_fp[32];  /* the server the identity is for */
static unsigned char g_seen[32];
short tofu_check(const char *h, unsigned short p, const unsigned char *fp)
{
	static unsigned char zero[32];

	(void)h; (void)p;
	CHECK(fp && memcmp(fp, zero, 32), "no fingerprint");
	memcpy(g_seen, fp, 32);
	return (short)g_tofu;
}
/* ---- Identities: one, for one host, port and folder ---- */
static Ident g_ident;
static const char *g_id_path;
static unsigned short g_id_port;

short ident_lookup(const char *h, unsigned short p, const char *sel,
    Ident *e, unsigned char *server)
{
	(void)h;
	if (!g_id_path || p != g_id_port ||
	    strncmp(sel, g_id_path, strlen(g_id_path)))
		return IDENT_NONE;
	*e = g_ident;
	memcpy(server, g_fp, 32);
	return IDENT_OK;
}
void entropy_seed(unsigned char *out)
{
	FILE *f = fopen("/dev/urandom", "rb");

	if (!f || fread(out, 1, 32, f) != 32)
		abort();
	fclose(f);
}
void entropy_time(void) {}

/* ---- Connection over sockets, same states as connection.c ---- */
static int g_sock = -1, g_opens;
static char g_sent[4000];
static int g_deaf, g_deaf_hits;
static long g_sent_len;

void conn_close(Connection *c)
{
	if (g_sock >= 0)
		close(g_sock);
	g_sock = -1;
	free(c->read_buf);
	c->read_buf = 0;
	c->read_len = 0;
	c->start_tick = 0;
	c->state = CONN_STATE_IDLE;
}
Boolean conn_connect(Connection *c, const char *host, short port,
    WindowPtr w)
{
	struct sockaddr_in a = { 0 };

	(void)w;
	CHECK(c->state == CONN_STATE_IDLE && g_sock < 0, "connect while open");
	if (strcmp(host, "nowhere") == 0) {
		c->state = CONN_STATE_ERROR;
		return false;
	}
	strcpy(c->host, host);
	g_opens++;
	g_sock = socket(AF_INET, SOCK_STREAM, 0);
	a.sin_family = AF_INET;
	a.sin_port = htons((unsigned short)port);
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	c->pb.ioResult = connect(g_sock, (struct sockaddr *)&a, sizeof(a)) ?
	    -1 : 0;
	c->read_buf = malloc(TCP_READ_BUFSIZ);
	c->state = CONN_STATE_OPENING;
	return true;
}
short conn_connect_poll(Connection *c)
{
	if (c->pb.ioResult) {
		c->state = CONN_STATE_ERROR;
		return -1;
	}
	c->state = CONN_STATE_RECEIVING;
	c->start_tick = TickCount();
	c->read_len = 0;
	return 0;
}
void conn_idle(Connection *c)
{
	struct pollfd p = { g_sock, POLLIN, 0 };
	ssize_t n;

	if (c->state != CONN_STATE_RECEIVING)
		return;
	if (c->start_tick && TickCount() - c->start_tick > 1800) {
		conn_close(c);
		c->timed_out = true;
		c->state = CONN_STATE_ERROR;
		return;
	}
	if (poll(&p, 1, 5) <= 0)
		return;
	n = read(g_sock, c->read_buf, (size_t)(g_chunk ? g_chunk :
	    TCP_READ_BUFSIZ));
	if (n <= 0) {
		conn_close(c);
		c->state = CONN_STATE_DONE;
		return;
	}
	c->read_len = (short)n;
	c->start_tick = TickCount();
}
OSErr conn_send(Connection *c, char *d, short n)
{
	if (c->state != CONN_STATE_RECEIVING)
		return -1;
	CHECK(n > 0, "empty send");
	/* A server that hangs up at once: sending fails after the request,
	 * but its reply is there to read */
	if (g_deaf && active_session->gopher.smol &&
	    active_session->gopher.smol->phase >= 3) {
		g_deaf_hits++;
		return -1;
	}
	if (g_sent_len + n < (long)sizeof(g_sent)) {
		memcpy(g_sent + g_sent_len, d, (size_t)n);
		g_sent_len += n;
	}
	return send(g_sock, d, (size_t)n, MSG_NOSIGNAL) == n ? 0 : -1;
}
OSErr conn_send_selector(Connection *c, const char *s)
{
	char b[600];

	return conn_send(c, b, (short)sprintf(b, "%s\r\n", s));
}

/* ---- Driving a load ---- */
static GopherState *gs;

/* Until it ends or asks */
static void
run(void)
{
	int i;

	for (i = 0; i < 20000 && gs->receiving; i++) {
		(void)gopher_idle(gs);
		if (gs->smol && (gs->smol->ask || gs->smol->cancelled))
			return;
	}
	CHECK(!gs->receiving, "never ended");
}

static void
go(const char *url)
{
	static char host[64], sel[256];
	short port;
	char type;

	CHECK(gopher_parse_uri(url, host, 64, &port, &type, sel, 256),
	    "parse %s", url);
	g_sent_len = 0;
	CHECK(gopher_navigate(gs, host, (unsigned short)port, type, sel),
	    "navigate %s", url);
	run();
}

/* All rows (or text), one per line */
static const char *
page(void)
{
	static char out[200000];
	size_t n = 0;
	short i;

	out[0] = 0;
	if (gs->page_type == PAGE_TEXT || gs->page_type == PAGE_HTML)
		return gs->text_buf;
	for (i = 0; i < gs->item_count && n < sizeof(out) - 500; i++) {
		GopherItem *it = &gs->items[i];
		char uri[GOPHER_URI_SIZE] = "";

		if (it->type != GOPHER_INFO)
			gopher_build_uri(uri, sizeof(uri), it->host,
			    it->port, it->type, it->selector);
		n += (size_t)sprintf(out + n, "%s%s%s\n", it->display,
		    uri[0] ? " -> " : "", uri);
	}
	return out;
}

static const char *
status(void)
{
	return gs->smol ? gs->smol->say : "(no fetch)";
}

#define HAS(s)  CHECK(strstr(page(), s), "no [%s] in:\n%.1500s\n(%s)", s, \
	page(), status())
#define SAYS(s) CHECK(strstr(status(), s), "status [%s], want [%s]", \
	status(), s)

static void
end(void)
{
	conn_close(&gs->conn);
	gs->receiving = false;
	smol_end(gs);
}

#define H "127.0.0.1"

static void
plain_tests(void)
{
	go("gopher://" H ":27070/");
	CHECK(!gs->smol && gs->page_type == PAGE_DIRECTORY &&
	    gs->item_count > 3, "gopher menu");

	go("finger://" H ":27979");
	CHECK(gs->page_type == PAGE_TEXT && gs->text_len > 10, "finger");
	CHECK(!memcmp(g_sent, "\r\n", 2) && g_sent_len == 2, "finger sent");
	SAYS("Done");
	end();
	CHECK(gs->page_type == PAGE_TEXT && gs->text_len > 10, "kept");

	go("nex://" H ":29000/");
	CHECK(gs->page_type == PAGE_DIRECTORY, "nex page");
	HAS(" -> nex://" H ":29000/");
	CHECK(gs->cur_type == SMOL_NEX, "cur_type");
	end();

	go("spartan://" H ":23300/");
	CHECK(gs->page_type == PAGE_DIRECTORY, "spartan page");
	HAS(" -> spartan://" H ":23300/");
	end();
	go("spartan://" H ":23300/echo?hi%20you");
	HAS("6 bytes received");
	HAS("hi you");
	end();
	go("spartan://" H ":23300/nothing-here");
	CHECK(gs->smol->is_error, "spartan error");
	HAS("Refresh");
	end();

	/* nobody listens: an error page, not a hang */
	go("nex://" H ":1/x");
	HAS("Could not connect");
	CHECK(gs->smol->is_error && !gs->receiving, "refused");
	CHECK(!strcmp(gs->cur_selector, "/x"), "refresh would retry");
	end();

	/* a cancel before the reply keeps the old page */
	go("finger://" H ":27979");
	end();
	{
		long len = gs->text_len;

		CHECK(gopher_navigate(gs, H, 23300, SMOL_SPARTAN, "/"), "nav");
		CHECK(gs->page_type == PAGE_NONE, "hidden");
		(void)gopher_idle(gs);
		end();
		CHECK(gs->page_type == PAGE_TEXT && gs->text_len == len &&
		    gs->cur_type == SMOL_FINGER, "restored");
	}
	/* a gopher download that another load replaces */
	go("gopher://" H ":27070/");
	gs->dl_refnum = 7;
	gs->dl_vrefnum = 1;
	gs->dl_filename[0] = 1;
	strcpy(gs->cur_selector, "/under");
	CHECK(gopher_navigate(gs, H, 27070, GOPHER_BINARY, "/picture.gif"),
	    "download");
	CHECK(gs->page_type == PAGE_DOWNLOAD &&
	    !strcmp(gs->cur_selector, "/picture.gif"), "downloading");
	g_deleted = 0;
	CHECK(gopher_navigate(gs, H, 23300, SMOL_SPARTAN, "/"), "nav");
	CHECK(g_deleted == 1 && gs->dl_refnum == 0, "partial file stays");
	end();
	CHECK(gs->page_type == PAGE_DIRECTORY && gs->item_count > 3 &&
	    !strcmp(gs->cur_selector, "/under"), "page under it: %s",
	    gs->cur_selector);

	/* a request for Gemini never leaves in the clear */
	CHECK(gopher_navigate(gs, H, 23300, SMOL_SPARTAN, "/"), "nav");
#ifndef GEOMYS_GEMINI
	{
		SmolURL u;
		int opens = g_opens;

		smol_parse("gemini://" H ":23300/", &u);
		g_sent_len = 0;
		smol_restart(gs, &u);
		run();
		CHECK(g_opens == opens && g_sent_len == 0, "clear text");
		HAS("can't open Gemini");
		end();
		go("gemini://" H ":23300/");
		CHECK(g_opens == opens && g_sent_len == 0, "clear text");
	}
#endif
	end();

	/* and a gopher load over a pending one */
	CHECK(gopher_navigate(gs, H, 23300, SMOL_SPARTAN, "/"), "nav");
	go("gopher://" H ":27070/");
	CHECK(!gs->smol && gs->item_count > 3, "gopher after pending");
}

#ifdef GEOMYS_GEMINI
#define G "gemini://" H ":29650"
static void
gemini_tests(void)
{
	SmolURL u;
	int i;

	go(G "/");
	CHECK(gs->page_type == PAGE_DIRECTORY && !gs->smol->is_error,
	    "gemini page: %s", status());
	HAS(" -> " G "/");
	SAYS("TLS 1.");
	SAYS("new site");
	CHECK(gs->smol->title[0], "title");
	CHECK(g_anim_ticks > 0, "yield never ticked");
	end();
	g_tofu = TOFU_SAME;

	CHECK(!gs->smol, "ended");
	go(G "/long");
	HAS("Station 40");
	CHECK(!gs->smol->early, "proper end");
	end();
	go(G "/abrupt");
	HAS("Cut off");
	SAYS("ended early");
	CHECK(gs->smol->early && !gs->smol->is_error, "early");
	end();
	g_deaf = 1;
	go(G "/long");
	HAS("Station 40");
	CHECK(!gs->smol->is_error, "deaf server: %s", status());
	end();
	g_deaf = 0;
	go(G "/docs");
	CHECK(gs->smol->redirects == 1, "redirect");
	CHECK(!strcmp(gs->cur_selector, "/docs/"), "moved to %s",
	    gs->cur_selector);
	HAS("Docs");
	end();
	go(G "/redirect-loop");
	HAS("keeps moving");
	end();
	go(G "/redirect-cross");
	CHECK(gs->smol->ask == SMOL_ASK_REDIRECT &&
	    gs->smol->next.type == '1', "cross redirect");
	end();
	go(G "/text");
	CHECK(gs->page_type == PAGE_TEXT && gs->text_len > 5, "text");
	end();

	go(G "/input");
	CHECK(gs->smol->ask == SMOL_ASK_INPUT && !gs->smol->secret &&
	    gs->smol->meta[0], "input");
	u = gs->smol->url;
	smol_set_query(u.selector, 256, "Gus & co", 8);
	smol_restart(gs, &u);
	run();
	HAS("You typed: Gus & co");
	CHECK(!strcmp(gs->cur_selector, "/input?Gus%20%26%20co"), "query");
	end();
	go(G "/secret");
	CHECK(gs->smol->ask == SMOL_ASK_INPUT && gs->smol->secret, "secret");
	u = gs->smol->url;
	smol_set_query(u.selector, 256, "xyzzy", 5);
	smol_restart(gs, &u);
	run();
	HAS("You typed: xyzzy");
	CHECK(!strcmp(gs->cur_selector, "/secret"), "secret stays out: %s",
	    gs->cur_selector);
	end();

	go(G "/temp");
	CHECK(gs->smol->is_error, "temp");
	end();
	go(G "/no-such-page");
	HAS("not found");
	end();

	/* a file: ask, then stream it to disk, page underneath kept */
	go(G "/text");
	end();
	go(G "/image");
	CHECK(gs->smol->ask == SMOL_ASK_SAVE &&
	    gs->smol->kind == SMOL_BODY_IMAGE, "image asks");
	gs->dl_prev_page = gs->smol->prev_page;
	gs->page_type = PAGE_DOWNLOAD;
	gs->dl_refnum = 7;
	g_file_len = 0;
	smol_begin_file(gs);
	run();
	CHECK(g_file_len > 20 && !memcmp(g_file, "GIF8", 4), "file %ld",
	    g_file_len);
	end();
	CHECK(gs->dl_prev_page == PAGE_TEXT && gs->text_len > 5, "under");
	gs->page_type = PAGE_TEXT;
	gs->dl_refnum = 0;

	/* changed certificate: nothing sent until accepted */
	g_tofu = TOFU_CHANGED;
	go("gemini://" H ":29651/");
	CHECK(gs->smol->ask == SMOL_ASK_CERT && !gs->smol->committed, "cert");
	gs->smol->cert_ok = true;
	gs->smol->ask = 0;
	run();
	CHECK(gs->page_type == PAGE_DIRECTORY && !gs->smol->is_error,
	    "after trust: %s", status());
	end();
	g_tofu = TOFU_NOMEM;
	go(G "/");
	HAS("Not enough memory");
	end();
	g_tofu = TOFU_SAME;

	/* Cmd-. in the middle of the arithmetic */
	g_ticks_per_call = 2;   /* a slow Mac: yields always count */
	for (i = 0; i < 3; i++) {
		g_abort = 1;
		CHECK(gopher_navigate(gs, H, 29650, SMOL_GEMINI, "/"), "nav");
		run();
		CHECK(gs->smol->cancelled, "abort");
		end();
		CHECK(gs->page_type == PAGE_DIRECTORY, "page kept");
	}
	g_abort = 0;
	g_ticks_per_call = 0;

	/* close at any step: nothing leaks (ASan) */
	for (i = 1; i < 40; i++) {
		int k;

		CHECK(gopher_navigate(gs, H, 29650, SMOL_GEMINI, "/long"),
		    "nav");
		for (k = 0; k < i && gs->receiving; k++)
			(void)gopher_idle(gs);
		end();
	}
	/* a plain server on a gemini URL */
	go("gemini://" H ":27070/");
	CHECK(gs->smol->is_error && !gs->receiving, "not TLS: %s", status());
	end();
}
#endif

/* ---- The built-in page: our own resource, no network ---- */

static char *g_home;
static long g_home_len;

Handle
GetResource(long type, short id)
{
	FILE *fp = id == 200 ? fopen("../../../resources/home.gmi", "rb") : 0;

	(void)type;
	if (!fp)
		return 0;
	free(g_home);
	g_home = malloc(30000);
	g_home_len = (long)fread(g_home, 1, 30000, fp);
	fclose(fp);
	return &g_home;
}

long
GetHandleSize(Handle h)
{
	(void)h;
	return g_home_len;
}

static void
home_tests(void)
{
	short i, links = 0;

	go("geomys://home");
	CHECK(gs->page_type == PAGE_DIRECTORY && !gs->smol->is_error &&
	    !gs->receiving, "home: %s", status());
	CHECK(!strcmp(gs->smol->title, "Geomys+"), "title %s",
	    gs->smol->title);
	HAS("super byway");
	HAS("Micheal Waltz");
	HAS("smithwicks-red");
	for (i = 0; i < gs->item_count; i++)
		if (gs->items[i].type != GOPHER_INFO)
			links++;
	CHECK(links == 18, "%d links", links);
	end();
	free(g_home);
	g_home = 0;
}

#ifdef GEOMYS_GEMINI
static void
identity_tests(void)
{
	static const char I[] = "gemini://127.0.0.1:29660";
	static char u[200];
	size_t len;
	int n;
#define GO(p) (snprintf(u, sizeof(u), "%s%s", I, p), go(u))

	strcpy(g_ident.name, "Gus");
	CHECK(!stls_make_identity("Gus", (const unsigned char *)
	    "0123456789abcdef0123456789abcdef", 32, 0, 0, g_ident.key,
	    g_ident.cert, &len), "make");
	g_ident.cert_len = (unsigned short)len;
	g_id_port = 29660;

	GO("/");
	HAS("You are a stranger");
	CHECK(!strstr(status(), "as Gus"), "%s", status());
	end();
	GO("/app/");
	CHECK(gs->smol->ask == SMOL_ASK_IDENT && gs->smol->status == 60 &&
	    !strcmp(gs->smol->meta, "Members only"), "asks");
	/* the user picks one: main.c starts the page again */
	g_id_path = "/app/";
	memcpy(g_fp, stls_cert_sha256(gs->smol->tls), 32);
	smol_restart(gs, &gs->smol->url);
	run();
	HAS("Welcome back, Gus");
	CHECK(strstr(status(), "as Gus") != 0, "%s", status());
	end();

	/* The server has another certificate. Whether the list of sites
	 * noticed, forgot the site or says all is well: the user is asked,
	 * and nobody is shown anything before that. */
	for (n = 0; n < 3; n++) {
		g_tofu = n == 0 ? TOFU_CHANGED : n == 1 ? TOFU_NEW :
		    TOFU_SAME;
		memset(g_fp, 7, 32);
		GO("/app/deep/room");
		CHECK(gs->smol->ask == SMOL_ASK_CERT &&
		    stls_identity_state(gs->smol->tls) == STLS_ID_WITHHELD,
		    "impostor sees nothing, %d", n);
		g_tofu = TOFU_SAME;
		memcpy(g_fp, stls_cert_sha256(gs->smol->tls), 32);
		gs->smol->cert_ok = true;
		gs->smol->ask = 0;
		run();
		HAS("Welcome back, Gus");
		end();
	}
	g_tofu = TOFU_SAME;

	/* outside the folder, and on the other port, we are strangers */
	GO("/");
	HAS("You are a stranger");
	end();
	GO("/go");
	HAS("Welcome back, Gus");
	end();
	GO("/away");
	CHECK(gs->smol->ask == SMOL_ASK_IDENT && gs->smol->url.port == 29661,
	    "did not follow");
	end();
	g_id_path = "/";
	GO("/denied");
	CHECK(gs->smol->ask == SMOL_ASK_IDENT && gs->smol->status == 61 &&
	    !strcmp(gs->smol->id_name, "Gus"), "61");
	end();
	GO("/bad");
	CHECK(gs->smol->ask == SMOL_ASK_IDENT && gs->smol->status == 62,
	    "62");
	end();
	/* trusted, but it could not be saved: no endless loop */
	memset(g_fp, 7, 32);
	GO("/");
	CHECK(gs->smol->ask == SMOL_ASK_CERT, "asks");
	n = g_opens;
	for (len = 0; len < 5 && gs->smol && gs->smol->ask; len++) {
		gs->smol->cert_ok = true;
		gs->smol->ask = 0;
		run();
	}
	HAS("You are a stranger");
	CHECK(len == 2, "asked %d times", (int)len);
	end();
}
#endif

int
main(int argc, char **argv)
{
	active_session = &g_s;
	g_s.window = &g_port;
	g_prefs.page_style = STYLE_TURBOGOPHER;
	gs = &g_s.gopher;
	gopher_init(gs);

#ifdef GEOMYS_GEMINI
	if (argc > 1) {
		identity_tests();
		gopher_cleanup(gs);
		printf("identities, %s: %d checks, %d failed\n", argv[1],
		    checks, fails);
		return fails != 0;
	}
#else
	(void)argc;
	(void)argv;
#endif
	for (g_chunk = 0; g_chunk < 3; g_chunk += 2) {
		plain_tests();
		home_tests();
#ifdef GEOMYS_GEMINI
		if (g_chunk == 0)
			gemini_tests();
#endif
	}
#ifdef GEOMYS_GEMINI
	g_chunk = 100;
	go(G "/long");
	HAS("Station 40");
	end();
#endif
	gopher_cleanup(gs);
	printf("page: %d checks, %d failed\n", checks, fails);
	return fails != 0;
}
