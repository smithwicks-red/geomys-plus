/*
 * unit.c - signature and certificate checks fed from stdin
 *
 * Lines (fields in hex, "-" for empty):
 *   ed   PK MSG SIG          -> prints 1 or 0
 *   cert SCHEME DER MSG SIG  -> parses DER, verifies; prints the result
 *                               code (0 = good) or "parse N"
 *   ecdh CURVE K POINT       -> prints the resulting point or "bad"
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "smol_tls_int.h"

static unsigned char *
unhex(const char *s, size_t *len)
{
	size_t n = strcmp(s, "-") == 0 ? 0 : strlen(s) / 2, i;
	/* exact size, so that ASan sees any overrun */
	unsigned char *b = malloc(n ? n : 1);

	for (i = 0; i < n; i ++) {
		unsigned v = 0;
		sscanf(s + 2 * i, "%2x", &v);
		b[i] = (unsigned char)v;
	}
	*len = n;
	return b;
}

int
main(void)
{
	static char line[400000];

	printf("selftest %d\n", stls_selftest());
	while (fgets(line, sizeof line, stdin) != NULL) {
		char *f[6];
		unsigned char *b[6];
		size_t l[6];
		int n = 0, i;

		for (f[0] = strtok(line, " \n"); n < 5 && f[n] != NULL; ) {
			f[++ n] = strtok(NULL, " \n");
		}
		if (n == 0) {
			continue;
		}
		for (i = 1; i < n; i ++) {
			b[i] = unhex(f[i], &l[i]);
		}
		if (strcmp(f[0], "ed") == 0) {
			printf("%d\n", smol_ed25519_verify(b[1], b[2], l[2],
				b[3], l[3]));
		} else if (strcmp(f[0], "cert") == 0) {
			smol_leaf lf;
			int r = smol_leaf_parse(&lf, b[2], l[2]);

			if (r != 0) {
				printf("parse %d\n", r);
			} else {
				printf("%d\n", smol_leaf_verify(&lf,
					(unsigned)(b[1][0] << 8 | b[1][1]),
					b[3], l[3], b[4], l[4]));
			}
		} else if (strcmp(f[0], "ecdh") == 0) {
			if (!SMOL_EC->mul(b[3], l[3], b[2], l[2], b[1][0])) {
				printf("bad\n");
			} else {
				for (i = 0; i < (int)l[3]; i ++) {
					printf("%02x", b[3][i]);
				}
				printf("\n");
			}
		}
		for (i = 1; i < n; i ++) {
			free(b[i]);
		}
		fflush(stdout);
	}
	return 0;
}
