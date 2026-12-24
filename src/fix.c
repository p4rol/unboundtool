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
 * fix.c: put right the records of unbound.conf that check finds wrong;
 * see fix.h for the steps.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
#include "check.h"
#include "conf.h"
#include "fix.h"
#include "remove.h"
#include "text.h"
#include "mem.h"

/* fix_build() writes a reverse record, as add does, into a change. */
_Static_assert(FIX_STMT_MAX >= ADD_LINE_MAX, "FIX_STMT_MAX is too small");

#define WORDS_MAX	64

static int
is_a(const struct conf_rec *r)
{
	return strcmp(r->type, "A") == 0;
}

static int
is_ptr(const struct conf_rec *r)
{
	return strcmp(r->type, "PTR") == 0 && r->has_ip;
}

static size_t
idx(const struct fix *f, const struct conf_rec *r)
{
	return (size_t)(r - f->c->rec);
}

static int
live(const struct fix *f, size_t i)
{
	return f->r[i].why == FIX_STAYS;
}

/* Record i goes, and why. */
static void
goes(struct fix *f, size_t i, int why, size_t ref, int by_answer)
{
	f->r[i].why = why;
	f->r[i].ref = ref;
	f->r[i].asked = by_answer;
	f->gone[i] = 1;
}

/* mem_grow(), noting a failure in f. */
static int
grow(struct fix *f, void **v, size_t *cap, size_t n, size_t size)
{
	if (mem_grow(v, cap, n, size, 16) == -1) {
		f->oom = 1;
		return -1;
	}
	return 0;
}

static void
leave(struct fix *f, int what, size_t rec, size_t ref)
{
	struct fix_left *l;

	if (grow(f, (void **)&f->left, &f->left_cap, f->nleft,
	    sizeof(*l)) == -1)
		return;
	l = &f->left[f->nleft++];
	l->what = what;
	l->rec = rec;
	l->ref = ref;
}

static struct fix_question *
question(struct fix *f, int kind)
{
	struct fix_question *q;

	if (grow(f, (void **)&f->q, &f->q_cap, f->nq, sizeof(*q)) == -1)
		return NULL;
	q = &f->q[f->nq++];
	memset(q, 0, sizeof(*q));
	q->kind = kind;
	return q;
}

/* A question to choose among the n records in v; too many are left. */
static void
choose(struct fix *f, int kind, size_t rec, const struct conf_rec *const *v,
    size_t n)
{
	struct fix_question *q;
	size_t i;

	if (n > FIX_OPTS_MAX) {
		leave(f, FIX_LEFT_MANY, rec, rec);
		return;
	}
	if ((q = question(f, kind)) == NULL)
		return;
	q->rec = rec;
	for (i = 0; i < n; i++)
		q->opt[q->nopt++] = idx(f, v[i]);
}

static size_t
q_line(const struct fix *f, const struct fix_question *q)
{
	size_t r = q->kind == FIX_Q_REMOVE || q->kind == FIX_Q_RENAME ?
	    q->rec : q->opt[0];

	return f->c->rec[r].place.line;
}

static const struct fix *sort_fix;

static int
cmp_question(const void *a, const void *b)
{
	size_t x = q_line(sort_fix, a), y = q_line(sort_fix, b);

	return x < y ? -1 : x > y;
}

/* The questions of a step, in file order. */
static size_t
asked(struct fix *f)
{
	sort_fix = f;
	qsort(f->q, f->nq, sizeof(*f->q), cmp_question);
	return f->oom ? 0 : f->nq;
}

static int
cmp_line(size_t a, size_t b)
{
	return a == b ? 0 : a < b ? -1 : 1;
}

/* By name, type and data, then line: copies sit together, first first. */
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
	if (is_a(x)) {
		if (x->ip != y->ip)
			return x->ip < y->ip ? -1 : 1;
	} else if ((r = text_casecmp(x->data, y->data)) != 0)
		return r;
	return cmp_line(x->place.line, y->place.line);
}

static int
cmp_addr(const void *a, const void *b)
{
	const struct conf_rec *x = *(const struct conf_rec *const *)a;
	const struct conf_rec *y = *(const struct conf_rec *const *)b;

	if (x->ip != y->ip)
		return x->ip < y->ip ? -1 : 1;
	return cmp_line(x->place.line, y->place.line);
}

static int
cmp_name(const void *a, const void *b)
{
	const struct conf_rec *x = *(const struct conf_rec *const *)a;
	const struct conf_rec *y = *(const struct conf_rec *const *)b;
	int r = text_casecmp(x->name, y->name);

	return r != 0 ? r : cmp_line(x->place.line, y->place.line);
}

#define PICK_ALL	0
#define PICK_A		1
#define PICK_PTR	2

/* The records still there of one kind, sorted; NULL if memory runs out. */
static const struct conf_rec **
pick(struct fix *f, int what, int (*cmp)(const void *, const void *),
    size_t *n)
{
	const struct conf *c = f->c;
	const struct conf_rec **v;
	size_t i;

	if ((v = malloc((c->nrec ? c->nrec : 1) * sizeof(*v))) == NULL) {
		f->oom = 1;
		return NULL;
	}
	*n = 0;
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (!live(f, i) || (what == PICK_A && !is_a(r)) ||
		    (what == PICK_PTR && !is_ptr(r)))
			continue;
		v[(*n)++] = r;
	}
	qsort(v, *n, sizeof(*v), cmp);
	return v;
}

/* The first of v[0..n-1], sorted by cmp_addr, with ip at or above it. */
static size_t
lower_ip(const struct conf_rec **v, size_t n, uint32_t ip)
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

/* The first of v[0..n-1], sorted by cmp_name, named name; or n. */
static size_t
find_name(const struct conf_rec **v, size_t n, const char *name)
{
	size_t lo = 0, hi = n;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (text_casecmp(v[mid]->name, name) < 0)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < n && text_casecmp(v[lo]->name, name) == 0 ? lo : n;
}

int
fix_init(struct fix *f, const struct conf *c, const char *text, size_t len)
{
	size_t i;

	memset(f, 0, sizeof(*f));
	f->c = c;
	f->text = text;
	f->len = len;
	if ((f->r = calloc(c->nrec ? c->nrec : 1, sizeof(*f->r))) == NULL ||
	    (f->gone = calloc(c->nrec ? c->nrec : 1, 1)) == NULL) {
		free(f->r);
		f->r = NULL;
		return -1;
	}
	for (i = 0; i < c->nrec; i++)
		f->r[i].target = -1;
	return 0;
}

void
fix_free(struct fix *f)
{
	free(f->r);
	free(f->gone);
	free(f->add);
	free(f->left);
	free(f->q);
	memset(f, 0, sizeof(*f));
}

/* Step 1: of records given twice, the first copy stays. */
void
fix_copies(struct fix *f)
{
	const struct conf_rec **v;
	size_t n, i, first = 0;

	f->nq = 0;
	if ((v = pick(f, PICK_ALL, cmp_rec, &n)) == NULL)
		return;
	for (i = 1; i < n; i++) {
		const struct conf_rec *x = v[first], *y = v[i];
		int same = text_casecmp(x->name, y->name) == 0 &&
		    strcmp(x->type, y->type) == 0 && (is_a(x) ?
		    x->ip == y->ip : text_casecmp(x->data, y->data) == 0);

		if (!same) {
			first = i;
			continue;
		}
		goes(f, idx(f, y), FIX_COPY, idx(f, x), 0);
	}
	free(v);
}

/* Step 2: a name with several addresses. */
size_t
fix_ask_addresses(struct fix *f)
{
	const struct conf_rec **v;
	size_t n, i, end;

	f->nq = 0;
	if ((v = pick(f, PICK_A, cmp_name, &n)) == NULL)
		return 0;
	for (i = 0; i < n; i = end) {
		for (end = i + 1; end < n && text_casecmp(v[end]->name,
		    v[i]->name) == 0; end++)
			;
		if (end - i > 1)
			choose(f, FIX_Q_ADDRESS, idx(f, v[i]), v + i, end - i);
	}
	free(v);
	return asked(f);
}

/* Is name in a zone of the file, its own or unbound's? */
static int
local_name(const struct conf *c, const char *name)
{
	const char *type;

	return conf_name_zone(c, name, &type) != NULL;
}

static void
ask_remove(struct fix *f, const struct conf_rec *p, int why, size_t ref)
{
	struct fix_question *q;

	if ((q = question(f, FIX_Q_REMOVE)) == NULL)
		return;
	q->rec = idx(f, p);
	q->why = why;
	q->ref = ref;
}

/* One reverse record alone for its address, naming none of its hosts. */
static void
lone_reverse(struct fix *f, const struct conf_rec *p,
    const struct conf_rec **hosts, size_t nh, const struct conf_rec **byname,
    size_t nname)
{
	const struct conf_rec *ok[FIX_OPTS_MAX + 1];
	size_t k, n;

	if (!local_name(f->c, p->data)) {
		leave(f, FIX_LEFT_OUTSIDE, idx(f, p), idx(f, p));
		return;
	}
	if (nh == 0) {
		if ((k = find_name(byname, nname, p->data)) < nname)
			ask_remove(f, p, FIX_STALE, idx(f, byname[k]));
		else
			ask_remove(f, p, FIX_ORPHAN, idx(f, p));
		return;
	}
	/* Only a host name will do: check finds anything else wrong. */
	for (k = 0, n = 0; k < nh; k++)
		if (text_host_name_ok(hosts[k]->name) && n <= FIX_OPTS_MAX)
			ok[n++] = hosts[k];
	if (n == 0)
		return;
	if (!fix_rewritable(f->text, p)) {
		leave(f, FIX_LEFT_WRITTEN, idx(f, p), idx(f, ok[0]));
		return;
	}
	if (n == 1)
		f->r[idx(f, p)].target = (ptrdiff_t)idx(f, ok[0]);
	else
		choose(f, FIX_Q_RENAME, idx(f, p), ok, n);
}

/* Step 3: each address's reverse records against its A records. */
size_t
fix_ask_reverse(struct fix *f)
{
	const struct conf_rec **ptr, **as = NULL, **byname = NULL;
	size_t nptr, na = 0, nname = 0, i, end, j, k;

	f->nq = 0;
	if ((ptr = pick(f, PICK_PTR, cmp_addr, &nptr)) == NULL ||
	    (as = pick(f, PICK_A, cmp_addr, &na)) == NULL ||
	    (byname = pick(f, PICK_A, cmp_name, &nname)) == NULL)
		goto out;
	for (i = 0; i < nptr; i = end) {
		const struct conf_rec **hosts;
		size_t nh, matching = 0, m = 0;

		for (end = i + 1; end < nptr && ptr[end]->ip == ptr[i]->ip;
		    end++)
			;
		j = lower_ip(as, na, ptr[i]->ip);
		hosts = as + j;
		for (nh = 0; j + nh < na && as[j + nh]->ip == ptr[i]->ip; nh++)
			;
		for (k = i; k < end; k++) {
			size_t h;
			int match = 0;

			for (h = 0; h < nh; h++)
				match |= text_casecmp(hosts[h]->name,
				    ptr[k]->data) == 0;
			if (match) {
				matching++;
				m = k;
			}
		}
		if (end - i == 1) {
			if (matching == 0)
				lone_reverse(f, ptr[i], hosts, nh, byname,
				    nname);
			continue;
		}
		if (matching == 1) {
			for (k = i; k < end; k++)
				if (k != m)
					ask_remove(f, ptr[k], FIX_SECOND,
					    idx(f, ptr[m]));
			continue;
		}
		choose(f, FIX_Q_KEEP_PTR, idx(f, ptr[i]), ptr + i, end - i);
	}
out:
	free(ptr);
	free(as);
	free(byname);
	return asked(f);
}

/* A record that stays, or one to add, with the TTL it has by now. */
struct zrec {
	const char	*zone;
	uint32_t	 ttl;
	size_t		 line;
	size_t		 rec;		/* index in c->rec */
	ptrdiff_t	 add;		/* index in f->add, or -1 */
};

static int
cmp_zrec(const void *a, const void *b)
{
	const struct zrec *x = a, *y = b;
	int r = text_casecmp(x->zone, y->zone);

	if (r != 0)
		return r;
	if (x->ttl != y->ttl)
		return x->ttl < y->ttl ? -1 : 1;
	if (x->line != y->line)
		return cmp_line(x->line, y->line);
	return x->add < y->add ? -1 : x->add > y->add;
}

/*
 * Step 4: in a zone where more than half of the records have one TTL,
 * the others take it, as check's notes say; those fix cannot rewrite stay
 * as they are.  The reverse records to add count, in their zones, and
 * take it too.
 */
void
fix_ttls(struct fix *f)
{
	const struct conf *c = f->c;
	struct zrec *z;
	size_t i, n = 0, start, end;

	f->nq = 0;
	if ((z = malloc((c->nrec + f->nadd + 1) * sizeof(*z))) == NULL) {
		f->oom = 1;
		return;
	}
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (!live(f, i) || (z[n].zone = conf_rec_zone(c, r)) == NULL)
			continue;
		z[n].ttl = f->r[i].set_ttl ? f->r[i].ttl : r->ttl;
		z[n].line = r->place.line;
		z[n].rec = i;
		z[n++].add = -1;
	}
	for (i = 0; i < f->nadd; i++) {
		const struct conf_rec *a = &c->rec[f->add[i].a];

		if ((z[n].zone = conf_reverse_zone(c, a->ip)) == NULL)
			continue;
		z[n].ttl = f->add[i].ttl;
		z[n].line = a->place.line;
		z[n].rec = f->add[i].a;
		z[n++].add = (ptrdiff_t)i;
	}
	qsort(z, n, sizeof(*z), cmp_zrec);
	for (start = 0; start < n; start = end) {
		size_t best = 0, run, k;
		uint32_t common = 0;

		for (end = start; end < n && text_casecmp(z[end].zone,
		    z[start].zone) == 0; end++)
			;
		for (k = start; k < end; k += run) {
			run = 1;
			while (k + run < end && z[k + run].ttl == z[k].ttl)
				run++;
			if (run > best) {
				best = run;
				common = z[k].ttl;
			}
		}
		if (best * 2 <= end - start)
			continue;
		for (k = start; k < end; k++) {
			struct fix_rec *fr = &f->r[z[k].rec];

			if (z[k].ttl == common)
				continue;
			if (z[k].add >= 0) {
				f->add[z[k].add].ttl = common;
				f->add[z[k].add].has_ttl = 1;
				continue;
			}
			if (!fix_rewritable(f->text, &c->rec[z[k].rec]))
				continue;
			fr->set_ttl = 1;
			fr->ttl = common;
			fr->ttl_have = best;
			fr->ttl_of = end - start;
		}
	}
	free(z);
}

/* A record unbound gives out: in a zone whose type does not ignore it. */
static int
given_out(const struct conf *c, const struct conf_rec *r)
{
	const char *z = conf_rec_zone(c, r);

	if (z == NULL)
		return 0;
	return r->zone < 0 || z != c->zone[r->zone].name ||
	    conf_zone_serves(c->zone[r->zone].type);
}

static void
add_reverse(struct fix *f, size_t a, int by_answer)
{
	const struct conf_rec *r = &f->c->rec[a];
	struct fix_add *n;

	if (grow(f, (void **)&f->add, &f->add_cap, f->nadd, sizeof(*n)) == -1)
		return;
	n = &f->add[f->nadd++];
	memset(n, 0, sizeof(*n));
	n->a = a;
	n->asked = by_answer;
	if (f->r[a].set_ttl) {
		n->ttl = f->r[a].ttl;
		n->has_ttl = 1;
	} else {
		n->ttl = r->ttl;
		n->has_ttl = r->has_ttl;
	}
	/* Placed among the reverse records that stay. */
	add_find_ptr_spot(f->text, f->len, f->c, r, f->gone, &n->spot);
}

/* Step 5: hosts without a reverse record, where check notes them. */
size_t
fix_ask_missing(struct fix *f)
{
	const struct conf_rec **as, **ptr = NULL, *ok[FIX_OPTS_MAX + 1];
	size_t na, nptr = 0, i, end, k, n;

	f->nq = 0;
	if ((as = pick(f, PICK_A, cmp_addr, &na)) == NULL ||
	    (ptr = pick(f, PICK_PTR, cmp_addr, &nptr)) == NULL)
		goto out;
	for (i = 0; i < na; i = end) {
		uint32_t ip = as[i]->ip;

		for (end = i + 1; end < na && as[end]->ip == ip; end++)
			;
		k = lower_ip(ptr, nptr, ip);
		if ((k < nptr && ptr[k]->ip == ip) || !text_host_ip(ip) ||
		    conf_net_edge(f->c, ip) != NULL ||
		    conf_reverse_zone(f->c, ip) == NULL)
			continue;
		for (n = 0, k = i; k < end; k++)
			if (given_out(f->c, as[k]) &&
			    text_host_name_ok(as[k]->name) && n <= FIX_OPTS_MAX)
				ok[n++] = as[k];
		if (n == 1)
			add_reverse(f, idx(f, ok[0]), 0);
		else if (n > 1)
			choose(f, FIX_Q_MISSING, idx(f, ok[0]), ok, n);
	}
out:
	free(as);
	free(ptr);
	return asked(f);
}

size_t
fix_default(const struct fix_question *q)
{
	return q->kind == FIX_Q_REMOVE ? 1 : 0;
}

/*
 * The reverse record kept from several for its address, if it names none
 * of the hosts there and there is only one: it takes that host's name, as
 * fix_ask_reverse() does with a reverse record alone.
 */
static void
rename_kept(struct fix *f, size_t p)
{
	const struct conf *c = f->c;
	const struct conf_rec *r = &c->rec[p];
	size_t i, hosts = 0, host = 0;

	for (i = 0; i < c->nrec; i++) {
		if (!live(f, i) || !is_a(&c->rec[i]) || c->rec[i].ip != r->ip)
			continue;
		if (text_casecmp(c->rec[i].name, r->data) == 0)
			return;
		hosts++;
		host = i;
	}
	if (hosts == 1 && !text_host_name_ok(c->rec[host].name))
		return;
	if (hosts == 1 && local_name(c, r->data) &&
	    fix_rewritable(f->text, r))
		f->r[p].target = (ptrdiff_t)host;
}

void
fix_answer(struct fix *f, const struct fix_question *q, size_t answer)
{
	const struct conf *c = f->c;
	size_t i, j, keep;

	if (q->kind == FIX_Q_REMOVE) {
		if (answer == 1)
			goes(f, q->rec, q->why, q->ref, 1);
		return;
	}
	if (answer == 0 || answer > q->nopt)
		return;
	keep = q->opt[answer - 1];
	switch (q->kind) {
	case FIX_Q_ADDRESS:
		for (i = 0; i < q->nopt; i++) {
			const struct conf_rec *o = &c->rec[q->opt[i]];

			if (q->opt[i] == keep)
				continue;
			goes(f, q->opt[i], FIX_OTHER_ADDRESS, keep, 1);
			/* Its reverse records go with it. */
			for (j = 0; j < c->nrec; j++)
				if (live(f, j) && is_ptr(&c->rec[j]) &&
				    c->rec[j].ip == o->ip &&
				    text_casecmp(c->rec[j].data, o->name) == 0)
					goes(f, j, FIX_WITH_HOST, q->opt[i], 1);
		}
		break;
	case FIX_Q_KEEP_PTR:
		for (i = 0; i < q->nopt; i++)
			if (q->opt[i] != keep)
				goes(f, q->opt[i], FIX_NOT_KEPT, keep, 1);
		rename_kept(f, keep);
		break;
	case FIX_Q_RENAME:
		f->r[q->rec].target = (ptrdiff_t)keep;
		f->r[q->rec].asked = 1;
		break;
	case FIX_Q_MISSING:
		add_reverse(f, keep, 1);
		break;
	}
}

/*
 * The statement for r with a new name for a reverse record (target, or
 * NULL) and a new TTL (if set_ttl): its keyword, then its quoted value
 * with the words one blank apart.  Only for a value unbound reads word by
 * word.  0, or -1 if r is not written so.
 */
static int
rewrite(const char *text, const struct conf_rec *r, const char *target,
    int set_ttl, uint32_t ttl, char *buf, size_t size)
{
	const char *kw = r->kind == CONF_LOCAL_DATA_PTR ? "local-data-ptr" :
	    "local-data";
	char val[FIX_STMT_MAX], num[16], *w[WORDS_MAX + 1], *p;
	size_t s = r->place.start_off, e = r->place.end_off, kl = strlen(kw);
	size_t at, n = 0, i, ttl_at = 0, wr = 0;
	char q;

	if (e - s < kl + 3 || memcmp(text + s, kw, kl) != 0 ||
	    text[s + kl] != ':')
		return -1;
	for (at = s + kl + 1; at < e && strchr(" \t\r\n", text[at]) != NULL;
	    at++)
		;
	q = text[at];
	if ((q != '"' && q != '\'') || e - at < 2 || text[e - 1] != q ||
	    e - 1 - (at + 1) >= sizeof(val) ||
	    !conf_value_simple(text + at + 1, e - 1 - (at + 1)))
		return -1;
	memcpy(val, text + at + 1, e - 1 - (at + 1));
	val[e - 1 - (at + 1)] = '\0';
	for (p = val; n < WORDS_MAX;) {
		while (*p == ' ' || *p == '\t')
			*p++ = '\0';
		if (*p == '\0')
			break;
		w[n++] = p;
		while (*p != '\0' && *p != ' ' && *p != '\t')
			p++;
	}
	if (*p != '\0' || n < 2)
		return -1;
	/* The TTL and the class come after the owner, in either order. */
	for (i = 1; i < n; i++) {
		if (ttl_at == 0 && w[i][0] >= '0' && w[i][0] <= '9')
			ttl_at = i;
		else if (!conf_is_class(w[i]))
			break;
	}
	if (r->kind == CONF_LOCAL_DATA_PTR ? i != n - 1 :
	    (i >= n - 1 || (strcmp(r->type, "PTR") == 0 && (i != n - 2 ||
	    text_casecmp(w[i], "PTR") != 0))))
		return -1;
	if (target != NULL) {
		if (strcmp(r->type, "PTR") != 0)
			return -1;
		w[n - 1] = (char *)(uintptr_t)target;
	}
	snprintf(num, sizeof(num), "%lu", (unsigned long)ttl);
	if (set_ttl && ttl_at > 0)
		w[ttl_at] = num;
	else if (set_ttl) {
		memmove(w + 2, w + 1, (n - 1) * sizeof(*w));
		w[1] = num;
		n++;
	}
	wr = (size_t)snprintf(buf, size, "%s: %c", kw, q);
	for (i = 0; i < n && wr < size; i++)
		wr += (size_t)snprintf(buf + wr, size - wr, "%s%s",
		    i ? " " : "", w[i]);
	if (wr < size)
		wr += (size_t)snprintf(buf + wr, size - wr, "%c", q);
	return wr < size ? 0 : -1;
}

int
fix_rewritable(const char *text, const struct conf_rec *r)
{
	char buf[FIX_STMT_MAX];

	return rewrite(text, r, strcmp(r->type, "PTR") == 0 ? "x" : NULL, 1,
	    0, buf, sizeof(buf)) == 0;
}

struct edit {
	size_t		 off;		/* in the old text */
	size_t		 len;		/* bytes it replaces */
	const char	*s;		/* what goes there */
	uint64_t	 order;		/* among insertions at one offset */
	size_t		 ch;		/* its change, or SIZE_MAX */
	size_t		 lead;		/* bytes of s before the statement */
	size_t		 new_off;	/* where s went in the new text */
};

static int
cmp_edit(const void *a, const void *b)
{
	const struct edit *x = a, *y = b;

	if (x->off != y->off)
		return x->off < y->off ? -1 : 1;
	/* At one offset, insertions first, in order. */
	if ((x->len == 0) != (y->len == 0))
		return x->len == 0 ? -1 : 1;
	return x->order < y->order ? -1 : x->order > y->order;
}

static int
cmp_change(const void *a, const void *b)
{
	const struct fix_change *x = a, *y = b;

	if (x->off != y->off)
		return x->off < y->off ? -1 : 1;
	if (x->kind != y->kind)
		return x->kind < y->kind ? -1 : 1;
	return x->new_line < y->new_line ? -1 : x->new_line > y->new_line;
}

/* fix_build() at work: what goes, and the edits that make the new text. */
struct build {
	struct fix		 *f;
	struct fix_result	 *res;
	const struct conf_rec	**gone;
	size_t			  ngone;
	struct remove_span	 *sp;		/* the lines going with them */
	size_t			  nsp;
	struct edit		 *ed;
	size_t			  ned;
	char			**lines;	/* added, one for each f->add */
};

static void
build_free(struct build *b)
{
	size_t i;

	if (b->lines != NULL)
		for (i = 0; i < b->f->nadd; i++)
			free(b->lines[i]);
	free(b->lines);
	free(b->gone);
	free(b->sp);
	free(b->ed);
}

/* Room for every change.  -1 if memory runs out. */
static int
build_alloc(struct build *b)
{
	const struct fix *f = b->f;
	struct fix_result *res = b->res;
	size_t i, k, ngone = 0, nrw = 0;

	for (i = 0; i < f->c->nrec; i++) {
		ngone += !live(f, i);
		nrw += live(f, i) && (f->r[i].target >= 0 || f->r[i].set_ttl);
	}
	k = ngone + nrw + f->nadd;
	if ((b->gone = calloc(ngone + 1, sizeof(*b->gone))) == NULL ||
	    (b->sp = calloc(ngone + 1, sizeof(*b->sp))) == NULL ||
	    (b->ed = calloc(k + 1, sizeof(*b->ed))) == NULL ||
	    (b->lines = calloc(k + 1, sizeof(*b->lines))) == NULL ||
	    (res->ch = calloc(k + 1, sizeof(*res->ch))) == NULL ||
	    (res->skip_old = calloc(k + 1, sizeof(size_t))) == NULL ||
	    (res->skip_new = calloc(k + 1, sizeof(size_t))) == NULL)
		return -1;
	return 0;
}

/* What goes: the records, in file order, with their lines. */
static void
build_removals(struct build *b)
{
	const struct fix *f = b->f;
	const struct conf *c = f->c;
	struct fix_result *res = b->res;
	size_t i;

	for (i = 0; i < c->nrec; i++)
		if (!live(f, i)) {
			struct fix_change *ch = &res->ch[res->nch++];

			b->gone[b->ngone++] = &c->rec[i];
			ch->kind = FIX_REMOVE;
			ch->rec = i;
			ch->off = c->rec[i].place.start_off;
			res->skip_old[res->nskip_old++] = ch->off;
		}
	res->removed = b->ngone;
	b->nsp = remove_spans(f->text, f->len, b->gone, b->ngone, NULL, b->sp);
	for (i = 0; i < b->nsp; i++) {
		b->ed[b->ned].off = b->sp[i].off;
		b->ed[b->ned].len = b->sp[i].len;
		b->ed[b->ned].s = "";
		b->ed[b->ned++].ch = SIZE_MAX;
	}
}

/* What is rewritten in place.  -1 if a record cannot be. */
static int
build_rewrites(struct build *b)
{
	const struct fix *f = b->f;
	const struct conf *c = f->c;
	struct fix_result *res = b->res;
	size_t i;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		struct fix_change *ch;
		struct edit *ed;

		if (!live(f, i) || (f->r[i].target < 0 && !f->r[i].set_ttl))
			continue;
		ch = &res->ch[res->nch];
		if (rewrite(f->text, r, f->r[i].target >= 0 ?
		    c->rec[f->r[i].target].name : NULL, f->r[i].set_ttl,
		    f->r[i].ttl, ch->stmt, sizeof(ch->stmt)) == -1)
			return -1;
		ch->kind = FIX_REWRITE;
		ch->rec = i;
		ch->off = r->place.start_off;
		res->skip_old[res->nskip_old++] = ch->off;
		ed = &b->ed[b->ned++];
		ed->off = r->place.start_off;
		ed->len = r->place.end_off - r->place.start_off;
		ed->s = ch->stmt;
		ed->ch = res->nch++;
		res->rewritten++;
	}
	return 0;
}

/* What is added: whole lines.  -1 if memory runs out. */
static int
build_additions(struct build *b)
{
	const struct fix *f = b->f;
	struct fix_result *res = b->res;
	size_t i;

	for (i = 0; i < f->nadd; i++) {
		const struct fix_add *a = &f->add[i];
		const struct conf_rec *r = &f->c->rec[a->a];
		struct fix_change *ch = &res->ch[res->nch];
		struct edit *ed;
		struct add_entry e;
		size_t n;

		memset(&e, 0, sizeof(e));
		snprintf(e.name, sizeof(e.name), "%s", r->name);
		e.ip = r->ip;
		e.ttl = a->ttl;
		e.has_ttl = a->has_ttl;
		e.ptr = 1;
		add_line_ptr(&e, "", ch->stmt, sizeof(ch->stmt));
		n = strlen(a->spot.indent) + strlen(ch->stmt) + 3;
		if ((b->lines[i] = malloc(n)) == NULL)
			return -1;
		snprintf(b->lines[i], n, "%s%s%s\n", a->spot.newline_first ?
		    "\n" : "", a->spot.indent, ch->stmt);
		ch->kind = FIX_ADD;
		ch->rec = a->a;
		ch->add = i;
		ch->off = a->spot.off;
		ed = &b->ed[b->ned++];
		ed->off = a->spot.off;
		ed->len = 0;
		ed->s = b->lines[i];
		ed->order = (uint64_t)r->ip << 32 | (uint64_t)(i & 0xffffffff);
		ed->lead = (size_t)a->spot.newline_first +
		    strlen(a->spot.indent);
		ed->ch = res->nch++;
		res->added++;
	}
	return 0;
}

/*
 * A new line placed after a record that goes, inside the lines that go
 * with it, goes where they start.
 */
static void
move_out_of_spans(struct build *b)
{
	size_t i, k;

	for (i = 0; i < b->ned; i++) {
		struct edit *ed = &b->ed[i];

		if (ed->len != 0)
			continue;
		for (k = 0; k < b->nsp; k++)
			if (b->sp[k].off < ed->off &&
			    ed->off < b->sp[k].off + b->sp[k].len)
				ed->off = b->sp[k].off;
	}
}

/*
 * Put the edits in, from the start, into res->text; none may overlap
 * another.  0, EINVAL if two overlap, or ENOMEM.
 */
static int
apply_edits(struct build *b)
{
	const struct fix *f = b->f;
	struct fix_result *res = b->res;
	struct edit *ed = b->ed;
	char *out;
	size_t i, k, w, cap, ln, at;

	qsort(ed, b->ned, sizeof(*ed), cmp_edit);
	cap = f->len + 1;
	for (i = 0; i < b->ned; i++) {
		if (i > 0 && ed[i].off < ed[i - 1].off + ed[i - 1].len)
			return EINVAL;
		cap += strlen(ed[i].s);
	}
	if ((out = malloc(cap)) == NULL)
		return ENOMEM;
	for (i = 0, w = 0, at = 0, ln = 1, k = 0; i < b->ned; i++) {
		size_t n = strlen(ed[i].s);

		memcpy(out + w, f->text + at, ed[i].off - at);
		w += ed[i].off - at;
		at = ed[i].off + ed[i].len;
		ed[i].new_off = w;
		memcpy(out + w, ed[i].s, n);
		w += n;
		if (ed[i].ch == SIZE_MAX)
			continue;
		/* Its line in the new text; k is how far lines are counted. */
		for (; k < ed[i].new_off + ed[i].lead; k++)
			ln += out[k] == '\n';
		res->ch[ed[i].ch].new_line = ln;
		res->skip_new[res->nskip_new++] = ed[i].new_off + ed[i].lead;
	}
	memcpy(out + w, f->text + at, f->len - at);
	w += f->len - at;
	out[w] = '\0';
	res->text = out;
	res->len = w;
	return 0;
}

int
fix_build(struct fix *f, struct fix_result *res)
{
	struct build b;
	int err = ENOMEM;

	memset(res, 0, sizeof(*res));
	memset(&b, 0, sizeof(b));
	b.f = f;
	b.res = res;
	if (f->oom || build_alloc(&b) == -1)
		goto fail;
	build_removals(&b);
	if (build_rewrites(&b) == -1) {
		err = EINVAL;
		goto fail;
	}
	if (build_additions(&b) == -1)
		goto fail;
	move_out_of_spans(&b);
	if ((err = apply_edits(&b)) != 0)
		goto fail;
	qsort(res->ch, res->nch, sizeof(*res->ch), cmp_change);
	build_free(&b);
	return 0;
fail:
	build_free(&b);
	fix_result_free(res);
	errno = err;
	return -1;
}

/* Problems check finds on line, not notes. */
static size_t
problems_on(const struct findings *fd, size_t line, const char **msg)
{
	size_t i, n = 0;

	for (i = 0; i < fd->n; i++)
		if (!fd->v[i].note && fd->v[i].line == line) {
			if (n++ == 0 && msg != NULL)
				*msg = fd->v[i].msg;
		}
	return n;
}

int
fix_verify(const struct conf *c, const struct conf *nc,
    const struct fix_result *res, char *why, size_t whysz)
{
	struct findings was, now;
	size_t i;
	int ok = 1;

	if (nc->problems_total > 0) {
		snprintf(why, whysz, "line %zu: %s", nc->problems[0].line,
		    nc->problems[0].msg);
		return 0;
	}
	if (nc->nrec != c->nrec - res->removed + res->added ||
	    !conf_same_except(c, res->skip_old, res->nskip_old, nc,
	    res->skip_new, res->nskip_new)) {
		snprintf(why, whysz, "other statements would change");
		return 0;
	}
	memset(&was, 0, sizeof(was));
	memset(&now, 0, sizeof(now));
	if (check_run(c, &was) == -1 || check_run(nc, &now) == -1) {
		check_free(&was);
		check_free(&now);
		return -1;
	}
	for (i = 0; i < res->nch && ok; i++) {
		const struct fix_change *ch = &res->ch[i];
		const char *msg = NULL;
		size_t had, has;

		if (ch->kind == FIX_REMOVE)
			continue;
		had = ch->kind == FIX_ADD ? 0 :
		    problems_on(&was, c->rec[ch->rec].place.line, NULL);
		if ((has = problems_on(&now, ch->new_line, &msg)) > had) {
			snprintf(why, whysz, "line %zu: %s", ch->new_line, msg);
			ok = 0;
		}
	}
	check_free(&was);
	check_free(&now);
	return ok;
}

void
fix_result_free(struct fix_result *res)
{
	free(res->text);
	free(res->ch);
	free(res->skip_old);
	free(res->skip_new);
	memset(res, 0, sizeof(*res));
}
