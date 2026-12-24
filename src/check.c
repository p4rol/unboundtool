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
 * check.c: find mistakes among the local zones and records of
 * unbound.conf.  unbound-checkconf refuses what unbound cannot load; these
 * are files it loads but that do not do what was meant:
 *
 *  - the same local-zone twice (unbound keeps the first);
 *  - the same record twice (unbound keeps one);
 *  - a name with two IPv4 addresses (unbound gives out both, in turn);
 *  - an address under two names;
 *  - a reverse record that does not match the name's address, or two for
 *    one address;
 *  - a record in no zone (unbound makes a transparent zone for it, which
 *    also lets other names through to the internet);
 *  - a host name with characters host names may not have;
 *  - a record in a local-zone whose type ignores records (the always_
 *    types);
 *  - a host given the network or broadcast address of a network that
 *    access-control lets ask.
 *
 * As notes only: a record whose TTL differs from that of most records in
 * its zone; a host without a reverse record where one could go; a host
 * outside every network access-control lets ask; an address unbound
 * listens on that no A record has.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "conf.h"
#include "text.h"
#include "mem.h"

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))
#else
#define PRINTF_LIKE(f, a)
#endif

#define SHOW_MAX	(CONF_NAME_MAX + 1)

struct ctx {
	const struct conf	*c;
	struct findings		*f;
	size_t			 seq;
	int			 oom;
};

static void found(struct ctx *, size_t, int, const char *, ...)
    PRINTF_LIKE(4, 5);

static void
found(struct ctx *x, size_t line, int note, const char *fmt, ...)
{
	struct findings *f = x->f;
	struct finding *n;
	va_list ap;

	if (x->oom)
		return;
	if (mem_grow(&f->v, &f->cap, f->n, sizeof(*f->v), 16) == -1) {
		x->oom = 1;
		return;
	}
	n = &f->v[f->n++];
	n->line = line;
	n->seq = x->seq++;
	n->note = note;
	va_start(ap, fmt);
	vsnprintf(n->msg, sizeof(n->msg), fmt, ap);
	va_end(ap);
	if (note)
		f->notes++;
}

/* A name as messages show it. */
static const char *
show(const char *s, char *buf)
{
	text_vis(buf, SHOW_MAX, s[0] == '\0' ? "." : s);
	return buf;
}

static const char *
show_ip(uint32_t ip, char *buf)
{
	text_format_ip(ip, buf, TEXT_IP_BUFSZ);
	return buf;
}

#define AT_MAX	(CONF_PATH_MAX + 64)

/* Where a record is, "line 12", or in the imported file of a merged conf. */
static const char *
at(const struct ctx *x, size_t line, char *buf)
{
	conf_where(x->c, line, buf, AT_MAX);
	return buf;
}

/* A record as messages name it: a reverse record by its address. */
static int
is_reverse(const struct conf_rec *r)
{
	return strcmp(r->type, "PTR") == 0 && r->addr[0] != '\0';
}

static const char *
label(const struct conf_rec *r, char *buf)
{
	if (is_reverse(r)) {
		text_vis(buf, SHOW_MAX, r->addr);
		return buf;
	}
	return show(r->name, buf);
}

/* An array of pointers to n elements of size bytes from base. */
static const void **
pointers(struct ctx *x, const void *base, size_t n, size_t size)
{
	const void **v;
	size_t i;

	if (n > SIZE_MAX / sizeof(*v) ||
	    (v = malloc((n ? n : 1) * sizeof(*v))) == NULL) {
		x->oom = 1;
		return NULL;
	}
	for (i = 0; i < n; i++)
		v[i] = (const char *)base + i * size;
	return v;
}

static int
cmp_line(size_t a, size_t b)
{
	return a == b ? 0 : a < b ? -1 : 1;
}

/* The same local-zone twice. */
static int
cmp_zone(const void *a, const void *b)
{
	const struct conf_zone *x = *(const struct conf_zone *const *)a;
	const struct conf_zone *y = *(const struct conf_zone *const *)b;
	int r = text_casecmp(x->name, y->name);

	return r != 0 ? r : cmp_line(x->place.line, y->place.line);
}

static void
check_zones(struct ctx *x)
{
	const struct conf *c = x->c;
	const struct conf_zone **v;
	char n1[SHOW_MAX];
	size_t i, first = 0;

	if ((v = (const struct conf_zone **)pointers(x, c->zone, c->nzone,
	    sizeof(*c->zone))) == NULL)
		return;
	qsort(v, c->nzone, sizeof(*v), cmp_zone);
	for (i = 1; i < c->nzone; i++) {
		if (text_casecmp(v[i]->name, v[first]->name) != 0) {
			first = i;
			continue;
		}
		found(x, v[i]->place.line, 0, "local-zone \"%s\" is already on "
		    "line %zu: unbound keeps that one", show(v[i]->name, n1),
		    v[first]->place.line);
	}
	free(v);
}

/* Records by name, type and data, then line: copies sit together. */
static int
same_data(const struct conf_rec *x, const struct conf_rec *y)
{
	if (strcmp(x->type, "A") == 0)
		return x->ip == y->ip;
	return text_casecmp(x->data, y->data) == 0;
}

static int
cmp_rec(const void *a, const void *b)
{
	const struct conf_rec *x = *(const struct conf_rec *const *)a;
	const struct conf_rec *y = *(const struct conf_rec *const *)b;
	int r;

	if ((r = text_casecmp(x->name, y->name)) != 0)
		return r;
	if ((r = strcmp(x->type, y->type)) != 0)
		return r;
	if (strcmp(x->type, "A") == 0) {
		if (x->ip != y->ip)
			return x->ip < y->ip ? -1 : 1;
	} else if ((r = text_casecmp(x->data, y->data)) != 0)
		return r;
	return cmp_line(x->place.line, y->place.line);
}

static int
same_name_type(const struct conf_rec *x, const struct conf_rec *y)
{
	return text_casecmp(x->name, y->name) == 0 &&
	    strcmp(x->type, y->type) == 0;
}

/*
 * The same record twice; and a name with two IPv4 addresses, each told
 * against the first of that name in the file.  v is sorted by cmp_rec.
 */
static void
check_copies(struct ctx *x, const struct conf_rec **v, size_t n)
{
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ], a2[TEXT_IP_BUFSZ], w[AT_MAX];
	size_t i, k, end, run;

	for (i = 0; i < n; i = end) {
		const struct conf_rec *first = v[i];

		for (end = i + 1; end < n && same_name_type(v[end], v[i]);
		    end++)
			if (v[end]->place.line < first->place.line)
				first = v[end];
		/* Within the group, by data then line: copies follow. */
		for (k = run = i; k < end; k++) {
			if (k > i && same_data(v[k], v[run])) {
				found(x, v[k]->place.line, 0, "%s %s: the same "
				    "record is on %s", label(v[k], n1),
				    v[k]->type, at(x, v[run]->place.line, w));
				continue;
			}
			run = k;
			if (strcmp(v[k]->type, "A") == 0 && v[k] != first)
				found(x, v[k]->place.line, 0, "%s has a second "
				    "address, %s, besides %s on %s: "
				    "unbound gives out both", show(v[k]->name,
				    n1), show_ip(v[k]->ip, a2),
				    show_ip(first->ip, a1),
				    at(x, first->place.line, w));
		}
	}
}

/* A records and reverse records by address, then line. */
static int
cmp_addr(const void *a, const void *b)
{
	const struct conf_rec *x = *(const struct conf_rec *const *)a;
	const struct conf_rec *y = *(const struct conf_rec *const *)b;

	if (x->ip != y->ip)
		return x->ip < y->ip ? -1 : 1;
	return cmp_line(x->place.line, y->place.line);
}

/*
 * Among records of one type with addresses, sorted by address: each that
 * names something other than the first for its address.  For A records the
 * name is the owner; for PTR records, the data.
 */
static void
check_shared(struct ctx *x, const struct conf_rec **v, size_t n, int ptr)
{
	char n1[SHOW_MAX], n2[SHOW_MAX], a1[TEXT_IP_BUFSZ], w[AT_MAX];
	size_t i, first = 0;

	for (i = 1; i < n; i++) {
		const char *a, *b;

		if (v[i]->ip != v[first]->ip) {
			first = i;
			continue;
		}
		a = ptr ? v[first]->data : v[first]->name;
		b = ptr ? v[i]->data : v[i]->name;
		if (text_casecmp(a, b) == 0)
			continue;	/* the same record: told already */
		if (ptr)
			found(x, v[i]->place.line, 0, "%s has a second reverse "
			    "record, naming %s; the one on %s names %s",
			    show_ip(v[i]->ip, a1), show(b, n2),
			    at(x, v[first]->place.line, w), show(a, n1));
		else
			found(x, v[i]->place.line, 0, "%s is also the address "
			    "of %s on %s", show_ip(v[i]->ip, a1),
			    show(a, n1), at(x, v[first]->place.line, w));
	}
}

/* The first A record named name in v (sorted by cmp_rec), or n. */
static size_t
find_a(const struct conf_rec **v, size_t n, const char *name)
{
	size_t lo = 0, hi = n;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;
		int r = text_casecmp(v[mid]->name, name);

		if (r == 0)
			r = strcmp(v[mid]->type, "A");
		if (r < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	if (lo < n && text_casecmp(v[lo]->name, name) == 0 &&
	    strcmp(v[lo]->type, "A") == 0)
		return lo;
	return n;
}

/* Each reverse record names a host whose address it is. */
static void
check_reverse(struct ctx *x, const struct conf_rec **byname, size_t n,
    const struct conf_rec **ptr, size_t nptr)
{
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ], a2[TEXT_IP_BUFSZ], w[AT_MAX];
	size_t i, j, k;

	for (i = 0; i < nptr; i++) {
		const struct conf_rec *p = ptr[i];
		int match = 0;

		if ((k = find_a(byname, n, p->data)) == n) {
			found(x, p->place.line, 0, "the reverse record for %s "
			    "names %s, which has no A record",
			    show_ip(p->ip, a1), show(p->data, n1));
			continue;
		}
		for (j = k; j < n && same_name_type(byname[j], byname[k]); j++)
			if (byname[j]->ip == p->ip)
				match = 1;
		if (!match)
			found(x, p->place.line, 0, "the reverse record for %s "
			    "names %s, whose address is %s (%s)",
			    show_ip(p->ip, a1), show(p->data, n1),
			    show_ip(byname[k]->ip, a2),
			    at(x, byname[k]->place.line, w));
	}
}

struct zrec {
	const char		*zone;
	const struct conf_rec	*r;
};

static int
cmp_zrec(const void *a, const void *b)
{
	const struct zrec *x = a, *y = b;
	int r = text_casecmp(x->zone, y->zone);

	if (r != 0)
		return r;
	if (x->r->ttl != y->r->ttl)
		return x->r->ttl < y->r->ttl ? -1 : 1;
	return cmp_line(x->r->place.line, y->r->place.line);
}

/*
 * In a zone where more than half of the records have one TTL, a note for
 * each record with another.
 */
static void
check_ttls(struct ctx *x)
{
	const struct conf *c = x->c;
	struct zrec *z;
	char n1[SHOW_MAX], n2[SHOW_MAX];
	size_t i, n = 0, start, end;

	if (c->nrec > SIZE_MAX / sizeof(*z) ||
	    (z = malloc((c->nrec ? c->nrec : 1) * sizeof(*z))) == NULL) {
		x->oom = 1;
		return;
	}
	for (i = 0; i < c->nrec; i++)
		if ((z[n].zone = conf_rec_zone(c, &c->rec[i])) != NULL)
			z[n++].r = &c->rec[i];
	qsort(z, n, sizeof(*z), cmp_zrec);
	for (start = 0; start < n; start = end) {
		size_t best = 0, run, k;
		uint32_t common = 0;

		for (end = start; end < n && text_casecmp(z[end].zone,
		    z[start].zone) == 0; end++)
			;
		for (k = start; k < end; k += run) {
			for (run = 1; k + run < end &&
			    z[k + run].r->ttl == z[k].r->ttl; run++)
				;
			if (run > best) {
				best = run;
				common = z[k].r->ttl;
			}
		}
		if (best * 2 <= end - start)
			continue;
		for (k = start; k < end; k++)
			if (z[k].r->ttl != common)
				found(x, z[k].r->place.line, 1, "%s %s has TTL "
				    "%lu, while %zu of the %zu records in %s "
				    "have %lu", label(z[k].r, n1),
				    z[k].r->type, (unsigned long)z[k].r->ttl,
				    best, end - start, show(z[k].zone, n2),
				    (unsigned long)common);
	}
	free(z);
}

/*
 * A record r is in a local-zone of its own whose type ignores records:
 * that zone, else NULL.
 */
static const struct conf_zone *
hiding_zone(const struct conf *c, const struct conf_rec *r)
{
	const struct conf_zone *z;

	if (r->zone < 0)
		return NULL;
	z = &c->zone[r->zone];
	if (conf_rec_zone(c, r) != z->name || conf_zone_serves(z->type))
		return NULL;
	return z;
}

/* Records unbound never gives out: their zone's type ignores them. */
static void
check_hidden(struct ctx *x)
{
	const struct conf *c = x->c;
	char n1[SHOW_MAX], n2[SHOW_MAX];
	size_t i;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		const struct conf_zone *z = hiding_zone(c, r);

		if (z != NULL)
			found(x, r->place.line, 0, "%s %s is in local-zone %s "
			    "(line %zu), which is %s: unbound ignores the "
			    "records in it", label(r, n1), r->type,
			    show(z->name, n2), z->place.line, z->type);
	}
}

/* Is v[i] (sorted by cmp_rec) the first A record of its name and address? */
static int
first_a(const struct conf_rec **v, size_t i)
{
	return strcmp(v[i]->type, "A") == 0 && (i == 0 ||
	    !same_name_type(v[i - 1], v[i]) || v[i - 1]->ip != v[i]->ip);
}

/* The first of the n in v, sorted by cmp_addr, at ip or above. */
static size_t
lower_addr(const struct conf_rec **v, size_t n, uint32_t ip)
{
	size_t lo = 0, hi = n;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (v[mid]->ip < ip)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo;
}

/* Is there a record for ip among the n in v, sorted by cmp_addr? */
static int
has_ip(const struct conf_rec **v, size_t n, uint32_t ip)
{
	size_t k = lower_addr(v, n, ip);

	return k < n && v[k]->ip == ip;
}

/* "192.168.10.0/24", or the first three networks and how many more. */
static void
show_nets(const struct conf *c, char *buf, size_t size)
{
	char a[TEXT_IP_BUFSZ];
	size_t i, w = 0;

	buf[0] = '\0';
	for (i = 0; i < c->nnet && i < 3 && w < size; i++) {
		text_format_ip(c->net[i].net, a, sizeof(a));
		w += (size_t)snprintf(buf + w, size - w, "%s%s/%d",
		    i == 0 ? "" : ", ", a, c->net[i].prefix);
	}
	if (c->nnet > 3 && w < size)
		snprintf(buf + w, size - w, " and %zu more", c->nnet - 3);
}

/*
 * Each host (the first A record of a name and address) against the
 * networks access-control lets ask: the network or broadcast address of
 * one of them is a mistake; outside all of them, worth a note.
 */
static void
check_networks(struct ctx *x, const struct conf_rec **byname, size_t n)
{
	const struct conf *c = x->c;
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ], a2[TEXT_IP_BUFSZ], nets[128];
	size_t i, k;

	if (c->nnet == 0)
		return;
	show_nets(c, nets, sizeof(nets));
	for (i = 0; i < n; i++) {
		const struct conf_rec *r = byname[i];
		const struct conf_net *edge;
		int inside = 0;

		if (!first_a(byname, i) || !text_host_ip(r->ip))
			continue;
		for (k = 0; k < c->nnet; k++)
			inside |= conf_net_has(&c->net[k], r->ip);
		if ((edge = conf_net_edge(c, r->ip)) != NULL)
			found(x, r->place.line, 0, "%s, the address of %s, is "
			    "the %s address of %s/%d (line %zu), not a host's",
			    show_ip(r->ip, a1), show(r->name, n1),
			    r->ip == edge->net ? "network" : "broadcast",
			    show_ip(edge->net, a2), edge->prefix, edge->line);
		if (!inside)
			found(x, r->place.line, 1, "%s, the address of %s, is "
			    "outside the networks access-control lets ask "
			    "(%s): is it right?", show_ip(r->ip, a1),
			    show(r->name, n1), nets);
	}
}

/*
 * A note for each host without a reverse record, where one could go: the
 * host is in a zone that gives out its records, has a host name and an
 * address a host may have, and a reverse record for it would be in a zone
 * too.  ptr holds the reverse records, sorted by cmp_addr.
 */
static void
check_missing_reverse(struct ctx *x, const struct conf_rec **byname,
    size_t n, const struct conf_rec **ptr, size_t nptr,
    const struct conf_rec **a, size_t na)
{
	const struct conf *c = x->c;
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ];
	size_t i, k;

	for (i = 0; i < n; i++) {
		const struct conf_rec *r = byname[i];
		int shared = 0;

		if (!first_a(byname, i) || has_ip(ptr, nptr, r->ip) ||
		    conf_rec_zone(c, r) == NULL || hiding_zone(c, r) != NULL ||
		    !text_host_ip(r->ip) || !text_host_name_ok(r->name) ||
		    conf_net_edge(c, r->ip) != NULL ||
		    conf_reverse_zone(c, r->ip) == NULL)
			continue;
		/* Another name with this address: fix asks which. */
		for (k = lower_addr(a, na, r->ip); k < na && a[k]->ip == r->ip;
		    k++)
			shared |= text_casecmp(a[k]->name, r->name) != 0;
		found(x, r->place.line, 1, "%s (%s) has no reverse record: "
		    "unboundtool fix %s", show(r->name, n1),
		    show_ip(r->ip, a1), shared ? "asks which name it gives" :
		    "adds one");
	}
}

/*
 * A note for each address unbound listens on that no A record has, once:
 * the machine unbound runs on has no name here.  Only in a file with A
 * records; a is sorted by cmp_addr.
 */
static void
check_interfaces(struct ctx *x, const struct conf_rec **a, size_t na)
{
	const struct conf *c = x->c;
	char a1[TEXT_IP_BUFSZ];
	size_t i, j;

	if (na == 0)
		return;
	for (i = 0; i < c->niface; i++) {
		const struct conf_iface *f = &c->iface[i];
		int told = 0;

		for (j = 0; j < i; j++)
			told |= c->iface[j].ip == f->ip;
		if (told || !text_host_ip(f->ip) || has_ip(a, na, f->ip))
			continue;
		found(x, f->line, 1, "%s, an address unbound listens on, has "
		    "no A record: give this machine a name with unboundtool "
		    "add", show_ip(f->ip, a1));
	}
}

static int
cmp_finding(const void *a, const void *b)
{
	const struct finding *x = a, *y = b;

	if (x->line != y->line)
		return x->line < y->line ? -1 : 1;
	return x->seq < y->seq ? -1 : x->seq > y->seq;
}

int
check_run(const struct conf *c, struct findings *f)
{
	struct ctx x;
	const struct conf_rec **byname, **a, **ptr;
	char n1[SHOW_MAX];
	size_t i, na = 0, nptr = 0;

	memset(&x, 0, sizeof(x));
	x.c = c;
	x.f = f;

	check_zones(&x);

	byname = (const struct conf_rec **)pointers(&x, c->rec, c->nrec,
	    sizeof(*c->rec));
	a = (const struct conf_rec **)pointers(&x, c->rec, c->nrec,
	    sizeof(*c->rec));
	ptr = (const struct conf_rec **)pointers(&x, c->rec, c->nrec,
	    sizeof(*c->rec));
	if (x.oom)
		goto out;
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (strcmp(r->type, "A") == 0)
			a[na++] = r;
		else if (strcmp(r->type, "PTR") == 0 && r->has_ip)
			ptr[nptr++] = r;
	}
	qsort(byname, c->nrec, sizeof(*byname), cmp_rec);
	check_copies(&x, byname, c->nrec);
	qsort(a, na, sizeof(*a), cmp_addr);
	check_shared(&x, a, na, 0);
	qsort(ptr, nptr, sizeof(*ptr), cmp_addr);
	check_shared(&x, ptr, nptr, 1);
	check_reverse(&x, byname, c->nrec, ptr, nptr);
	check_hidden(&x);
	check_networks(&x, byname, c->nrec);
	check_missing_reverse(&x, byname, c->nrec, ptr, nptr, a, na);
	check_interfaces(&x, a, na);

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (conf_rec_zone(c, r) == NULL && is_reverse(r))
			found(&x, r->place.line, 0, "the reverse record for %s "
			    "is in no local-zone, so unbound makes a "
			    "transparent zone for it: is the address right?",
			    label(r, n1));
		else if (conf_rec_zone(c, r) == NULL)
			found(&x, r->place.line, 0, "%s is in no local-zone, "
			    "so unbound makes a transparent zone for it: is "
			    "the zone name right?", show(r->name, n1));
		if (strcmp(r->type, "A") == 0 && !text_host_name_ok(r->name))
			found(&x, r->place.line, 0, "\"%s\" is not a host "
			    "name: use letters, digits and \"-\" between the "
			    "dots", show(r->name, n1));
		if (strcmp(r->type, "PTR") == 0 &&
		    !text_host_name_ok(r->data))
			found(&x, r->place.line, 0, "the reverse record names "
			    "\"%s\", which is not a host name",
			    show(r->data, n1));
	}
	check_ttls(&x);

out:
	free(byname);
	free(a);
	free(ptr);
	if (x.oom) {
		errno = ENOMEM;
		return -1;
	}
	qsort(f->v, f->n, sizeof(*f->v), cmp_finding);
	return 0;
}

void
check_free(struct findings *f)
{
	free(f->v);
	memset(f, 0, sizeof(*f));
}
