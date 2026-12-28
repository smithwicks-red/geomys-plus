/*
 * loadanim.h - small ASCII-art "loading" animations, one per protocol.
 */
#ifndef LOADANIM_H
#define LOADANIM_H

#define LOADANIM_GOPHER   0   /* gopher digging */
#define LOADANIM_GEMINI   1   /* Gemini capsule adrift in orbit */
#define LOADANIM_FINGER   2   /* pointing hand zooming past */
#define LOADANIM_SPARTAN  3   /* a sword, light glinting off it */
#define LOADANIM_NEX      4   /* night express train */

/* Surprises that belong to a theme */
#define LOADANIM_PINT     5   /* Smithwicks: a pint being poured */
#define LOADANIM_STAR     6   /* Claude: a twinkling star */
#define LOADANIM_KINDS    7

/* Pure part (host-testable, no Toolbox): the text of one frame. */
#define LOADANIM_ROWS    10   /* tallest kind; see loadanim_rows() */
#define LOADANIM_COLS    40
/* Fills rows with NUL-terminated 7-bit strings, space padded to
 * LOADANIM_COLS. frame counts up from 0 and wraps by itself. */
void loadanim_frame(short kind, short frame,
    char rows[LOADANIM_ROWS][LOADANIM_COLS + 1]);
/* Rows a kind really uses (the rest are blank), and its loop length. */
short loadanim_rows(short kind);
short loadanim_frames(short kind);
/* Frames of one pass: what a page waits for before it shows. */
short loadanim_pass(short kind);

/* Which picture for this load: kind, or now and then the theme's special
 * one (-1: it has none). dice is any number that changes, as TickCount. */
short loadanim_pick(short kind, short special, unsigned long dice);
/* The next pick is the special one: a theme was just chosen. */
void loadanim_surprise_next(void);

#ifndef LOADANIM_HOST
#include <Windows.h>
/* Mac part. One animation per window; a slot is keyed by the window. */
void loadanim_start(WindowPtr win, short kind);
/* Cheap; call from the idle loop and the TLS yield hook. Draws only
 * when a new frame is due and only for a visible window. */
void loadanim_tick(WindowPtr win);
/* Stops and InvalRects the area it used. Safe when not running. */
void loadanim_stop(WindowPtr win);
Boolean loadanim_active(WindowPtr win);
/* The page is ready. Stops now if one pass has been shown; if not, the
 * window is "holding": the page stays hidden (content_draw knows) until
 * loadanim_tick ends the pass, or until loadanim_stop. */
void loadanim_release(WindowPtr win);
Boolean loadanim_holding(WindowPtr win);
/* Redraw the current frame inside an update event. */
void loadanim_draw(WindowPtr win);
#endif

#endif
