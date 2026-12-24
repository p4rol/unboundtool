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
 * Unit tests for unboundtool tidy: levels, the unit, comments, records
 * evened out, what is left alone, and that a second tidy changes nothing.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "tidy.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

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

/*
 * Tidy text: the result must be want, differ only in blanks, hold the same
 * statements, and stay as it is when tidied again.  Returns the changes.
 */
static struct tidy
tidied(const char *text, const char *want)
{
	struct conf *c = parse(text), *nc, *again_c;
	struct tidy t, again;

	memset(&t, 0, sizeof(t));
	CHECK(tidy_run(text, strlen(text), c, &t) == 0);
	CHECK(t.text != NULL && strlen(t.text) == t.len);
	if (t.text == NULL || strcmp(t.text, want) != 0) {
		fprintf(stderr, "  got:\n%s  wanted:\n%s", t.text ? t.text : "",
		    want);
		CHECK(0);
	}
	CHECK(tidy_only_blanks(text, strlen(text), t.text, t.len));
	nc = parse(t.text);
	CHECK(nc->problems_total == 0 && nc->nrec == c->nrec);
	CHECK(conf_same_statements(c, nc, NULL, 0));
	memset(&again, 0, sizeof(again));
	again_c = parse(t.text);
	CHECK(tidy_run(t.text, t.len, again_c, &again) == 0);
	CHECK(again.nlines == 0 && again.len == t.len &&
	    memcmp(again.text, t.text, t.len) == 0);
	tidy_free(&again);
	done(again_c);
	done(nc);
	done(c);
	return t;
}

/* A common layout: zones at the start, records one level in. */
static void
test_home_layout(void)
{
	struct tidy t = tidied(
	    "# top\n"
	    "server:\n"
	    "        interface: 192.168.10.1\n"
	    "        # logfile: /cache/dns.log\n"
	    "\n"
	    "# home.arpa is the domain\n"
	    "local-zone: \"home.arpa\" static \n"
	    "        local-data: \"firewall.home.arpa  10800 A 192.168.10.1\"\n"
	    "        local-data: \"pi-zero.home.arpa 10800 A 192.168.10.3\"\n"
	    "\n"
	    "forward-zone:\n"
	    "    name: .\n"
	    "\n"
	    "    ## Google\n"
	    "    forward-addr: 8.8.8.8@853#dns.google\n"
	    "   \n"
	    "# EOF \n",
	    "# top\n"
	    "server:\n"
	    "        interface: 192.168.10.1\n"
	    "        # logfile: /cache/dns.log\n"
	    "\n"
	    "# home.arpa is the domain\n"
	    "local-zone: \"home.arpa\" static\n"
	    "        local-data: \"firewall.home.arpa 10800 A 192.168.10.1\"\n"
	    "        local-data: \"pi-zero.home.arpa 10800 A 192.168.10.3\"\n"
	    "\n"
	    "forward-zone:\n"
	    "        name: .\n"
	    "\n"
	    "        ## Google\n"
	    "        forward-addr: 8.8.8.8@853#dns.google\n"
	    "\n"
	    "# EOF\n");

	CHECK(strcmp(t.unit, "        ") == 0 &&
	    strcmp(t.unit_desc, "8 spaces") == 0);
	CHECK(t.zone_level == 0);
	CHECK(t.nlines == 7);
	CHECK(t.nchange == 5);
	if (t.nchange == 5) {
		CHECK(t.change[0].first == 7 && t.change[0].last == 7 &&
		    strcmp(t.change[0].what, "blanks at the end go") == 0);
		CHECK(t.change[1].first == 8 && t.change[1].last == 8 &&
		    strcmp(t.change[1].what,
		    "blanks in the record evened out") == 0);
		CHECK(t.change[2].first == 12 && t.change[2].last == 12 &&
		    strcmp(t.change[2].what,
		    "indented 4 spaces, now 8 spaces") == 0);
		CHECK(t.change[3].first == 14 && t.change[3].last == 15);
		CHECK(t.change[4].first == 16 && t.change[4].last == 17 &&
		    strcmp(t.change[4].what, "blanks at the end go") == 0);
	}
	tidy_free(&t);
}

/* Zones one level in: records two, with tabs. */
static void
test_nested(void)
{
	struct tidy t = tidied(
	    "server:\n"
	    "\tport: 53\n"
	    "\tlocal-zone: a.test static\n"
	    "\tlocal-data: \"x.a.test A 10.0.0.1\"\n"
	    "  local-data-ptr:   \"10.0.0.1   x.a.test\"\n"
	    "\t\t# x's own comment\n"
	    "\tlocal-data: 'y.a.test A 10.0.0.2'\n"
	    "access-control: 10.0.0.0/8 allow\n"
	    "local-data: \"z.test A 10.0.0.3\"\n",
	    "server:\n"
	    "\tport: 53\n"
	    "\tlocal-zone: a.test static\n"
	    "\t\tlocal-data: \"x.a.test A 10.0.0.1\"\n"
	    "\t\tlocal-data-ptr: \"10.0.0.1 x.a.test\"\n"
	    "\t\t# x's own comment\n"
	    "\t\tlocal-data: 'y.a.test A 10.0.0.2'\n"
	    "\taccess-control: 10.0.0.0/8 allow\n"
	    "\tlocal-data: \"z.test A 10.0.0.3\"\n");

	CHECK(strcmp(t.unit, "\t") == 0 && t.zone_level == 1);
	CHECK(t.nchange >= 1 &&
	    strcmp(t.change[0].what, "indented a tab, now 2 tabs") == 0);
	tidy_free(&t);
}

/* What tidy leaves alone. */
static void
test_left_alone(void)
{
	struct tidy t;

	/* Records with quotes, escapes or comments in them; other lines. */
	t = tidied(
	    "server:\n"
	    "  local-data: 'x.test  TXT \"a  b\"'\n"
	    "  local-data: \"y\\.z.test  A 10.0.0.1\"\n"
	    "  local-data:\n"
	    "      \"w.test  A 10.0.0.2\"\n",
	    "server:\n"
	    "  local-data: 'x.test  TXT \"a  b\"'\n"
	    "  local-data: \"y\\.z.test  A 10.0.0.1\"\n"
	    "  local-data:\n"
	    "      \"w.test  A 10.0.0.2\"\n");
	CHECK(t.nlines == 0);
	tidy_free(&t);

	/* No statement indented yet: a tab. */
	t = tidied("server:\nport: 53\n", "server:\n\tport: 53\n");
	CHECK(strcmp(t.unit, "\t") == 0);
	tidy_free(&t);

	/* Already tidy, and the empty file. */
	t = tidied("server:\n\tport: 53\n", "server:\n\tport: 53\n");
	CHECK(t.nlines == 0 && t.nchange == 0);
	tidy_free(&t);
	t = tidied("", "");
	CHECK(t.nlines == 0);
	tidy_free(&t);
}

/*
 * Statements sharing a line: only the first sets the indent, a record
 * after another statement is evened out too.  A tie for the unit goes to
 * the first indent.  CRLF; no final line break.
 */
static void
test_lines(void)
{
	struct tidy t;

	t = tidied(
	    "server: port: 53\n"
	    "   local-zone: t static local-data: \"a.t  A 10.0.0.1\"  \n"
	    "  interface: 10.0.0.1",
	    "server: port: 53\n"
	    "   local-zone: t static local-data: \"a.t A 10.0.0.1\"\n"
	    "   interface: 10.0.0.1");
	tidy_free(&t);

	t = tidied("server:\r\n  port: 53 \r\n    port: 54\r\n",
	    "server:\r\n  port: 53\r\n  port: 54\r\n");
	CHECK(t.nlines == 2);
	tidy_free(&t);
}

static void
test_describe(void)
{
	char b[32];

	tidy_describe("", 0, b, sizeof(b));
	CHECK(strcmp(b, "no indent") == 0);
	tidy_describe("\t", 1, b, sizeof(b));
	CHECK(strcmp(b, "a tab") == 0);
	tidy_describe("\t\t  ", 4, b, sizeof(b));
	CHECK(strcmp(b, "2 tabs and 2 spaces") == 0);
	tidy_describe(" ", 1, b, sizeof(b));
	CHECK(strcmp(b, "a space") == 0);
	CHECK(tidy_only_blanks("a b\nc", 5, "ab\n  c", 6));
	CHECK(!tidy_only_blanks("a b\nc", 5, "ab c", 4));
	CHECK(!tidy_only_blanks("ab", 2, "abc", 3));
}

int
main(void)
{
	test_home_layout();
	test_nested();
	test_left_alone();
	test_lines();
	test_describe();
	printf("test_tidy: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
