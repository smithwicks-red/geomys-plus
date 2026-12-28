/*
 * preffile.h - small data files next to the preferences
 */
#ifndef PREFFILE_H
#define PREFFILE_H

#include <Types.h>

/* Read up to *len bytes and set *len. Returns fnfErr (and *len = 0) only
 * if there really is no file; any other error means there may be one. */
OSErr preffile_read(ConstStr255Param name, void *buf, long *len);
/* Replace the file. Written under another name first, and the old one is
 * kept until the new one is in place, so a full disk or a crash at any
 * moment leaves one of them. Names are at most 25 characters. */
OSErr preffile_write(ConstStr255Param name, const void *buf, long len);
/* Rename a file out of the way; an earlier one by that name goes. */
OSErr preffile_set_aside(ConstStr255Param name, ConstStr255Param aside);

#endif
