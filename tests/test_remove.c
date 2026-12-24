/*
 * Copyright (c) 2026 p4rol
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
/*
 * Unit tests for unboundtool remove: the hosts offered, matching, the
 * records that go with a host, the lines that go with them, and that every
 * other statement stays.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "remove.h"
#include "text.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

#define IP(a, b, c, d)	((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | \
			    (uint32_t)(c) << 8 | (uint32_t)(d))

static struct conf *
parse(const char *text)
{
	struct conf *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, strlen(text), c) == -1) {
		perror("parse");
		exit(1);
	}
	if (c->problems_total != 0)
		fprintf(stderr, "  read problem at %zu: %s\n",
		    c->problems[0].line, c->problems[0].msg);
	return c;
}

static void
done(struct conf *c)
{
	conf_free(c);
	free(c);
}

static const char *const HOSTS =
    "server:\n"
    "local-zone: \"home.arpa\" static\n"
    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"		/* 3 */
    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"		/* 4 */
    "\tlocal-data: \"PI.home.arpa. A 192.168.10.2\"\n"		/* 5: copy */
    "\tlocal-data: \"pi.home.arpa A 192.168.10.20\"\n"		/* 6 */
    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n"	/* 7 */
    "\tlocal-data: \"pi.home.arpa TXT hello\"\n"		/* 8 */
    "\tlocal-data-ptr: \"192.168.10.9 old.home.arpa\"\n"	/* 9 */
    "\tlocal-data-ptr: \"192.168.10.9 old.home.arpa\"\n"	/* 10 */
    "\tlocal-data: '9.10.168.192.in-addr.arpa PTR other.home.arpa'\n";

static void
test_hosts_and_match(void)
{
	struct conf *c = parse(HOSTS);
	const struct conf_rec *v[16], *g[16];
	size_t n, k, hit[16];

	n = remove_hosts(c, v, 16);
	CHECK(n == 5);
	if (n != 5) {
		done(c);
		return;
	}
	CHECK(v[0]->place.line == 3 && v[1]->place.line == 6 &&
	    v[2]->place.line == 7);
	/* Reverse records alone, each once. */
	CHECK(v[3]->place.line == 9 && v[4]->place.line == 11);

	/* A name, with or without its zone, in any case. */
	k = remove_match(c, v, n, "pi", hit, 16);
	CHECK(k == 2 && hit[0] == 0 && hit[1] == 1);
	CHECK(remove_match(c, v, n, "PI.home.arpa.", hit, 16) == 2);
	CHECK(remove_match(c, v, n, "bento", hit, 16) == 1 && hit[0] == 2);
	CHECK(remove_match(c, v, n, "big", hit, 16) == 0);
	CHECK(remove_match(c, v, n, "pi.home", hit, 16) == 0);
	CHECK(remove_match(c, v, n, "home.arpa", hit, 16) == 0);
	/* An address: every host with it. */
	k = remove_match(c, v, n, "192.168.10.2", hit, 16);
	CHECK(k == 2 && hit[0] == 0 && hit[1] == 2);
	k = remove_match(c, v, n, "192.168.10.9", hit, 16);
	CHECK(k == 2 && hit[0] == 3 && hit[1] == 4);
	CHECK(remove_match(c, v, n, "old", hit, 16) == 1 && hit[0] == 3);
	CHECK(remove_match(c, v, n, "", hit, 16) == 0);

	/* What goes with pi at .2: its copy and its reverse record. */
	k = remove_records(c, v[0], g, 16);
	CHECK(k == 3 && g[0]->place.line == 3 && g[1]->place.line == 4 &&
	    g[2]->place.line == 5);
	/* bento has no reverse record: .2's names pi. */
	k = remove_records(c, v[2], g, 16);
	CHECK(k == 1 && g[0]->place.line == 7);
	/* A reverse record alone goes with its copies. */
	k = remove_records(c, v[3], g, 16);
	CHECK(k == 2 && g[0]->place.line == 9 && g[1]->place.line == 10);
	done(c);
}

/*
 * Remove the host query names (the only match, or the first) from text:
 * the result must be want, read back without problems, and hold every
 * other statement.
 */
static void
removed(const char *text, const char *query, const char *want,
    size_t first_line, size_t last_line)
{
	struct conf *c = parse(text), *nc;
	const struct conf_rec *v[32], *g[REMOVE_RECS_MAX];
	struct remove_span sp[REMOVE_RECS_MAX];
	size_t n, k, hit[32], i, skip[REMOVE_RECS_MAX], nsp, len;
	char *out;

	n = remove_hosts(c, v, 32);
	CHECK(remove_match(c, v, n, query, hit, 32) >= 1);
	k = remove_records(c, v[hit[0]], g, REMOVE_RECS_MAX);
	for (i = 0; i < k; i++)
		skip[i] = g[i]->place.start_off;
	nsp = remove_spans(text, strlen(text), g, k, v[hit[0]], sp);
	CHECK(nsp >= 1 && sp[0].first_line == first_line &&
	    sp[nsp - 1].last_line == last_line);
	out = remove_apply(text, strlen(text), sp, nsp, &len);
	CHECK(out != NULL && strlen(out) == len);
	if (strcmp(out, want) != 0) {
		fprintf(stderr, "  got:\n%s  wanted:\n%s", out, want);
		CHECK(0);
	}
	nc = parse(out);
	CHECK(nc->problems_total == 0 && nc->nrec + k == c->nrec);
	CHECK(conf_same_statements(c, nc, skip, k));
	free(out);
	done(nc);
	done(c);
}

static void
test_lines(void)
{
	/* The A line and the reverse line after it, with a trailing comment. */
	removed("server:\n"
	    "local-zone: home.arpa static\n"
	    "  local-data: \"a.home.arpa A 10.0.0.1\"\n"
	    "  local-data: \"b.home.arpa A 10.0.0.2\" # the NAS\n"
	    "  local-data-ptr: \"10.0.0.2 b.home.arpa\"\n"
	    "  local-data: \"c.home.arpa A 10.0.0.3\"\n",
	    "b",
	    "server:\n"
	    "local-zone: home.arpa static\n"
	    "  local-data: \"a.home.arpa A 10.0.0.1\"\n"
	    "  local-data: \"c.home.arpa A 10.0.0.3\"\n", 4, 5);

	/* Comments directly above go; one after a blank line stays. */
	removed("server:\n"
	    "# hosts\n"
	    "\n"
	    "  # the printer,\n"
	    "  # upstairs\n"
	    "  local-data: \"p.test A 10.0.0.9\"\n"
	    "  local-data: \"q.test A 10.0.0.8\"\n",
	    "p.test",
	    "server:\n"
	    "# hosts\n"
	    "\n"
	    "  local-data: \"q.test A 10.0.0.8\"\n", 4, 6);

	/* Two blank lines left together: one goes. */
	removed("server:\n"
	    "local-data: \"a.test A 10.0.0.1\"\n"
	    "\n"
	    "local-data: \"b.test A 10.0.0.2\"\n"
	    "\n"
	    "local-data: \"c.test A 10.0.0.3\"\n",
	    "b.test",
	    "server:\n"
	    "local-data: \"a.test A 10.0.0.1\"\n"
	    "\n"
	    "local-data: \"c.test A 10.0.0.3\"\n", 4, 5);

	/* The reverse record elsewhere: two spans. */
	removed("server:\n"
	    "local-data: \"a.test A 10.0.0.1\"\n"
	    "local-data: \"b.test A 10.0.0.2\"\n"
	    "# reverse\n"
	    "local-data-ptr: \"10.0.0.1 a.test\"\n"
	    "local-data-ptr: \"10.0.0.2 b.test\"\n",
	    "10.0.0.1",
	    "server:\n"
	    "local-data: \"b.test A 10.0.0.2\"\n"
	    "# reverse\n"
	    "local-data-ptr: \"10.0.0.2 b.test\"\n", 2, 5);

	/* The last line without a line break. */
	removed("server:\nlocal-data: \"a.test A 10.0.0.1\"\n"
	    "local-data: \"b.test A 10.0.0.2\"",
	    "b.test",
	    "server:\nlocal-data: \"a.test A 10.0.0.1\"\n", 3, 3);
}

/* A record sharing its line goes alone; the rest of the line stays. */
static void
test_shared_lines(void)
{
	removed("server:\n"
	    "local-zone: test static local-data: \"a.test A 10.0.0.1\" # x\n"
	    "local-data: \"b.test A 10.0.0.2\"\n",
	    "a.test",
	    "server:\n"
	    "local-zone: test static # x\n"
	    "local-data: \"b.test A 10.0.0.2\"\n", 2, 2);

	removed("server:\n"
	    "  local-data: \"a.test A 10.0.0.1\"   local-zone: test static\n",
	    "a.test",
	    "server:\n"
	    "  local-zone: test static\n", 2, 2);

	/* A statement over several lines goes whole, comment inside too. */
	removed("server:\n"
	    "local-data:\n"
	    "  # its value follows\n"
	    "  \"a.test A 10.0.0.1\"\n"
	    "local-data: \"b.test A 10.0.0.2\"\n",
	    "a.test",
	    "server:\n"
	    "local-data: \"b.test A 10.0.0.2\"\n", 2, 4);
}

/* conf_same_statements sees a changed or lost statement. */
static void
test_same_statements(void)
{
	struct conf *a = parse("server:\n  port: 53\n  local-zone: t static\n");
	struct conf *b = parse("server:\nport: \"53\" # same\nlocal-zone: t "
	    "static\n");
	struct conf *d = parse("server:\n  port: 54\n  local-zone: t static\n");
	struct conf *e = parse("server:\n  local-zone: t static\n");
	size_t skip;

	CHECK(conf_same_statements(a, b, NULL, 0));
	CHECK(!conf_same_statements(a, d, NULL, 0));
	CHECK(!conf_same_statements(a, e, NULL, 0));
	skip = a->stmt[1].start_off;
	CHECK(conf_same_statements(a, e, &skip, 1));
	CHECK(!conf_same_statements(e, a, NULL, 0));
	done(a);
	done(b);
	done(d);
	done(e);
}

int
main(void)
{
	test_hosts_and_match();
	test_lines();
	test_shared_lines();
	test_same_statements();
	printf("test_remove: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
