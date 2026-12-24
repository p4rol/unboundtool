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
 * Unit tests for unboundtool hosts: the record types -t reads, which
 * records a name or an address matches, the filter, the counts by type,
 * and the totals line and summary they print.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "hosts.h"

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

static const char *const FILE_TEXT =
    "server:\n"
    "local-zone: \"home.arpa\" static\n"
    "local-zone: \"lab.home.arpa\" static\n"
    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"		/* 4 */
    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"		/* 5 */
    "\tlocal-data: \"pi.home.arpa AAAA fd00::2\"\n"		/* 6 */
    "\tlocal-data: \"pi.home.arpa TXT hello\"\n"		/* 7 */
    "\tlocal-data: \"www.home.arpa CNAME pi.home.arpa\"\n"	/* 8 */
    "\tlocal-data: \"pi.lab.home.arpa A 192.168.10.20\"\n"	/* 9 */
    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"		/* 10 */
    "\tlocal-data-ptr: \"192.168.10.5 nas.home.arpa.\"\n";	/* 11 */

/* The record on a line of the file. */
static const struct conf_rec *
at(const struct conf *c, size_t line)
{
	size_t i;

	for (i = 0; i < c->nrec; i++)
		if (c->rec[i].place.line == line)
			return &c->rec[i];
	fprintf(stderr, "no record on line %zu\n", line);
	exit(1);
}

static void
test_types(void)
{
	struct hosts_filter f;
	char msg[128];
	int i;

	memset(&f, 0, sizeof(f));
	CHECK(hosts_add_types(&f, "a,ptr", msg, sizeof(msg)) == 0);
	CHECK(hosts_add_types(&f, "A,Aaaa", msg, sizeof(msg)) == 0);
	CHECK(f.ntype == 3);
	CHECK(strcmp(f.type[0], "A") == 0);
	CHECK(strcmp(f.type[1], "PTR") == 0);
	CHECK(strcmp(f.type[2], "AAAA") == 0);
	CHECK(hosts_add_types(&f, "TYPE65534", msg, sizeof(msg)) == 0);
	CHECK(f.ntype == 4);

	/* Words that are not record types, and the message for each. */
	CHECK(hosts_add_types(&f, "", msg, sizeof(msg)) == -1);
	CHECK(strcmp(msg, "\"\" is not a record type") == 0);
	CHECK(hosts_add_types(&f, "A,,PTR", msg, sizeof(msg)) == -1);
	CHECK(hosts_add_types(&f, "A,", msg, sizeof(msg)) == -1);
	CHECK(hosts_add_types(&f, "1A", msg, sizeof(msg)) == -1);
	CHECK(strcmp(msg, "\"1A\" is not a record type") == 0);
	CHECK(hosts_add_types(&f, "A-B", msg, sizeof(msg)) == -1);
	CHECK(hosts_add_types(&f, "A B", msg, sizeof(msg)) == -1);
	/* CONF_TYPE_MAX letters fit; one more does not. */
	CHECK(hosts_add_types(&f, "ABCDEFGHIJKLMNO", msg, sizeof(msg)) == 0);
	CHECK(hosts_add_types(&f, "ABCDEFGHIJKLMNOP", msg, sizeof(msg)) ==
	    -1);
	CHECK(strstr(msg, "ABCDEFGHIJKLMNOP") != NULL);
	CHECK(hosts_add_types(&f, "x\x1b", msg, sizeof(msg)) == -1);
	CHECK(strcmp(msg, "\"x\\x1b\" is not a record type") == 0);

	/* At most HOSTS_TYPES_MAX types; a type given twice counts once. */
	memset(&f, 0, sizeof(f));
	for (i = 0; i < HOSTS_TYPES_MAX; i++) {
		char t[8];

		snprintf(t, sizeof(t), "T%d", i);
		CHECK(hosts_add_types(&f, t, msg, sizeof(msg)) == 0);
	}
	CHECK(hosts_add_types(&f, "T0", msg, sizeof(msg)) == 0);
	CHECK(f.ntype == HOSTS_TYPES_MAX);
	CHECK(hosts_add_types(&f, "MORE", msg, sizeof(msg)) == -1);
	CHECK(strcmp(msg, "more than 16 record types") == 0);
}

static void
test_match(void)
{
	struct conf *c = parse(FILE_TEXT);

	/* A name, with or without its zone, in any case, final dot or not. */
	CHECK(hosts_match(c, at(c, 4), "pi"));
	CHECK(hosts_match(c, at(c, 4), "pi.home.arpa"));
	CHECK(hosts_match(c, at(c, 4), "PI.Home.Arpa."));
	CHECK(hosts_match(c, at(c, 4), "pi."));
	/* Every record it owns, and the reverse record that gives it. */
	CHECK(hosts_match(c, at(c, 6), "pi"));
	CHECK(hosts_match(c, at(c, 7), "pi"));
	CHECK(hosts_match(c, at(c, 5), "pi"));
	/* A CNAME pointing to it, as remove lists them; and by its own name. */
	CHECK(hosts_match(c, at(c, 8), "pi"));
	CHECK(hosts_match(c, at(c, 8), "www"));
	CHECK(!hosts_match(c, at(c, 8), "nas"));
	/* pi.lab.home.arpa without either of the zones it is in. */
	CHECK(hosts_match(c, at(c, 9), "pi"));
	CHECK(hosts_match(c, at(c, 9), "pi.lab"));
	CHECK(hosts_match(c, at(c, 9), "pi.lab.home.arpa"));
	CHECK(!hosts_match(c, at(c, 4), "pi.lab"));
	/* A reverse record whose data has a final dot. */
	CHECK(hosts_match(c, at(c, 11), "nas"));
	/* Part of a label, or of the zone, is not the name. */
	CHECK(!hosts_match(c, at(c, 4), "p"));
	CHECK(!hosts_match(c, at(c, 4), "home.arpa"));
	CHECK(!hosts_match(c, at(c, 4), "arpa"));
	/* An empty name would be the root, above every name. */
	CHECK(!hosts_match(c, at(c, 4), ""));
	CHECK(!hosts_match(c, at(c, 4), "."));
	CHECK(!hosts_match(c, at(c, 4), ".."));
	CHECK(!hosts_match(c, at(c, 4), ".home.arpa"));

	/* An address: its A records and its reverse records only. */
	CHECK(hosts_match(c, at(c, 4), "192.168.10.2"));
	CHECK(hosts_match(c, at(c, 5), "192.168.10.2"));
	CHECK(!hosts_match(c, at(c, 6), "192.168.10.2"));
	CHECK(!hosts_match(c, at(c, 9), "192.168.10.2"));
	CHECK(!hosts_match(c, at(c, 4), "192.168.10.20"));
	CHECK(!hosts_match(c, at(c, 7), "0.0.0.0"));
	/* The reverse record by its own name. */
	CHECK(hosts_match(c, at(c, 5), "2.10.168.192.in-addr.arpa"));
	done(c);

	/* A zone that unbound makes by itself counts as the zone too. */
	c = parse("server:\n"
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n");
	CHECK(hosts_match(c, &c->rec[0], "pi"));
	done(c);
	c = parse("server:\n"
	    "\tlocal-zone: \"home.arpa\" nodefault\n"
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n");
	CHECK(!hosts_match(c, &c->rec[0], "pi"));
	CHECK(hosts_match(c, &c->rec[0], "pi.home.arpa"));
	done(c);
}

static void
test_filter(void)
{
	struct conf *c = parse(FILE_TEXT);
	const struct conf_rec **v;
	struct hosts_filter f;
	char *query[] = { "pi", "192.168.10.5", "nosuch" };
	char msg[128];
	size_t n, hits[3];

	/* No filter: every record, in order. */
	memset(&f, 0, sizeof(f));
	CHECK(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0);
	CHECK(hosts_filter(c, &f, v, n, hits) == c->nrec);
	free(v);

	/* Names and addresses: each record once, and the hits of each. */
	f.query = query;
	f.nquery = 3;
	CHECK(hosts_sort(c, HOSTS_BY_IP, &v, &n) == 0);
	n = hosts_filter(c, &f, v, n, hits);
	CHECK(n == 8);
	CHECK(hits[0] == 6 && hits[1] == 2 && hits[2] == 0);
	CHECK(v[0] == at(c, 4) && v[1] == at(c, 5));
	CHECK(v[2] == at(c, 10) && v[3] == at(c, 11));
	free(v);

	/* With types: only those, and the hits count only those. */
	CHECK(hosts_add_types(&f, "ptr", msg, sizeof(msg)) == 0);
	CHECK(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0);
	n = hosts_filter(c, &f, v, n, hits);
	CHECK(n == 2);
	CHECK(hits[0] == 1 && hits[1] == 1 && hits[2] == 0);
	free(v);

	/* Types alone. */
	f.nquery = 0;
	CHECK(hosts_add_types(&f, "TXT", msg, sizeof(msg)) == 0);
	CHECK(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0);
	CHECK(hosts_filter(c, &f, v, n, hits) == 3);
	free(v);
	done(c);
}

/* What fn prints for c and k. */
static char *
printed(int (*fn)(FILE *, const struct conf *, const struct hosts_counts *),
    const struct conf *c, const struct hosts_counts *k)
{
	char *buf = NULL;
	size_t len = 0;
	FILE *f;

	if ((f = open_memstream(&buf, &len)) == NULL) {
		perror("open_memstream");
		exit(1);
	}
	if (fn != NULL)
		fn(f, c, k);
	else
		hosts_totals(f, c, k);
	fclose(f);
	return buf;
}

/* What hosts_types() prints for k. */
static char *
types_printed(const struct hosts_counts *k)
{
	char *buf = NULL;
	size_t len = 0;
	FILE *f;

	if ((f = open_memstream(&buf, &len)) == NULL) {
		perror("open_memstream");
		exit(1);
	}
	hosts_types(f, k);
	fclose(f);
	return buf;
}

static void
test_counts(void)
{
	struct conf *c = parse(FILE_TEXT);
	const struct conf_rec **v;
	struct hosts_counts k;
	size_t n;
	char *s;

	CHECK(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0);
	memset(&k, 0, sizeof(k));
	CHECK(hosts_count(c, v, n, &k) == 0);
	CHECK(k.records == 8 && k.imported == 0);
	CHECK(k.n == 5);
	/* By type name. */
	CHECK(strcmp(k.v[0].type, "A") == 0 && k.v[0].records == 3);
	CHECK(strcmp(k.v[1].type, "AAAA") == 0 && k.v[1].records == 1);
	CHECK(strcmp(k.v[2].type, "CNAME") == 0);
	CHECK(strcmp(k.v[3].type, "PTR") == 0 && k.v[3].records == 2);
	CHECK(strcmp(k.v[4].type, "TXT") == 0);

	s = printed(NULL, c, &k);
	CHECK(strcmp(s, "8 records: 3 A, 1 AAAA, 1 CNAME, 2 PTR, 1 TXT\n")
	    == 0);
	free(s);
	s = printed(hosts_summary, c, &k);
	CHECK(strcmp(s,
	    "Type   Records\n"
	    "A            3\n"
	    "AAAA         1\n"
	    "CNAME        1\n"
	    "PTR          2\n"
	    "TXT          1\n"
	    "Total        8\n") == 0);
	free(s);
	s = printed(hosts_summary_csv, c, &k);
	CHECK(strcmp(s, "type,records\nA,3\nAAAA,1\nCNAME,1\nPTR,2\nTXT,1\n")
	    == 0);
	free(s);
	hosts_counts_free(&k);
	CHECK(k.v == NULL && k.n == 0 && k.records == 0);

	/* Records after line 9 count as imported, as in a merged conf. */
	c->import_after = 9;
	CHECK(hosts_count(c, v, n, &k) == 0);
	CHECK(k.records == 8 && k.imported == 2);
	CHECK(k.v[0].imported == 1 && k.v[3].imported == 1);
	s = printed(NULL, c, &k);
	CHECK(strcmp(s, "8 records (2 imported): 3 A, 1 AAAA, 1 CNAME, "
	    "2 PTR, 1 TXT\n") == 0);
	free(s);
	s = printed(hosts_summary, c, &k);
	CHECK(strcmp(s,
	    "Type    Records  Imported\n"
	    "A             3         1\n"
	    "AAAA          1         0\n"
	    "CNAME         1         0\n"
	    "PTR           2         1\n"
	    "TXT           1         0\n"
	    "Total         8         2\n") == 0);
	free(s);
	s = printed(hosts_summary_csv, c, &k);
	CHECK(strncmp(s, "type,records,imported\nA,3,1\n", 28) == 0);
	free(s);
	hosts_counts_free(&k);
	c->import_after = 0;

	/* Every record of the file, as check counts them. */
	CHECK(hosts_count_all(c, &k) == 0);
	CHECK(k.records == 8 && k.n == 5);
	s = types_printed(&k);
	CHECK(strcmp(s, "3 A, 1 AAAA, 1 CNAME, 2 PTR, 1 TXT") == 0);
	free(s);
	hosts_counts_free(&k);

	/* No records, and one record. */
	CHECK(hosts_count(c, v, 0, &k) == 0);
	s = printed(NULL, c, &k);
	CHECK(strcmp(s, "0 records\n") == 0);
	free(s);
	s = types_printed(&k);
	CHECK(strcmp(s, "") == 0);
	free(s);
	s = printed(hosts_summary, c, &k);
	CHECK(strcmp(s, "Type   Records\nTotal        0\n") == 0);
	free(s);
	CHECK(hosts_count(c, v, 1, &k) == 0);
	s = printed(NULL, c, &k);
	CHECK(strcmp(s, "1 record: 1 A\n") == 0);
	free(s);
	hosts_counts_free(&k);
	free(v);
	done(c);
}

int
main(void)
{
	test_types();
	test_match();
	test_filter();
	test_counts();
	printf("test_hosts: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
