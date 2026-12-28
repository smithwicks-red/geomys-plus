/*
 * entropy.h - random seed for TLS. See the warning in entropy.c.
 */
#ifndef ENTROPY_H
#define ENTROPY_H

#define ENTROPY_SEED_LEN  32

/* Pure part: a SHA-256 pool. */
void entropy_add(const void *data, short len);
void entropy_extract(unsigned char out[ENTROPY_SEED_LEN]);

#ifndef SMOL_HOST_TEST
#include <Events.h>
void entropy_init(void);                    /* at launch: load the seed */
void entropy_event(const EventRecord *e);   /* every event, also null */
void entropy_time(void);                    /* something just happened */
/* 32 bytes for one connection. Also renews the seed file. */
void entropy_seed(unsigned char out[ENTROPY_SEED_LEN]);
#endif

#endif
