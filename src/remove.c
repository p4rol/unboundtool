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
 * remove.c: find a host and take its records out of unbound.conf.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "remove.h"
#include "text.h"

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

/* Is there an A record for p's address with the name p gives? */
static int
has_host(const struct conf *c, const struct conf_rec *p)
{
	size_t i;

	for (i = 0; i < c->nrec; i++)
		if (is_a(&c->rec[i]) && c->rec[i].ip == p->ip &&
		    text_casecmp(c->rec[i].name, p->data) == 0)
			return 1;
	return 0;
}

size_t
remove_hosts(const struct conf *c, const struct conf_rec **out, size_t max)
{
	size_t i, j, n = 0;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		int copy = 0;

		if (!is_a(r))
			continue;
		for (j = 0; j < i && !copy; j++)
			copy = is_a(&c->rec[j]) && c->rec[j].ip == r->ip &&
			    text_casecmp(c->rec[j].name, r->name) == 0;
		if (copy)
			continue;
		if (n < max)
			out[n] = r;
		n++;
	}
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		int copy = 0;

		if (!is_ptr(r) || has_host(c, r))
			continue;
		for (j = 0; j < i && !copy; j++)
			copy = is_ptr(&c->rec[j]) && c->rec[j].ip == r->ip &&
			    text_casecmp(c->rec[j].data, r->data) == 0;
		if (copy)
			continue;
		if (n < max)
			out[n] = r;
		n++;
	}
	return n;
}

/*
 * Does query name full: all of it, or its first labels when the rest is
 * the zone the name is in?
 */
static int
names(const struct conf *c, const char *full, const char *query)
{
	size_t q = strlen(query), i;

	if (text_casecmp(full, query) == 0)
		return 1;
	if (q == 0 || strlen(full) <= q + 1 || full[q] != '.')
		return 0;
	for (i = 0; i < q; i++)
		if (text_lower((unsigned char)full[i]) !=
		    text_lower((unsigned char)query[i]))
			return 0;
	for (i = 0; i < c->nzone; i++)
		if (conf_zone_real(&c->zone[i]) &&
		    text_casecmp(full + q + 1, c->zone[i].name) == 0)
			return 1;
	return 0;
}

size_t
remove_match(const struct conf *c, const struct conf_rec *const *v,
    size_t n, const char *query, size_t *out, size_t max)
{
	char q[CONF_NAME_MAX + 2];
	size_t i, k = 0, len = strlen(query);
	uint32_t ip;
	int by_ip = text_parse_ip(query, &ip) == 0;

	if (len >= sizeof(q))
		return 0;
	memcpy(q, query, len + 1);
	if (len > 1 && q[len - 1] == '.')
		q[len - 1] = '\0';
	for (i = 0; i < n; i++) {
		const struct conf_rec *r = v[i];
		int hit;

		if (by_ip)
			hit = r->ip == ip;
		else
			hit = names(c, is_a(r) ? r->name : r->data, q);
		if (hit) {
			if (k < max)
				out[k] = i;
			k++;
		}
	}
	return k;
}

size_t
remove_records(const struct conf *c, const struct conf_rec *h,
    const struct conf_rec **out, size_t max)
{
	size_t i, n = 0;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		int goes;

		if (is_a(h))
			goes = (is_a(r) && r->ip == h->ip &&
			    text_casecmp(r->name, h->name) == 0) ||
			    (is_ptr(r) && r->ip == h->ip &&
			    text_casecmp(r->data, h->name) == 0);
		else
			goes = is_ptr(r) && r->ip == h->ip &&
			    text_casecmp(r->data, h->data) == 0;
		if (goes && n < max)
			out[n++] = r;
	}
	return n;
}

static int
is_blank(char ch)
{
	return ch == ' ' || ch == '\t' || ch == '\r';
}

static size_t
line_start(const char *text, size_t off)
{
	while (off > 0 && text[off - 1] != '\n')
		off--;
	return off;
}

/* The line at off (a line start) holds only blanks; not past the end. */
static int
blank_line(const char *text, size_t len, size_t off)
{
	if (off >= len)
		return 0;
	for (; off < len && text[off] != '\n'; off++)
		if (!is_blank(text[off]))
			return 0;
	return 1;
}

/*
 * The line at off (a line start) is a comment.  Quoted values cannot run
 * over a line break in unbound.conf, so a line that starts with "#" after
 * blanks is all comment.
 */
static int
comment_line(const char *text, size_t len, size_t off)
{
	while (off < len && is_blank(text[off]))
		off++;
	return off < len && text[off] == '#';
}

/* Just after the line at off: past its "\n", or the end of the text. */
static size_t
next_line(const char *text, size_t len, size_t off)
{
	while (off < len && text[off] != '\n')
		off++;
	return off < len ? off + 1 : len;
}

static size_t
line_of(const char *text, size_t off)
{
	size_t i, line = 1;

	for (i = 0; i < off; i++)
		line += text[i] == '\n';
	return line;
}

static void
span_of(const char *text, size_t len, const struct conf_rec *r,
    int comments, struct remove_span *sp)
{
	size_t s = r->place.start_off, e = r->place.end_off, p = e, off, end;
	int alone_after;

	while (p < len && is_blank(text[p]))
		p++;
	alone_after = p >= len || text[p] == '\n' || text[p] == '#';
	if (r->place.first && alone_after) {
		/* The whole line, with a comment after the record. */
		off = line_start(text, s);
		end = next_line(text, len, p);
		while (comments && off > 0 &&
		    comment_line(text, len, line_start(text, off - 1)))
			off = line_start(text, off - 1);
		sp->part = 0;
	} else if (alone_after) {
		/* After another statement: it and the blanks before it. */
		off = s;
		while (off > 0 && is_blank(text[off - 1]))
			off--;
		end = e;
		sp->part = 1;
	} else {
		/* Before another statement: it and the blanks after it. */
		off = s;
		end = p;
		sp->part = 1;
	}
	sp->off = off;
	sp->len = end - off;
}

size_t
remove_spans(const char *text, size_t len,
    const struct conf_rec *const *recs, size_t n,
    const struct conf_rec *host, struct remove_span *out)
{
	struct remove_span sp;
	size_t i, k = 0;

	for (i = 0; i < n; i++) {
		span_of(text, len, recs[i], recs[i] == host, &sp);
		/* In file order: join one that touches the one before. */
		if (k > 0 && sp.off <= out[k - 1].off + out[k - 1].len) {
			size_t end = sp.off + sp.len;

			if (sp.off < out[k - 1].off) {
				out[k - 1].len += out[k - 1].off - sp.off;
				out[k - 1].off = sp.off;
			}
			if (end > out[k - 1].off + out[k - 1].len)
				out[k - 1].len = end - out[k - 1].off;
			out[k - 1].part &= sp.part;
			continue;
		}
		out[k++] = sp;
	}
	for (i = 0; i < k; i++) {
		struct remove_span *s = &out[i];
		size_t end = s->off + s->len;

		/* Two blank lines left together: one goes. */
		if (!s->part && s->off > 0 &&
		    blank_line(text, len, line_start(text, s->off - 1)) &&
		    blank_line(text, len, end) &&
		    (i + 1 == k || out[i + 1].off >= next_line(text, len, end)))
			s->len = next_line(text, len, end) - s->off;
		s->first_line = line_of(text, s->off);
		s->last_line = s->len > 0 ?
		    line_of(text, s->off + s->len - 1) : s->first_line;
	}
	return k;
}

char *
remove_apply(const char *text, size_t len, const struct remove_span *sp,
    size_t n, size_t *outlen)
{
	char *out;
	size_t i, from = 0, w = 0;

	if ((out = malloc(len + 1)) == NULL)
		return NULL;
	for (i = 0; i < n; i++) {
		memcpy(out + w, text + from, sp[i].off - from);
		w += sp[i].off - from;
		from = sp[i].off + sp[i].len;
	}
	memcpy(out + w, text + from, len - from);
	w += len - from;
	out[w] = '\0';
	*outlen = w;
	return out;
}
