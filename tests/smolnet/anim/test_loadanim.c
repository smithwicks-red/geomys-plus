/* Host test for src/smolnet/loadanim.c.
 * Build and run:  make -C tests/smolnet/anim test
 * "test_loadanim dump" prints every frame of one loop (for preview.py). */
#include <stdio.h>
#include <string.h>
#include "loadanim.h"

static int failures;

static void
check(int ok, const char *what, int k, int f)
{
	if (!ok) {
		printf("FAIL kind %d frame %d: %s\n", k, f, what);
		failures++;
	}
}

static void
check_frame(int k, int f)
{
	/* guard bytes around the buffer catch writes outside it */
	struct {
		char a[64];
		char rows[LOADANIM_ROWS][LOADANIM_COLS + 1];
		char b[64];
	} m;
	int r, i, marks = 0;

	memset(&m, 0x5A, sizeof m);
	loadanim_frame((short)k, (short)f, m.rows);
	for (i = 0; i < 64; i++)
		check(m.a[i] == 0x5A && m.b[i] == 0x5A, "guard", k, f);
	for (r = 0; r < LOADANIM_ROWS; r++) {
		check(m.rows[r][LOADANIM_COLS] == '\0', "NUL", k, f);
		check(strlen(m.rows[r]) == LOADANIM_COLS, "width", k, f);
		for (i = 0; i < LOADANIM_COLS; i++) {
			unsigned char c = (unsigned char)m.rows[r][i];
			check(c >= 0x20 && c < 0x7F, "printable", k, f);
			marks += c != ' ';
			check(r < loadanim_rows((short)k) || c == ' ' || k < 0 ||
			    k >= LOADANIM_KINDS, "row past the end", k, f);
		}
	}
	check(marks > 0, "blank frame", k, f);
}

int
main(int argc, char **argv)
{
	char a[LOADANIM_ROWS][LOADANIM_COLS + 1];
	char b[LOADANIM_ROWS][LOADANIM_COLS + 1];
	int k, f, r, n;

	if (argc > 1 && !strcmp(argv[1], "dump")) {
		for (k = 0; k < LOADANIM_KINDS; k++)
			for (f = 0; f < loadanim_frames((short)k); f++) {
				loadanim_frame((short)k, (short)f, a);
				printf("#%d %d %d\n", k, f, loadanim_rows((short)k));
				for (r = 0; r < loadanim_rows((short)k); r++)
					printf("%s\n", a[r]);
			}
		return 0;
	}

	for (k = 0; k < LOADANIM_KINDS; k++) {
		n = loadanim_frames((short)k);
		check(n >= 12 && n <= 64, "loop length", k, 0);
		for (f = 0; f < 4 * n; f++) {
			check_frame(k, f);
			loadanim_frame((short)k, (short)f, a);
			loadanim_frame((short)k, (short)(f % n), b);
			check(!memcmp(a, b, sizeof a), "wrap", k, f);
		}
		/* extremes, including a counter that overflowed */
		check_frame(k, 32767);
		check_frame(k, -32768);
		check_frame(k, -1);
	}
	{
		/* surprises: on the first load, about 1 in 5, spaced out */
		unsigned long dice = 12345;
		int hits = 0, gap = 0, lo = 99, hi = 0;

		loadanim_surprise_next();
		check(loadanim_pick(1, 5, 7) == 5, "first pick", 5, 0);
		for (f = 0; f < 100000; f++) {
			dice = dice * 1103515245UL + 12345UL;
			dice &= 0xFFFFFFFFUL;
			if (loadanim_pick(1, 5, dice >> 8) == 5) {
				hits++;
				if (gap < lo)
					lo = gap;
				if (gap > hi)
					hi = gap;
				gap = 0;
			} else
				gap++;
		}
		printf("surprises: 1 in %.1f, %d to %d plain loads between\n",
		    100000.0 / hits, lo, hi);
		check(lo >= 2 && hi <= 8, "spacing", 5, 0);
		for (f = 0; f < 50; f++)
			check(loadanim_pick(2, -1, f) == 2, "no special", 2, f);
	}
	check_frame(-1, 0);
	check_frame(99, 5);
	printf(failures ? "%d failures\n" : "all frames ok\n", failures);
	return failures != 0;
}
