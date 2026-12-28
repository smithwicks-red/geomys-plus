/* Host tests for the pure part of ident.c: who is shown where */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../../src/smolnet/ident.h"

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static IdentTable *t;
static const unsigned char S[32] = { 1 }, S2[32] = { 2 };

/* Name shown at an address, or "" */
static const char *
at(const char *host, unsigned short port, const char *sel)
{
	short i = ident_table_find(t, host, port, sel);

	return i < 0 ? "" : ident_table_get(t, t->s[i].id)->name;
}
static unsigned long
add(const char *name)
{
	static Ident e;
	unsigned long id = 0;

	memset(&e, 0, sizeof(e));
	strcpy(e.name, name);
	e.cert_len = 300;
	CHECK(ident_table_add(t, &e, &id) == IDENT_OK && id);
	return id;
}
#define IS(a, b)  CHECK(!strcmp(a, b))
static const char *
scope(const char *sel)
{
	static char p[IDENT_PATH_LEN];

	ident_scope(sel, p, sizeof(p));
	return p;
}

int
main(void)
{
	unsigned long gus, bob, eve;
	char longsel[300];
	int i;

	t = malloc(sizeof(*t));
	ident_table_init(t);
	ident_table_seal(t);
	CHECK(ident_table_ok(t, sizeof(*t)));
	gus = add("Gus");
	bob = add("Bob");
	IS(at("a.org", 1965, "/"), "");

	CHECK(ident_table_bind(t, gus, "a.org", 1965, "/app/", S) == IDENT_OK);
	IS(at("a.org", 1965, "/app/"), "Gus");
	IS(at("a.org", 1965, "/app"), "Gus");
	IS(at("a.org", 1965, "/app?x"), "Gus");
	IS(at("a.org", 1965, "/app/x/y?z"), "Gus");
	IS(at("a.org", 1965, "/apple"), "");
	IS(at("a.org", 1965, "/"), "");
	IS(at("a.org", 1965, ""), "");
	IS(at("a.org", 1965, "/x?/app/"), "");
	IS(at("a.org", 1966, "/app/"), "");
	IS(at("b.org", 1965, "/app/"), "");
	IS(at("a.org.evil.org", 1965, "/app/"), "");

	/* the closest one wins; a wider choice replaces those inside */
	CHECK(ident_table_bind(t, bob, "a.org", 1965, "/app/bob/", S) == 0);
	IS(at("a.org", 1965, "/app/bob/1"), "Bob");
	IS(at("a.org", 1965, "/app/1"), "Gus");
	CHECK(ident_table_bind(t, bob, "a.org", 1965, "/", S) == 0);
	CHECK(t->sites == 1);
	IS(at("a.org", 1965, "/app/1"), "Bob");
	IS(at("a.org", 1965, ""), "Bob");
	IS(at("b.org", 1965, "/"), "");

	/* tricks with encoded dots and slashes */
	CHECK(ident_table_bind(t, gus, "s.org", 1965, "/~gus/", S) == 0);
	IS(at("s.org", 1965, "/~gus/a%20b?%2e"), "Gus");
	IS(at("s.org", 1965, "/~gus/%2e%2e/~eve/log"), "");
	IS(at("s.org", 1965, "/~gus/.%2E/~eve/log"), "");
	IS(at("s.org", 1965, "/~gus/..%2f~eve/log"), "");
	IS(at("a.org", 1965, "/x%2Fy"), "Bob");
	IS(scope("/~gus/x%2fy"), "/");

	/* a new certificate, for one server only */
	CHECK(ident_table_trust(t, "s.org", 1965, S) == 0);
	CHECK(ident_table_trust(t, "s.org", 1965, S2) == 1);
	CHECK(!memcmp(t->s[ident_table_find(t, "s.org", 1965,
	    "/~gus/")].server, S2, 32));
	CHECK(!memcmp(t->s[ident_table_find(t, "a.org", 1965,
	    "/")].server, S, 32));
	ident_table_unbind(t, ident_table_find(t, "s.org", 1965, "/~gus/"));
	CHECK(t->sites == 1);

	/* bad input */
	CHECK(ident_table_bind(t, 99, "a.org", 1965, "/", S) == IDENT_NONE);
	CHECK(ident_table_bind(t, gus, "a.org", 1965, "app/", S) != IDENT_OK);
	CHECK(ident_table_bind(t, gus, "a.org", 1965, "/app", S) != IDENT_OK);
	CHECK(ident_table_bind(t, gus, "a.org", 1965, "", S) != IDENT_OK);
	CHECK(t->sites == 1);

	/* full: refuses, but replacing still works */
	for (i = 1; i < IDENT_SITES; i++) {
		char h[20];

		sprintf(h, "h%d.org", i);
		CHECK(ident_table_bind(t, gus, h, 1965, "/", S) == IDENT_OK);
	}
	CHECK(ident_table_bind(t, gus, "x.org", 1965, "/", S) == IDENT_FULL);
	CHECK(ident_table_bind(t, gus, "a.org", 1965, "/", S) == IDENT_OK);
	IS(at("a.org", 1965, "/"), "Gus");
	ident_table_seal(t);
	CHECK(ident_table_ok(t, sizeof(*t)));

	/* damage */
	CHECK(!ident_table_ok(t, sizeof(*t) - 1));
	for (i = 0; i < (int)sizeof(*t); i += 97) {
		((unsigned char *)t)[i] ^= 4;
		CHECK(!ident_table_ok(t, sizeof(*t)));
		((unsigned char *)t)[i] ^= 4;
	}

	/* deleting takes the places along, and no id comes back */
	ident_table_delete(t, gus);
	CHECK(t->count == 1 && t->sites == 0);
	IS(at("a.org", 1965, "/"), "");
	eve = add("Eve");
	CHECK(eve != gus && eve != bob);
	CHECK(!ident_table_get(t, gus));
	CHECK(ident_table_get(t, bob));
	while (t->count < IDENT_MAX)
		add("more");
	{
		Ident e = t->e[0];

		CHECK(ident_table_add(t, &e, &gus) == IDENT_FULL);
	}

	IS(scope("/"), "/");
	IS(scope(""), "/");
	IS(scope("/login"), "/");
	IS(scope("/app/"), "/app/");
	IS(scope("/app/login?a/b"), "/app/");
	IS(scope("/~gus"), "/~gus/");
	IS(scope("/~gus/a/b"), "/~gus/");
	IS(scope("/~gus?q"), "/~gus/");
	IS(scope("/~"), "/");
	memset(longsel, 'a', sizeof(longsel));
	longsel[0] = '/';
	strcpy(longsel + 200, "/b");
	IS(scope(longsel), "/");
	free(t);
	printf("identities: %d failed\n", fails);
	return fails != 0;
}
