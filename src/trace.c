/*
 * trace.c - a log for tracking down freezes. See trace.h.
 */
#ifdef GEOMYS_TRACE

#include <Quickdraw.h>
#include <Files.h>
#include <Memory.h>
#include <Multiverse.h>
#include <stdio.h>
#include <string.h>
#include "trace.h"

#define MAX_LINES  1500

static short g_vol;
static long g_dir;
static short g_lines = -1;      /* -1: no log */
static unsigned long g_start;

#define LOG_FILE  ((ConstStr255Param)"\pGeomys+ Log")

/* Opened and closed each time: whatever happens next, it is saved. */
static void
write_line(const char *text)
{
	short ref;
	long len = (long)strlen(text);

	if (HOpen(g_vol, g_dir, LOG_FILE, fsRdWrPerm, &ref) != noErr)
		return;
	SetFPos(ref, fsFromLEOF, 0);
	FSWrite(ref, &len, text);
	FSClose(ref);
	FlushVol(0L, g_vol);
}

void
trace(const char *what, long a, long b)
{
	char line[160];

	if (g_lines < 0 || g_lines >= MAX_LINES)
		return;
	g_lines++;
	snprintf(line, sizeof(line), "%5ld.%02ld  %.90s  %ld %ld\r",
	    (long)(TickCount() - g_start) / 60,
	    ((long)(TickCount() - g_start) % 60) * 100 / 60, what, a, b);
	write_line(line);
}

static long
gestalt(OSType what)
{
	long v = 0;

	return Gestalt(what, &v) == noErr ? v : -1L;
}

void
trace_begin(void)
{
	char line[160];
	short i;

	g_start = TickCount();
	/* 0x8000: the disk the Mac started from. Preferences is the
	 * second choice. */
	for (i = 0; i < 2; i++) {
		if (FindFolder((short)0x8000, i ? 'pref' : 'desk', false,
		    &g_vol, &g_dir) != noErr)
			continue;
		HDelete(g_vol, g_dir, LOG_FILE);
		if (HCreate(g_vol, g_dir, LOG_FILE, 'ttxt', 'TEXT') == noErr)
			break;
	}
	if (i == 2)
		return;
	g_lines = 0;
	write_line("Geomys+ log, built " __DATE__ " " __TIME__ "\r");
	snprintf(line, sizeof(line), "System %lx, machine %ld, CPU %lx, "
	    "RAM %ld MB, VM %lx\r", gestalt('sysv'), gestalt('mach'),
	    gestalt('cput'), gestalt('ram ') / 1048576L, gestalt('vm  '));
	write_line(line);
	snprintf(line, sizeof(line), "Open Transport %lx, version %lx\r",
	    gestalt('otan'), gestalt('otvr'));
	write_line(line);
	TRACE2("free memory, largest block", FreeMem(), MaxBlock());
}

#endif /* GEOMYS_TRACE */
