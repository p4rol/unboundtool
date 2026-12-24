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
 * hosts.c: choose, order, count and print the local-data records.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "hosts.h"
#include "mem.h"
#include "text.h"

#define SHOWN_MAX	(4 * CONF_DATA_MAX + 1)

/* A reverse record shown by its address. */
static int
by_address(const struct conf_rec *r)
{
	return strcmp(r->type, "PTR") == 0 && r->addr[0] != '\0';
}

static int
by_line(const struct conf_rec *x, const struct conf_rec *y)
{
	if (x->place.line != y->place.line)
		return x->place.line < y->place.line ? -1 : 1;
	return 0;
}

static int
name_order(const struct conf_rec *x, const struct conf_rec *y)
{
	int r;

	if ((r = text_name_cmp(x->name, y->name)) != 0)
		return r;
	if ((r = strcmp(x->type, y->type)) != 0)
		return r;
	return by_line(x, y);
}

static int
cmp_name(const void *a, const void *b)
{
	const struct conf_rec *x = *(const struct conf_rec *const *)a;
	const struct conf_rec *y = *(const struct conf_rec *const *)b;
	int px = by_address(x), py = by_address(y), r;

	if (px != py)
		return px ? 1 : -1;
	if (px) {
		if (x->has_ip != y->has_ip)
			return x->has_ip ? -1 : 1;
		if (x->has_ip && x->ip != y->ip)
			return x->ip < y->ip ? -1 : 1;
		if ((r = text_casecmp(x->addr, y->addr)) != 0)
			return r;
		return by_line(x, y);
	}
	return name_order(x, y);
}

static int
cmp_ip(const void *a, const void *b)
{
	const struct conf_rec *x = *(const struct conf_rec *const *)a;
	const struct conf_rec *y = *(const struct conf_rec *const *)b;

	if (x->has_ip != y->has_ip)
		return x->has_ip ? -1 : 1;
	if (!x->has_ip)
		return cmp_name(a, b);
	if (x->ip != y->ip)
		return x->ip < y->ip ? -1 : 1;
	/* The address before its reverse record. */
	if (by_address(x) != by_address(y))
		return by_address(x) ? 1 : -1;
	return name_order(x, y);
}

int
hosts_sort(const struct conf *c, int order, const struct conf_rec ***out,
    size_t *nout)
{
	const struct conf_rec **v;
	size_t i;

	*out = NULL;
	*nout = 0;
	if (c->nrec == 0)
		return 0;
	if (c->nrec > SIZE_MAX / sizeof(*v)) {
		errno = ENOMEM;
		return -1;
	}
	if ((v = malloc(c->nrec * sizeof(*v))) == NULL)
		return -1;
	for (i = 0; i < c->nrec; i++)
		v[i] = &c->rec[i];
	qsort(v, c->nrec, sizeof(*v), order == HOSTS_BY_IP ? cmp_ip :
	    cmp_name);
	*out = v;
	*nout = c->nrec;
	return 0;
}

/* The name as the table shows it: without its zone, if it has one. */
static void
short_name(const struct conf *c, const struct conf_rec *r, char *buf,
    size_t size)
{
	const char *z = conf_rec_zone(c, r);
	size_t n = strlen(r->name), zl;
	char tmp[CONF_NAME_MAX + 1];

	if (by_address(r)) {
		text_vis(buf, size, r->addr);
		return;
	}
	if (z != NULL && (zl = strlen(z)) > 0 && n > zl + 1 &&
	    text_name_in(r->name, z)) {
		memcpy(tmp, r->name, n - zl - 1);
		tmp[n - zl - 1] = '\0';
		text_vis(buf, size, tmp);
	} else
		text_vis(buf, size, n == 0 ? "." : r->name);
}

static void
zone_text(const struct conf *c, const struct conf_rec *r, char *buf,
    size_t size, const char *none)
{
	const char *z = conf_rec_zone(c, r);

	if (z == NULL)
		snprintf(buf, size, "%s", none);
	else
		text_vis(buf, size, z[0] == '\0' ? "." : z);
}

struct row {
	char	name[CONF_NAME_MAX * 4 + 1];
	char	data[SHOWN_MAX];
	char	ttl[16];
	char	zone[CONF_NAME_MAX * 4 + 1];
};

static void
fill_row(const struct conf *c, const struct conf_rec *r, struct row *w)
{
	short_name(c, r, w->name, sizeof(w->name));
	text_vis(w->data, sizeof(w->data), r->data);
	snprintf(w->ttl, sizeof(w->ttl), "%lu", (unsigned long)r->ttl);
	zone_text(c, r, w->zone, sizeof(w->zone), "-");
}

/* Each row is made twice, for the widths and to print it: no copies. */
int
hosts_table(FILE *f, const struct conf *c, const struct conf_rec *const *v,
    size_t n)
{
	static struct row w;
	size_t i, wn = strlen("Name"), wt = strlen("Type"), wd = strlen("Data"),
	    wl = strlen("TTL"), wz = strlen("Zone");

	for (i = 0; i < n; i++) {
		fill_row(c, v[i], &w);
		if (strlen(w.name) > wn)
			wn = strlen(w.name);
		if (strlen(v[i]->type) > wt)
			wt = strlen(v[i]->type);
		if (strlen(w.data) > wd)
			wd = strlen(w.data);
		if (strlen(w.ttl) > wl)
			wl = strlen(w.ttl);
	}
	if (c->import_after == 0) {
		fprintf(f, "%-*s  %-*s  %-*s  %-*s  %s\n", (int)wn, "Name",
		    (int)wt, "Type", (int)wd, "Data", (int)wl, "TTL", "Zone");
		for (i = 0; i < n; i++) {
			fill_row(c, v[i], &w);
			fprintf(f, "%-*s  %-*s  %-*s  %-*s  %s\n", (int)wn,
			    w.name, (int)wt, v[i]->type, (int)wd, w.data,
			    (int)wl, w.ttl, w.zone);
		}
		return 0;
	}
	/* With import's file read, a column says which records are its. */
	for (i = 0; i < n; i++) {
		fill_row(c, v[i], &w);
		if (strlen(w.zone) > wz)
			wz = strlen(w.zone);
	}
	fprintf(f, "%-*s  %-*s  %-*s  %-*s  %-*s  %s\n", (int)wn, "Name",
	    (int)wt, "Type", (int)wd, "Data", (int)wl, "TTL", (int)wz, "Zone",
	    "Imported");
	for (i = 0; i < n; i++) {
		fill_row(c, v[i], &w);
		fprintf(f, "%-*s  %-*s  %-*s  %-*s  %-*s  %s\n", (int)wn,
		    w.name, (int)wt, v[i]->type, (int)wd, w.data, (int)wl,
		    w.ttl, (int)wz, w.zone,
		    conf_line_imported(c, v[i]->place.line) ? "yes" : "-");
	}
	return 0;
}

int
hosts_csv(FILE *f, const struct conf *c, const struct conf_rec *const *v,
    size_t n)
{
	char zone[CONF_NAME_MAX + 2], ttl[16];
	size_t i;

	fputs(c->import_after == 0 ? "name,type,data,ttl,zone,address\n" :
	    "name,type,data,ttl,zone,address,imported\n", f);
	for (i = 0; i < n; i++) {
		const struct conf_rec *r = v[i];
		const char *z = conf_rec_zone(c, r);
		char ip[TEXT_IP_BUFSZ];
		const char *addr = r->addr;

		if (strcmp(r->type, "A") == 0) {
			text_format_ip(r->ip, ip, sizeof(ip));
			addr = ip;
		}
		snprintf(zone, sizeof(zone), "%s", z == NULL ? "" :
		    z[0] == '\0' ? "." : z);
		snprintf(ttl, sizeof(ttl), "%lu", (unsigned long)r->ttl);
		text_csv_field(f, r->name[0] == '\0' ? "." : r->name);
		fputc(',', f);
		text_csv_field(f, r->type);
		fputc(',', f);
		text_csv_field(f, r->data);
		fputc(',', f);
		text_csv_field(f, ttl);
		fputc(',', f);
		text_csv_field(f, zone);
		fputc(',', f);
		text_csv_field(f, addr);
		if (c->import_after > 0)
			fputs(conf_line_imported(c, r->place.line) ? ",yes" :
			    ",no", f);
		fputc('\n', f);
	}
	return 0;
}

/* A record type as a word: a letter, then letters and digits. */
static int
type_word(const char *s, size_t len)
{
	size_t i;

	if (len == 0 || len > CONF_TYPE_MAX)
		return 0;
	for (i = 0; i < len; i++) {
		int ch = text_lower((unsigned char)s[i]);

		if (!(ch >= 'a' && ch <= 'z') && (i == 0 || ch < '0' ||
		    ch > '9'))
			return 0;
	}
	return 1;
}

int
hosts_add_types(struct hosts_filter *f, const char *list, char *msg,
    size_t size)
{
	char w[CONF_TYPE_MAX + 1], bad[64], shown[4 * sizeof(bad)];
	const char *p = list, *e;
	size_t len, i;

	for (;; p = e + 1) {
		if ((e = strchr(p, ',')) == NULL)
			e = p + strlen(p);
		len = (size_t)(e - p);
		if (!type_word(p, len)) {
			snprintf(bad, sizeof(bad), "%.*s", (int)(len <
			    sizeof(bad) ? len : sizeof(bad) - 1), p);
			text_vis(shown, sizeof(shown), bad);
			snprintf(msg, size, "\"%s\" is not a record type",
			    shown);
			return -1;
		}
		for (i = 0; i < len; i++)
			w[i] = p[i] >= 'a' && p[i] <= 'z' ?
			    (char)(p[i] - 'a' + 'A') : p[i];
		w[len] = '\0';
		for (i = 0; i < f->ntype && strcmp(f->type[i], w) != 0; i++)
			;
		if (i == f->ntype) {
			if (f->ntype == HOSTS_TYPES_MAX) {
				snprintf(msg, size, "more than %d record types",
				    HOSTS_TYPES_MAX);
				return -1;
			}
			memcpy(f->type[f->ntype++], w, len + 1);
		}
		if (*e == '\0')
			return 0;
	}
}

/* The same name, without regard to case or a final dot. */
static int
same_name(const char *a, const char *b)
{
	return text_name_in(a, b) && text_name_in(b, a);
}

/*
 * Is name the name q, or q in a zone: a local-zone of the file, or the
 * zone unbound makes by itself for name?  As remove's names(), which
 * leaves out unbound's own zones.
 */
static int
name_is(const struct conf *c, const char *name, const char *q)
{
	size_t ql = strlen(q), i;
	const char *rest, *d;

	if (same_name(name, q))
		return 1;
	if (strlen(name) <= ql + 1 || name[ql] != '.')
		return 0;
	for (i = 0; i < ql; i++)
		if (text_lower((unsigned char)name[i]) !=
		    text_lower((unsigned char)q[i]))
			return 0;
	rest = name + ql + 1;
	for (i = 0; i < c->nzone; i++)
		if (conf_zone_real(&c->zone[i]) &&
		    same_name(rest, c->zone[i].name))
			return 1;
	return (d = conf_default_zone(c, name)) != NULL && same_name(rest, d);
}

int
hosts_match(const struct conf *c, const struct conf_rec *r,
    const char *query)
{
	char q[CONF_NAME_MAX + 1];
	size_t len = strlen(query);
	uint32_t ip;

	if (text_parse_ip(query, &ip) == 0)
		return r->has_ip && r->ip == ip;
	if (len > 0 && query[len - 1] == '.')
		len--;
	/* No empty label: "" and "." would be the root, above every name. */
	if (len == 0 || len > CONF_NAME_MAX || query[0] == '.' ||
	    query[len - 1] == '.')
		return 0;
	memcpy(q, query, len);
	q[len] = '\0';
	if (name_is(c, r->name, q))
		return 1;
	return (strcmp(r->type, "PTR") == 0 || strcmp(r->type, "CNAME") == 0) &&
	    name_is(c, r->data, q);
}

static int
type_shown(const struct hosts_filter *f, const char *type)
{
	size_t i;

	if (f->ntype == 0)
		return 1;
	for (i = 0; i < f->ntype; i++)
		if (strcmp(f->type[i], type) == 0)
			return 1;
	return 0;
}

size_t
hosts_filter(const struct conf *c, const struct hosts_filter *f,
    const struct conf_rec **v, size_t n, size_t *hits)
{
	size_t i, j, k = 0;
	int keep;

	for (j = 0; j < f->nquery; j++)
		hits[j] = 0;
	for (i = 0; i < n; i++) {
		if (!type_shown(f, v[i]->type))
			continue;
		keep = f->nquery == 0;
		for (j = 0; j < f->nquery; j++)
			if (hosts_match(c, v[i], f->query[j])) {
				hits[j]++;
				keep = 1;
			}
		if (keep)
			v[k++] = v[i];
	}
	return k;
}

static int
cmp_count(const void *a, const void *b)
{
	const struct hosts_count *x = a, *y = b;

	return strcmp(x->type, y->type);
}

/* Count r into k; the types are sorted afterwards. */
static int
count_one(const struct conf *c, const struct conf_rec *r,
    struct hosts_counts *k)
{
	size_t j;
	int imp;

	for (j = 0; j < k->n && strcmp(k->v[j].type, r->type) != 0; j++)
		;
	if (j == k->n) {
		if (mem_grow(&k->v, &k->cap, k->n, sizeof(*k->v), 8) == -1)
			return -1;
		memset(&k->v[j], 0, sizeof(k->v[j]));
		snprintf(k->v[j].type, sizeof(k->v[j].type), "%s", r->type);
		k->n++;
	}
	imp = conf_line_imported(c, r->place.line);
	k->v[j].records++;
	k->v[j].imported += (size_t)imp;
	k->records++;
	k->imported += (size_t)imp;
	return 0;
}

int
hosts_count(const struct conf *c, const struct conf_rec *const *v,
    size_t n, struct hosts_counts *k)
{
	size_t i;

	for (i = 0; i < n; i++)
		if (count_one(c, v[i], k) == -1)
			return -1;
	if (k->n > 1)
		qsort(k->v, k->n, sizeof(*k->v), cmp_count);
	return 0;
}

int
hosts_count_all(const struct conf *c, struct hosts_counts *k)
{
	size_t i;

	for (i = 0; i < c->nrec; i++)
		if (count_one(c, &c->rec[i], k) == -1)
			return -1;
	if (k->n > 1)
		qsort(k->v, k->n, sizeof(*k->v), cmp_count);
	return 0;
}

void
hosts_counts_free(struct hosts_counts *k)
{
	free(k->v);
	memset(k, 0, sizeof(*k));
}

void
hosts_types(FILE *f, const struct hosts_counts *k)
{
	char t[4 * CONF_TYPE_MAX + 1];
	size_t i;

	for (i = 0; i < k->n; i++) {
		text_vis(t, sizeof(t), k->v[i].type);
		fprintf(f, "%s%zu %s", i == 0 ? "" : ", ", k->v[i].records, t);
	}
}

void
hosts_totals(FILE *f, const struct conf *c, const struct hosts_counts *k)
{
	fprintf(f, "%zu %s", k->records, k->records == 1 ? "record" :
	    "records");
	if (c->import_after > 0)
		fprintf(f, " (%zu imported)", k->imported);
	if (k->n > 0)
		fputs(": ", f);
	hosts_types(f, k);
	fputc('\n', f);
}

static size_t
digits(size_t n)
{
	size_t d = 1;

	while (n >= 10) {
		n /= 10;
		d++;
	}
	return d;
}

static void
summary_row(FILE *f, int imp, int wt, int wn, const char *type,
    size_t records, size_t imported)
{
	fprintf(f, "%-*s  %*zu", wt, type, wn, records);
	if (imp)
		fprintf(f, "  %*zu", wn, imported);
	fputc('\n', f);
}

int
hosts_summary(FILE *f, const struct conf *c, const struct hosts_counts *k)
{
	char t[4 * CONF_TYPE_MAX + 1];
	size_t i, wt = strlen("Total"), wn = strlen("Imported");
	int imp = c->import_after > 0;

	for (i = 0; i < k->n; i++) {
		text_vis(t, sizeof(t), k->v[i].type);
		if (strlen(t) > wt)
			wt = strlen(t);
	}
	if (!imp)
		wn = strlen("Records");
	if (digits(k->records) > wn)
		wn = digits(k->records);
	fprintf(f, "%-*s  %*s", (int)wt, "Type", (int)wn, "Records");
	if (imp)
		fprintf(f, "  %*s", (int)wn, "Imported");
	fputc('\n', f);
	for (i = 0; i < k->n; i++) {
		text_vis(t, sizeof(t), k->v[i].type);
		summary_row(f, imp, (int)wt, (int)wn, t, k->v[i].records,
		    k->v[i].imported);
	}
	summary_row(f, imp, (int)wt, (int)wn, "Total", k->records,
	    k->imported);
	return 0;
}

int
hosts_summary_csv(FILE *f, const struct conf *c,
    const struct hosts_counts *k)
{
	size_t i;
	int imp = c->import_after > 0;

	fputs(imp ? "type,records,imported\n" : "type,records\n", f);
	for (i = 0; i < k->n; i++) {
		text_csv_field(f, k->v[i].type);
		fprintf(f, ",%zu", k->v[i].records);
		if (imp)
			fprintf(f, ",%zu", k->v[i].imported);
		fputc('\n', f);
	}
	return 0;
}
