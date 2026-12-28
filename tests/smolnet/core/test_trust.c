/* Host tests for the pure parts of tofu.c and entropy.c */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../src/smolnet/tofu.h"
#include "../../../src/smolnet/entropy.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

int
main(void)
{
	TofuTable *t = malloc(sizeof(*t));
	unsigned char a[32], b[32], c[32];
	char host[64];
	short i, at;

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
