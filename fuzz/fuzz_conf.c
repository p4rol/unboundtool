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
 * Fuzz the unbound.conf reader, the hosts reports and the checks.  For any
 * input:
 *  - problems point at lines that exist, with a message;
 *  - zones and records are within the limits of their structs, in file
 *    order, and each starts at its keyword in the text;
 *  - an A record has its address; a record's zone is a real zone above it;
 *  - the table and the CSV are printable ASCII, one line per record plus
 *    the header, in both orders;
 *  - the counts by type add up, are the ones check prints, and print as
 *    ASCII; the first record's name, address and type each keep it, and
 *    every record kept matches;
 *  - the findings are in line order and point at lines that exist;
 *  - adding a host to a clean file gives a clean file with the host;
 *  - removing the first or last host of a clean file leaves every other
 *    statement as it was;
 *  - tidy changes only blanks, keeps every statement, and is stable;
 *  - fix with the default answers, with and without -t, gives a file
 *    without problems that keeps every other statement, with no check
 *    problem on a changed line; without -t, a second fix changes nothing;
 *  - networks and interfaces read are within their limits.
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
#include "fix.h"
#include "hosts.h"
#include "remove.h"
#include "text.h"
#include "tidy.h"

int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

static void
require(int ok, const char *what)
{
	if (!ok) {
		fprintf(stderr, "fuzz_conf: %s\n", what);
		abort();
	}
}

static int
terminated(const char *s, size_t size)
{
	return memchr(s, '\0', size) != NULL;
}

static void
check_place(const struct conf_place *p, const uint8_t *data, size_t size,
    size_t lines, const char *keyword)
{
	size_t k = strlen(keyword);

	require(p->line >= 1 && p->line <= lines, "place line");
	require(p->start_off < p->end_off && p->end_off <= size,
	    "place offsets");
	require(p->start_off + k <= size &&
	    memcmp(data + p->start_off, keyword, k) == 0,
	    "place does not start at its keyword");
	require(terminated(p->indent, sizeof(p->indent)), "indent");
	require(p->first || p->indent[0] == '\0', "indent when not first");
}

static void
check_report(const struct conf *c, int order, int csv)
{
	const struct conf_rec **v;
	char *buf = NULL;
	size_t i, n, len = 0, lines = 0;
	FILE *f;

	require(hosts_sort(c, order, &v, &n) == 0, "sort failed");
	require(n == c->nrec, "sort lost records");
	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	require((csv ? hosts_csv(f, c, v, n) : hosts_table(f, c, v, n)) == 0,
	    "report failed");
	require(fclose(f) == 0, "close failed");
	for (i = 0; i < len; i++) {
		unsigned char ch = (unsigned char)buf[i];

		require(ch == '\n' || (ch >= 0x20 && ch < 0x7f),
		    "report not printable ASCII");
		lines += ch == '\n';
	}
	require(lines == n + 1, "report line count");
	free(buf);
	free(v);
}

/* Printable ASCII lines only. */
static void
check_printable(const char *buf, size_t len, const char *what)
{
	size_t i;

	for (i = 0; i < len; i++) {
		unsigned char ch = (unsigned char)buf[i];

		require(ch == '\n' || (ch >= 0x20 && ch < 0x7f), what);
	}
	require(len > 0 && buf[len - 1] == '\n', what);
}

static void
check_printed(const struct conf *c, const struct hosts_counts *k)
{
	char *buf = NULL;
	size_t len = 0;
	FILE *f;

	if ((f = open_memstream(&buf, &len)) == NULL)
		abort();
	hosts_totals(f, c, k);
	require(hosts_summary(f, c, k) == 0, "summary failed");
	require(hosts_summary_csv(f, c, k) == 0, "summary CSV failed");
	require(fclose(f) == 0, "close failed");
	check_printable(buf, len, "totals or summary not printable ASCII");
	free(buf);
}

/*
 * The counts add up, by type name; the first record's name, address and
 * type each keep it, and every record kept matches.
 */
static void
check_filter(const struct conf *c)
{
	const struct conf_rec **v;
	struct hosts_counts k, all;
	struct hosts_filter f;
	char *query[2], addr[TEXT_IP_BUFSZ], msg[128];
	size_t i, n, m, sum = 0, hits[2];
	uint32_t ip;

	require(hosts_sort(c, HOSTS_BY_NAME, &v, &n) == 0, "sort failed");
	memset(&k, 0, sizeof(k));
	require(hosts_count(c, v, n, &k) == 0, "count failed");
	require(k.records == n && k.imported <= n, "counts");
	for (i = 0; i < k.n; i++) {
		require(k.v[i].records > 0 &&
		    k.v[i].imported <= k.v[i].records, "count of a type");
		require(i == 0 || strcmp(k.v[i - 1].type, k.v[i].type) < 0,
		    "types not in order");
		sum += k.v[i].records;
	}
	require(sum == n, "counts do not add up");
	check_printed(c, &k);
	memset(&all, 0, sizeof(all));
	require(hosts_count_all(c, &all) == 0, "count failed");
	require(all.n == k.n && all.records == k.records &&
	    all.imported == k.imported, "check's counts are not hosts'");
	for (i = 0; i < k.n; i++)
		require(strcmp(all.v[i].type, k.v[i].type) == 0 &&
		    all.v[i].records == k.v[i].records,
		    "check's counts are not hosts'");
	hosts_counts_free(&all);
	if (n == 0) {
		hosts_counts_free(&k);
		return;
	}

	/*
	 * Not the root's name, one with an empty first label, nor one that
	 * reads as an address: hosts takes none of these as a name.
	 */
	memset(&f, 0, sizeof(f));
	f.query = query;
	if (v[0]->name[0] != '\0' && v[0]->name[0] != '.' &&
	    text_parse_ip(v[0]->name, &ip) == -1)
		query[f.nquery++] = (char *)(uintptr_t)v[0]->name;
	if (v[0]->has_ip) {
		text_format_ip(v[0]->ip, addr, sizeof(addr));
		query[f.nquery++] = addr;
	}
	m = hosts_filter(c, &f, v, n, hits);
	require(m >= 1 && m <= n, "a query lost its record");
	for (i = 0; i < f.nquery; i++)
		require(hits[i] >= 1, "a query lost its record");
	for (i = 0; i < m; i++)
		require(f.nquery == 0 || hosts_match(c, v[i], query[0]) ||
		    (f.nquery == 2 && hosts_match(c, v[i], query[1])),
		    "a record kept that matches nothing");
	free(v);

	require(hosts_sort(c, HOSTS_BY_IP, &v, &n) == 0, "sort failed");
	memset(&f, 0, sizeof(f));
	if (hosts_add_types(&f, v[0]->type, msg, sizeof(msg)) == 0) {
		for (i = 0; i < k.n && strcmp(k.v[i].type, v[0]->type) != 0;
		    i++)
			;
		require(i < k.n, "a type not counted");
		require(hosts_filter(c, &f, v, n, hits) == k.v[i].records,
		    "-t lost records of its type");
	}
	hosts_counts_free(&k);
	free(v);
}

static void
check_findings(const struct conf *c, size_t lines)
{
	struct findings f;
	size_t i, notes = 0;

	memset(&f, 0, sizeof(f));
	require(check_run(c, &f) == 0, "check failed");
	for (i = 0; i < f.n; i++) {
		require(f.v[i].line >= 1 && f.v[i].line <= lines,
		    "finding line out of range");
		require(i == 0 || f.v[i - 1].line <= f.v[i].line,
		    "findings out of order");
		require(terminated(f.v[i].msg, sizeof(f.v[i].msg)) &&
		    f.v[i].msg[0] != '\0', "finding message");
		notes += f.v[i].note != 0;
	}
	require(notes == f.notes, "note count");
	check_free(&f);
}

/*
 * Adding a host to a file without problems, in the zone add would offer
 * first, at an unused address: the new text reads back without problems,
 * one or two records more, the A record in its zone, and check finds no
 * problem on the new lines.
 */
static void
check_add(const struct conf *c, const uint8_t *data, size_t size)
{
	struct add_entry e;
	struct add_place p;
	struct conf *r;
	struct findings f;
	char why[ADD_WHY_LEN], *out;
	size_t zone, i, len, a_line = 0, ptr_line = 0;

	if (c->problems_total != 0 || add_zones(c, &zone, 1) == 0)
		return;
	memset(&e, 0, sizeof(e));
	e.zone = zone;
	if (add_check_name(c, zone, "fuzz-new-host", e.name, sizeof(e.name),
	    why, sizeof(why)) == -1)
		return;
	for (e.ip = 0x0afffe01; e.ip < 0x0afffe01 + 4096; e.ip++) {
		char ip[TEXT_IP_BUFSZ];

		text_format_ip(e.ip, ip, sizeof(ip));
		if (add_check_ip(c, ip, &e.ip, why, sizeof(why)) == 0)
			break;
	}
	e.ttl = 300;
	e.has_ttl = 1;
	e.ptr = add_reverse_of(c, e.ip) == NULL;
	add_find_place((const char *)data, size, c, &e, &p);
	require(p.a.off <= size && (!p.ptr_apart || p.ptr.off <= size),
	    "place out of the text");
	out = add_insert((const char *)data, size, &e, &p, &len);
	require(out != NULL && len > size, "insert failed");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(out, len, r) == 0, "parse after add failed");
	if (r->problems_total != 0)
		fprintf(stderr, "after add: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "problems after add");
	require(r->nrec == c->nrec + 1 + (size_t)e.ptr, "record count");
	for (i = 0; i < r->nrec; i++) {
		const struct conf_rec *n = &r->rec[i];

		if (strcmp(n->type, "A") == 0 && n->ip == e.ip &&
		    strcmp(n->name, e.name) == 0) {
			require(a_line == 0, "new A record twice");
			require(n->zone == (ptrdiff_t)zone,
			    "new A out of zone");
			require(n->has_ttl && n->ttl == 300, "new A TTL");
			a_line = n->place.line;
		}
		if (n->kind == CONF_LOCAL_DATA_PTR && n->ip == e.ip &&
		    strcmp(n->data, e.name) == 0) {
			require(ptr_line == 0, "new PTR twice");
			ptr_line = n->place.line;
		}
	}
	require(a_line != 0 && (ptr_line != 0) == e.ptr, "new records lost");
	memset(&f, 0, sizeof(f));
	require(check_run(r, &f) == 0, "check after add failed");
	for (i = 0; i < f.n; i++) {
		if (f.v[i].note)
			continue;
		if (f.v[i].line == a_line || f.v[i].line == ptr_line)
			fprintf(stderr, "after add: line %zu: %s\n",
			    f.v[i].line, f.v[i].msg);
		require(f.v[i].line != a_line, "check finds the new A wrong");
		/* Without unbound's own zone the reverse record has none. */
		require(f.v[i].line != ptr_line ||
		    strstr(f.v[i].msg, "in no local-zone") != NULL,
		    "check finds the new PTR wrong");
	}
	check_free(&f);
	conf_free(r);
	free(r);
	free(out);
}

/*
 * remove: taking out a host of a file without problems leaves a file
 * without problems that holds every other statement, in order.
 */
static void
check_remove_one(const struct conf *c, const struct conf_rec *h,
    const uint8_t *data, size_t size)
{
	const struct conf_rec *g[REMOVE_RECS_MAX];
	struct remove_span sp[REMOVE_RECS_MAX];
	size_t k, i, nsp, len, skip[REMOVE_RECS_MAX];
	struct conf *r;
	char *out;

	k = remove_records(c, h, g, REMOVE_RECS_MAX);
	require(k >= 1, "a host without records");
	if (k == REMOVE_RECS_MAX)
		return;
	for (i = 0; i < k; i++)
		skip[i] = g[i]->place.start_off;
	nsp = remove_spans((const char *)data, size, g, k, h, sp);
	require(nsp >= 1 && nsp <= k, "span count");
	for (i = 0; i < nsp; i++)
		require(sp[i].off + sp[i].len <= size &&
		    (i == 0 || sp[i - 1].off + sp[i - 1].len < sp[i].off) &&
		    sp[i].first_line <= sp[i].last_line, "spans");
	out = remove_apply((const char *)data, size, sp, nsp, &len);
	require(out != NULL && len < size, "remove failed");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(out, len, r) == 0, "parse after remove failed");
	if (r->problems_total != 0)
		fprintf(stderr, "after remove: line %zu: %s\n",
		    r->problems[0].line, r->problems[0].msg);
	require(r->problems_total == 0, "problems after remove");
	require(r->nrec + k == c->nrec, "record count after remove");
	require(conf_same_statements(c, r, skip, k),
	    "remove changed another statement");
	conf_free(r);
	free(r);
	free(out);
}

static void
check_remove(const struct conf *c, const uint8_t *data, size_t size)
{
	const struct conf_rec **v;
	size_t n;

	if (c->problems_total != 0 || c->nrec == 0)
		return;
	if ((v = calloc(c->nrec, sizeof(*v))) == NULL)
		abort();
	n = remove_hosts(c, v, c->nrec);
	require(n <= c->nrec, "more hosts than records");
	if (n > 0)
		check_remove_one(c, v[0], data, size);
	if (n > 1)
		check_remove_one(c, v[n - 1], data, size);
	free(v);
}

/*
 * tidy: only blanks change, the statements and records stay, the result
 * reads without problems, and a second tidy changes nothing.
 */
static void
check_tidy(const struct conf *c, const uint8_t *data, size_t size)
{
	struct tidy t, again;
	struct conf *r;
	size_t i;

	if (c->problems_total != 0)
		return;
	memset(&t, 0, sizeof(t));
	require(tidy_run((const char *)data, size, c, &t) == 0, "tidy failed");
	require(tidy_only_blanks((const char *)data, size, t.text, t.len),
	    "tidy changed more than blanks");
	require((t.nlines == 0) == (t.len == size &&
	    memcmp(t.text, data, size) == 0), "tidy's count of changes");
	for (i = 0; i < t.nchange; i++)
		require(t.change[i].first <= t.change[i].last &&
		    (i == 0 || t.change[i - 1].last < t.change[i].first),
		    "tidy's changes out of order");
	if ((r = calloc(1, sizeof(*r))) == NULL)
		abort();
	require(conf_parse(t.text, t.len, r) == 0, "parse after tidy failed");
	require(r->problems_total == 0 && r->nrec == c->nrec &&
	    r->nzone == c->nzone, "tidy changed what is read");
	require(conf_same_statements(c, r, NULL, 0),
	    "tidy changed a statement");
	memset(&again, 0, sizeof(again));
	require(tidy_run(t.text, t.len, r, &again) == 0 && again.nlines == 0 &&
	    again.len == t.len && memcmp(again.text, t.text, t.len) == 0,
	    "a second tidy changed something");
	tidy_free(&again);
	tidy_free(&t);
	conf_free(r);
	free(r);
}

/*
 * fix with the default answers on a text without problems: the new text
 * reads without problems, has the records it should, keeps every other
 * statement, and check finds no problem on a new or rewritten line.
 * Returns how many changes, with the new text in *out (malloc'd) if any.
 */
static size_t
fix_once(const char *text, size_t len, int ttls, char **out, size_t *outlen)
{
	struct conf *c, *r;
	struct fix f;
	struct fix_result res;
	char why[CHECK_MSG_LEN + 64];
	size_t step, i, n;

	*out = NULL;
	if ((c = calloc(1, sizeof(*c))) == NULL)
		abort();
	require(conf_parse(text, len, c) == 0, "parse before fix failed");
	require(c->problems_total == 0, "fix given a file with problems");
	require(fix_init(&f, c, text, len) == 0, "fix_init failed");
	fix_copies(&f);
	for (step = 0; step < 3; step++) {
		struct fix_question *qs;

		if (step == 2 && ttls)
			fix_ttls(&f);
		n = step == 0 ? fix_ask_addresses(&f) : step == 1 ?
		    fix_ask_reverse(&f) : fix_ask_missing(&f);
		if ((qs = malloc((n ? n : 1) * sizeof(*qs))) == NULL)
			abort();
		memcpy(qs, f.q, n * sizeof(*qs));
		for (i = 0; i < n; i++) {
			require(qs[i].kind == FIX_Q_REMOVE ||
			    (qs[i].nopt >= 2 && qs[i].nopt <= FIX_OPTS_MAX),
			    "question choices");
			fix_answer(&f, &qs[i], fix_default(&qs[i]));
		}
		free(qs);
	}
	if (ttls)
		fix_ttls(&f);
	require(!f.oom, "fix ran out of memory");
	require(fix_build(&f, &res) == 0, "fix_build failed");
	n = res.nch;
	if (n > 0) {
		if ((r = calloc(1, sizeof(*r))) == NULL)
			abort();
		require(conf_parse(res.text, res.len, r) == 0,
		    "parse after fix failed");
		switch (fix_verify(c, r, &res, why, sizeof(why))) {
		case -1:
			abort();
		case 0:
			fprintf(stderr, "after fix: %s\n", why);
			require(0, "fix_verify refused the new text");
		}
		conf_free(r);
		free(r);
		*out = res.text;
		*outlen = res.len;
		res.text = NULL;
	}
	fix_result_free(&res);
	fix_free(&f);
	conf_free(c);
	free(c);
	return n;
}

/* fix, with and without -t; without, a second run changes nothing. */
static void
check_fix(const struct conf *c, const uint8_t *data, size_t size)
{
	char *out, *again;
	size_t len, alen;

	if (c->problems_total != 0)
		return;
	if (fix_once((const char *)data, size, 0, &out, &len) > 0) {
		require(fix_once(out, len, 0, &again, &alen) == 0,
		    "a second fix changed something");
		free(again);
	}
	free(out);
	fix_once((const char *)data, size, 1, &out, &len);
	free(out);
}

int
LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct conf *c;
	size_t i, lines = 1, prev = 0;

	for (i = 0; i < size; i++)
		if (data[i] == '\n')
			lines++;
	if ((c = calloc(1, sizeof(*c))) == NULL)
		return 0;
	if (conf_parse((const char *)data, size, c) == -1) {
		conf_free(c);
		free(c);
		return 0;
	}

	require(c->nlines == lines, "line count");
	require(c->nproblems == (c->problems_total < CONF_PROBLEMS_MAX ?
	    c->problems_total : CONF_PROBLEMS_MAX), "problem count");
	for (i = 0; i < c->nproblems; i++) {
		require(c->problems[i].line >= 1 &&
		    c->problems[i].line <= lines, "problem line out of range");
		require(terminated(c->problems[i].msg,
		    sizeof(c->problems[i].msg)) &&
		    c->problems[i].msg[0] != '\0', "problem message");
	}
	for (i = 0; i < c->nzone; i++) {
		const struct conf_zone *z = &c->zone[i];

		require(terminated(z->name, sizeof(z->name)), "zone name");
		require(terminated(z->type, sizeof(z->type)) &&
		    z->type[0] != '\0', "zone type");
		check_place(&z->place, data, size, lines, "local-zone");
		require(z->place.line >= prev, "zones out of file order");
		prev = z->place.line;
	}
	prev = 0;
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		size_t k;

		require(r->kind == CONF_LOCAL_DATA ||
		    r->kind == CONF_LOCAL_DATA_PTR, "kind");
		require(terminated(r->name, sizeof(r->name)), "record name");
		require(terminated(r->data, sizeof(r->data)), "record data");
		require(terminated(r->addr, sizeof(r->addr)), "record addr");
		require(terminated(r->type, sizeof(r->type)) &&
		    r->type[0] != '\0', "record type");
		for (k = 0; r->type[k] != '\0'; k++)
			require((r->type[k] >= 'A' && r->type[k] <= 'Z') ||
			    (r->type[k] >= '0' && r->type[k] <= '9'),
			    "record type not upper case");
		require(strcmp(r->type, "A") != 0 || r->has_ip, "A without ip");
		require(r->kind == CONF_LOCAL_DATA ||
		    strcmp(r->type, "PTR") == 0, "local-data-ptr not PTR");
		require(r->has_ttl || r->ttl == CONF_DEFAULT_TTL, "ttl");
		require(r->zone >= -1 && r->zone < (ptrdiff_t)c->nzone,
		    "zone index");
		if (r->zone >= 0) {
			require(conf_zone_real(&c->zone[r->zone]),
			    "zone not real");
			require(text_name_in(r->name, c->zone[r->zone].name),
			    "record not in its zone");
		}
		check_place(&r->place, data, size, lines, "local-data");
		require(r->place.line >= prev, "records out of file order");
		prev = r->place.line;
	}

	for (i = 0; i < c->nnet; i++)
		require(c->net[i].prefix >= 0 && c->net[i].prefix <= 32 &&
		    c->net[i].line >= 1 && c->net[i].line <= lines &&
		    conf_net_has(&c->net[i], c->net[i].net), "network");
	for (i = 0; i < c->niface; i++)
		require(c->iface[i].line >= 1 && c->iface[i].line <= lines,
		    "interface line");

	check_report(c, HOSTS_BY_NAME, 0);
	check_report(c, HOSTS_BY_IP, 1);
	check_filter(c);
	check_findings(c, lines);
	check_add(c, data, size);
	check_remove(c, data, size);
	check_tidy(c, data, size);
	check_fix(c, data, size);

	conf_free(c);
	free(c);
	return 0;
}
