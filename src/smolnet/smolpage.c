/*
 * smolpage.c - loads Gemini, Finger, Spartan and Nex pages
 * See smolpage.h.
 */

#include <Memory.h>
#include <Quickdraw.h>
#include <Events.h>
#include <Windows.h>
#include <Files.h>
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "../trace.h"
#include "smolpage.h"
#include "connection.h"
#include "main.h"
#include "settings.h"
#include "content.h"
#include "loadanim.h"
#ifdef GEOMYS_GEMINI
#include "../tls/smol_tls_errors.h"
#include "entropy.h"
#include "tofu.h"
#include "ident.h"
#endif
#ifdef GEOMYS_TALKIP
#include "talkip.h"
#endif

/* f->phase */
#define PH_CONNECT  0
#define PH_SECURE   1   /* TLS handshake */
#define PH_SEND     2
#define PH_HEADER   3
#define PH_BODY     4
#define PH_LOCAL    5   /* the built-in page: no network at all */

#define TEXT_HOME_ID  200

extern GeomysPrefs g_prefs;

static void
say(SmolFetch *f, const char *fmt, const char *arg)
{
	snprintf(f->say, sizeof(f->say), fmt, arg);
	f->say_new = true;
}

static void
end_tls(SmolFetch *f)
{
#ifdef GEOMYS_GEMINI
	if (f->tls) {
		stls_free(f->tls);
		f->tls = 0L;
	}
	f->tls_eof = false;
	f->send_dead = false;
	f->cert_ok = false;
	f->plain_len = f->plain_off = 0;
#else
	(void)f;
#endif
}

/* ---- Building the page ---- */

static void
add_row(void *ctx, short style, const SmolURL *url, const char *text,
    short len)
{
	GopherState *gs = (GopherState *)ctx;
	SmolFetch *f = gs->smol;
	GopherItem *item;

	if (style == SMOL_STYLE_H1 && !f->title[0] && len > 0) {
		if (len > (short)sizeof(f->title) - 1)
			len = sizeof(f->title) - 1;
		memcpy(f->title, text, len);
		f->title[len] = '\0';
	}
	item = gopher_new_item(gs);
	if (!item)
		return;         /* full: gopher.c marked it truncated */
	memcpy(item->display, text, len);
	item->display[len] = '\0';
	item->style = (char)style;
	item->type = GOPHER_INFO;
	if (url) {
		item->type = url->type;
		item->port = url->port;
		strcpy(item->host, url->host);
		strcpy(item->selector, url->selector);
	}
#ifdef GEOMYS_GOPHER_PLUS
	item->score = -1;
#endif
	gs->item_count++;
}

/* Get the parser ready to wrap to the window as it is now */
static void
start_doc(GopherState *gs, SmolFetch *f, short kind)
{
	static unsigned char cw[128];
	GrafPtr save;
	Rect r;
	short c, font, size, width;

	GetPort(&save);
	SetPort(f->win);
	font = ((GrafPtr)f->win)->txFont;
	size = ((GrafPtr)f->win)->txSize;
	TextFont(g_prefs.font_id);
	TextSize(g_prefs.font_size);
	for (c = 0; c < 128; c++)
		cw[c] = (unsigned char)CharWidth((char)c);
	TextFont(font);
	TextSize(size);
	SetPort(save);

	/* Leave room for the widest row prefix of the page style */
	content_get_rect(f->win, &r);
	width = r.right - r.left - 12 - cw[' '] *
	    (g_prefs.page_style == STYLE_TURBOGOPHER ? 3 : 6);
	smol_doc_init(&f->doc, kind, &f->url, width, cw, add_row, gs);
	f->doc.bold = 1;
}

/* The reply is a page: replace the old one */
static Boolean
commit(GopherState *gs, SmolFetch *f, short kind)
{
	short page = PAGE_TEXT;

	if (kind == SMOL_BODY_GEMTEXT || kind == SMOL_BODY_LISTING)
		page = PAGE_DIRECTORY;
#ifdef GEOMYS_HTML
	else if (kind == SMOL_BODY_HTML)
		page = PAGE_HTML;
#endif
	f->kind = kind;
	f->committed = true;
	if (!gopher_begin_page(gs, page))
		return false;

	strcpy(gs->cur_host, f->url.host);
	gs->cur_port = f->url.port;
	gs->cur_type = f->url.type;
	strcpy(gs->cur_selector, f->url.selector);
	if (f->secret)
		smol_set_query(gs->cur_selector,
		    sizeof(gs->cur_selector), 0L, 0);

	/* These protocols are UTF-8; finger could be anything */
	if (f->url.type != SMOL_FINGER)
		gs->utf8_confirmed = true;
	if (page == PAGE_DIRECTORY)
		start_doc(gs, f, kind);
	f->phase = PH_BODY;
	return true;
}

/* Loading is over; say holds the final status */
static void
stop_loading(GopherState *gs, SmolFetch *f)
{
	end_tls(f);
	conn_close(&gs->conn);
	gs->conn.state = CONN_STATE_IDLE;
	gs->receiving = false;
	f->ask = SMOL_ASK_NONE;
}

void
smol_fail(GopherState *gs, const char *title, const char *detail)
{
	static const char retry[] =
	    "To try again, choose Refresh from the Go menu.";
	SmolFetch *f = gs->smol;

	if (f->committed) {
		/* Part of the page is there: keep it */
		if (f->phase == PH_BODY && gs->page_type == PAGE_DIRECTORY)
			smol_doc_finish(&f->doc);
#ifdef GEOMYS_DOWNLOAD
		if (gs->page_type == PAGE_DOWNLOAD ||
		    gs->page_type == PAGE_IMAGE)
			gs->dl_error = true;
#endif
	} else if (commit(gs, f, SMOL_BODY_GEMTEXT)) {
		smol_doc_feed(&f->doc, "# ", 2);
		smol_doc_feed(&f->doc, title, (long)strlen(title));
		smol_doc_feed(&f->doc, "\012\012", 2);
		if (detail && detail[0]) {
			/* a server's words must not become markup */
			smol_doc_feed(&f->doc, "\342\200\234", 3);
			smol_doc_feed(&f->doc, detail, (long)strlen(detail));
			smol_doc_feed(&f->doc, "\342\200\235\012\012", 5);
		}
		if (strncmp(title, "This edition", 12) != 0)
			smol_doc_feed(&f->doc, retry,
			    (long)sizeof(retry) - 1);
		smol_doc_finish(&f->doc);
		f->title[0] = '\0';
	}
	f->is_error = true;
	say(f, "%.70s", title);
	stop_loading(gs, f);
}

/* The connection ended and everything received was used */
static Boolean
finish(GopherState *gs, SmolFetch *f, Boolean early)
{
	if (f->phase != PH_BODY) {
		if (f->url.type == SMOL_FINGER || f->url.type == SMOL_NEX) {
			if (!commit(gs, f, SMOL_BODY_TEXT)) {
				smol_fail(gs, "Not enough memory", 0L);
				return true;
			}
			say(f, "The server had nothing to say", 0L);
			stop_loading(gs, f);
			return true;
		}
		smol_fail(gs, "The server hung up without a reply", 0L);
		return true;
	}

	if (gs->page_type == PAGE_DIRECTORY)
		smol_doc_finish(&f->doc);
	f->early = early;
#ifdef GEOMYS_GEMINI
	if (f->tls) {
		Boolean shown = stls_identity_state(f->tls) == STLS_ID_SHOWN;

		snprintf(f->say, sizeof(f->say), "Done \320 %s%s%s%s%s%s",
		    stls_version_text(f->tls), shown ? ", as " : "",
		    shown ? f->id_name : "",
		    f->cert_unsaved ? ", certificate not saved" :
		    f->cert_new ? ", new site remembered" : "",
		    gs->text_truncated ? " (truncated)" : "",
		    early ? " (ended early)" : "");
		f->say_new = true;
	} else
#endif
	{
		say(f, gs->text_truncated ? "Done (truncated)" : "Done", 0L);
	}
	stop_loading(gs, f);
	return true;
}

/* ---- Starting ---- */

#ifndef GEOMYS_GEMINI
#define NO_GEMINI  "This edition of Geomys+ can't open Gemini"
#endif

static Boolean
connect_to(GopherState *gs, SmolFetch *f)
{
	f->phase = PH_CONNECT;
	f->in_off = 0;
	f->ask = SMOL_ASK_NONE;
	smol_line_init(&f->hdr);
	end_tls(f);
	conn_close(&gs->conn);
	gs->conn.state = CONN_STATE_IDLE;
	if (f->url.type == SMOL_HOME) {
		f->phase = PH_LOCAL;
		return true;
	}
	return conn_connect(&gs->conn, f->url.host, (short)f->url.port, 0L);
}

Boolean
smol_start(GopherState *gs, const char *host, unsigned short port,
    char type, const char *selector)
{
	SmolFetch *f = (SmolFetch *)NewPtr(sizeof(SmolFetch));

	if (!f) {
		/* main.c already gave up on the load before this one */
		if (gs->smol) {
			conn_close(&gs->conn);
			gs->receiving = false;
			smol_end(gs);
		}
		return false;
	}
	memset(f, 0, sizeof(SmolFetch));
	/* host and selector may live in the page or in the old fetch:
	 * copy before anything is freed */
	strncpy(f->url.host, host, sizeof(f->url.host) - 1);
	strncpy(f->url.selector, selector, sizeof(f->url.selector) - 1);
	f->url.port = port;
	f->url.type = type == SMOL_SPARTAN_ASK ? SMOL_SPARTAN : type;
	f->win = g_window;

	smol_end(gs);
#ifdef GEOMYS_DOWNLOAD
	gopher_drop_download(gs);
#endif

#ifndef GEOMYS_GEMINI
	if (type == SMOL_GEMINI) {
		f->prev_page = gs->page_type;
		gs->smol = f;
		gs->receiving = false;
		smol_fail(gs, NO_GEMINI, 0L);
		gs->receiving = true;   /* lets main.c finish the page */
		return true;
	}
#endif
	if (!connect_to(gs, f)) {
		DisposePtr((Ptr)f);
		return false;
	}
	f->prev_page = gs->page_type;
	gs->page_type = PAGE_NONE;
	gs->smol = f;
	gs->selector_sent = false;
	gs->receiving = true;
	return true;
}

void
smol_restart(GopherState *gs, const SmolURL *url)
{
	SmolFetch *f = gs->smol;

	if (url != &f->url)
		f->url = *url;
#ifdef GEOMYS_GEMINI
	f->tls_flags = 0;
	f->cert_new = f->cert_unsaved = false;
	f->id_retry = false;
#else
	if (f->url.type == SMOL_GEMINI) {
		smol_fail(gs, NO_GEMINI, 0L);
		return;
	}
#endif
	if (!connect_to(gs, f))
		smol_fail(gs, "Could not connect", 0L);
}

#ifdef GEOMYS_DOWNLOAD
void
smol_begin_file(GopherState *gs)
{
	SmolFetch *f = gs->smol;

	f->committed = true;
	f->phase = PH_BODY;
	f->ask = SMOL_ASK_NONE;
}
#endif

void
smol_end(GopherState *gs)
{
	SmolFetch *f = gs->smol;

	if (!f)
		return;
	end_tls(f);
	if (!f->committed)
		gs->page_type = f->prev_page;
	gs->smol = 0L;
	DisposePtr((Ptr)f);
}

/* ---- Reading the reply ---- */

/* Act on a complete header line. Returns true if the page changed. */
static Boolean
got_header(GopherState *gs, SmolFetch *f)
{
	Boolean gemini = (f->url.type == SMOL_GEMINI);
	short status = smol_header(f->url.type, f->hdr.line, &f->meta);
	short group, r;

	f->status = status;
	if (status < 0) {
		smol_fail(gs, "The server's reply made no sense", 0L);
		return true;
	}
	group = gemini ? status / 10 : status;

	switch (group) {
	case 1:
		f->secret = (status == 11);
		conn_close(&gs->conn);
		f->ask = SMOL_ASK_INPUT;
		return false;
	case 2:
		f->kind = smol_mime_kind(f->meta);
		if (f->kind == SMOL_BODY_IMAGE ||
		    f->kind == SMOL_BODY_BINARY) {
#ifdef GEOMYS_DOWNLOAD
			f->ask = SMOL_ASK_SAVE;
			return false;
#else
			smol_fail(gs,
			    "This edition of Geomys+ can't save files",
			    f->meta);
			return true;
#endif
		}
		if (!commit(gs, f, f->kind))
			smol_fail(gs, "Not enough memory", 0L);
		return true;
	case 3:
		if (++f->redirects > SMOL_MAX_REDIRECTS) {
			smol_fail(gs, "This page keeps moving", 0L);
			return true;
		}
		f->secret = false;      /* that was the last address */
		r = smol_resolve(&f->url, f->meta, &f->next);
		conn_close(&gs->conn);
		if (r == SMOL_E_SCHEME)
			f->ask = SMOL_ASK_WEB;
		else if (r != SMOL_OK) {
			smol_fail(gs, "This page moved to a bad address",
			    f->meta);
			return true;
		} else if (f->next.type != f->url.type)
			f->ask = SMOL_ASK_REDIRECT;
		else {
			say(f, "Moved to %.50s\311", f->next.host);
			smol_restart(gs, &f->next);
			return !gs->receiving;
		}
		return false;
	case 6:
		conn_close(&gs->conn);
#ifdef GEOMYS_GEMINI
		if (stls_identity_state(f->tls) != STLS_ID_SHOWN)
			f->id_name[0] = '\0';
#endif
		f->ask = SMOL_ASK_IDENT;
		return false;
	default:
		smol_fail(gs, smol_status_title(f->url.type, status),
		    f->meta);
		return true;
	}
}

/*
 * Use up to len bytes of reply. Returns how many were taken: fewer
 * when the user must be asked something first.
 */
static short
consume(GopherState *gs, SmolFetch *f, char *buf, short len,
    Boolean *changed)
{
	short used, r;

	if (f->phase != PH_BODY) {
		if (f->url.type == SMOL_FINGER || f->url.type == SMOL_NEX) {
			short kind = SMOL_BODY_TEXT;

			if (f->url.type == SMOL_NEX)
				kind = smol_nex_kind(f->url.selector);
			if (kind == SMOL_BODY_IMAGE ||
			    kind == SMOL_BODY_BINARY) {
				f->kind = kind;
#ifdef GEOMYS_DOWNLOAD
				f->ask = SMOL_ASK_SAVE;
#else
				smol_fail(gs, "This edition of Geomys+ "
				    "can't save files", 0L);
				*changed = true;
#endif
				return 0;
			}
			if (!commit(gs, f, kind)) {
				smol_fail(gs, "Not enough memory", 0L);
				*changed = true;
				return 0;
			}
			return 0;       /* comes back for the body */
		}
		r = smol_line_feed(&f->hdr, buf, len, &used);
		if (r < 0) {
			smol_fail(gs, "The server's reply made no sense", 0L);
			*changed = true;
		} else if (r > 0 && got_header(gs, f))
			*changed = true;
		return used;
	}

	if (gs->page_type == PAGE_DIRECTORY)
		smol_doc_feed(&f->doc, buf, len);
	else
		gopher_process_bytes(gs, buf, len);
	*changed = true;
	return len;
}

/* May consume() go on with the bytes it was given? */
#define flowing(gs, f)  ((gs)->receiving && !(f)->ask && \
    (gs)->conn.state != CONN_STATE_OPENING)

/* ---- TLS ---- */

#ifdef GEOMYS_GEMINI
/*
 * Is a Cmd-. waiting? EventAvail shows only the first key, so walk the
 * queue in low memory, as it has been since the first Mac. Nothing is
 * removed: the event loop gets every key in order, and a Cmd-. does
 * nothing there once the load is over.
 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Warray-bounds"    /* low memory, on purpose */
static Boolean
cancel_key_waiting(void)
{
	const EvQEl *q = (const EvQEl *)LMGetEventQueue().qHead;
	short i;

	for (i = 0; q && i < 100; i++) {
		if (q->evtQWhat == keyDown &&
		    (q->evtQModifiers & cmdKey) &&
		    (q->evtQMessage & charCodeMask) == '.')
			return true;
		q = (const EvQEl *)q->qLink;
	}
	return false;
}
#pragma GCC diagnostic pop

/*
 * Called from inside long calculations. Keeps the picture moving and
 * notices Cmd-. but touches nothing else: no navigation, no redraw.
 */
static int
on_yield(void *ctx)
{
	SmolFetch *f = (SmolFetch *)ctx;
	static unsigned long next;
	unsigned long now = TickCount();
	EventRecord ev;

	if ((long)(now - next) < 0)
		return 0;
	next = now + 3;
#ifdef GEOMYS_TALKIP
	talkip_idle();
#endif
	loadanim_tick(f->win);

	(void)EventAvail(keyDownMask, &ev);     /* lets others run, too */
	if (FrontWindow() == f->win && cancel_key_waiting())
		f->cancelled = true;
	return f->cancelled ? 1 : 0;
}

/*
 * If the user chose an identity for this address, have it ready. It is
 * tied to the certificate the server had then. If it comes with another
 * one it is told there is none, and check_cert() asks the user; once
 * trusted, pump_tls() connects again.
 */
static Boolean
set_identity(SmolFetch *f)
{
	static Ident id;
	Boolean ok = true;

	f->id_name[0] = '\0';
	switch (ident_lookup(f->url.host, f->url.port, f->url.selector,
	    &id, f->id_server)) {
	case IDENT_OK:
		strcpy(f->id_name, id.name);
		ok = stls_set_identity(f->tls, id.key, id.cert,
		    id.cert_len, f->id_server) != 0;
		memset(&id, 0, sizeof(id));
		break;
	case IDENT_NOMEM:
		ok = false;
		break;
	}
	return ok;
}

/* Is there an identity here, but for a different certificate? */
static Boolean
other_server(const SmolFetch *f)
{
	return f->id_name[0] && memcmp(f->id_server,
	    stls_cert_sha256(f->tls), sizeof(f->id_server)) != 0;
}

static Boolean
begin_tls(SmolFetch *f)
{
	static unsigned char seed[ENTROPY_SEED_LEN];

	TRACE("tls: seed");
	entropy_seed(seed);
	TRACE("tls: keys");
	f->tls = stls_new(f->url.host, seed, sizeof(seed), f->tls_flags,
	    on_yield, f);
	TRACE2("tls: ready", f->tls != 0L, 0);
	memset(seed, 0, sizeof(seed));
	return f->tls && set_identity(f);
}

/*
 * Send what TLS wants sent. A server that is done may have closed its
 * side, and then sending fails while its last words still wait to be
 * read. So a failure only means: stop sending, and read on. The way the
 * connection ends says what happened.
 */
static void
flush_tls(GopherState *gs, SmolFetch *f)
{
	const unsigned char *p;
	size_t n;

	while ((p = stls_pending(f->tls, &n)) != 0L && n > 0) {
		if (n > 4096)
			n = 4096;
		if (!f->send_dead &&
		    conn_send(&gs->conn, (char *)p, (short)n) != noErr)
			f->send_dead = true;
		stls_sent(f->tls, n);
	}
}

/* The handshake is done: is this the server we met before? */
static void
check_cert(GopherState *gs, SmolFetch *f)
{
	switch (tofu_check(f->url.host, f->url.port,
	    stls_cert_sha256(f->tls))) {
	case TOFU_UNSURE:
		f->cert_unsure = true;
		f->ask = SMOL_ASK_CERT;
		return;
	case TOFU_CHANGED:
		f->cert_unsure = false;
		f->ask = SMOL_ASK_CERT;
		return;
	case TOFU_NOMEM:
		smol_fail(gs, "Not enough memory to check this server", 0L);
		return;
	case TOFU_UNSAVED:
		f->cert_unsaved = true;
		break;
	case TOFU_NEW:
		f->cert_new = true;
		break;
	}
	/* The list of known sites forgets, an identity doesn't */
	if (other_server(f)) {
		f->cert_unsure = false;
		f->ask = SMOL_ASK_CERT;
		return;
	}
	f->cert_ok = true;
}

static Boolean
tls_failed(GopherState *gs, SmolFetch *f)
{
	static char why[80];

	if (f->cancelled)
		return false;           /* main.c cancels the load */
	strncpy(why, stls_error_text(f->tls), sizeof(why) - 1);
	if (stls_error(f->tls) == STLS_ERR_TRUNCATED)
		return finish(gs, f, true);
	smol_fail(gs, "The secure connection failed", why);
	return true;
}

/* Move bytes between the connection, TLS and the page */
static Boolean
pump_tls(GopherState *gs, SmolFetch *f)
{
	Connection *c = &gs->conn;
	Boolean changed = false;
	Boolean closed = (c->state != CONN_STATE_RECEIVING);
	size_t n;
	short st, len;

	for (;;) {
		/* No goodbye once it is over: MacTCP would wait for the
		 * server to confirm it */
		st = stls_state(f->tls);
		if (!closed && (st == STLS_HANDSHAKE || st == STLS_READY))
			flush_tls(gs, f);

		if (st == STLS_RETRY_TLS12) {
			f->tls_flags |= STLS_FLAG_TLS12;
			say(f, "Trying an older handshake\311", 0L);
			if (!connect_to(gs, f)) {
				smol_fail(gs, "Could not connect", 0L);
				return true;
			}
			return changed;
		}

		if (st == STLS_READY && f->phase == PH_SECURE) {
			if (!f->cert_ok) {
				check_cert(gs, f);
				if (!gs->receiving)
					return true;
				if (f->ask)
					return changed;
			}
			if (other_server(f) && !f->id_retry &&
			    stls_identity_state(f->tls) == STLS_ID_WITHHELD) {
				f->id_retry = true;
				say(f, "Connecting again as %.31s\311",
				    f->id_name);
				if (!connect_to(gs, f)) {
					smol_fail(gs, "Could not connect",
					    0L);
					return true;
				}
				return changed;
			}
			/* The whole request fits in one write or fails */
			len = smol_request(f->req, sizeof(f->req), &f->url);
			for (n = 0; n < (size_t)len; ) {
				size_t w = stls_write(f->tls, f->req + n,
				    len - n);

				if (w > 0)
					flush_tls(gs, f);
				if (w == 0 || f->send_dead) {
					smol_fail(gs, "The server hung up",
					    0L);
					return true;
				}
				n += w;
			}
			f->phase = PH_HEADER;
			say(f, "Waiting for %.50s\311", f->url.host);
			continue;
		}

		/* Readable text first: it may still hold back input */
		while (f->phase >= PH_HEADER) {
			if (f->plain_off >= f->plain_len) {
				f->plain_off = 0;
				f->plain_len = (short)stls_read(f->tls,
				    f->plain, sizeof(f->plain));
				if (f->plain_len == 0)
					break;
			}
			f->plain_off += consume(gs, f,
			    f->plain + f->plain_off,
			    f->plain_len - f->plain_off, &changed);
			if (!flowing(gs, f) || !f->tls)
				return changed;
		}

		if (st == STLS_ERROR)
			return tls_failed(gs, f);
		if (st == STLS_CLOSED)
			return finish(gs, f, false);

		if (f->in_off < c->read_len) {
			n = stls_feed(f->tls, (unsigned char *)c->read_buf +
			    f->in_off, c->read_len - f->in_off);
			f->in_off += (short)n;
			/* Our own arithmetic is not the server's delay */
			c->start_tick = TickCount();
			if (n == 0 && stls_state(f->tls) == st) {
				smol_fail(gs, "The secure connection stalled",
				    0L);
				return true;
			}
			continue;
		}
		if (closed && !f->tls_eof) {
			f->tls_eof = true;
			stls_eof(f->tls);
			continue;
		}
		if (closed)
			return finish(gs, f, true);
		return changed;
	}
}
#endif /* GEOMYS_GEMINI */

/* ---- The event loop's part ---- */

/* geomys://home: gemtext from our own resource fork */
static Boolean
load_local(GopherState *gs, SmolFetch *f)
{
	Handle h = GetResource('TEXT', TEXT_HOME_ID);

	if (!h || !commit(gs, f, SMOL_BODY_GEMTEXT)) {
		smol_fail(gs, "Not enough memory", 0L);
		return true;
	}
	TRACE2("home: size", GetHandleSize(h), 0);
	HNoPurge(h);
	HLock(h);
	smol_doc_feed(&f->doc, *h, GetHandleSize(h));
	HUnlock(h);
	HPurge(h);
	TRACE2("home: rows", gs->item_count, 0);
	return finish(gs, f, false);
}

Boolean
smol_idle(GopherState *gs)
{
	SmolFetch *f = gs->smol;
	Connection *c = &gs->conn;
	Boolean changed = false;
	short r;

	if (f->ask || f->cancelled)
		return false;
#ifndef GEOMYS_GEMINI
	if (f->is_error) {
		gs->receiving = false;
		return true;
	}
#endif

	if (f->phase == PH_LOCAL)
		return load_local(gs, f);

	if (c->state == CONN_STATE_OPENING) {
#ifdef GEOMYS_GEMINI
		/* The key pair takes a while; make it while the
		 * connection opens */
		if (f->url.type == SMOL_GEMINI && !f->tls) {
			if (!begin_tls(f) && !f->cancelled) {
				smol_fail(gs, "Not enough memory for a "
				    "secure connection", 0L);
				return true;
			}
			if (f->cancelled)
				return false;
			c->connect_start_tick = TickCount();
		}
#endif
		r = conn_connect_poll(c);
		if (r == 1)
			return false;
		if (r < 0) {
			c->timed_out = false;
			smol_fail(gs, "Could not connect", 0L);
			return true;
		}
#ifdef GEOMYS_GEMINI
		if (f->tls) {
			TRACE("tls: connected, handshake");
			f->phase = PH_SECURE;
			say(f, "Securing the connection\311", 0L);
			return false;
		}
#endif
		f->phase = PH_SEND;
	}

	if (f->phase == PH_SEND) {
		/* Whatever led here: Gemini never goes out in the clear */
		if (f->url.type == SMOL_GEMINI) {
			smol_fail(gs, "No secure connection", 0L);
			return true;
		}
		r = smol_request(f->req, sizeof(f->req), &f->url);
		if (r <= 0 || conn_send(c, f->req, r) != noErr) {
			smol_fail(gs, "The server hung up", 0L);
			return true;
		}
		f->phase = PH_HEADER;
		say(f, "Waiting for %.50s\311", f->url.host);
		return false;
	}

	if (f->in_off >= c->read_len) {
		c->read_len = 0;
		f->in_off = 0;
		conn_idle(c);
#ifdef GEOMYS_GEMINI
		if (c->read_len > 0)
			entropy_time();
#endif
	}
	if (c->state == CONN_STATE_ERROR) {
		Boolean dl = false;

#ifdef GEOMYS_DOWNLOAD
		dl = (gs->page_type == PAGE_DOWNLOAD ||
		    gs->page_type == PAGE_IMAGE);
#endif
		if (!dl)
			c->timed_out = false;
		smol_fail(gs, f->phase == PH_BODY ?
		    "The server stopped answering" :
		    "The server took too long to answer", 0L);
		return true;
	}

#ifdef GEOMYS_GEMINI
	if (f->tls)
		return pump_tls(gs, f);
#endif

	while (f->in_off < c->read_len) {
		f->in_off += consume(gs, f, c->read_buf + f->in_off,
		    c->read_len - f->in_off, &changed);
		if (!flowing(gs, f))
			return changed;
	}
	if (c->state != CONN_STATE_RECEIVING)
		return finish(gs, f, false);
	return changed;
}
