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
 * Fuzz unboundtool import's reading and writing.  The input is hosts(5)
 * lines; after a line "#unbound.conf" it is the file to import into
 * instead of a small one built in.  For any input:
 *  - problems point at lines that exist; with none, every host read has an
 *    IPv4 address and a name of one word;
 *  - the plan writes each name and address once, and leaves nothing out
 *    without saying why;
 *  - the file built from it is one import wrote, intact, and reads back
 *    with no problems as an A record for each host written and a reverse
 *    record for each that has one;
 *  - read beside unbound.conf (conf_merge()), check runs and its findings
 *    point at lines that exist.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
#include "check.h"
#include "conf.h"
#include "imported.h"
#include "text.h"

#define SEP	"#unbound.conf\n"

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static const char builtin[] =
    "server:\n"
    "\tinterface: 192.168.10.1\n"
    "\taccess-control: 192.168.10.0/24 allow\n"
    "local-zone: \"home.arpa\" static\n"
    "\tlocal-data: \"firewall.home.arpa 10800 A 192.168.10.1\"\n"
    "\tlocal-data-ptr: \"192.168.10.1 10800 firewall.home.arpa\"\n"
    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
    "\tlocal-data: \"www.home.arpa 10800 CNAME pi.home.arpa.\"\n";

static void
require(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "fuzz_import: %s\n", what);
		abort();
	}
}

static size_t
count_lines(const char *s, size_t n)
{
	size_t i, lines = 1;

	for (i = 0; i < n; i++)
		lines += s[i] == '\n';
	return lines;
}

static void
check_built(const struct conf *c, const struct imported_plan *p)
{
	struct conf *r, m;
	struct findings f;
	char *text;
	size_t len, i, j, ptrs = 0;

	if ((text = imported_build(p, &len)) == NULL)
		abort();
	require(imported_is_ours(text, len), "built file not ours");
	require(imported_intact(text, len), "built file not intact");
	if ((r = calloc(1, sizeof(*r))) == NULL ||
	    conf_parse(text, len, r) == -1)
		abort();
	if (r->problems_total != 0)
		fprintf(stderr, "re-read problem: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "built file has problems");
	for (i = 0; i < p->n; i++) {
		const struct imported_entry *x = &p->v[i];
		int found = 0;

		if (x->left_out)
			continue;
		ptrs += x->e.ptr != 0;
		for (j = 0; j < r->nrec && !found; j++)
			found = strcmp(r->rec[j].type, "A") == 0 &&
			    r->rec[j].ip == x->e.ip &&
			    text_casecmp(r->rec[j].name, x->e.name) == 0;
		require(found, "a written host is not in the file");
	}
	require(r->nrec == p->written + ptrs, "record count");

	memset(&m, 0, sizeof(m));
	require(conf_merge(c, "unbound.conf", r, "imported", &m) == 0,
	    "merge failed");
	memset(&f, 0, sizeof(f));
	require(check_run(&m, &f) == 0, "check failed");
	for (i = 0; i < f.n; i++)
		require(f.v[i].line >= 1 && f.v[i].line <= m.nlines,
		    "finding line out of range");
	check_free(&f);
	conf_free(&m);
	conf_free(r);
	free(r);
	free(text);
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	const char *hosts = (const char *)data, *main_text = builtin, *sep;
	size_t hlen = size, mlen = strlen(builtin), i, j, nz;
	size_t zones[16];
	struct imported_input in;
	struct imported_plan p;
	struct conf *c;
	uint32_t ttl;
	int has_ttl;

	for (i = 0, sep = NULL; i + strlen(SEP) <= size && sep == NULL; i++)
		if (memcmp(hosts + i, SEP, strlen(SEP)) == 0)
			sep = hosts + i;
	if (sep != NULL) {
		hlen = (size_t)(sep - hosts);
		main_text = sep + strlen(SEP);
		mlen = size - hlen - strlen(SEP);
	}

	memset(&in, 0, sizeof(in));
	if (imported_read_hosts(hosts, hlen, &in) == -1)
		return 0;
	for (i = 0; i < in.nproblems; i++)
		require(in.problems[i].line >= 1 &&
		    in.problems[i].line <= count_lines(hosts, hlen),
		    "problem line out of range");
	for (i = 0; i < in.n; i++) {
		size_t n = strlen(in.v[i].name);

		require(n > 0 && n <= CONF_NAME_MAX + 1, "name length");
		for (j = 0; j < n; j++)
			require((unsigned char)in.v[i].name[j] > ' ' &&
			    in.v[i].name[j] != '#', "name not one word");
	}
	if (in.problems_total > 0) {
		imported_input_free(&in);
		return 0;
	}

	if ((c = calloc(1, sizeof(*c))) == NULL ||
	    conf_parse(main_text, mlen, c) == -1) {
		imported_input_free(&in);
		if (c != NULL) {
			conf_free(c);
			free(c);
		}
		return 0;
	}
	nz = add_zones(c, zones, 16);
	if (nz > 16)
		nz = 16;
	if (c->problems_total == 0 && nz > 0) {
		size_t zone = add_default_zone(c, zones, nz);

		if (add_default_ttl(c, zone, &ttl, &has_ttl) == -1) {
			ttl = CONF_DEFAULT_TTL;
			has_ttl = 0;
		}
		memset(&p, 0, sizeof(p));
		require(imported_plan(c, zone, ttl, has_ttl, &in, &p) == 0,
		    "plan failed");
		require(p.n + p.repeats == in.n, "hosts lost");
		require(p.written + p.left == p.n, "plan counts");
		for (i = 0; i < p.n; i++) {
			const struct imported_entry *x = &p.v[i];

			if (x->left_out || !x->e.ptr)
				require(x->why[0] != '\0', "no reason given");
			if (x->left_out)
				continue;
			require(text_host_name_ok(x->e.name), "bad name kept");
			for (j = 0; j < i; j++)
				require(p.v[j].left_out ||
				    p.v[j].e.ip != x->e.ip ||
				    text_casecmp(p.v[j].e.name, x->e.name) != 0,
				    "a host written twice");
		}
		check_built(c, &p);
		imported_plan_free(&p);
	}
	imported_input_free(&in);
	conf_free(c);
	free(c);
	return 0;
}
