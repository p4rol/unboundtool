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
 * Unit tests for the file unboundtool import writes (imported.c) and for
 * reading it beside unbound.conf: conf_merge(), conf_where() and
 * conf_add_problem().
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "conf.h"
#include "imported.h"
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

#define MAIN \
	"server:\n" \
	"local-zone: \"home.arpa\" static\n" \
	"\tlocal-data: \"firewall.home.arpa 10800 A 192.168.10.1\"\n" \
	"\tlocal-data-ptr: \"192.168.10.1 10800 firewall.home.arpa\"\n" \
	"\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n" \
	"\tlocal-data: \"www.home.arpa 10800 CNAME pi.home.arpa.\"\n"

static struct conf *
parse(const char *text)
{
	struct conf *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, strlen(text), c) == -1) {
		perror("parse");
		exit(1);
	}
	return c;
}

static void
done(struct conf *c)
{
	conf_free(c);
	free(c);
}

static void
read_hosts(const char *text, struct imported_input *in)
{
	memset(in, 0, sizeof(*in));
	if (imported_read_hosts(text, strlen(text), in) == -1) {
		perror("read");
		exit(1);
	}
}

static int
has_problem(const struct imported_input *in, size_t line, const char *part)
{
	size_t i;

	for (i = 0; i < in->nproblems; i++)
		if (in->problems[i].line == line &&
		    strstr(in->problems[i].msg, part) != NULL)
			return 1;
	return 0;
}

static void
test_read_hosts(void)
{
	struct imported_input in;

	read_hosts("# a comment\n"
	    "\n"
	    "192.168.10.2\tpi\n"
	    "  192.168.10.3   pi-zero   # with a comment\r\n"
	    "fd00::1 v6\n"
	    "192.168.10.4 srv", &in);
	CHECK(in.problems_total == 0);
	CHECK(in.n == 3 && in.ipv6 == 1);
	if (in.n == 3) {
		CHECK(strcmp(in.v[0].name, "pi") == 0 &&
		    in.v[0].ip == IP(192, 168, 10, 2) && in.v[0].line == 3);
		CHECK(strcmp(in.v[1].name, "pi-zero") == 0 &&
		    in.v[1].line == 4);
		/* The last line needs no line break. */
		CHECK(strcmp(in.v[2].name, "srv") == 0 && in.v[2].line == 6);
	}
	imported_input_free(&in);

	read_hosts("10.0.0.1\n"
	    "10.0.0.256 big\n"
	    "host 10.0.0.1\n"
	    "10.0.0.2 a b\n"
	    "010.0.0.3 zero\n"
	    "10.0.0.4 ok\n", &in);
	CHECK(in.problems_total == 5);
	CHECK(has_problem(&in, 1, "has no name"));
	CHECK(has_problem(&in, 2, "is not an IPv4 address"));
	CHECK(has_problem(&in, 3, "\"host\" is not an IPv4 address"));
	CHECK(has_problem(&in, 4, "aliases are not imported"));
	CHECK(has_problem(&in, 5, "is not an IPv4 address"));
	CHECK(in.n == 1);
	imported_input_free(&in);

	read_hosts("", &in);
	CHECK(in.n == 0 && in.problems_total == 0);
	imported_input_free(&in);
}

static const struct imported_entry *
entry(const struct imported_plan *p, const char *name, uint32_t ip)
{
	size_t i;

	for (i = 0; i < p->n; i++)
		if (p->v[i].e.ip == ip && strcmp(p->v[i].e.name, name) == 0)
			return &p->v[i];
	return NULL;
}

static void
test_plan(void)
{
	struct conf *c = parse(MAIN);
	struct imported_input in;
	struct imported_plan p;
	const struct imported_entry *x;

	read_hosts("192.168.10.9 pixel-01\n"
	    "192.168.10.2 pi\n"			/* in the file already */
	    "192.168.10.20 www\n"		/* a CNAME there */
	    "192.168.10.21 firewall\n"		/* the file gives .1 */
	    "192.168.10.1 gw\n"		/* its PTR names firewall */
	    "192.168.10.30 nas.home.arpa.\n"	/* absolute, in the zone */
	    "192.168.10.31 x.example.\n"	/* absolute, outside */
	    "192.168.10.32 bad_name\n"
	    "192.168.10.33 one\n"
	    "192.168.10.33 two\n"		/* the PTR names one */
	    "192.168.10.9 pixel-01\n"		/* twice: once */
	    "192.168.10.34 PIXEL-01\n",	/* same name, any case */
	    &in);
	memset(&p, 0, sizeof(p));
	CHECK(imported_plan(c, 0, 10800, 1, &in, &p) == 0);
	CHECK(p.repeats == 1);
	CHECK(p.written + p.left == p.n && p.left == 4);

	CHECK((x = entry(&p, "pixel-01.home.arpa", IP(192, 168, 10, 9))) &&
	    !x->left_out && x->e.ptr && x->dup == NULL && x->e.ttl == 10800);
	CHECK((x = entry(&p, "pi.home.arpa", IP(192, 168, 10, 2))) &&
	    !x->left_out && x->e.ptr && x->dup == &c->rec[2]);
	CHECK((x = entry(&p, "www.home.arpa", IP(192, 168, 10, 20))) &&
	    x->left_out && strstr(x->why, "CNAME") != NULL);
	CHECK((x = entry(&p, "firewall.home.arpa", IP(192, 168, 10, 21))) &&
	    x->left_out && strstr(x->why, "gives it 192.168.10.1") != NULL);
	CHECK((x = entry(&p, "gw.home.arpa", IP(192, 168, 10, 1))) &&
	    !x->left_out && !x->e.ptr &&
	    strstr(x->why, "names firewall.home.arpa") != NULL);
	CHECK((x = entry(&p, "nas.home.arpa", IP(192, 168, 10, 30))) &&
	    !x->left_out);
	CHECK((x = entry(&p, "x.example.", IP(192, 168, 10, 31))) &&
	    x->left_out && strstr(x->why, "not in home.arpa") != NULL);
	CHECK((x = entry(&p, "bad_name", IP(192, 168, 10, 32))) &&
	    x->left_out && strstr(x->why, "not a host name") != NULL);
	CHECK((x = entry(&p, "one.home.arpa", IP(192, 168, 10, 33))) &&
	    x->e.ptr);
	CHECK((x = entry(&p, "two.home.arpa", IP(192, 168, 10, 33))) &&
	    !x->left_out && !x->e.ptr &&
	    strstr(x->why, "names one.home.arpa") != NULL);
	/* Written ones first, by address; the left out after them. */
	CHECK(p.n > 0 && p.v[0].e.ip == IP(192, 168, 10, 1) &&
	    p.v[p.n - 1].left_out);
	imported_plan_free(&p);
	imported_input_free(&in);
	done(c);
}

static void
test_build(void)
{
	struct conf *c = parse(MAIN), *r;
	struct imported_input in;
	struct imported_plan p;
	char *text, *edited;
	size_t len, i;

	read_hosts("192.168.10.9 pixel-01\n192.168.10.3 pi-zero\n"
	    "192.168.10.2 pi\n", &in);
	memset(&p, 0, sizeof(p));
	CHECK(imported_plan(c, 0, 10800, 1, &in, &p) == 0);
	text = imported_build(&p, &len);
	CHECK(text != NULL && strlen(text) == len);
	if (text == NULL)
		exit(1);
	CHECK(imported_is_ours(text, len));
	CHECK(imported_intact(text, len));
	CHECK(strstr(text, "\nserver:\n\tlocal-data: \"pi.home.arpa 10800 A "
	    "192.168.10.2\"\n\tlocal-data-ptr: \"192.168.10.2 10800 "
	    "pi.home.arpa\"\n\tlocal-data: \"pi-zero.home.arpa") != NULL);

	/* It reads back cleanly, as the same records. */
	r = parse(text);
	CHECK(r->problems_total == 0 && r->nrec == 6);
	for (i = 0; i + 1 < r->nrec; i += 2)
		CHECK(strcmp(r->rec[i].type, "A") == 0 &&
		    strcmp(r->rec[i + 1].type, "PTR") == 0 &&
		    r->rec[i].ip == r->rec[i + 1].ip);
	done(r);

	/* A change anywhere after the header, or to the checksum, shows. */
	edited = strdup(text);
	edited[len - 3] = edited[len - 3] == '1' ? '2' : '1';
	CHECK(!imported_intact(edited, len));
	free(edited);
	edited = strdup(text);
	edited[strstr(edited, "# check ") - edited + 8] ^= 1;
	CHECK(!imported_intact(edited, len));
	free(edited);
	/* A comment added after the checksum, or a header taken away. */
	CHECK(!imported_intact("# Written by unboundtool import.\n"
	    "server:\n", 41));
	CHECK(!imported_is_ours("server:\n", 8));
	CHECK(!imported_intact("", 0));

	/* No hosts: a file with nothing but server:. */
	imported_plan_free(&p);
	imported_input_free(&in);
	free(text);
	memset(&in, 0, sizeof(in));
	memset(&p, 0, sizeof(p));
	CHECK(imported_plan(c, 0, 10800, 1, &in, &p) == 0);
	text = imported_build(&p, &len);
	CHECK(text != NULL && imported_intact(text, len) &&
	    strstr(text, "\nserver:\n") != NULL &&
	    strstr(text, "local-data") == NULL);
	free(text);
	imported_plan_free(&p);
	done(c);
}

static void
test_merge(void)
{
	struct conf *c = parse(MAIN "include-toplevel: \"imp.conf\"\n");
	struct conf *imp = parse("# header\nserver:\n"
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n");
	struct conf m;
	struct findings f;
	char where[128];
	size_t i;
	int same = 0, second = 0;

	memset(&m, 0, sizeof(m));
	CHECK(c->problems_total == 0 && imp->problems_total == 0);
	CHECK(conf_merge(c, "unbound.conf", imp, "imp.conf", &m) == 0);
	CHECK(m.nrec == c->nrec + imp->nrec && m.nzone == c->nzone);
	CHECK(m.import_after == c->nlines);
	/* The imported records find the main file's zone. */
	CHECK(m.rec[c->nrec].zone == 0);
	CHECK(conf_line_imported(&m, c->nlines + 3));
	CHECK(!conf_line_imported(&m, c->nlines));
	conf_where(&m, c->nlines + 3, where, sizeof(where));
	CHECK(strcmp(where, "line 3 of imp.conf") == 0);
	conf_where(&m, 5, where, sizeof(where));
	CHECK(strcmp(where, "line 5 of unbound.conf") == 0);
	conf_where(c, 5, where, sizeof(where));
	CHECK(strcmp(where, "line 5") == 0);

	/* check on the merged conf sees the copy across the two files. */
	memset(&f, 0, sizeof(f));
	CHECK(check_run(&m, &f) == 0);
	for (i = 0; i < f.n; i++) {
		if (f.v[i].line == c->nlines + 3 && strstr(f.v[i].msg,
		    "the same record is on line 5 of unbound.conf") != NULL)
			same = 1;
		if (strstr(f.v[i].msg, "nas.home.arpa (192.168.10.5) has no "
		    "reverse record") != NULL)
			second = 1;
	}
	CHECK(same && second);
	check_free(&f);
	conf_free(&m);
	done(imp);
	done(c);
}

static void
test_add_problem(void)
{
	struct conf *c = parse("server:\n");
	size_t i;

	CHECK(c->nproblems == 0);
	conf_add_problem(c, 2, "second");
	conf_add_problem(c, 4, "fourth");
	conf_add_problem(c, 3, "third");
	conf_add_problem(c, 1, "first");
	conf_add_problem(c, 9, "last");
	CHECK(c->nproblems == 5 && c->problems_total == 5);
	for (i = 1; i < c->nproblems; i++)
		CHECK(c->problems[i - 1].line <= c->problems[i].line);
	CHECK(strcmp(c->problems[0].msg, "first") == 0);
	CHECK(strcmp(c->problems[2].msg, "third") == 0);
	/* Full: an earlier line takes the place of the last one. */
	for (i = c->nproblems; i < CONF_PROBLEMS_MAX; i++)
		conf_add_problem(c, 50, "filler");
	CHECK(c->nproblems == CONF_PROBLEMS_MAX);
	conf_add_problem(c, 2, "early");
	conf_add_problem(c, 99, "too late");
	CHECK(c->nproblems == CONF_PROBLEMS_MAX &&
	    c->problems_total == CONF_PROBLEMS_MAX + 2);
	CHECK(strcmp(c->problems[2].msg, "early") == 0);
	CHECK(strcmp(c->problems[CONF_PROBLEMS_MAX - 1].msg, "filler") == 0);
	done(c);
}

static void
test_find(void)
{
	struct conf *imp = parse("server:\n"
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.3 nas.home.arpa\"\n");

	CHECK(imported_find_name(imp, "PI.home.arpa") == &imp->rec[0]);
	CHECK(imported_find_name(imp, "nas.home.arpa") == NULL);
	CHECK(imported_find_ip(imp, IP(192, 168, 10, 2)) == &imp->rec[0]);
	CHECK(imported_find_ip(imp, IP(192, 168, 10, 3)) == &imp->rec[1]);
	CHECK(imported_find_ip(imp, IP(192, 168, 10, 4)) == NULL);
	done(imp);
}

int
main(void)
{
	test_read_hosts();
	test_plan();
	test_build();
	test_merge();
	test_add_problem();
	test_find();
	printf("test_imported: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
