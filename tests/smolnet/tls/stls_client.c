/*
 * stls_client.c - drives src/tls over a socket, or over a recording
 *
 * usage: stls_client [options] host port
 *   -2         start with TLS 1.2 (otherwise 1.3 with fallback)
 *   -n         no fallback: report RETRY_TLS12 and stop
 *   -c N       feed N bytes at a time (default 4096)
 *   -r N       read at most N bytes at a time (default 512)
 *   -s NAME    host name given to stls_new (default: host)
 *   -q TEXT    request line, CRLF added (default gemini://NAME/)
 *   -R FILE    record the bytes received from the server
 *   -P FILE    replay FILE instead of connecting
 *   -a N       make the Nth yield call cancel
 *   -i NAME    make an identity and show it; -I shows it to a server that
 *              has another certificate than expected (it must not get it)
 *   -f N       make the Nth allocation fail
 * The seed is fixed, so a recording can be replayed.
 *
 * Built with -Wl,--wrap=malloc,--wrap=free to measure heap use.
 */
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "smol_tls.h"
#include "smol_tls_errors.h"
#include "bearssl_hash.h"

/* ---- heap accounting ---- */
void *__real_malloc(size_t n);
void __real_free(void *p);
static size_t heap_now, heap_peak;
static long heap_fail_at;       /* -f N: fail the Nth allocation */

void *
__wrap_malloc(size_t n)
{
	size_t *p;

	if (heap_fail_at > 0 && -- heap_fail_at == 0) {
		return NULL;
	}
	p = __real_malloc(n + 16);
	if (p == NULL) {
		return NULL;
	}
	p[0] = n;
	memset((char *)p + 16, 0xA5, n);        /* catch reads of garbage */
	heap_now += n;
	if (heap_now > heap_peak) {
		heap_peak = heap_now;
	}
	return (char *)p + 16;
}

void
__wrap_free(void *q)
{
	size_t *p;

	if (q == NULL) {
		return;
	}
	p = (size_t *)(void *)((char *)q - 16);
	heap_now -= p[0];
	__real_free(p);
}

/* ---- stack painting (meaningful without sanitizers only) ---- */
#define PAINT 40000
static uintptr_t paint_lo, paint_hi;

static void __attribute__((noinline, no_sanitize("address")))
stack_paint(void)
{
	volatile unsigned char a[PAINT];
	size_t i;

	for (i = 0; i < PAINT; i ++) {
		a[i] = 0x5C;
	}
	paint_lo = (uintptr_t)a;
	paint_hi = paint_lo + PAINT;
}

static size_t __attribute__((noinline, no_sanitize("address")))
stack_used(void)
{
	volatile unsigned char *p;

	for (p = (volatile unsigned char *)paint_lo;
		(uintptr_t)p < paint_hi && *p == 0x5C; p ++);
	return (size_t)(paint_hi - (uintptr_t)p);
}

static long yields, abort_at;

static int
on_yield(void *ctx)
{
	(void)ctx;
	yields ++;
	return abort_at > 0 && yields >= abort_at;
}

static int
dial(const char *host, const char *port)
{
	struct sockaddr_in sa;
	int fd;

	memset(&sa, 0, sizeof sa);
	sa.sin_family = AF_INET;
	sa.sin_port = htons((unsigned short)atoi(port));
	if (inet_pton(AF_INET, host, &sa.sin_addr) != 1) {
		return -1;
	}
	fd = socket(AF_INET, SOCK_STREAM, 0);
	if (connect(fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
		perror("connect");
		return -1;
	}
	return fd;
}

int
main(int argc, char **argv)
{
	const char *sni = NULL, *req = NULL, *recf = NULL, *play = NULL;
	const char *host, *port;
	int flags = 0, nofall = 0, o, fd, retried = 0, i;
	size_t chunk = 4096, rchunk = 512;
	unsigned char seed[48];
	static unsigned char net[16384], buf[16384];
	char rq[1100];
	FILE *in, *rec;
	SmolTLS *t;
	size_t nlen, noff, body, reqoff, n;
	br_sha256_context sc;
	unsigned char h[32];
	int eof, wrongfp = 0;
	const unsigned char *p;
	const char *idname = NULL;
	static unsigned char ikey[STLS_KEY_LEN], icert[STLS_CERT_MAX];
	static unsigned char known[32];
	size_t icert_len = 0;

	static char obuf[4096];
	size_t heap_base;

	setvbuf(stdout, obuf, _IOFBF, sizeof obuf);
	while ((o = getopt(argc, argv, "2nc:r:s:q:R:P:a:f:i:I")) != -1) {
		switch (o) {
		case '2': flags = STLS_FLAG_TLS12; break;
		case 'n': nofall = 1; break;
		case 'c': chunk = (size_t)atol(optarg); break;
		case 'r': rchunk = (size_t)atol(optarg); break;
		case 's': sni = optarg; break;
		case 'q': req = optarg; break;
		case 'R': recf = optarg; break;
		case 'P': play = optarg; break;
		case 'a': abort_at = atol(optarg); break;
		case 'i': idname = optarg; break;
		case 'I': wrongfp = 1; break;
		case 'f': heap_fail_at = atol(optarg); break;
		default: return 99;
		}
	}
	host = optind < argc ? argv[optind] : "127.0.0.1";
	port = optind + 1 < argc ? argv[optind + 1] : "1965";
	if (sni == NULL) {
		sni = host;
	}
	if (req == NULL) {
		snprintf(rq, sizeof rq, "gemini://%s/\r\n", sni);
	} else {
		snprintf(rq, sizeof rq, "%s\r\n", req);
	}
	for (i = 0; i < (int)sizeof seed; i ++) {
		seed[i] = (unsigned char)(i * 7 + 1);
	}

	if (idname != NULL) {
		i = stls_make_identity(idname, seed, sizeof seed, on_yield,
			NULL, ikey, icert, &icert_len);
		if (i != 0) {
			printf("identity err=%d\n", i);
			return 95;
		}
		if (getenv("STLS_FP") != NULL) {
			for (i = 0; i < 32; i ++) {
				unsigned v;

				sscanf(getenv("STLS_FP") + 2 * i, "%2x", &v);
				known[i] = (unsigned char)v;
			}
		}
		known[0] ^= (unsigned char)wrongfp;
		if (getenv("STLS_CERT_OUT") != NULL) {
			FILE *f = fopen(getenv("STLS_CERT_OUT"), "wb");

			fwrite(icert, 1, icert_len, f);
			fclose(f);
		}
	}

again:
	fd = -1;
	in = rec = NULL;
	if (play != NULL) {
		in = fopen(play, "rb");
	} else {
		fd = dial(host, port);
		if (fd < 0) {
			return 98;
		}
	}
	if (recf != NULL) {
		rec = fopen(recf, "wb");
	}
	br_sha256_init(&sc);
	body = reqoff = nlen = noff = 0;
	eof = 0;
	heap_base = heap_peak = heap_now;
	stack_paint();
	t = stls_new(sni, seed, sizeof seed, flags, on_yield, NULL);
	if (t == NULL) {
		printf("stls_new failed\n");
		return 97;
	}
	if (idname != NULL && !stls_set_identity(t, ikey, icert, icert_len,
		known))
	{
		printf("stls_set_identity failed\n");
		stls_free(t);
		return 94;
	}
	for (;;) {
		/* 1. ciphertext out */
		p = stls_pending(t, &n);
		if (n > 0) {
			if (fd >= 0) {
				ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
				if (w <= 0) {
					stls_eof(t);
				} else {
					n = (size_t)w;
				}
			}
			stls_sent(t, n);
			continue;
		}
		/* 2. plaintext in */
		while ((n = stls_read(t, buf, rchunk)) > 0) {
			br_sha256_update(&sc, buf, n);
			body += n;
		}
		i = stls_state(t);
		if (i == STLS_ERROR || i == STLS_CLOSED
			|| i == STLS_RETRY_TLS12)
		{
			break;
		}
		/* 3. request */
		if (i == STLS_READY && reqoff < strlen(rq)) {
			n = stls_write(t, rq + reqoff, strlen(rq) - reqoff);
			reqoff += n;
			if (n > 0) {
				continue;
			}
		}
		/* 4. ciphertext in */
		if (noff < nlen) {
			n = nlen - noff;
			if (n > chunk) {
				n = chunk;
			}
			noff += stls_feed(t, net + noff, n);
			continue;
		}
		if (eof) {
			stls_eof(t);
			continue;
		}
		if (in != NULL) {
			nlen = fread(net, 1, sizeof net, in);
		} else {
			ssize_t r = recv(fd, net, sizeof net, 0);
			nlen = r > 0 ? (size_t)r : 0;
		}
		noff = 0;
		if (nlen == 0) {
			eof = 1;
		} else if (rec != NULL) {
			fwrite(net, 1, nlen, rec);
		}
	}
	if (rec != NULL) {
		fclose(rec);
	}
	if (in != NULL) {
		fclose(in);
	}
	if (fd >= 0) {
		close(fd);
	}
	if (i == STLS_RETRY_TLS12 && !nofall) {
		stls_free(t);
		flags = STLS_FLAG_TLS12;
		retried = 1;
		goto again;
	}
	br_sha256_out(&sc, h);
	printf("state=%d err=%d ver=\"%s\" retried=%d body=%lu sha=",
		i, stls_error(t), stls_version_text(t), retried,
		(unsigned long)body);
	for (o = 0; o < 32; o ++) {
		printf("%02x", h[o]);
	}
	printf(" fp=");
	for (o = 0; o < 32; o ++) {
		printf("%02x", stls_cert_sha256(t)[o]);
	}
	printf(" id=%d yields=%ld heap=%lu stack=%lu text=\"%s\"\n",
		stls_identity_state(t), yields,
		(unsigned long)(heap_peak - heap_base),
		(unsigned long)stack_used(),
		stls_error_text(t));
	stls_free(t);
	if (in == NULL && rec == NULL && heap_now != heap_base) {
		printf("LEAK %ld bytes\n", (long)(heap_now - heap_base));
		return 96;
	}
	return i == STLS_ERROR ? 1 : i == STLS_RETRY_TLS12 ? 3 : 0;
}
