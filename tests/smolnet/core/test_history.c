/* Host tests for history.c and cache.c: a full history shifts, and the
 * cache has to shift with it. */
#include <stdio.h>
#include "macstub.h"
#include "../../../src/session.h"
#include "../../../src/history.h"
#include "../../../src/cache.h"
#include "../../../src/sysutil.h"

BrowserSession *active_session;
bool TrapAvailable(unsigned long t) { (void)t; return false; }
OSErr stub_memerr;
static BrowserSession g_s;
static int fails;
#define CHECK(c) do { if (!(c)) { fails++; \
	printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static GopherState gs;

/* Visit page number n, as main.c does */
static void
visit(int n)
{
	char sel[16];

	sprintf(sel, "/%d", n);
	cache_invalidate_from(g_s.id, history_current_index() + 1);
	history_push("h", 70, '0', sel, sel, 0);
	if (!gs.text_buf) {
		gs.text_buf = malloc(100);
		gs.text_buf_capacity = 100;
	}
	gs.page_type = PAGE_TEXT;
	strcpy(gs.text_buf, sel);
	gs.text_len = (long)strlen(sel);
	cache_store(g_s.id, history_current_index(), &gs);
}

/* Entry on top and cached page agree */
static void
same(const HistoryEntry *e)
{
	CHECK(e != 0);
	if (e && cache_retrieve(g_s.id, history_current_index(), &gs)) {
		gs.text_buf[gs.text_len] = 0;
		if (strcmp(gs.text_buf, e->selector) != 0) {
			fails++;
			printf("FAIL: entry %s shows page %s\n",
			    e->selector, gs.text_buf);
		}
	}
}

int
main(void)
{
	int i;

	active_session = &g_s;
	cache_init();
	history_init();

	/* A on screen, B pending, C replaces it, C cancelled */
	visit(1);
	history_push("b", 1, 'x', "/b", "b", 0);
	history_drop_last();
	history_set_index(0);
	history_push("c", 1, 'x', "/c", "c", 0);
	history_drop_last();
	history_set_index(0);
	CHECK(history_count() == 1 && history_current_index() == 0);
	same(history_current());
	history_drop_last();
	history_set_index(-1);
	CHECK(history_current() == 0 && !history_can_back() &&
	    !history_can_forward());

	for (i = 1; i <= HISTORY_MAX + 5; i++)
		visit(i);
	same(history_current());
	cache_store(g_s.id, history_current_index(), &gs);  /* reuse */
	cache_store(g_s.id, history_current_index(), &gs);
	while (history_can_back())
		same(history_back());
	while (history_can_forward())
		same(history_forward());
	CHECK(cache_retrieve(g_s.id, history_current_index(), &gs));
	CHECK(!strcmp(history_current()->selector, "/15"));

	cache_cleanup();
	free(gs.text_buf);
	free(gs.text_lines);
	printf("history: %d failed\n", fails);
	return fails != 0;
}
