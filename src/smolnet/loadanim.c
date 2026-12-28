/*
 * loadanim.c - small ASCII-art "loading" animations, one per protocol.
 *
 * The first half is pure C (define LOADANIM_HOST to test it on the
 * host); the second half draws the frames with QuickDraw.
 */

#include "loadanim.h"

#define W LOADANIM_COLS
#define H LOADANIM_ROWS

typedef char Canvas[H][W + 1];

/* Loop length of each animation, in frames. */
static const unsigned char kFrames[LOADANIM_KINDS] = { 16, 62, 14, 24, 24, 36, 24 };

/* Rows each one uses. */
static const unsigned char kRows[LOADANIM_KINDS] = { 6, 10, 6, 5, 6, 10, 9 };

/* One pass: the hole dug, or everything gone past (2 to 4 seconds). */
static const unsigned char kPass[LOADANIM_KINDS] = { 16, 33, 14, 18, 24, 34, 24 };

/* ---- helpers ------------------------------------------------------ */

static void
put(Canvas c, short x, short y, char ch)
{
	if (x >= 0 && x < W && y >= 0 && y < H)
		c[y][x] = ch;
}

/* Draw text as is (spaces overwrite), clipped to the box. */
static void
text(Canvas c, short x, short y, const char *s)
{
	while (*s)
		put(c, x++, y, *s++);
}

/*
 * Draw a sprite. Spaces before the first and after the last mark of a
 * line are see-through; spaces inside the outline hide the background.
 */
static void
sprite(Canvas c, short x, short y, const char *const *rows, short n)
{
	short r, i, first, last;

	for (r = 0; r < n; r++) {
		const char *s = rows[r];

		first = -1;
		last = -1;
		for (i = 0; s[i]; i++) {
			if (s[i] != ' ') {
				if (first < 0)
					first = i;
				last = i;
			}
		}
		if (first < 0)
			continue;
		for (i = first; i <= last; i++)
			put(c, x + i, y + r, s[i]);
	}
}

/* Stars: x, y, phase. They twinkle every third frame. */
static void
stars(Canvas c, const unsigned char (*s)[3], short n, short f)
{
	static const char kTwinkle[4] = { '.', '+', '.', '*' };
	short i;

	for (i = 0; i < n; i++)
		put(c, s[i][0], s[i][1],
		    kTwinkle[((f / 3) + s[i][2]) & 3]);
}

/* ---- gopher -------------------------------------------------------- */

static const char *const kGopher[4] = {
	" ()_____()",
	" /  o o  \\",
	"( ==(@)== )",
	" \\__|_|__/"
};

static void
draw_gopher(Canvas c, short f)
{
	short phase = f & 3;
	short depth = f >> 2;             /* 0..3 */
	short i;

	/* ground, with the hole cut out of it */
	for (i = 0; i < W; i++)
		c[4][i] = '"';
	if (depth == 0) {
		text(c, 16, 4, "\\_______/");
	} else if (depth == 1) {
		text(c, 16, 4, "\\       /");
		text(c, 17, 5, "'---'");
	} else {
		text(c, 16, 4, "|       |");
		text(c, 16, 5, "\\_______/");
	}

	/* dirt pile grows on the far side */
	if (depth == 0) {
		text(c, 31, 3, ".:.");
	} else if (depth == 1) {
		text(c, 30, 3, ".:%:.");
	} else if (depth == 2) {
		text(c, 31, 2, ".:.");
		text(c, 29, 3, ".:%#%:.");
	} else {
		text(c, 31, 1, ".");
		text(c, 29, 2, ".:%%%:.");
		text(c, 27, 3, ".:%#%#%#%:.");
	}

	sprite(c, 2, 0, kGopher, 4);

	switch (phase) {
	case 0:                           /* shovel into the hole */
		text(c, 13, 2, "m_");
		text(c, 15, 3, "\\_");
		text(c, 17, 4, depth ? " \\_V " : "_\\V_");
		break;
	case 1:                           /* lift a load */
		text(c, 13, 2, "m=====\\%%/");
		text(c, 19, 1, ".:");
		break;
	case 2:                           /* toss it */
		text(c, 13, 2, "m__");
		text(c, 16, 1, "__\\_/");
		text(c, 22, 0, "%:*.");
		break;
	default:                          /* it lands on the pile */
		text(c, 13, 2, "m_");
		text(c, 15, 3, "\\_");
		text(c, 25, 0, ".  *:");
		text(c, 30, 1, depth == 3 ? ":%." : "'%:");
		break;
	}
}

/* ---- Gemini capsule ------------------------------------------------ */

/* White adapter section, dark re-entry cone with its two hatches, then
 * the stepped nose. Tilted, as if seen from another craft in orbit. */
static const char *const kCapsule[8] = {
	"                   __",
	"              _.--\\  \\",
	"      _..-:####\\  .\\-'",
	" _.-'\\##(]#(]###\\-'",
	"\\     \\#######:'",
	" \\ USA \\###:'",
	"  \\   _.\\'",
	"   '-'"
};

static void
draw_gemini(Canvas c, short f)
{
	static const unsigned char kStars[8][3] = {
		{ 3, 0, 0 }, { 14, 1, 2 }, { 27, 0, 1 }, { 37, 2, 3 },
		{ 2, 5, 1 }, { 33, 5, 0 }, { 20, 4, 2 }, { 10, 3, 3 }
	};
	/* One column a frame: a slow drift. Starts in view, climbs out at
	 * the top right, comes back at the lower left. */
	short x = (short)((26 + f) % 62) - 21;
	short y = (short)((40 - x) / 12) - 1;

	stars(c, kStars, 8, f >> 1);

	/* the edge of the Earth */
	text(c, 12, 8, "__..--------..__");
	text(c, 3, 9, "__..--''");
	text(c, 29, 9, "''--..__");

	sprite(c, x, y, kCapsule, 8);
}

/* ---- pointing finger ----------------------------------------------- */

static const char *const kHand[6] = {
	" __  _____",
	"|  |/     '------------.",
	"|()|       ____________)",
	"|  |      (____)",
	"|  |      (___)",
	"|__|\\.____(__)"
};

static void
draw_finger(Canvas c, short f)
{
	short x = (short)(5 + f * 5) - 22;      /* in from the left */
	short jit = f & 1;

	text(c, x - 11 + jit, 1, "--- - ---");
	text(c, x - 14 + jit * 2, 2, "======  ====");
	text(c, x - 9 - jit, 3, "-  - --");
	text(c, x - 12 + jit, 4, "==== ====");
	sprite(c, x, 0, kHand, 6);
}

/* ---- Spartan: a sword ---------------------------------------------- */

static const char *const kSword[5] = {
	"        /\\",
	"        ||_______________________",
	" (@)####||-----------------------'>",
	"        ||'''''''''''''''''''''''",
	"        \\/"
};

static void
draw_spartan(Canvas c, short f)
{
	short x = (short)(12 + f * 2);    /* the glint, sliding to the tip */
	short odd = f & 1;

	sprite(c, 2, 0, kSword, 5);
	if (x < 34) {
		put(c, x, 0, odd ? '\'' : '|');
		put(c, x - 1, 1, '-');
		put(c, x, 1, odd ? '*' : '+');
		put(c, x + 1, 1, '-');
		put(c, x, 2, odd ? '.' : '|');
	} else if (x < 44) {
		put(c, 37, 1, odd ? '|' : '.');
		put(c, 38, 2, odd ? '*' : '-');
		put(c, 37, 3, odd ? '|' : '\'');
	}
}

/* ---- night train --------------------------------------------------- */

static const char *const kTrain[3] = {
	" ________   ________   ___   _||_",
	"| [] [] [] | [] [] [] | |[]|_|    \\",
	"|__________|=|__________|=|________|_\\"
};

static const char *const kWheels[2] = {
	" 'o'    'o'   'o'    'o'    (O)--(O) \\\\",
	" 'O'    'O'   'O'    'O'    (o)==(o) \\\\"
};

static void
draw_nex(Canvas c, short f)
{
	static const unsigned char kStars[7][3] = {
		{ 2, 0, 0 }, { 11, 1, 2 }, { 18, 0, 1 }, { 25, 1, 3 },
		{ 31, 0, 2 }, { 6, 2, 1 }, { 38, 2, 0 }
	};
	short x = (short)(3 + f * 3) - 36;      /* in from the left */
	short puff = f % 3;

	stars(c, kStars, 7, f);
	text(c, 34, 0, "_");
	text(c, 33, 1, "(_(");

	/* smoke drifts back from the funnel */
	put(c, x + 30 - puff, 1, 'o');
	put(c, x + 26 - puff, 0 + (puff == 0), 'O');
	text(c, x + 20 - puff, 0, "(  )");
	text(c, x + 14 - puff, 0, puff == 1 ? ". '" : "' .");

	sprite(c, x, 2, kTrain, 3);
	sprite(c, x, 5, &kWheels[f & 1], 1);
}

/* ---- Smithwicks theme: a pint being poured ------------------------- */

static const char *const kPint[8] = {
	"|          |",
	"|          |",
	"(          )",
	" \\        /",
	"  |      |",
	"  |      |",
	"  |      |",
	"  |______|"
};

/* First column and width of the inside, for each of those rows */
static const unsigned char kInside[8][2] = {
	{ 1, 10 }, { 1, 10 }, { 1, 10 }, { 2, 8 },
	{ 3, 6 }, { 3, 6 }, { 3, 6 }, { 3, 6 }
};

static void
draw_pint(Canvas c, short f)
{
	static const char kFoam[4] = { 'o', 'O', 'o', '0' };
	/* 0..14: beer rises to row 2; 15..: the head settles */
	short beer = f < 24 ? (short)(7 - f / 4) : 1;   /* top row of beer */
	short foam = f < 4 ? 0 : f < 12 ? 1 : 2;        /* rows of head */
	short x = 14, y = 2;
	short r, i;

	if (beer < 2)
		beer = 2;
	sprite(c, x, y, kPint, 8);

	for (r = 0; r < 8; r++) {
		short l = x + kInside[r][0], w = kInside[r][1];

		for (i = 0; i < w; i++) {
			if (r >= beer && r < 7) {
				/* bubbles rise one row every other frame */
				short b = (short)((i * 5 + r + f / 2) % 11);

				put(c, l + i, y + r,
				    b == 0 ? 'o' : b == 4 ? '.' : ':');
			} else if (r < beer && r >= beer - foam) {
				put(c, l + i, y + r, kFoam[(i * 3 + r +
				    (f < 26 ? f / 2 : 0)) & 3]);
			}
		}
	}
	if (f >= 24) {
		/* the crown, just over the rim */
		for (i = 0; i < 8; i++)
			put(c, x + 2 + i, y - 1, i & 1 ? 'o' : '_');
		text(c, x + 1, y - 1, "(");
		text(c, x + 10, y - 1, ")");
		if (f >= 27) {
			text(c, 7, 3, "\\ | /");
			text(c, 28, 3, "\\ | /");
			text(c, 5, 5, "-- *");
			text(c, 31, 5, "* --");
		}
		return;
	}
	/* tap and stream */
	text(c, x + 3, 0, "[____]=");
	for (r = 1; r < y + beer - foam; r++)
		text(c, x + 5, r, (r + f) & 1 ? "||" : "|:");
}

/* ---- Claude theme: a twinkling star -------------------------------- */

static void
draw_star(Canvas c, short f)
{
	/* it swells, glitters and draws in again */
	static const unsigned char kSize[12] = {
		0, 1, 2, 3, 4, 4, 4, 4, 3, 2, 1, 0
	};
	static const unsigned char kSparks[6][3] = {
		{ 5, 1, 0 }, { 33, 2, 2 }, { 9, 7, 3 }, { 30, 7, 1 },
		{ 2, 4, 2 }, { 37, 5, 0 }
	};
	short n = kSize[f % 12];
	short turn = (f / 12) & 1;        /* odd beats lean on the diagonals */
	short straight = turn ? (short)(n - 1) : n;
	short slant = turn ? n : (short)(n - 1);
	short cx = 20, cy = 4;
	short i;

	stars(c, kSparks, 6, f);
	for (i = 1; i <= straight; i++) {
		put(c, cx, cy - i, '|');
		put(c, cx, cy + i, '|');
	}
	for (i = 1; i <= straight * 2; i++) {
		put(c, cx - i, cy, '-');
		put(c, cx + i, cy, '-');
	}
	for (i = 1; i <= slant; i++) {
		short dx = (short)(i * 3 / 2);

		put(c, cx - dx, cy - i, '\\');
		put(c, cx + dx, cy - i, '/');
		put(c, cx - dx, cy + i, '/');
		put(c, cx + dx, cy + i, '\\');
	}
	put(c, cx, cy, n > 1 ? '*' : n ? '+' : '.');
}

/* ---- surprises ----------------------------------------------------- */

/*
 * A theme can have a picture of its own, and it stays a surprise: about
 * one load in five, never two close together, never too long away.
 */
#define SURPRISE_REST   2       /* plain loads after each one, at least */
#define SURPRISE_ODDS   3       /* then one chance in this many */
#define SURPRISE_MOST   8       /* and by the ninth load, for certain */

static short g_since;           /* plain loads since the last surprise */

void
loadanim_surprise_next(void)
{
	g_since = SURPRISE_MOST;
}

short
loadanim_pick(short kind, short special, unsigned long dice)
{
	if (special < 0)
		return kind;
	if (g_since >= SURPRISE_MOST ||
	    (g_since >= SURPRISE_REST &&
	    (dice ^ (dice >> 4)) % SURPRISE_ODDS == 0)) {
		g_since = 0;
		return special;
	}
	g_since++;
	return kind;
}

/* ---- frame --------------------------------------------------------- */

short
loadanim_frames(short kind)
{
	if (kind < 0 || kind >= LOADANIM_KINDS)
		kind = LOADANIM_GOPHER;
	return kFrames[kind];
}

short
loadanim_pass(short kind)
{
	if (kind < 0 || kind >= LOADANIM_KINDS)
		kind = LOADANIM_GOPHER;
	return kPass[kind];
}

short
loadanim_rows(short kind)
{
	if (kind < 0 || kind >= LOADANIM_KINDS)
		kind = LOADANIM_GOPHER;
	return kRows[kind];
}

void
loadanim_frame(short kind, short frame, char rows[H][W + 1])
{
	short r, i, f;

	for (r = 0; r < H; r++) {
		for (i = 0; i < W; i++)
			rows[r][i] = ' ';
		rows[r][W] = '\0';
	}

	f = (short)((unsigned short)frame %
	    (unsigned short)loadanim_frames(kind));

	switch (kind) {
	case LOADANIM_GEMINI:
		draw_gemini(rows, f);
		break;
	case LOADANIM_FINGER:
		draw_finger(rows, f);
		break;
	case LOADANIM_SPARTAN:
		draw_spartan(rows, f);
		break;
	case LOADANIM_PINT:
		draw_pint(rows, f);
		break;
	case LOADANIM_STAR:
		draw_star(rows, f);
		break;
	case LOADANIM_NEX:
		draw_nex(rows, f);
		break;
	default:
		draw_gopher(rows, f);
		break;
	}
}

#ifndef LOADANIM_HOST

/* ---- Mac drawing --------------------------------------------------- */

#include <Quickdraw.h>
#include <Windows.h>
#include <Events.h>
#include <Multiverse.h>
#include <string.h>

#include "../browser.h"
#include "../content.h"      /* SCROLLBAR_WIDTH */
#include "../color.h"
#include "../theme.h"

#define SLOTS        8
#define FRAME_TICKS  7       /* 60/7 = about 8.5 frames a second */
#define MONACO       4
#define PAD_H        8
#define PAD_V        5

typedef struct {
	WindowPtr     win;       /* 0L = free */
	short         kind;
	short         frame;
	short         shown;     /* frames so far, up to one pass */
	unsigned long start;     /* TickCount of the first frame */
	unsigned long last;      /* TickCount of the current frame */
	Rect          box;       /* where it was drawn last */
	Boolean       drawn;
	Boolean       hold;      /* a finished page waits behind it */
} Slot;

static Slot      g_slot[SLOTS];
static RgnHandle g_saved_clip;          /* made once, then reused */

static const char *const kCaption[LOADANIM_KINDS] = {
	"Digging...", "In orbit...", "Pointing...",
	"En garde...", "All aboard...",
	"Pouring...", "Thinking..."
};

static Slot *
find_slot(WindowPtr win)
{
	short i;

	for (i = 0; i < SLOTS; i++)
		if (g_slot[i].win == win)
			return &g_slot[i];
	return 0L;
}

/* InvalRect the box, if it was ever drawn. */
static void
forget_box(Slot *s)
{
	GrafPtr save;

	if (!s->drawn)
		return;
	GetPort(&save);
	SetPort(s->win);
	InvalRect(&s->box);
	SetPort(save);
	s->drawn = false;
}

/* Paint one margin strip in the background colour. */
static void
fill_strip(short l, short t, short r, short b, Boolean inverted)
{
	Rect q;

	SetRect(&q, l, t, r, b);
	if (inverted)
		PaintRect(&q);
	else
		EraseRect(&q);
}

static void
draw_slot(Slot *s)
{
	char rows[H][W + 1];
	char caption[W];
	GrafPtr save;
	GrafPtr port = (GrafPtr)s->win;
	PenState pen;
	FontInfo info;
	Rect area, box;
	short font, size, mode;
	Style face;
	short cw, lh, tw, th, x, y, i, len, nrows;
	Boolean inverted = false;
#ifdef GEOMYS_COLOR
	RGBColor fore, back;
#endif

	if (!s->win || !((WindowPeek)s->win)->visible)
		return;
	if (!g_saved_clip) {
		g_saved_clip = NewRgn();
		if (!g_saved_clip)
			return;
	}

	GetPort(&save);
	SetPort(s->win);
	font = port->txFont;
	face = port->txFace;
	mode = port->txMode;
	size = port->txSize;
	GetPenState(&pen);

	TextFont(MONACO);
	TextSize(9);
	TextFace(0);
	GetFontInfo(&info);
	cw = CharWidth('M');
	lh = info.ascent + info.descent;
	tw = cw * W;
	nrows = loadanim_rows(s->kind);
	th = lh * (nrows + 1);              /* art plus caption */

	browser_get_content_rect(s->win, &area);
	area.right -= SCROLLBAR_WIDTH;

	if (area.right - area.left < tw + 2 * PAD_H ||
	    area.bottom - area.top < th + 2 * PAD_V) {
		forget_box(s);
	} else {
		box.left = area.left +
		    (area.right - area.left - tw - 2 * PAD_H) / 2;
		box.top = area.top +
		    (area.bottom - area.top - th - 2 * PAD_V) / 2;
		box.right = box.left + tw + 2 * PAD_H;
		box.bottom = box.top + th + 2 * PAD_V;

		/* the window was resized: clean up the old place */
		if (s->drawn && !EqualRect(&box, &s->box))
			forget_box(s);
		s->box = box;
		s->drawn = true;

		GetClip(g_saved_clip);
		ClipRect(&box);
		PenNormal();
#ifdef GEOMYS_COLOR
		if (g_has_color_qd) {
			RGBColor fg = { 0, 0, 0 };
			RGBColor bg = { 0xFFFF, 0xFFFF, 0xFFFF };
#ifdef GEOMYS_THEMES
			const ThemeColors *t = theme_current();

			if (t) {
				fg.red = (unsigned short)t->text.r * 257;
				fg.green = (unsigned short)t->text.g * 257;
				fg.blue = (unsigned short)t->text.b * 257;
				bg.red = (unsigned short)t->bg.r * 257;
				bg.green = (unsigned short)t->bg.g * 257;
				bg.blue = (unsigned short)t->bg.b * 257;
			}
#endif
			GetForeColor(&fore);
			GetBackColor(&back);
			RGBForeColor(&fg);
			RGBBackColor(&bg);
		} else
#endif
		{
#ifdef GEOMYS_THEMES
			inverted = theme_is_dark() ? true : false;
#endif
		}
		TextMode(inverted ? notSrcCopy : srcCopy);

		/* Only the margins are filled; the text rows paint their
		 * own background, so nothing flickers. */
		x = box.left + PAD_H;
		y = box.top + PAD_V;
		fill_strip(box.left, box.top, box.right, y, inverted);
		fill_strip(box.left, y + th, box.right, box.bottom,
		    inverted);
		fill_strip(box.left, y, x, y + th, inverted);
		fill_strip(x + tw, y, box.right, y + th, inverted);
		if (inverted)
			PenMode(patBic);
		FrameRect(&box);

		loadanim_frame(s->kind, s->frame, rows);
		for (i = 0; i < nrows; i++) {
			MoveTo(x, y + i * lh + info.ascent);
			DrawText(rows[i], 0, W);
		}
		memset(caption, ' ', W);
		len = strlen(kCaption[s->kind]);
		memcpy(caption + (W - len) / 2, kCaption[s->kind], len);
		MoveTo(x, y + nrows * lh + info.ascent);
		DrawText(caption, 0, W);

#ifdef GEOMYS_COLOR
		if (g_has_color_qd) {
			RGBForeColor(&fore);
			RGBBackColor(&back);
		}
#endif
		SetClip(g_saved_clip);
	}

	SetPenState(&pen);
	TextFont(font);
	TextSize(size);
	TextFace(face);
	TextMode(mode);
	SetPort(save);
#ifdef GEOMYS_THEMES
	/* theme.c caches the last colour it set */
	theme_reset_cache();
#endif
}

void
loadanim_start(WindowPtr win, short kind)
{
	Slot *s;

	if (!win)
		return;
	if (kind < 0 || kind >= LOADANIM_KINDS)
		kind = LOADANIM_GOPHER;
	s = find_slot(win);
	if (!s) {
		s = find_slot(0L);
		if (!s)
			return;
		s->win = win;
		s->drawn = false;
	}
	s->kind = kind;
	s->frame = 0;
	s->shown = 1;
	s->hold = false;
	s->start = s->last = TickCount();
	draw_slot(s);
}

/* Has it been round once? On a Mac too slow for the frame rate, twice
 * the time it should take is enough. */
static Boolean
pass_done(const Slot *s)
{
	short pass = loadanim_pass(s->kind);

	return s->shown > pass ||
	    TickCount() - s->start >= (unsigned long)pass * FRAME_TICKS * 2;
}

void
loadanim_tick(WindowPtr win)
{
	Slot *s;
	unsigned long now;

	if (!win || !(s = find_slot(win)))
		return;
	now = TickCount();
	if (now - s->last < FRAME_TICKS)
		return;
	/* keep the beat, unless it is lost anyway */
	if (now - s->last < 2 * FRAME_TICKS)
		s->last += FRAME_TICKS;
	else
		s->last = now;
	if (s->shown <= loadanim_pass(s->kind))
		s->shown++;
	if (s->hold && pass_done(s)) {
		loadanim_stop(win);
		return;
	}
	s->frame = (s->frame + 1) % loadanim_frames(s->kind);
	draw_slot(s);
}

void
loadanim_stop(WindowPtr win)
{
	Slot *s;

	if (!win || !(s = find_slot(win)))
		return;
	if (s->hold) {
		/* the page behind has not been drawn at all */
		GrafPtr save;
		Rect r;

		GetPort(&save);
		SetPort(win);
		browser_get_content_rect(win, &r);
		InvalRect(&r);
		SetPort(save);
		s->hold = false;
		s->drawn = false;
	}
	forget_box(s);
	s->win = 0L;
}

void
loadanim_release(WindowPtr win)
{
	Slot *s;

	if (!win || !(s = find_slot(win)))
		return;
	/* nothing to wait for if the window is too small for it */
	if (!s->drawn || pass_done(s))
		loadanim_stop(win);
	else
		s->hold = true;
}

Boolean
loadanim_holding(WindowPtr win)
{
	Slot *s;

	return win && (s = find_slot(win)) != 0L && s->hold;
}

Boolean
loadanim_active(WindowPtr win)
{
	return win && find_slot(win) != 0L;
}

void
loadanim_draw(WindowPtr win)
{
	Slot *s;

	if (win && (s = find_slot(win)))
		draw_slot(s);
}

#endif /* LOADANIM_HOST */
