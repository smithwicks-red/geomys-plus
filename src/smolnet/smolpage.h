/*
 * smolpage.h - loads Gemini, Finger, Spartan and Nex pages
 *
 * One SmolFetch hangs off a window's GopherState while such a page
 * loads. gopher.c hands over to smol_start() and smol_idle(); main.c
 * answers what needs the user (f->ask) and frees it with smol_end().
 *
 * The page on screen before is kept (page_type is PAGE_NONE meanwhile)
 * until the reply is known to be a page, so a cancel, a cancelled
 * question or a download can bring it back.
 */
#ifndef SMOLPAGE_H
#define SMOLPAGE_H

#include <Windows.h>
#include "smolnet.h"
#include "gopher.h"
#ifdef GEOMYS_GEMINI
#include "../tls/smol_tls.h"
#endif

/* Questions for the user. Loading waits until ask is 0 again. */
#define SMOL_ASK_NONE      0
#define SMOL_ASK_INPUT     1    /* f->meta is the prompt */
#define SMOL_ASK_REDIRECT  2    /* to another protocol: f->next */
#define SMOL_ASK_WEB       3    /* redirect we can't follow: f->meta */
#define SMOL_ASK_SAVE      4    /* body is a file: f->kind */
#define SMOL_ASK_CERT      5    /* the certificate changed */
#define SMOL_ASK_IDENT     6    /* wants to know who you are: f->status */

#define SMOL_MAX_REDIRECTS 5

typedef struct SmolFetch {
	SmolURL     url;            /* what is loading */
	SmolURL     next;
	WindowPtr   win;
	short       phase;
	short       ask;
	short       kind;           /* SMOL_BODY_* */
	short       status;         /* of the reply */
	short       prev_page;      /* page_type to go back to */
	short       redirects;
	Boolean     committed;      /* the old page is gone */
	Boolean     cancelled;      /* Cmd-. during a handshake */
	Boolean     is_error;       /* an error page, not worth caching */
	Boolean     secret;         /* typed text stays out of the URL */
	Boolean     early;          /* ended without a proper goodbye */
	Boolean     pushed;         /* main.c: owns the last history entry */
	short       home;           /* main.c: entry of the kept old page */
	Boolean     say_new;        /* say has news for the status bar */
	char        say[80];        /* progress, then the final status */
	char        title[80];      /* first heading */

	SmolLine    hdr;
	char        *meta;          /* points into hdr */
	short       in_off;         /* used up part of conn.read_buf */
#ifdef GEOMYS_GEMINI
	SmolTLS     *tls;
	short       tls_flags;
	Boolean     tls_eof;
	Boolean     send_dead;      /* the server stopped listening */
	Boolean     cert_ok;        /* checked, or accepted by the user */
	Boolean     cert_new;
	Boolean     cert_unsaved;
	Boolean     cert_unsure;    /* asking because our list is damaged */
	Boolean     id_retry;       /* connected again to show who we are */
	char        id_name[32];    /* identity for this address, or "" */
	unsigned char id_server[32]; /* and the server it is meant for */
	short       plain_len, plain_off;
	char        plain[1024];
#endif
	char        req[SMOL_REQ_MAX];
	SmolDoc     doc;
} SmolFetch;

/* Called by gopher_navigate() for our types. */
Boolean smol_start(GopherState *gs, const char *host, unsigned short port,
    char type, const char *selector);
/* Same page load, other address: after a redirect or an answer. A
 * failure becomes an error page. */
void smol_restart(GopherState *gs, const SmolURL *url);
/* Called by gopher_idle(). True when rows arrived or loading ended. */
Boolean smol_idle(GopherState *gs);
#ifdef GEOMYS_DOWNLOAD
/* The body goes to the file main.c opened (gs->dl_refnum) */
void smol_begin_file(GopherState *gs);
#endif
/* Free everything and, if nothing replaced it, restore the old page. */
void smol_end(GopherState *gs);
/* End the load with a page that says why. detail may be NULL. */
void smol_fail(GopherState *gs, const char *title, const char *detail);

#endif /* SMOLPAGE_H */
