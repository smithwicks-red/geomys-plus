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

long
preffile_read(ConstStr255Param name, void *buf, long max)
{
	long count = max;
	short ref;
	OSErr err;

	if (open_file(name, fsRdPerm) != noErr)
		return 0;
	ref = g_pb.ioParam.ioRefNum;
	err = FSRead(ref, &count, (Ptr)buf);
	FSClose(ref);
	return (err == noErr || err == eofErr) ? count : 0;
}

OSErr
preffile_write(ConstStr255Param name, const void *buf, long len)
{
	long count = len;
	short ref, vref;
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
	if (err == noErr) {
		ref = g_pb.ioParam.ioRefNum;
		err = FSWrite(ref, &count, (Ptr)buf);
		err2 = FSClose(ref);
		if (err == noErr)
			err = err2;
	}
	if (err == noErr) {
		err = delete_file(name);
		if (err == fnfErr)
			err = noErr;
	}
	if (err == noErr)
		err = pb_for((ConstStr255Param)TEMP_NAME);
	if (err == noErr) {
		vref = g_pb.ioParam.ioVRefNum;
		g_pb.ioParam.ioMisc = (Ptr)name;
		err = PBHRenameSync(&g_pb);
		FlushVol(0L, vref);
	}
	if (err != noErr)
		(void)delete_file((ConstStr255Param)TEMP_NAME);
	return err;
}
