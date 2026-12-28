/*
 * fuzz.c - mutates server flights and feeds them to the client
 *
 * usage: fuzz ITERATIONS FILE...    (FILE: recording from stls_client -R;
 *                                    a name containing "12" is TLS 1.2)
 *
 * 1. Raw: the recorded bytes, damaged, through the public interface.
 * 2. Deep (TLS 1.3): the handshake keys are taken from the client, the
 *    flight is decrypted here, damaged in the clear and handed to the
 *    message layer, which record protection would otherwise shield.
 * Run it under ASan and UBSan. Any success with damaged data that the
 * transcript covers is a failure.
 */
#include "../../../src/tls/smol_tls13.c"
#include <stdio.h>

static uint32_t rs = 0x12345678;

static uint32_t
rnd(uint32_t n)
{
	rs ^= rs << 13;
	rs ^= rs >> 17;
	rs ^= rs << 5;
	return rs % n;
}

static size_t
mutate(unsigned char *b, size_t len, size_t max)
{
	int k;

	for (k = 1 + (int)rnd(3); k > 0 && len > 8; k --) {
		size_t p = rnd((uint32_t)len), n;

		switch (rnd(7)) {
		case 0: b[p] ^= (unsigned char)(1u << rnd(8)); break;
		case 1: b[p] = (unsigned char)rnd(256); break;
		case 2: b[p] = rnd(2) ? 0xFF : 0; break;
		case 3: len = p; break;                 /* truncate */
		case 4:                                 /* delete */
			n = 1 + rnd(16);
			if (p + n < len) {
				memmove(b + p, b + p + n, len - p - n);
				len -= n;
			}
			break;
		case 5:                                 /* insert */
			n = 1 + rnd(16);
			if (len + n <= max) {
				memmove(b + p + n, b + p, len - p);
				len += n;
			}
			break;
		case 6:                                 /* nudge a length */
			if (p + 1 < len) {
				b[p + 1] = (unsigned char)(b[p + 1]
					+ (rnd(2) ? 1 : -1));
			}
			break;
		}
	}
	return len;
}

static SmolTLS *
new_client(int tls12)
{
	unsigned char seed[48];
	int i;

	for (i = 0; i < 48; i ++) {
		seed[i] = (unsigned char)(i * 7 + 1);
	}
	return stls_new("localhost", seed, 48,
		tls12 ? STLS_FLAG_TLS12 : 0, NULL, NULL);
}

/* Copy a client that has just derived its handshake keys; saves doing the
 * key exchange for every run. */
static SmolTLS *
clone(const SmolTLS *t)
{
	SmolTLS *c = malloc(sizeof *c);

	*c = *t;
	c->sni = NULL;
	c->t13 = malloc(sizeof *c->t13);
	memcpy(c->t13, t->t13, sizeof *c->t13);
	return c;
}

static void
drain(SmolTLS *t)
{
	unsigned char b[700];
	size_t n;

	while (stls_read(t, b, sizeof b) > 0);
	stls_pending(t, &n);
	stls_sent(t, n);
}

/* Returns the final state. */
static int
play(SmolTLS *t, const unsigned char *d, size_t len)
{
	size_t off = 0;

	drain(t);
	while (off < len) {
		size_t n = 1 + rnd(2000);
		unsigned char *c;

		if (n > len - off) {
			n = len - off;
		}
		c = malloc(n);          /* exact size for ASan */
		memcpy(c, d + off, n);
		off += stls_feed(t, c, n);
		free(c);
		drain(t);
	}
	if (stls_state(t) == STLS_READY) {
		static const char rq[] = "gemini://localhost/\r\n";

		stls_write(t, rq, sizeof rq - 1);
		drain(t);
	}
	stls_eof(t);
	stls_error_text(t);
	return stls_state(t);
}

int
main(int argc, char **argv)
{
	long iters = atol(argv[1]), i;
	int a;
	long good = 0, total = 0;

	for (a = 2; a < argc; a ++) {
		static unsigned char orig[65536], work[66000], clear[65536];
		FILE *f = fopen(argv[a], "rb");
		size_t len, hs_len, off, clen;
		int tls12 = strstr(argv[a], "12") != NULL;
		SmolTLS *t, *tmpl;
		int counts[5] = { 0, 0, 0, 0, 0 };

		if (f == NULL) {
			perror(argv[a]);
			return 1;
		}
		len = fread(orig, 1, sizeof orig, f);
		fclose(f);
		t = new_client(tls12);
		if (play(t, orig, len) == STLS_ERROR
			&& stls_error(t) != STLS_ERR_TRUNCATED)
		{
			printf("%s: replay failed: %s\n", argv[a],
				stls_error_text(t));
			return 1;
		}
		stls_free(t);

		for (i = 0; i < iters; i ++) {
			memcpy(work, orig, len);
			t = new_client(tls12);
			clen = mutate(work, len, sizeof work);
			counts[play(t, work, clen)] ++;
			stls_free(t);
			total ++;
		}
		printf("%-14s raw : hs %d ready %d closed %d error %d "
			"retry %d\n", argv[a], counts[0], counts[1],
			counts[2], counts[3], counts[4]);
		if (tls12) {
			continue;
		}

		/* Deep. Feed up to the first encrypted record. */
		off = 0;
		while (orig[off] != REC_APPDATA) {
			off += 5 + (size_t)br_dec16be(orig + off + 3);
		}
		hs_len = off;
		t = new_client(0);
		stls_feed(t, orig, hs_len);
		clen = 0;
		while (off < len) {
			unsigned char nonce[12];
			size_t rl = br_dec16be(orig + off + 3);
			keys13 k = t->t13->rd;

			memcpy(work, orig + off, 5 + rl);
			next_nonce(&t->t13->rd, nonce);
			if (orig[off] != REC_APPDATA || !t13_aead(t->t13->suite,
				k.key, nonce, work, 5, work + 5, rl - 16,
				work + 5 + rl - 16, 0))
			{
				break;          /* application keys from here */
			}
			memcpy(clear + clen, work + 5, rl - 17);
			clen += rl - 17;
			off += 5 + rl;
		}
		stls_free(t);
		tmpl = new_client(0);
		stls_feed(tmpl, orig, hs_len);
		memset(counts, 0, sizeof counts);
		for (i = -1; i < iters * 4; i ++) {
			size_t n, m;

			t = clone(tmpl);
			memcpy(work, clear, clen);
			m = i < 0 ? clen : mutate(work, clen, sizeof work);
			for (off = 0; off < m
				&& stls_state(t) == STLS_HANDSHAKE; off += n)
			{
				unsigned char *c;

				n = rnd(4) == 0 ? 1 + rnd(40) : m - off;
				if (n > m - off) {
					n = m - off;
				}
				c = malloc(n);
				memcpy(c, work + off, n);
				on_handshake_data(t, c, n);
				free(c);
			}
			if (i < 0 && stls_state(t) != STLS_READY) {
				printf("%s: deep replay failed\n", argv[a]);
				return 1;
			}
			if (i >= 0) {
				counts[stls_state(t)] ++;
				total ++;
				if (stls_state(t) == STLS_READY && !(m >= clen
					&& memcmp(work, clear, clen) == 0))
				{
					good ++;
				}
			}
			stls_free(t);
		}
		stls_free(tmpl);
		printf("%-14s deep: hs %d ready %d closed %d error %d "
			"retry %d\n", argv[a], counts[0], counts[1],
			counts[2], counts[3], counts[4]);
	}
	printf("fuzz: %ld runs, %ld damaged handshakes accepted\n",
		total, good);
	return good != 0;
}
