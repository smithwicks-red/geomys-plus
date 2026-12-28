/*
 * identui.c - dialogs for identities (client certificates)
 */

#include <Quickdraw.h>
#include <Events.h>
#include <Dialogs.h>
#include <Windows.h>
#include <Memory.h>
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "identui.h"
#include "ident.h"
#include "entropy.h"
#include "smolui.h"
#include "dialogs.h"
#include "macutil.h"
#ifdef GEOMYS_TALKIP
#include "talkip.h"
#endif

#define DLOG_IDENT_ASK     153
#define DLOG_IDENT_NEW     154
#define DLOG_IDENT_MANAGE  155
#define ALRT_IDENT_DELETE  152

#define ROW_HEIGHT  16

/* ---- Items ---- */

static void
enable_button(DialogPtr dlg, short item, Boolean on)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(dlg, item, &type, &h, &r);
	HiliteControl((ControlHandle)h, on ? 0 : 255);
}

static void
set_radio(DialogPtr dlg, short item, Boolean on)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(dlg, item, &type, &h, &r);
	SetControlValue((ControlHandle)h, on ? 1 : 0);
}

static void
complain(short why)
{
	show_error_alert(
	    why == IDENT_NOMEM ? "Not enough memory for that." :
	    why == IDENT_FULL ? "There is no room for more. Remove one you "
	    "don't need in Options > Identities." :
	    why == IDENT_DAMAGED ? "Your identities can't be read. The file "
	    "\322Geomys+ Identities\323 in the Preferences folder may be "
	    "damaged. Put back a copy, or move it away to start over." :
	    "Your identities could not be saved. The disk may be full or "
	    "locked.");
}

/* ---- Lists: at most two in a dialog ---- */

static struct {
	short       item;
	ListHandle  list;
} g_lists[2];

static ListHandle
list_of(short item)
{
	return g_lists[0].item == item ? g_lists[0].list :
	    g_lists[1].item == item ? g_lists[1].list : 0L;
}

static pascal void
draw_list(DialogPtr dlg, short item)
{
	ListHandle list = list_of(item);
	short type;
	Handle h;
	Rect r;

	GetDialogItem(dlg, item, &type, &h, &r);
	if (list)
		LUpdate(((WindowPtr)dlg)->visRgn, list);
	FrameRect(&r);
}

static Boolean
make_list(DialogPtr dlg, short n, short item)
{
	short type;
	Handle h;
	Rect r, bounds;
	Point cell;

	GetDialogItem(dlg, item, &type, &h, &r);
	InsetRect(&r, 1, 1);
	r.right -= 15;
	SetRect(&bounds, 0, 0, 1, 0);
	cell.h = r.right - r.left;
	cell.v = ROW_HEIGHT;
	g_lists[n].list = LNew(&r, &bounds, cell, 0, (WindowPtr)dlg, true,
	    false, false, true);
	g_lists[n].item = item;
	if (!g_lists[n].list)
		return false;
	(**g_lists[n].list).selFlags = lOnlyOne;
	InsetRect(&r, -1, -1);
	r.right += 15;
	SetDialogItem(dlg, item, type, (Handle)draw_list, &r);
	return true;
}

static void
free_lists(void)
{
	short i;

	for (i = 0; i < 2; i++) {
		if (g_lists[i].list)
			LDispose(g_lists[i].list);
		g_lists[i].list = 0L;
		g_lists[i].item = 0;
	}
}

static void
list_clear(short item)
{
	ListHandle list = list_of(item);

	if ((**list).dataBounds.bottom > 0)
		LDelRow(0, 0, list);    /* 0 rows means all */
}

static void
list_add(short item, const char *text)
{
	ListHandle list = list_of(item);
	Cell c;

	c.h = 0;
	c.v = LAddRow(1, (**list).dataBounds.bottom, list);
	LSetCell((Ptr)text, (short)strlen(text), c, list);
}

static short
list_selected(short item)
{
	Cell c;

	c.h = c.v = 0;
	return LGetSelect(true, &c, list_of(item)) ? c.v : -1;
}

static void
list_select(short item, short row)
{
	ListHandle list = list_of(item);
	Cell c;

	if (row < 0 || row >= (**list).dataBounds.bottom)
		return;
	c.h = 0;
	c.v = row;
	LSetSelect(true, c, list);
	LAutoScroll(list);
}

/* Returns true for a double click */
static Boolean
list_click(short item)
{
	Point pt;

	GetMouse(&pt);
	return LClick(pt, 0, list_of(item));
}

static void
fill_names(short item, const IdentTable *t)
{
	short i;

	list_clear(item);
	for (i = 0; i < (short)t->count; i++)
		list_add(item, t->e[i].name);
}

/* ---- A new identity ---- */

#define NEW_BAR     6
#define MIX_GOAL  120           /* mouse positions; a key counts as 4 */
#define KEY_YIELDS 460          /* about what the calculation takes */

static DialogPtr g_new_dlg;
static short g_bar, g_bar_max;  /* how far, 0 = no bar */

static pascal void
draw_bar(DialogPtr dlg, short item)
{
	short type, w;
	Handle h;
	Rect r;

	if (!g_bar_max)
		return;
	GetDialogItem(dlg, item, &type, &h, &r);
	FrameRect(&r);
	InsetRect(&r, 2, 2);
	w = r.right - r.left;
	r.right = r.left + (short)((long)w *
	    (g_bar > g_bar_max ? g_bar_max : g_bar) / g_bar_max);
	PaintRect(&r);
}

static void
start_bar(DialogPtr dlg, short max)
{
	short type;
	Handle h;
	Rect r;

	GetDialogItem(dlg, NEW_BAR, &type, &h, &r);
	EraseRect(&r);
	g_bar = 0;
	g_bar_max = max;
	draw_bar(dlg, NEW_BAR);
}

/*
 * Collects mouse movements for the key. Every position goes into the
 * pool with the time it was noticed, down to a microsecond.
 */
static pascal Boolean
mix_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
	static Point last;
	short add = 0;

	if (evt->what == nullEvent) {
		if (evt->where.h != last.h || evt->where.v != last.v)
			add = 1;
		last = evt->where;
	} else if (evt->what == keyDown) {
		char key = evt->message & charCodeMask;

		if (key == 0x1B || (key == '.' && (evt->modifiers & cmdKey)))
			return std_dlg_filter(dlg, evt, item);
		add = 4;
	}
	if (add) {
		entropy_event(evt);
		g_bar += add;
		draw_bar(dlg, NEW_BAR);
		if (g_bar >= MIX_GOAL) {
			*item = NEW_BAR;
			return true;
		}
	}
	if (evt->what == keyDown || evt->what == autoKey) {
		*item = 0;
		return true;
	}
	return std_dlg_filter(dlg, evt, item);
}

static int
key_yield(void *ctx)
{
	static unsigned long next;
	unsigned long now = TickCount();

	(void)ctx;
	g_bar++;
	if ((long)(now - next) >= 0) {
		next = now + 6;
#ifdef GEOMYS_TALKIP
		talkip_idle();
#endif
		draw_bar(g_new_dlg, NEW_BAR);
	}
	return 0;
}

/* Name to key: true if *e is ready */
static Boolean
new_dialog(DialogPtr dlg, Ident *e)
{
	static char text[256];
	static unsigned char seed[ENTROPY_SEED_LEN];
	size_t len;
	short item = 0, n;
	int err;

	setup_default_button_outline(dlg, 5);
	for (;;) {
		ModalDialog((ModalFilterUPP)std_dlg_filter, &item);
		if (item == 2)
			return false;
		if (item != 1)
			continue;
		dlg_get_text(dlg, 4, text, sizeof(text));
		smol_trim(text);
		n = (short)strlen(text);
		if (n > 0 && n < IDENT_NAME_LEN)
			break;
		SysBeep(5);
		SelectDialogItemText(dlg, 4, 0, 32767);
	}
	strcpy(e->name, text);

	HideDialogItem(dlg, 4);
	HideDialogItem(dlg, 1);
	HideDialogItem(dlg, 5);
	dlg_set_text(dlg, 3, "Now wiggle the mouse until the bar is full. "
	    "Your Mac has no dice of its own, so your hand makes the key "
	    "one nobody can guess.");
	start_bar(dlg, MIX_GOAL);
	do {
		ModalDialog((ModalFilterUPP)mix_filter, &item);
	} while (item != 2 && item != NEW_BAR);
	if (item == 2)
		return false;

	dlg_set_text(dlg, 3, "Making the key\311");
	enable_button(dlg, 2, false);
	start_bar(dlg, KEY_YIELDS);
	SetCursor(*GetCursor(watchCursor));
	n = smol_from_mac(e->name, (short)strlen(e->name), text,
	    STLS_NAME_MAX + 1);
	text[n] = '\0';
	entropy_seed(seed);
	err = stls_make_identity(text, seed, sizeof(seed), key_yield, 0L,
	    e->key, e->cert, &len);
	memset(seed, 0, sizeof(seed));
	InitCursor();
	e->cert_len = (unsigned short)len;
	if (err) {
		show_error_alert("The key could not be made.");
		return false;
	}
	return true;
}

/* Asks for a name, adds the identity to the table and saves. Returns
 * its place, or -1. */
static short
ident_new(IdentTable *t)
{
	static Ident e;
	DialogPtr dlg;
	short type, r;
	unsigned long id;
	Handle h;
	Rect box;
	GrafPtr save;
	Boolean ok;

	if (t->count >= IDENT_MAX) {
		complain(IDENT_FULL);
		return -1;
	}
	dlg = get_modal_dialog(DLOG_IDENT_NEW);
	if (!dlg) {
		complain(IDENT_NOMEM);
		return -1;
	}
	memset(&e, 0, sizeof(e));
	GetPort(&save);
	SetPort((GrafPtr)dlg);
	g_new_dlg = dlg;
	g_bar_max = 0;
	GetDialogItem(dlg, NEW_BAR, &type, &h, &box);
	SetDialogItem(dlg, NEW_BAR, type, (Handle)draw_bar, &box);
	center_dialog_on_screen(dlg);
	SelectWindow((WindowPtr)dlg);
	ok = new_dialog(dlg, &e);
	DisposeDialog(dlg);
	SetPort(save);

	r = IDENT_OK;
	if (ok) {
		r = ident_table_add(t, &e, &id);
		if (r == IDENT_OK) {
			r = ident_save(t);
			if (r != IDENT_OK)
				ident_table_delete(t, id);
		}
	}
	memset(&e, 0, sizeof(e));
	if (r != IDENT_OK)
		complain(r);
	return ok && r == IDENT_OK ? (short)t->count - 1 : -1;
}

/* ---- A capsule asks ---- */

#define ASK_TEXT   3
#define ASK_LIST   4
#define ASK_NEW    6
#define ASK_ALL    7
#define ASK_PART   8

short
ident_ask(const SmolURL *url, short status, const char *meta,
    const char *shown, const unsigned char *server)
{
	static char text[256], words[100];
	static char path[IDENT_PATH_LEN];
	Str255 title;
	IdentTable *t;
	DialogPtr dlg;
	short item = 0, why, row, done = 0, type;
	Boolean part = false;
	Handle h;
	Rect r;
	GrafPtr save;

	InitCursor();
	t = ident_load(&why);
	if (!t) {
		complain(why);
		return 0;
	}
	dlg = get_modal_dialog(DLOG_IDENT_ASK);
	if (!dlg) {
		ident_dispose(t);
		complain(IDENT_NOMEM);
		return 0;
	}
	GetPort(&save);
	SetPort((GrafPtr)dlg);

	smol_to_mac(meta, words, sizeof(words));
	if (shown[0] && status == 61)
		snprintf(text, sizeof(text), "%.50s knows you as "
		    "\322%.31s\323, but that identity may not open this page.",
		    url->host, shown);
	else if (shown[0] && status == 62)
		snprintf(text, sizeof(text), "%.50s doesn't accept the "
		    "identity \322%.31s\323.", url->host, shown);
	else
		snprintf(text, sizeof(text), "%.50s asks who you are. Pick an "
		    "identity to show it, or make a new one. It works like a "
		    "key: no password needed.", url->host);
	if (words[0]) {
		short n = (short)strlen(text);

		snprintf(text + n, sizeof(text) - n, "\015It says: "
		    "\322%.60s\323", words);
	}
	dlg_set_text(dlg, ASK_TEXT, text);
	setup_default_button_outline(dlg, 5);

	ident_scope(url->selector, path, sizeof(path));
	if (path[1]) {
		snprintf(text, sizeof(text), "Only in %.44s", path);
		c2pstr(title, text);
		GetDialogItem(dlg, ASK_PART, &type, &h, &r);
		SetControlTitle((ControlHandle)h, title);
		/* A folder like /~gus/ is somebody's own capsule */
		part = path[1] == '~';
	} else
		HideDialogItem(dlg, ASK_PART);
	set_radio(dlg, part ? ASK_PART : ASK_ALL, true);

	if (!make_list(dlg, 0, ASK_LIST))
		complain(IDENT_NOMEM);
	else {
		fill_names(ASK_LIST, t);
		list_select(ASK_LIST, 0);
		enable_button(dlg, 1, t->count > 0);
		center_dialog_on_screen(dlg);
		SelectWindow((WindowPtr)dlg);
		do {
			ModalDialog((ModalFilterUPP)std_dlg_filter, &item);
			row = list_selected(ASK_LIST);
			/* Return with nothing to use yet: make one */
			if (item == 1 && t->count == 0)
				item = ASK_NEW;
			switch (item) {
			case ASK_NEW:
				row = ident_new(t);
				SetPort((GrafPtr)dlg);
				if (row < 0)
					break;
				fill_names(ASK_LIST, t);
				list_select(ASK_LIST, row);
				enable_button(dlg, 1, true);
				break;
			case ASK_LIST:
				if (list_click(ASK_LIST))
					item = 1;
				row = list_selected(ASK_LIST);
				enable_button(dlg, 1, row >= 0);
				break;
			case ASK_ALL:
			case ASK_PART:
				part = (item == ASK_PART);
				set_radio(dlg, ASK_ALL, !part);
				set_radio(dlg, ASK_PART, part);
				break;
			}
		} while (item != 2 && (item != 1 || row < 0));
		if (item == 1) {
			why = ident_table_bind(t, t->e[row].id, url->host,
			    url->port, part ? path : "/", server);
			if (why == IDENT_OK)
				why = ident_save(t);
			if (why == IDENT_OK)
				done = 1;
			else
				complain(why);
		}
	}
	free_lists();
	DisposeDialog(dlg);
	SetPort(save);
	ident_dispose(t);
	return done;
}

/* ---- Options > Identities ---- */

#define MAN_NEW     2
#define MAN_LIST    4
#define MAN_DELETE  6
#define MAN_STOP    7
#define MAN_SITES   8

/* Cmd-. and Escape close this one */
static pascal Boolean
manage_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
	Boolean hit = std_dlg_filter(dlg, evt, item);

	if (hit && evt->what == keyDown)
		*item = 1;
	return hit;
}

static short g_site[IDENT_SITES];       /* row -> t->s[] */

/* Show where the selected identity is used */
static void
fill_sites(DialogPtr dlg, const IdentTable *t)
{
	static char text[256];
	short who = list_selected(MAN_LIST), i, n = 0;

	list_clear(MAN_SITES);
	for (i = 0; who >= 0 && i < (short)t->sites; i++) {
		const IdentSite *s = &t->s[i];

		if (s->id != t->e[who].id)
			continue;
		if (s->port == 1965)
			snprintf(text, sizeof(text), "%s%s", s->host,
			    s->path);
		else
			snprintf(text, sizeof(text), "%s:%u%s", s->host,
			    s->port, s->path);
		list_add(MAN_SITES, text);
		g_site[n++] = i;
	}
	enable_button(dlg, MAN_DELETE, who >= 0);
	enable_button(dlg, MAN_STOP, false);
}

/* Save after a change. If that fails, go back to what the file has. */
static void
keep(IdentTable **t)
{
	short why = ident_save(*t), r;
	IdentTable *old;

	if (why == IDENT_OK)
		return;
	complain(why);
	old = ident_load(&r);
	if (old) {
		ident_dispose(*t);
		*t = old;
	}
}

void
ident_manage(void)
{
	static char text[256];
	IdentTable *t;
	DialogPtr dlg;
	short item = 0, row, site, why;
	GrafPtr save;

	InitCursor();
	t = ident_load(&why);
	if (!t) {
		complain(why);
		return;
	}
	dlg = get_modal_dialog(DLOG_IDENT_MANAGE);
	if (!dlg) {
		ident_dispose(t);
		complain(IDENT_NOMEM);
		return;
	}
	GetPort(&save);
	SetPort((GrafPtr)dlg);
	setup_default_button_outline(dlg, 5);
	if (!make_list(dlg, 0, MAN_LIST) || !make_list(dlg, 1, MAN_SITES)) {
		complain(IDENT_NOMEM);
		goto done;
	}
	fill_names(MAN_LIST, t);
	list_select(MAN_LIST, 0);
	fill_sites(dlg, t);
	center_dialog_on_screen(dlg);
	SelectWindow((WindowPtr)dlg);

	do {
		ModalDialog((ModalFilterUPP)manage_filter, &item);
		row = list_selected(MAN_LIST);
		site = list_selected(MAN_SITES);
		switch (item) {
		case MAN_NEW:
			row = ident_new(t);
			SetPort((GrafPtr)dlg);
			if (row < 0)
				break;
			fill_names(MAN_LIST, t);
			list_select(MAN_LIST, row);
			fill_sites(dlg, t);
			break;
		case MAN_LIST:
			(void)list_click(MAN_LIST);
			if (list_selected(MAN_LIST) != row)
				fill_sites(dlg, t);
			break;
		case MAN_SITES:
			(void)list_click(MAN_SITES);
			enable_button(dlg, MAN_STOP,
			    list_selected(MAN_SITES) >= 0);
			break;
		case MAN_STOP:
			if (site < 0)
				break;
			ident_table_unbind(t, g_site[site]);
			keep(&t);
			fill_sites(dlg, t);
			break;
		case MAN_DELETE:
			if (row < 0)
				break;
			snprintf(text, sizeof(text), "Delete the identity "
			    "\322%.31s\323? Capsules that know you by it "
			    "won't recognize you any more. It can't be "
			    "brought back.", t->e[row].name);
			if (smol_confirm(ALRT_IDENT_DELETE, text)) {
				ident_table_delete(t, t->e[row].id);
				keep(&t);
				fill_names(MAN_LIST, t);
				list_select(MAN_LIST, row < (short)t->count ?
				    row : row - 1);
				fill_sites(dlg, t);
			}
			SetPort((GrafPtr)dlg);
			break;
		}
	} while (item != 1);
done:
	free_lists();
	DisposeDialog(dlg);
	SetPort(save);
	ident_dispose(t);
}
