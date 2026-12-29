/*
 * trace.h - a log for tracking down freezes (build.sh --trace)
 *
 * Each line goes to "Geomys+ Log" on the Desktop and is on the disk
 * before trace() returns, so it survives a frozen Mac. No addresses the
 * user visits and nothing they type is written. Compiles to nothing
 * without GEOMYS_TRACE.
 */
#ifndef TRACE_H
#define TRACE_H

#ifdef GEOMYS_TRACE
void trace_begin(void);
void trace(const char *what, long a, long b);
#define TRACE_BEGIN()       trace_begin()
#define TRACE(what)         trace(what, 0L, 0L)
#define TRACE2(what, a, b)  trace(what, (long)(a), (long)(b))
#else
#define TRACE_BEGIN()       ((void)0)
#define TRACE(what)         ((void)0)
#define TRACE2(what, a, b)  ((void)0)
#endif

#endif
