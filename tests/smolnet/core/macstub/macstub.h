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
#define ioErr        (-36)
#define fnfErr       (-43)
#define dskFulErr    (-34)
#define eofErr       (-39)
#define dupFNErr     (-48)
#define wrPermErr    (-61)
#define memFullErr   (-108)
#define fsRdPerm     1
#define fsWrPerm     2
#define keyDown      3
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
OSErr FSRead(short ref, long *count, void *buf);
OSErr HDelete(short vref, long dir, ConstStr255Param name);
OSErr FSDelete(ConstStr255Param name, short vref);
OSErr FlushVol(void *name, short vref);
void GetDateTime(unsigned long *secs);

/* The event queue in low memory */
typedef struct QElem { struct QElem *qLink; } *QElemPtr;
typedef struct { short qFlags; QElemPtr qHead, qTail; } QHdr, *QHdrPtr;
typedef struct { QElemPtr qLink; short qType, evtQWhat; long evtQMessage,
	evtQWhen; Point evtQWhere; short evtQModifiers; } EvQEl;
QHdrPtr GetEvQHdr(void);
#define LMGetEventQueue() (*GetEvQHdr())

/* Just what preffile.c uses of the File Manager */
typedef struct { struct { unsigned char *ioNamePtr; short ioVRefNum,
	ioRefNum; char ioPermssn; Ptr ioMisc; } ioParam;
	struct { long ioDirID; struct { long fdType, fdCreator; }
	ioFlFndrInfo; } fileParam; } HParamBlockRec;
OSErr PBHOpenSync(HParamBlockRec *);
OSErr PBHCreateSync(HParamBlockRec *);
OSErr PBHDeleteSync(HParamBlockRec *);
OSErr PBHRenameSync(HParamBlockRec *);
OSErr PBHGetFInfoSync(HParamBlockRec *);
OSErr PBHSetFInfoSync(HParamBlockRec *);

/* No temporary memory */
#define _Gestalt              0
#define gestaltSystemVersion  0
#define Gestalt(s, r)         ((void)(r), -1)
#define TempNewHandle(n, e)   (*(e) = -1, (Handle)0)
#define MoveHHi(h)            ((void)0)
#define HLock(h)              ((void)0)
#define DisposeHandle(h)      ((void)(h))
#define HUnlock(h)            ((void)0)
#define HNoPurge(h)           ((void)0)
#define HPurge(h)             ((void)0)
Handle GetResource(long, short);        /* the home page only */
long GetHandleSize(Handle);
typedef unsigned char TrapType;
#endif
