/*
 * entropy.c - random seed for TLS
 *
 * Be honest about this: a classic Mac has no random number hardware,
 * and what is gathered here is modest. The pool is a SHA-256 state fed
 * with mouse positions, event times, clocks and network timing, and it
 * is carried from launch to launch in a seed file so it keeps growing.
 * That is fine against someone who only watches the network. It is not
 * a promise against someone who can guess when the machine was started
 * and has seen the seed file, least of all on the very first page of a
 * fresh install.
 */

#include <string.h>
#include "entropy.h"
#include "bearssl_hash.h"

static unsigned char g_pool[32];
static unsigned char g_buf[64];     /* gathered, not yet hashed */
static short g_fill;
static unsigned long g_count;

/* pool = SHA-256(pool, what, counter, buffer) */
static void
churn(unsigned char what, unsigned char out[32])
{
	static br_sha256_context c;

	g_count++;
	br_sha256_init(&c);
	br_sha256_update(&c, g_pool, sizeof(g_pool));
	br_sha256_update(&c, &what, 1);
	br_sha256_update(&c, &g_count, sizeof(g_count));
	br_sha256_update(&c, g_buf, sizeof(g_buf));
	br_sha256_out(&c, out);
}

void
entropy_add(const void *data, short len)
{
	const unsigned char *p = (const unsigned char *)data;

	/* Hashing each event would be slow on a 68000: fill a block */
	while (len-- > 0) {
		g_buf[g_fill++] ^= *p++;
		if (g_fill == (short)sizeof(g_buf)) {
			g_fill = 0;
			churn(0, g_pool);
		}
	}
}

void
entropy_extract(unsigned char out[ENTROPY_SEED_LEN])
{
	churn(1, out);
	churn(2, g_pool);       /* out can't be computed back from it */
}

#ifndef SMOL_HOST_TEST

#include <Events.h>
#include <OSUtils.h>
#include <Memory.h>
#include <Windows.h>
#include <Multiverse.h>
#include "preffile.h"
#include "sysutil.h"

#define SEED_FILE  ((ConstStr255Param)"\pGeomys+ Random Seed")

#define TRAP_MICROSECONDS  0xA193

/* The headers don't declare Microseconds for 68k: result in A0 (high)
 * and D0 (low) */
static unsigned long
microseconds_low(void)
{
	register unsigned long d0 __asm__("d0");

	__asm__ volatile(".short 0xA193" : "=d" (d0) : :
	    "d1", "d2", "a0", "a1", "cc", "memory");
	return d0;
}

void
entropy_time(void)
{
	static short have_us = -1;
	unsigned long t[2];

	if (have_us < 0)
		have_us = TrapAvailable(TRAP_MICROSECONDS) ? 1 : 0;
	t[0] = TickCount();
	t[1] = have_us ? microseconds_low() : 0;
	entropy_add(t, sizeof(t));
}

void
entropy_event(const EventRecord *e)
{
	static Point last;

	/* Null events only count when the mouse moved */
	if (e->what == nullEvent && e->where.h == last.h &&
	    e->where.v == last.v)
		return;
	last = e->where;
	entropy_add(e, sizeof(*e));
	entropy_time();
}

static void
save_seed(void)
{
	static unsigned char seed[32];

	entropy_extract(seed);
	(void)preffile_write(SEED_FILE, seed, sizeof(seed));
	memset(seed, 0, sizeof(seed));
}

void
entropy_init(void)
{
	static unsigned char seed[32];
	unsigned long v[6];
	long n;

	n = sizeof(seed);
	(void)preffile_read(SEED_FILE, seed, &n);
	entropy_add(seed, (short)n);

	GetDateTime(&v[0]);
	v[1] = (unsigned long)FreeMem();
	v[2] = (unsigned long)LMGetRndSeed();
	v[3] = (unsigned long)v;
	v[4] = (unsigned long)NewHandle(0);
	if (v[4])
		DisposeHandle((Handle)v[4]);
	v[5] = (unsigned long)FrontWindow();
	entropy_add(v, sizeof(v));
	entropy_time();

	/* Replace the file right away: the same seed must never start
	 * two launches */
	save_seed();
}

void
entropy_seed(unsigned char out[ENTROPY_SEED_LEN])
{
	entropy_time();
	entropy_extract(out);
	save_seed();
}

#endif /* SMOL_HOST_TEST */
