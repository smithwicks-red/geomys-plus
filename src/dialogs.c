/*
 * dialogs.c - Dialog management for Geomys
 */

#include <Quickdraw.h>
#include <Fonts.h>
#include <Events.h>
#include <Windows.h>
#include <Menus.h>
#include <Dialogs.h>
#include <Memory.h>
#include <ToolUtils.h>
#include <Resources.h>
#include <Gestalt.h>
#include <string.h>
#include <stdio.h>

#include "main.h"
#include "dialogs.h"
#include "macutil.h"
#include "sysutil.h"
#include "color.h"
#ifdef GEOMYS_TALKIP
#include "talkip.h"
#endif

/* ---- Status window UI ---- */

/* Status window dimensions (centered on 512x342 screen) */
#define STATUS_WIN_W   320
#define STATUS_WIN_H    40

WindowPtr
conn_status_show(const char *msg)
{
	WindowPtr w;
	Rect r;
	Rect scr;
	short scr_w, scr_h;
	Str255 title;
	GrafPtr save;
	Str255 ps;
	short len;

	scr = qd.screenBits.bounds;
	scr_w = scr.right - scr.left;
	scr_h = scr.bottom - scr.top;
	SetRect(&r,
	    scr.left + (scr_w - STATUS_WIN_W) / 2,
	    scr.top + (scr_h - STATUS_WIN_H) / 2 + 20,
	    scr.left + (scr_w + STATUS_WIN_W) / 2,
	    scr.top + (scr_h + STATUS_WIN_H) / 2 + 20);
	title[0] = 0;
	w = NewWindow(0L, &r, title, true, dBoxProc,
	    (WindowPtr)-1L, false, 0L);
	if (w) {
		Rect clip_r;

		GetPort(&save);
		SetPort(w);
		TextFont(0);   /* Chicago */
		TextSize(12);
		SetRect(&clip_r, 0, 0, STATUS_WIN_W, STATUS_WIN_H);
		ClipRect(&clip_r);
		len = strlen(msg);
		if (len > 255) len = 255;
		ps[0] = len;
		memcpy(ps + 1, msg, len);
		MoveTo(10, 26);
		DrawString(ps);
		SetPort(save);
	}
	return w;
}

void
conn_status_update(WindowPtr w, const char *msg)
{
	GrafPtr save;
	Rect r;
	Str255 ps;
	short len;

	if (!w) return;
	GetPort(&save);
	SetPort(w);
	SetRect(&r, 0, 0, STATUS_WIN_W, STATUS_WIN_H);
	ClipRect(&r);
	EraseRect(&r);
	len = strlen(msg);
	if (len > 255) len = 255;
	ps[0] = len;
	memcpy(ps + 1, msg, len);
	MoveTo(10, 26);
	DrawString(ps);
	SetPort(save);
}

void
conn_status_close(WindowPtr w)
{
	if (w)
		DisposeWindow(w);
}

/* ---- Default button outline ---- */

/* Draw a 3-pixel rounded rect outline around the default button (item 1) */
pascal void
draw_default_button(WindowPtr dlg, short item)
{
	short item_type;
	Handle item_h;
	Rect item_rect, outline_r;

	(void)item;  /* unused - always outline item 1 */
	GetDialogItem((DialogPtr)dlg, 1, &item_type, &item_h, &item_rect);
	outline_r = item_rect;
	InsetRect(&outline_r, -4, -4);
	PenSize(3, 3);
	FrameRoundRect(&outline_r, 16, 16);
	PenNormal();
}

/* Register the default button outline UserItem in a dialog */
void
setup_default_button_outline(DialogPtr dlg, short outline_item)
{
	short item_type;
	Handle item_h;
	Rect item_rect;

	GetDialogItem(dlg, outline_item, &item_type, &item_h, &item_rect);
	SetDialogItem(dlg, outline_item, userItem,
	    (Handle)draw_default_button, &item_rect);
}

/* ---- HIG-appropriate modal dialog proc ---- */

/*
 * Return the correct window proc for modal dialogs:
 *   System 6:  dBoxProc      (plain box, no title bar)
 *   System 7+: movableDBoxProc (movable modal with title bar)
 */
short
modal_dialog_proc(void)
{
	static short proc = -1;
	long sysver;

	if (proc < 0) {
		proc = dBoxProc;
		if (TrapAvailable(_GestaltDispatch) &&
		    Gestalt(gestaltSystemVersion, &sysver) == noErr &&
		    sysver >= 0x0700)
			proc = movableDBoxProc;
	}
	return proc;
}

/*
 * Load a modal dialog from a DLOG resource, patching the procID
 * to match the running system's HIG convention.
 * Resources are defined as dBoxProc (System 6 baseline); on System 7+
 * the procID is patched to movableDBoxProc before creation.
 */
#define DLOG_PROCID_OFFSET 8  /* offset of procID in DLOG resource (after Rect) */

DialogPtr
get_modal_dialog(short dlog_id)
{
	Handle h;
	short target;
	DialogPtr dlg;

	target = modal_dialog_proc();

	h = GetResource('DLOG', dlog_id);
	if (h && target != dBoxProc) {
		HNoPurge(h);
		HLock(h);
		*(short *)(*h + DLOG_PROCID_OFFSET) = target;
	}

	dlg = GetNewDialog(dlog_id, 0L, (WindowPtr)-1L);

	/* Restore resource so reloads get the original value */
	if (h && target != dBoxProc) {
		*(short *)(*h + DLOG_PROCID_OFFSET) = dBoxProc;
		HUnlock(h);
		HPurge(h);
	}

	return dlg;
}

/* ---- Dialog centering ---- */

/*
 * Center a dialog on the main screen.
 * Works on both System 6 (screenBits) and System 7+.
 */
void
center_dialog_on_screen(DialogPtr dlg)
{
	Rect dlg_r, scr;
	short w, h, left, top;

	dlg_r = ((WindowPtr)dlg)->portRect;
	w = dlg_r.right - dlg_r.left;
	h = dlg_r.bottom - dlg_r.top;

	scr = qd.screenBits.bounds;
	/* Account for menu bar (~20px) */
	scr.top += 20;

	left = scr.left + (scr.right - scr.left - w) / 2;
	top = scr.top + (scr.bottom - scr.top - h) / 3;  /* 1/3 from top */

	MoveWindow((WindowPtr)dlg, left, top, false);
	ShowWindow((WindowPtr)dlg);
}

/* ---- Standard dialog filter ---- */

/*
 * Dialog filter for Return=OK, Cmd+.=Cancel.
 * Also handles update events for windows behind movable modals.
 */
pascal Boolean
std_dlg_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
#ifdef GEOMYS_TALKIP
	/* the event loop isn't running behind a modal dialog; without
	 * this the MacIP lease expires after a few minutes */
	talkip_idle();
#endif

	/* Handle dragging of movableDBoxProc dialogs.
	 * Some System 7 ROMs don't have ModalDialog handle
	 * inDrag for movable modals — do it explicitly. */
	if (evt->what == mouseDown) {
		WindowPtr win;
		short part = FindWindow(evt->where, &win);

		if (part == inDrag && win == (WindowPtr)dlg) {
			Rect limit = qd.screenBits.bounds;

			InsetRect(&limit, 4, 4);
			DragWindow(win, evt->where, &limit);
			*item = 0;      /* not the last button again */
			return true;
		}
	}

	/* Handle update events for windows behind movable modals.
	 * Dispatches to handle_update() for full window redraw
	 * (chrome, content, scrollbar) instead of empty
	 * BeginUpdate/EndUpdate which would leave blank areas. */
	if (evt->what == updateEvt) {
		WindowPtr win = (WindowPtr)evt->message;

		if (win != (WindowPtr)dlg) {
			/* A background dialog window (e.g. the download
			 * progress dialog) must be serviced through the
			 * Dialog Manager.  Routing it to handle_update
			 * would EraseRect it — blanking the dialog
			 * permanently (P2-11).  Other windows (the
			 * browser window, clipboard) still go through
			 * handle_update. */
			if (((WindowPeek)win)->windowKind == dialogKind) {
				GrafPtr save;

				GetPort(&save);
				SetPort(win);
				BeginUpdate(win);
				UpdateDialog((DialogPtr)win, win->visRgn);
				EndUpdate(win);
				SetPort(save);
			} else {
				handle_update(evt);
			}
			/* P1-13: set a non-item so the caller's
			 * do-while(item != …) loop keeps going instead
			 * of reading uninitialized stack. */
			*item = 0;
			return true;
		}
	}

	if (evt->what == keyDown) {
		char key = evt->message & charCodeMask;
		if (key == '\r' || key == '\n' || key == 0x03) {
			*item = 1;  /* OK button */
			return true;
		}
		if ((evt->modifiers & cmdKey) && key == '.') {
			*item = 2;  /* Cancel button */
			return true;
		}
		if (key == 0x1B) {  /* Escape */
			*item = 2;
			return true;
		}
	}
	return false;
}

/* ---- About dialog ---- */

#define URL_PLUS      "https://github.com/smithwicks-red/geomys-plus"
#define URL_HOME      "http://smithwicks.freeshell.net"
#define URL_ORIGINAL  "https://github.com/ecliptik/geomys"

static void
set_item_text(DialogPtr dlg, short item, const char *text)
{
	short item_type;
	Handle item_h;
	Rect r;
	Str255 pstr;

	c2pstr(pstr, text);
	GetDialogItem(dlg, item, &item_type, &item_h, &r);
	SetDialogItemText(item_h, pstr);
}

static void
do_credits(void)
{
	DialogPtr dlg;
	short item;

	dlg = get_modal_dialog(DLOG_CREDITS_ID);
	if (!dlg)
		return;
	set_item_text(dlg, 3,
	    "Geomys, by Micheal Waltz (ecliptik), is the browser "
	    "underneath: windows, themes, favorites, Gopher+ and "
	    "much more. ISC license.");
#ifdef GEOMYS_GEMINI
	set_item_text(dlg, 4,
	    "Gemini's TLS: BearSSL by Thomas Pornin, macTLS by "
	    "Patrick Britton, and Certainly by Matt Baker. "
	    "MIT license.");
#else
	set_item_text(dlg, 4,
	    "Built with Retro68 by Wolfgang Thaller.");
#endif
	set_item_text(dlg, 5,
	    "Networking: wallops and subtext by joshua stein, and "
	    "the University of Illinois. ISC license.");
#ifdef GEOMYS_GEMINI
	set_item_text(dlg, 6,
	    "Built with Retro68 by Wolfgang Thaller, and with AI "
	    "assistance (Claude).");
#else
	set_item_text(dlg, 6, "Built with AI assistance (Claude).");
#endif
	center_dialog_on_screen(dlg);
	SelectWindow((WindowPtr)dlg);
	setup_default_button_outline(dlg, 2);
	do {
		ModalDialog((ModalFilterUPP)std_dlg_filter, &item);
	} while (item != 1 && item != 2);
	DisposeDialog(dlg);
}

static void
running_on(char *buf, short size)
{
	char machine[32];

	get_machine_name(machine, sizeof(machine));
	snprintf(buf, size, "Running on %s", machine);
}

#ifdef GEOMYS_COLOR
/*
 * The brushed-metal panel, a sibling of Classic Media Center's About box.
 * The picture holds everything but the version and the machine.
 */
static PicHandle g_about_pic;
static char g_about_version[40];
static char g_about_machine[64];

static pascal void
about_draw_proc(WindowPtr win, short item)
{
	RGBColor ink = { 0x2424, 0x3636, 0x1A1A };
	RGBColor black = { 0, 0, 0 };
	Rect r = ((GrafPtr)win)->portRect;

	(void)item;
	DrawPicture(g_about_pic, &r);
	RGBForeColor(&ink);
	TextFont(4);            /* Monaco */
	TextSize(9);
	TextMode(srcOr);
	MoveTo(123, 99);
	DrawText(g_about_version, 0, strlen(g_about_version));
	MoveTo(123, 112);
	DrawText(g_about_machine, 0, strlen(g_about_machine));
	RGBForeColor(&black);
}

static pascal Boolean
about_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
	if (evt->what == mouseDown) {
		WindowPtr win;
		Point pt = evt->where;

		/* drag by the title strip, right of the close button */
		if (FindWindow(pt, &win) == inContent &&
		    win == (WindowPtr)dlg) {
			GlobalToLocal(&pt);
			if (pt.v < 27 && pt.h > 24) {
				Rect limit = qd.screenBits.bounds;

				InsetRect(&limit, 4, 4);
				DragWindow(win, evt->where, &limit);
				*item = 0;
				return true;
			}
		}
	}
	if (evt->what == keyDown && (evt->message & charCodeMask) == 0x1B) {
		*item = 2;
		return true;
	}
	return std_dlg_filter(dlg, evt, item);
}

/* Returns the item that closed it, or 0 if it can't be shown here */
static short
about_panel(void)
{
	DialogPtr dlg;
	GDHandle dev;
	Handle item_h;
	Rect r;
	short item, item_type;
	StringHandle ver;

	if (!g_has_color_qd)
		return 0;
	dev = GetMainDevice();
	if (!dev || (**(**dev).gdPMap).pixelSize < 8)
		return 0;
	g_about_pic = GetPicture(PICT_ABOUT_ID);
	if (!g_about_pic)
		return 0;
	HNoPurge((Handle)g_about_pic);

	dlg = GetNewDialog(DLOG_ABOUT_PANEL_ID, 0L, (WindowPtr)-1L);
	if (!dlg) {
		HPurge((Handle)g_about_pic);
		return 0;
	}
	/* "Geomys+ 1.4.0", or a commit instead of the number: build.sh
	 * stamps it */
	g_about_version[0] = '\0';
	ver = GetString(STR_VERSION_ID);
	if (ver && **ver > 8 && **ver < 24) {
		char num[24];
		short len = **ver - 8;

		memcpy(num, (char *)*ver + 9, len);
		num[len] = '\0';
		snprintf(g_about_version, sizeof(g_about_version), "%s %s",
		    strchr(num, '.') ? "version" : "test build", num);
	}
	running_on(g_about_machine, sizeof(g_about_machine));

	GetDialogItem(dlg, 7, &item_type, &item_h, &r);
	SetDialogItem(dlg, 7, userItem, (Handle)about_draw_proc, &r);
	center_dialog_on_screen(dlg);
	SelectWindow((WindowPtr)dlg);
	do {
		ModalDialog((ModalFilterUPP)about_filter, &item);
	} while (item < 1 || item > 6);
	DisposeDialog(dlg);
	HPurge((Handle)g_about_pic);
	return item;
}
#endif

/* The dialog for black and white. Returns the item that closed it. */
static short
about_plain(void)
{
	DialogPtr dlg;
	short item;
	char line[64];

	dlg = get_modal_dialog(DLOG_ABOUT_ID);
	if (!dlg)
		return 1;
	running_on(line, sizeof(line));
	set_item_text(dlg, 4, line);
	center_dialog_on_screen(dlg);
	SelectWindow((WindowPtr)dlg);
	setup_default_button_outline(dlg, 8);
	do {
		ModalDialog((ModalFilterUPP)std_dlg_filter, &item);
	} while (item != 1 && item != 2 && item != 9);
	DisposeDialog(dlg);
	return item == 9 ? 3 : item;
}

void
do_about(void)
{
	short item = 0;

#ifdef GEOMYS_COLOR
	item = about_panel();
#endif
	if (item == 0)
		item = about_plain();

	switch (item) {
	case 3:
		do_credits();
		break;
	case 4:
		do_html_url_dialog(URL_PLUS, URL_PLUS);
		break;
	case 5:
		do_html_url_dialog(URL_HOME, URL_HOME);
		break;
	case 6:
		do_html_url_dialog(URL_ORIGINAL, URL_ORIGINAL);
		break;
	}
}
