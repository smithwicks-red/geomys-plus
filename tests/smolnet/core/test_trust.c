/* Host tests for the pure parts of tofu.c and entropy.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "macstub.h"
#include "../../../src/smolnet/preffile.h"
#include "../../../src/smolnet/tofu.h"
#include "../../../src/smolnet/entropy.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- A disk in memory ---- */

#define FILES 8
static struct { char name[32]; unsigned char data[30000]; long len; }
    disk[FILES];
static int open_ref = -1, fail_open, fail_read, fail_write, fail_rename;
static long open_pos;

static int
lookup(const unsigned char *p)
{
	int i;

	for (i = 0; i < FILES; i++)
		if (disk[i].name[0] && strlen(disk[i].name) == p[0] &&
		    !memcmp(disk[i].name, p + 1, p[0]))
			return i;
	return -1;
}
static int
exists(const char *name)
{
	int i;

	for (i = 0; i < FILES; i++)
		if (!strcmp(disk[i].name, name))
			return i + 1;
	return 0;
}
OSErr prefs_get_location(short *v, long *d) { *v = 1; *d = 2; return 0; }
OSErr PBHOpenSync(HParamBlockRec *p)
{
	int i = lookup(p->ioParam.ioNamePtr);

	if (i < 0)
		return fnfErr;
	if (fail_open)
		return ioErr;
	CHECK(open_ref < 0);
	open_ref = i;
	open_pos = 0;
	if (p->ioParam.ioPermssn == fsWrPerm)
		disk[i].len = 0;
	p->ioParam.ioRefNum = 9;
	return 0;
}
OSErr PBHCreateSync(HParamBlockRec *p)
{
	int i;

	if (lookup(p->ioParam.ioNamePtr) >= 0)
		return dupFNErr;
	for (i = 0; disk[i].name[0]; i++)
		;
	memcpy(disk[i].name, p->ioParam.ioNamePtr + 1,
	    p->ioParam.ioNamePtr[0]);
	disk[i].name[p->ioParam.ioNamePtr[0]] = 0;
	disk[i].len = 0;
	return 0;
}
OSErr PBHDeleteSync(HParamBlockRec *p)
{
	int i = lookup(p->ioParam.ioNamePtr);

	if (i < 0)
		return fnfErr;
	disk[i].name[0] = 0;
	return 0;
}
OSErr PBHRenameSync(HParamBlockRec *p)
{
	int i = lookup(p->ioParam.ioNamePtr);
	unsigned char *to = (unsigned char *)p->ioParam.ioMisc;

	CHECK(to[0] <= 31);
	if (i < 0)
		return fnfErr;
	if (fail_rename && --fail_rename == 0)
		return ioErr;
	if (lookup(to) >= 0)
		return dupFNErr;
	memcpy(disk[i].name, to + 1, to[0]);
	disk[i].name[to[0]] = 0;
	return 0;
}
OSErr PBHGetFInfoSync(HParamBlockRec *p)
{
	return lookup(p->ioParam.ioNamePtr) < 0 ? fnfErr : 0;
}
OSErr PBHSetFInfoSync(HParamBlockRec *p) { return PBHGetFInfoSync(p); }
OSErr FSRead(short r, long *n, void *b)
{
	long have = disk[open_ref].len - open_pos;

	(void)r;
	if (fail_read)
		return ioErr;
	if (*n > have)
		*n = have;
	memcpy(b, disk[open_ref].data + open_pos, (size_t)*n);
	open_pos += *n;
	return *n < have ? 0 : eofErr;
}
OSErr FSWrite(short r, long *n, const void *b)
{
	(void)r;
	if (fail_write)
		return dskFulErr;
	memcpy(disk[open_ref].data + disk[open_ref].len, b, (size_t)*n);
	disk[open_ref].len += *n;
	return 0;
}
OSErr FSClose(short r) { (void)r; open_ref = -1; return 0; }
OSErr FlushVol(void *n, short v) { (void)n; (void)v; return 0; }
void GetDateTime(unsigned long *t) { static unsigned long now = 1000; *t = now++; }

#define KNOWN "Geomys+ Known Hosts"
#define BAD   "Geomys+ Known Hosts (bad)"
#define OLD   "Geomys+ Known Hosts (old)"

/* What each launch sees. argv picks one, as the module keeps its doubts
 * until the program ends. */
static int
file_tests(int which)
{
	static unsigned char a[32] = "aaaa", b[32] = "bbbb";
	static unsigned char before[30000];
	long len;
	int k;

	/* a first launch, then three known hosts */
	CHECK(tofu_check("one", 1965, a) == TOFU_NEW);
	CHECK(tofu_check("two", 1965, a) == TOFU_NEW);
	CHECK(tofu_check("three", 1965, a) == TOFU_NEW);
	CHECK(tofu_check("one", 1965, a) == TOFU_SAME);
	CHECK(tofu_check("one", 1965, b) == TOFU_CHANGED);
	CHECK(tofu_check("one", 1965, a) == TOFU_SAME);
	k = exists(KNOWN);
	CHECK(k && !exists(OLD) && !exists(BAD));
	len = disk[k - 1].len;
	memcpy(before, disk[k - 1].data, (size_t)len);

	switch (which) {
	case 0:         /* can't be read: ask, and never touch it */
	case 1:
		*(which ? &fail_open : &fail_read) = 1;
		CHECK(tofu_check("one", 1965, b) == TOFU_UNSURE);
		CHECK(tofu_check("new", 1965, a) == TOFU_UNSURE);
		CHECK(tofu_trust("one", 1965, b) == TOFU_UNSAVED);
		CHECK(tofu_check("one", 1965, b) == TOFU_SAME);
		CHECK(tofu_check("one", 1965, a) == TOFU_CHANGED);
		fail_open = fail_read = 0;
		CHECK(tofu_check("two", 1965, b) == TOFU_CHANGED);
		CHECK(tofu_check("new", 1965, a) == TOFU_UNSURE);
		CHECK(tofu_trust("new", 1965, a) == TOFU_UNSAVED);
		k = exists(KNOWN);
		CHECK(k && disk[k - 1].len == len &&
		    !memcmp(before, disk[k - 1].data, (size_t)len));
		break;
	case 2:         /* damaged header: everyone is saved */
		disk[k - 1].data[0] ^= 1;
		CHECK(tofu_check("one", 1965, b) == TOFU_CHANGED);
		CHECK(tofu_check("two", 1965, a) == TOFU_SAME);
		CHECK(exists(BAD) && exists(KNOWN));
		CHECK(tofu_check("new", 1965, a) == TOFU_UNSURE);
		CHECK(tofu_trust("new", 1965, a) == TOFU_SAME);
		CHECK(tofu_check("new", 1965, a) == TOFU_SAME);
		break;
	case 3:         /* one entry damaged: that one asks */
		disk[k - 1].data[len - 3 * (long)sizeof(TofuEntry) + 1] ^= 4;
		CHECK(tofu_check("one", 1965, b) == TOFU_UNSURE);
		CHECK(tofu_check("two", 1965, b) == TOFU_CHANGED);
		CHECK(tofu_check("three", 1965, a) == TOFU_SAME);
		CHECK(exists(BAD));
		break;
	case 4:         /* cut off */
		disk[k - 1].len -= 5;
		CHECK(tofu_check("three", 1965, b) == TOFU_UNSURE);
		CHECK(tofu_check("one", 1965, a) == TOFU_SAME);
		break;
	case 5:         /* empty file */
		disk[k - 1].len = 0;
		CHECK(tofu_check("one", 1965, b) == TOFU_UNSURE);
		break;
	case 6:         /* damaged and the disk is full: it stays */
		disk[k - 1].data[0] ^= 1;
		fail_write = 1;
		CHECK(tofu_check("one", 1965, b) == TOFU_CHANGED);
		CHECK(tofu_check("new", 1965, b) == TOFU_UNSURE);
		k = exists(KNOWN);
		CHECK(k && disk[k - 1].len == len);
		break;
	case 7:         /* full disk: old list kept, change still seen */
		fail_write = 1;
		CHECK(tofu_check("new", 1965, a) == TOFU_UNSAVED);
		CHECK(tofu_check("new", 1965, b) == TOFU_CHANGED);
		CHECK(tofu_check("two", 1965, b) == TOFU_CHANGED);
		break;
	case 8:         /* a rename fails at either step */
		for (k = 1; k <= 2; k++) {
			fail_rename = k;
			CHECK(tofu_check(k == 1 ? "n1" : "n2", 1965, a) ==
			    TOFU_UNSAVED);
			CHECK(tofu_check("two", 1965, b) == TOFU_CHANGED);
			CHECK(exists(KNOWN));
		}
		break;
	case 9:         /* crash between the renames */
		strcpy(disk[k - 1].name, OLD);
		CHECK(tofu_check("one", 1965, b) == TOFU_CHANGED);
		CHECK(tofu_check("new", 1965, a) == TOFU_NEW);
		CHECK(exists(KNOWN) && !exists(OLD));
		CHECK(tofu_check("one", 1965, a) == TOFU_SAME);
		break;
	}
	printf("trust, file case %d: %d failed\n", which, fails);
	return fails != 0;
}

int
main(int argc, char **argv)
{
	TofuTable *t = malloc(sizeof(*t));
	unsigned char a[32], b[32], c[32];
	char host[64];
	short i, at;

	if (argc > 1) {
		free(t);
		return file_tests(atoi(argv[1]));
	}

	memset(a, 1, 32);
	memset(b, 1, 32);
	b[31] = 2;

	/* garbage, empty and cut-off files */
	memset(t, 0xFF, sizeof(*t));
	tofu_table_fix(t, sizeof(*t));
	CHECK(t->count == 0);
	tofu_table_fix(t, 0);
	CHECK(t->count == 0);
	CHECK(tofu_table_check(t, "h", 1965, a, &at) == TOFU_NEW);

	tofu_table_put(t, "h", 1965, a, 10);
	CHECK(tofu_table_check(t, "h", 1965, a, &at) == TOFU_SAME && at == 0);
	CHECK(tofu_table_check(t, "h", 1965, b, &at) == TOFU_CHANGED);
	CHECK(tofu_table_check(t, "h", 1966, b, &at) == TOFU_NEW);
	tofu_table_put(t, "h", 1965, b, 11);
	CHECK(t->count == 1);
	CHECK(tofu_table_check(t, "h", 1965, b, &at) == TOFU_SAME);

	for (i = 0; i < TOFU_MAX - 1; i++) {
		sprintf(host, "h%d.example", i);
		tofu_table_put(t, host, 1965, a, 100 + i);
	}
	CHECK(t->count == TOFU_MAX);
	tofu_table_put(t, "h", 1965, b, 1000);          /* fresh again */
	tofu_table_put(t, "new", 1965, a, 1001);        /* evicts h0 */
	CHECK(t->count == TOFU_MAX);
	CHECK(tofu_table_check(t, "h0.example", 1965, a, &at) == TOFU_NEW);
	CHECK(tofu_table_check(t, "h1.example", 1965, a, &at) == TOFU_SAME);
	CHECK(tofu_table_check(t, "h", 1965, b, &at) == TOFU_SAME);

	CHECK(tofu_table_size(t) == (long)sizeof(*t));
	tofu_table_fix(t, tofu_table_size(t) - 1);      /* last one cut */
	CHECK(t->count == TOFU_MAX - 1);
	tofu_table_fix(t, 5);
	CHECK(t->count == 0);
	free(t);

	entropy_extract(a);
	entropy_extract(b);
	CHECK(memcmp(a, b, 32) != 0);
	entropy_add("x", 1);            /* not yet a full block */
	entropy_extract(c);
	CHECK(memcmp(b, c, 32) != 0 && memcmp(a, c, 32) != 0);
	for (i = 0; i < 1000; i++)
		entropy_add(&i, sizeof(i));
	entropy_extract(a);
	CHECK(memcmp(a, c, 32) != 0);

	printf("trust: %d failed\n", fails);
	return fails != 0;
}
