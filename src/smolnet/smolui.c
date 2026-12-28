/*
 * smolui.c - questions that Gemini and Spartan pages ask
 */

#include <Quickdraw.h>
#include <Events.h>
#include <Dialogs.h>
#include <Windows.h>
#include <Multiverse.h>
#include <string.h>
#include <stdio.h>

#include "smolui.h"
#include "dialogs.h"
#include "macutil.h"
#include "utf8.h"

#define ALRT_CERT_CHANGED  150
#define ALRT_MOVED         151
#define DLOG_INPUT         150

#define NONE    ((ConstStr255Param)"\p")
#define BULLET  '\245'

/* ---- Text ---- */

void
smol_to_mac(const char *src, char *dst, short size)
{
	short len = (short)strlen(src), n;

	if (len > size - 1)
		/* don't cut a character in half */
		for (len = size - 1; len > 0 &&
		    ((unsigned char)src[len] & 0xC0) == 0x80; len--)
			;
	n = utf8_transcode_line(dst, size - 1, src, len, 1);
	if (n < 0) {
		memcpy(dst, src, len);
		n = len;
	}
	dst[n] = '\0';
}

/* Mac Roman 80-FF in Unicode */
static const unsigned short mac_roman[128] = {
	0x00C4, 0x00C5, 0x00C7, 0x00C9, 0x00D1, 0x00D6, 0x00DC, 0x00E1,
	0x00E0, 0x00E2, 0x00E4, 0x00E3, 0x00E5, 0x00E7, 0x00E9, 0x00E8,
	0x00EA, 0x00EB, 0x00ED, 0x00EC, 0x00EE, 0x00EF, 0x00F1, 0x00F3,
	0x00F2, 0x00F4, 0x00F6, 0x00F5, 0x00FA, 0x00F9, 0x00FB, 0x00FC,
	0x2020, 0x00B0, 0x00A2, 0x00A3, 0x00A7, 0x2022, 0x00B6, 0x00DF,
	0x00AE, 0x00A9, 0x2122, 0x00B4, 0x00A8, 0x2260, 0x00C6, 0x00D8,
	0x221E, 0x00B1, 0x2264, 0x2265, 0x00A5, 0x00B5, 0x2202, 0x2211,
	0x220F, 0x03C0, 0x222B, 0x00AA, 0x00BA, 0x03A9, 0x00E6, 0x00F8,
	0x00BF, 0x00A1, 0x00AC, 0x221A, 0x0192, 0x2248, 0x2206, 0x00AB,
	0x00BB, 0x2026, 0x00A0, 0x00C0, 0x00C3, 0x00D5, 0x0152, 0x0153,
	0x2013, 0x2014, 0x201C, 0x201D, 0x2018, 0x2019, 0x00F7, 0x25CA,
	0x00FF, 0x0178, 0x2044, 0x00A4, 0x2039, 0x203A, 0xFB01, 0xFB02,
	0x2021, 0x00B7, 0x201A, 0x201E, 0x2030, 0x00C2, 0x00CA, 0x00C1,
	0x00CB, 0x00C8, 0x00CD, 0x00CE, 0x00CF, 0x00CC, 0x00D3, 0x00D4,
	0xF8FF, 0x00D2, 0x00DA, 0x00DB, 0x00D9, 0x0131, 0x02C6, 0x02DC,
	0x00AF, 0x02D8, 0x02D9, 0x02DA, 0x00B8, 0x02DD, 0x02DB, 0x02C7
};

short
smol_from_mac(const char *src, short len, char *dst, short size)
{
	short i, o = 0;

	for (i = 0; i < len && o < size - 3; i++) {
		unsigned char c = (unsigned char)src[i];
		unsigned short u;

		if (c == '\015')
			c = '\012';
		if (c < 0x80) {
			dst[o++] = (char)c;
			continue;
		}
		u = mac_roman[c - 0x80];
		if (u >= 0x800) {
			dst[o++] = (char)(0xE0 | (u >> 12));
			dst[o++] = (char)(0x80 | ((u >> 6) & 0x3F));
		} else
			dst[o++] = (char)(0xC0 | (u >> 6));
		dst[o++] = (char)(0x80 | (u & 0x3F));
	}
	return o;
}

/* ---- Text question ---- */

static char g_secret[128];
static short g_secret_len;

/*
 * Keeps the typed text here and shows bullets. Typing and Backspace at
 * the end is all that works, so the two never get out of step.
 */
static pascal Boolean
secret_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
	if (evt->what == mouseDown) {
		short type;
		Handle h;
		Rect r;
		Point pt = evt->where;
		GrafPtr save;

		GetPort(&save);
		SetPort((GrafPtr)dlg);
		GlobalToLocal(&pt);
		SetPort(save);
		GetDialogItem(dlg, 4, &type, &h, &r);
		if (PtInRect(pt, &r)) {
			*item = 0;
			return true;
		}
	}
	if (evt->what == keyDown || evt->what == autoKey) {
		char key = evt->message & charCodeMask;

		if (key == '\010') {
			if (g_secret_len == 0) {
				*item = 0;
				return true;
			}
			g_secret_len--;
			return false;
		}
		if ((unsigned char)key >= 0x20 && key != 0x7F &&
		    !(evt->modifiers & cmdKey)) {
			if (g_secret_len >= (short)sizeof(g_secret)) {
				*item = 0;
				return true;
			}
			g_secret[g_secret_len++] = key;
			evt->message = (evt->message & ~charCodeMask) |
			    (unsigned char)BULLET;
			return false;
		}
		if (evt->what == keyDown && std_dlg_filter(dlg, evt, item))
			return true;
		*item = 0;
		return true;
	}
	return std_dlg_filter(dlg, evt, item);
}

short
smol_ask_text(const char *prompt, Boolean secret, char *buf, short size)
{
	static char text[256];
	DialogPtr dlg;
	short item, len = -1;

	InitCursor();
	dlg = get_modal_dialog(DLOG_INPUT);
	if (!dlg)
		return -1;
	center_dialog_on_screen(dlg);
	SelectWindow((WindowPtr)dlg);

	smol_to_mac(prompt[0] ? prompt : "This page asks for some text:",
	    text, sizeof(text));
	dlg_set_text(dlg, 3, text);
	setup_default_button_outline(dlg, 5);
	SelectDialogItemText(dlg, 4, 0, 32767);
	g_secret_len = 0;

	do {
		ModalDialog((ModalFilterUPP)(secret ? secret_filter :
		    std_dlg_filter), &item);
	} while (item != 1 && item != 2);

	if (item == 1) {
		if (secret)
			len = smol_from_mac(g_secret, g_secret_len, buf,
			    size);
		else {
			dlg_get_text(dlg, 4, text, sizeof(text));
			len = smol_from_mac(text, (short)strlen(text), buf,
			    size);
		}
	}
	memset(g_secret, 0, sizeof(g_secret));
	DisposeDialog(dlg);
	return len;
}

/* ---- Alerts ---- */

/*
 * std_dlg_filter claims update events with item 0. ModalDialog loops
 * then, but an alert ends, so tell it those were not for it.
 */
static pascal Boolean
alert_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
	Boolean hit = std_dlg_filter(dlg, evt, item);

	return evt->what == updateEvt ? false : hit;
}

/* The same, but Cmd-. and Escape mean Cancel, which is item 1 here */
static pascal Boolean
trust_filter(DialogPtr dlg, EventRecord *evt, short *item)
{
	if (!alert_filter(dlg, evt, item))
		return false;
	if (evt->what == keyDown)
		*item = 1;
	return true;
}

Boolean
smol_confirm(short alert, const char *msg)
{
	Str255 pmsg;

	InitCursor();
	c2pstr(pmsg, msg);
	ParamText(pmsg, NONE, NONE, NONE);
	return CautionAlert(alert, (ModalFilterUPP)trust_filter) == 2;
}

Boolean
smol_ask_trust(const char *host, Boolean unsure)
{
	static char msg[256];

	if (unsure)
		snprintf(msg, sizeof(msg), "The list of known sites is "
		    "damaged or can't be read, so Geomys+ can't tell if "
		    "%.60s is the site you visited before. Your request "
		    "has not been sent yet.", host);
	else
		snprintf(msg, sizeof(msg), "%.60s has a new certificate, not the one "
	    "Geomys+ remembers. Sites do renew them, but someone could also "
	    "be posing as this site. Your request has not been sent yet.", host);
	return smol_confirm(ALRT_CERT_CHANGED, msg);
}

Boolean
smol_ask_moved(const char *url)
{
	static char msg[256];
	Str255 pmsg;

	InitCursor();
	snprintf(msg, sizeof(msg), "This page has moved to another kind of "
	    "server:\015%.170s\015Open it there?", url);
	c2pstr(pmsg, msg);
	ParamText(pmsg, NONE, NONE, NONE);
	return NoteAlert(ALRT_MOVED, (ModalFilterUPP)alert_filter) == 1;
}
