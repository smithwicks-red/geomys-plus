/* Just enough Toolbox to run gopher.c and smolpage.c on the host. */
#ifndef MACSTUB_H
#define MACSTUB_H
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef unsigned char Boolean, Byte, Str63[64], Str255[256];
#define true 1
#define false 0
typedef char *Ptr, **Handle;
typedef short OSErr;
typedef unsigned char *StringPtr;
typedef const unsigned char *ConstStr255Param;
typedef struct { short v, h; } Point;
typedef struct { short top, left, bottom, right; } Rect;
typedef struct GrafPort { Rect portRect; short txFont, txSize; } GrafPort,
    *GrafPtr, *WindowPtr, *DialogPtr;
typedef struct { short what; long message, when; Point where;
	short modifiers; } EventRecord;
typedef void *ControlHandle, *TEHandle, *CursHandle, *RgnHandle;
typedef void *TCPNotifyUPP, *UDPNotifyUPP, *TCPIOCompletionUPP,
    *UDPIOCompletionUPP;
typedef void *StreamPtr;
typedef unsigned long ip_addr;
typedef unsigned short tcp_port, udp_port;
typedef struct { short ioResult; } TCPiopb, UDPiopb;
typedef struct { short length; Ptr ptr; } wdsEntry;
struct TCPStatusPB { short x; };

#define noErr        0
#define keyDownMask  8
#define cmdKey       256
#define charCodeMask 255

#define NewPtr(n)     ((Ptr)malloc((size_t)(n)))
#define DisposePtr(p) free(p)
#define FreeMem()     (100L << 20)
#define CompactMem(n) (n)
extern OSErr stub_memerr;
#define MemError()    stub_memerr
#define SetPtrSize(p, n) ((void)(p), (void)(n))     /* always "fails" */

unsigned long TickCount(void);
WindowPtr FrontWindow(void);
Boolean EventAvail(short mask, EventRecord *ev);
Boolean GetNextEvent(short mask, EventRecord *ev);
#define GetPort(p)   (*(p) = 0)
#define SetPort(p)   ((void)(p))
#define TextFont(n)  ((void)0)
#define TextSize(n)  ((void)(n))
#define CharWidth(c) 6
OSErr FSWrite(short ref, long *count, const void *buf);
OSErr FSClose(short ref);
#endif
