/*
 * smolnet.h - Gemini, Finger, Spartan and Nex for Geomys+
 *
 * Pure C: no Toolbox, no network. URLs, requests, reply headers and an
 * incremental page parser that turns gemtext (or a Nex listing) into
 * rows. Everything takes data split at any byte.
 */
#ifndef SMOLNET_H
#define SMOLNET_H

/* Private item types. A protocol is a type, so a page is still (host,
 * port, type, selector) everywhere. Control characters can't be typed
 * in a URL, and gopher.c refuses them from a gopher server's menu. */
#define SMOL_GEMINI       '\021'
#define SMOL_FINGER       '\022'
#define SMOL_SPARTAN      '\023'
#define SMOL_NEX          '\024'
#define SMOL_SPARTAN_ASK  '\025'  /* spartan "=:" link: asks for text */

#define SMOL_HOME         '\026'  /* geomys://home, the built-in page */

#define smol_is_type(t)  ((t) >= SMOL_GEMINI && (t) <= SMOL_HOME)
#define SMOL_HOME_URL     "geomys://home"

#define SMOL_HOST_MAX      64
#define SMOL_SEL_MAX      256
#define SMOL_LINE_MAX    1100   /* a header or link line (URLs are <= 1024) */
#define SMOL_REQ_MAX      620   /* any request, data included */

/* Selector by type: gemini, spartan and nex keep the path (and ?query)
 * as sent on the wire; finger keeps the decoded user name. */
typedef struct {
	char            type;
	unsigned short  port;
	char            host[SMOL_HOST_MAX];
	char            selector[SMOL_SEL_MAX];
} SmolURL;

#define SMOL_OK         0
#define SMOL_E_SCHEME (-1)   /* well formed, but not a protocol of ours */
#define SMOL_E_BAD    (-2)
#define SMOL_E_LONG   (-3)

/* Parse any of our URLs, a bare host (gopher) or a bare user@host
 * (finger). A gopher selector is taken as it is, blanks at its end
 * included: use smol_trim() on what a user typed. */
/* Drop blanks at both ends, in place. */
void smol_trim(char *s);
short smol_parse(const char *uri, SmolURL *out);

/* Resolve a link found on a page. RFC 3986 section 5; fragments are
 * dropped. Unlike smol_parse, gopher selectors are %-decoded. */
short smol_resolve(const SmolURL *base, const char *ref, SmolURL *out);

/* Write the URL of a page. smol_parse() reads it back unchanged. */
void smol_build_uri(char *uri, short uri_size, const char *host,
    unsigned short port, char type, const char *selector);
const char *smol_scheme(char type);

/* Replace the query of a gemini or spartan selector with typed text,
 * %-encoded. text == NULL just removes it. 0 = too long. */
short smol_set_query(char *selector, short size, const char *text,
    short len);

/* A file name for saving: the last part of the path, decoded. */
void smol_file_name(const char *selector, char *name, short size);

/* The bytes to send for a page. Returns the length, 0 on error. */
short smol_request(char *buf, short size, const SmolURL *u);

/* ---- Reply header ---- */

typedef struct {
	short   len;
	char    done;
	char    line[SMOL_LINE_MAX];
} SmolLine;

void smol_line_init(SmolLine *l);
/* Eats bytes up to and including LF; CR LF is stripped. Sets *used.
 * Returns 1 = line complete, 0 = need more, -1 = line too long. */
short smol_line_feed(SmolLine *l, const char *p, short n, short *used);
/* Split "NN meta" (gemini) or "N meta" (spartan). *meta points into
 * line. Returns the status number or -1. */
short smol_header(char type, char *line, char **meta);

#define SMOL_BODY_GEMTEXT  0
#define SMOL_BODY_TEXT     1
#define SMOL_BODY_HTML     2
#define SMOL_BODY_IMAGE    3
#define SMOL_BODY_BINARY   4
#define SMOL_BODY_LISTING  5   /* nex directory */
short smol_mime_kind(const char *mime);   /* "" = text/gemini */
short smol_nex_kind(const char *path);    /* by file name */

/* Short, friendly text for a failed reply (not 1x, 2x or 3x). */
const char *smol_status_title(char type, short status);

/* ---- Page parser ---- */

#define SMOL_ROW_MAX  99    /* bytes in a row: GopherItem.display - 1 */

#define SMOL_STYLE_PLAIN   0
#define SMOL_STYLE_H1      1
#define SMOL_STYLE_H2      2
#define SMOL_STYLE_H3      3
#define SMOL_STYLE_QUOTE   4
#define SMOL_STYLE_PRE     5

/* One finished row. url is NULL for text, else the row is a link and
 * url->type its item type ('h' with "URL:..." for web links). text is
 * UTF-8 as received and is not NUL-terminated. */
typedef void (*SmolEmitProc)(void *ctx, short style, const SmolURL *url,
    const char *text, short len);

typedef struct {
	SmolEmitProc emit;
	void        *ctx;
	const SmolURL *base;        /* must outlive the parser */
	short       kind;           /* SMOL_BODY_GEMTEXT or _LISTING */
	short       width;          /* wrap width, same unit as cw */
	unsigned char cw[128];      /* ASCII character widths */
	short       bold;           /* extra width of a bold character */

	/* line state */
	char        state;
	char        pre;            /* inside ``` */
	char        first;          /* nothing parsed yet (BOM check) */
	char        esc;            /* inside an ANSI escape */
	char        skip_sp;        /* drop spaces here */
	char        style;
	char        link_due;       /* next row carries link_url */
	char        contin;         /* row continues a wrapped line */
	char        nowrap;
	char        pfx[4];
	short       pfx_len;

	/* current row */
	char        out[SMOL_ROW_MAX + 1];
	short       out_len;
	short       out_w;
	short       brk;            /* offset just after the last space */
	short       ind_len;        /* indent bytes on wrapped rows */
	char        indent[4];
	short       col;            /* columns, for tabs */

	SmolURL     link_url;
	short       buf_len;
	char        buf[SMOL_LINE_MAX];
} SmolDoc;

/* cw NULL = every character is 1 wide (width is then in columns).
 * Headings are drawn bold: set d->bold afterwards if that is wider. */
void smol_doc_init(SmolDoc *d, short kind, const SmolURL *base,
    short width, const unsigned char *cw, SmolEmitProc emit, void *ctx);
void smol_doc_feed(SmolDoc *d, const char *p, long n);
void smol_doc_finish(SmolDoc *d);   /* last line without a newline */

#endif /* SMOLNET_H */
