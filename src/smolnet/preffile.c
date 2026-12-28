/*
 * preffile.c - small data files next to the preferences
 *
 * Preferences folder on System 7, the default volume on System 6, as
 * settings.c does for the preferences themselves.
 */

#include <Files.h>
#include <Multiverse.h>
#include <string.h>

#include "preffile.h"
#include "settings.h"

#define TEMP_NAME  "\pGeomys+ (tmp)"

static HParamBlockRec g_pb;     /* static: the stack is small */

/* Point g_pb at a file. Returns noErr or why there is no folder. */
static OSErr
pb_for(ConstStr255Param name)
{
	short vref;
	long dir;
	OSErr err;

	err = prefs_get_location(&vref, &dir);
	if (err != noErr)
		return err;
	memset(&g_pb, 0, sizeof(g_pb));
	g_pb.ioParam.ioNamePtr = (StringPtr)name;
	g_pb.ioParam.ioVRefNum = vref;
	g_pb.fileParam.ioDirID = dir;
	return noErr;
}

static OSErr
open_file(ConstStr255Param name, char perm)
{
	OSErr err = pb_for(name);

	if (err != noErr)
		return err;
	g_pb.ioParam.ioPermssn = perm;
	return PBHOpenSync(&g_pb);
}

static OSErr
delete_file(ConstStr255Param name)
{
	OSErr err = pb_for(name);

	return err != noErr ? err : PBHDeleteSync(&g_pb);
}

static OSErr
rename_file(ConstStr255Param from, ConstStr255Param to)
{
	OSErr err = pb_for(from);

	if (err != noErr)
		return err;
	g_pb.ioParam.ioMisc = (Ptr)to;
	return PBHRenameSync(&g_pb);
}

/* "Name" -> "Name (old)", the previous file while it is replaced */
static ConstStr255Param
backup_name(ConstStr255Param name)
{
	static unsigned char old[32];
	short n = name[0];

	if (n > 25)
		n = 25;
	memcpy(old + 1, name + 1, n);
	memcpy(old + 1 + n, " (old)", 6);
	old[0] = (unsigned char)(n + 6);
	return old;
}

OSErr
preffile_read(ConstStr255Param name, void *buf, long *len)
{
	long max = *len;
	short ref;
	OSErr err;

	*len = 0;
	err = open_file(name, fsRdPerm);
	if (err == fnfErr)      /* cut off while it was replaced? */
		err = open_file(backup_name(name), fsRdPerm);
	if (err != noErr)
		return err;
	ref = g_pb.ioParam.ioRefNum;
	err = FSRead(ref, &max, (Ptr)buf);
	FSClose(ref);
	if (err != noErr && err != eofErr)
		return err;
	*len = max;
	return noErr;
}

/* Create and fill TEMP_NAME */
static OSErr
write_temp(const void *buf, long len)
{
	long count = len;
	short ref;
	OSErr err, err2;

	(void)delete_file((ConstStr255Param)TEMP_NAME);
	err = pb_for((ConstStr255Param)TEMP_NAME);
	if (err == noErr)
		err = PBHCreateSync(&g_pb);
	if (err != noErr)
		return err;

	if (pb_for((ConstStr255Param)TEMP_NAME) == noErr) {
		long dir = g_pb.fileParam.ioDirID;

		if (PBHGetFInfoSync(&g_pb) == noErr) {
			g_pb.fileParam.ioDirID = dir;
			g_pb.fileParam.ioFlFndrInfo.fdType = 'pref';
			g_pb.fileParam.ioFlFndrInfo.fdCreator = 'GEO+';
			PBHSetFInfoSync(&g_pb);
		}
	}

	err = open_file((ConstStr255Param)TEMP_NAME, fsWrPerm);
	if (err != noErr)
		return err;
	ref = g_pb.ioParam.ioRefNum;
	err = FSWrite(ref, &count, (Ptr)buf);
	err2 = FSClose(ref);
	return err != noErr ? err : err2;
}

OSErr
preffile_write(ConstStr255Param name, const void *buf, long len)
{
	ConstStr255Param old = backup_name(name);
	Boolean moved = false;
	OSErr err;

	err = write_temp(buf, len);
	if (err == noErr) {
		/* With no file of that name, an "(old)" one may be the only
		 * copy: it stays until the new file has its name */
		err = pb_for(name);
		if (err == noErr)
			err = PBHGetFInfoSync(&g_pb);
		if (err == noErr) {
			err = delete_file(old);
			if (err == noErr || err == fnfErr)
				err = rename_file(name, old);
			moved = (err == noErr);
		} else if (err == fnfErr)
			err = noErr;
	}
	if (err == noErr) {
		err = rename_file((ConstStr255Param)TEMP_NAME, name);
		if (err == noErr)
			(void)delete_file(old);
		else if (moved)
			(void)rename_file(old, name);
	}
	if (err != noErr)
		(void)delete_file((ConstStr255Param)TEMP_NAME);
	if (pb_for(name) == noErr)
		FlushVol(0L, g_pb.ioParam.ioVRefNum);
	return err;
}

OSErr
preffile_set_aside(ConstStr255Param name, ConstStr255Param aside)
{
	OSErr err = delete_file(aside);

	if (err != noErr && err != fnfErr)
		return err;
	err = rename_file(name, aside);
	if (err == fnfErr)
		err = rename_file(backup_name(name), aside);
	return err;
}
