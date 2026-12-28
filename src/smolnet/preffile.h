/*
 * preffile.h - small data files next to the preferences
 */
#ifndef PREFFILE_H
#define PREFFILE_H

#include <Types.h>

/* Read up to max bytes. Returns the count, 0 if there is no file. */
long preffile_read(ConstStr255Param name, void *buf, long max);
/* Replace the file. Written under a temporary name first, so a full
 * disk leaves the old contents alone. */
OSErr preffile_write(ConstStr255Param name, const void *buf, long len);

#endif
