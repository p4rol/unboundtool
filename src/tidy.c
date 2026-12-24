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
 * tidy.c: lay out unbound.conf evenly; see tidy.h for the rules.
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
#include "keywords.h"
#include "tidy.h"
#include "mem.h"

#define KIND_CLAUSE	0
#define KIND_ZONE	1
#define KIND_RECORD	2
#define KIND_OTHER	3

#define UNITS_MAX	16	/* different indents counted for the unit */

struct info {
	int	kind;
	int	first;		/* first on its line */
	size_t	line_off;	/* start of its line */
	int	level;
	int	inner;		/* level of a comment after it */
};

struct buf {
	char	*s;
	size_t	 len;
	size_t	 cap;
	int	 oom;
};

static void
put(struct buf *b, const char *s, size_t n)
{
	if (b->oom)
		return;
	if (mem_room(&b->s, &b->cap, b->len, n) == -1) {
		b->oom = 1;
		return;
	}
	memcpy(b->s + b->len, s, n);
	b->len += n;
	b->s[b->len] = '\0';
}

static int
is_blank(char ch)
{
	return ch == ' ' || ch == '\t';
}

static size_t
line_start(const char *text, size_t off)
{
	while (off > 0 && text[off - 1] != '\n')
		off--;
	return off;
}

void
tidy_describe(const char *indent, size_t n, char *buf, size_t size)
{
	size_t i, tabs = 0, spaces = 0;
	char a[16] = "", b[16] = "";

	for (i = 0; i < n; i++) {
		if (indent[i] == '\t')
			tabs++;
		else
			spaces++;
	}
	if (tabs == 0 && spaces == 0) {
		snprintf(buf, size, "no indent");
		return;
	}
	if (tabs == 1)
		snprintf(a, sizeof(a), "a tab");
	else if (tabs > 1)
		snprintf(a, sizeof(a), "%zu tabs", tabs);
	if (spaces == 1)
		snprintf(b, sizeof(b), "a space");
	else if (spaces > 1)
		snprintf(b, sizeof(b), "%zu spaces", spaces);
	snprintf(buf, size, "%s%s%s", a, a[0] && b[0] ? " and " : "", b);
}

/* What each statement is, and the level its line gets. */
static struct info *
classify(const char *text, const struct conf *c, int *zone_level)
{
	struct info *v;
	size_t i, at0 = 0, in = 0;
	int server = 0, block = 0;

	if ((v = calloc(c->nstmt ? c->nstmt : 1, sizeof(*v))) == NULL)
		return NULL;
	for (i = 0; i < c->nstmt; i++) {
		const struct conf_stmt *s = &c->stmt[i];
		const struct keyword *k = keyword_find(s->keyword,
		    strlen(s->keyword));
		size_t p;

		v[i].line_off = line_start(text, s->start_off);
		v[i].first = 1;
		for (p = v[i].line_off; p < s->start_off; p++)
			if (!is_blank(text[p]))
				v[i].first = 0;
		if (k != NULL && k->nargs == 0) {
			v[i].kind = KIND_CLAUSE;
			server = strcmp(s->keyword, "server") == 0;
		} else if (server && strcmp(s->keyword, "local-zone") == 0)
			v[i].kind = KIND_ZONE;
		else if (server && (strcmp(s->keyword, "local-data") == 0 ||
		    strcmp(s->keyword, "local-data-ptr") == 0))
			v[i].kind = KIND_RECORD;
		else
			v[i].kind = KIND_OTHER;
		if (v[i].kind == KIND_ZONE && v[i].first) {
			if (s->start_off == v[i].line_off)
				at0++;
			else
				in++;
		}
	}
	/* Local-zone lines keep the level most of them have. */
	*zone_level = in > at0;
	for (i = 0; i < c->nstmt; i++) {
		switch (v[i].kind) {
		case KIND_CLAUSE:
			v[i].level = 0;
			v[i].inner = 1;
			block = 0;
			break;
		case KIND_ZONE:
			v[i].level = *zone_level;
			v[i].inner = *zone_level + 1;
			block = 1;
			break;
		case KIND_RECORD:
			v[i].level = block ? *zone_level + 1 : 1;
			v[i].inner = v[i].level;
			break;
		default:
			v[i].level = 1;
			v[i].inner = 1;
			block = 0;
			break;
		}
	}
	return v;
}

/* The indent most statements one level in have; a tab if none. */
static void
find_unit(const char *text, const struct conf *c, const struct info *v,
    struct tidy *t)
{
	size_t off[UNITS_MAX], len[UNITS_MAX], count[UNITS_MAX];
	size_t i, j, n = 0, best = 0;

	for (i = 0; i < c->nstmt; i++) {
		size_t o = v[i].line_off, l = c->stmt[i].start_off - o;

		if (!v[i].first || v[i].level != 1 || l == 0 ||
		    l > CONF_INDENT_MAX / 2)
			continue;
		for (j = 0; j < n; j++)
			if (len[j] == l &&
			    memcmp(text + off[j], text + o, l) == 0)
				break;
		if (j == n) {
			if (n == UNITS_MAX)
				continue;
			off[n] = o;
			len[n] = l;
			count[n++] = 0;
		}
		count[j]++;
	}
	for (j = 1; j < n; j++)
		if (count[j] > count[best])
			best = j;
	if (n == 0)
		snprintf(t->unit, sizeof(t->unit), "\t");
	else
		snprintf(t->unit, sizeof(t->unit), "%.*s", (int)len[best],
		    text + off[best]);
	tidy_describe(t->unit, strlen(t->unit), t->unit_desc,
	    sizeof(t->unit_desc));
}

static void
put_indent(struct buf *b, const struct tidy *t, int level)
{
	int i;

	for (i = 0; i < level; i++)
		put(b, t->unit, strlen(t->unit));
}

/*
 * A record that starts at off, on one line, quoted, and read word by word:
 * write it evened out into b and return the offset after it; 0 if it is
 * not such a record (nothing written).
 */
static size_t
even_record(const char *text, size_t eol, const struct conf_stmt *s,
    const struct conf *c, size_t *ri, struct buf *b)
{
	const struct conf_rec *r = NULL;
	size_t kw = s->start_off + strlen(s->keyword) + 1, q, end, j;
	char quote;
	int words = 0;

	while (*ri < c->nrec && c->rec[*ri].place.start_off < s->start_off)
		(*ri)++;
	if (*ri < c->nrec && c->rec[*ri].place.start_off == s->start_off)
		r = &c->rec[*ri];
	if (r == NULL || r->place.end_off > eol || r->place.end_off < kw + 2)
		return 0;
	end = r->place.end_off;
	quote = text[end - 1];
	if (quote != '"' && quote != '\'')
		return 0;
	for (q = kw; q < end && is_blank(text[q]); q++)
		;
	if (q >= end - 1 || text[q] != quote ||
	    !conf_value_simple(text + q + 1, end - 1 - (q + 1)))
		return 0;
	put(b, text + s->start_off, kw - s->start_off);
	put(b, " ", 1);
	put(b, &quote, 1);
	for (j = q + 1; j < end - 1;) {
		size_t w;

		while (j < end - 1 && is_blank(text[j]))
			j++;
		if (j == end - 1)
			break;
		for (w = j; w < end - 1 && !is_blank(text[w]); w++)
			;
		if (words++)
			put(b, " ", 1);
		put(b, text + j, w - j);
		j = w;
	}
	put(b, &quote, 1);
	return end;
}

static int
add_change(struct tidy *t, size_t line, const char *what)
{
	struct tidy_change *ch;

	t->nlines++;
	if (t->nchange > 0) {
		ch = &t->change[t->nchange - 1];
		if (ch->last + 1 == line && strcmp(ch->what, what) == 0) {
			ch->last = line;
			return 0;
		}
	}
	if (mem_grow(&t->change, &t->change_cap, t->nchange,
	    sizeof(*t->change), 16) == -1)
		return -1;
	ch = &t->change[t->nchange++];
	ch->first = ch->last = line;
	snprintf(ch->what, sizeof(ch->what), "%s", what);
	return 0;
}

/* Where a line is, in the text. */
struct line_at {
	size_t	start;
	size_t	p;		/* its first byte that is not blank */
	size_t	end;		/* after its last byte that is not blank */
	size_t	eol;		/* its end, before any "\r" */
};

/* tidy_run() going through the text, line by line. */
struct walk {
	const char		*text;
	const struct conf	*c;
	const struct info	*v;
	const struct tidy	*t;
	size_t			 k;	/* the first statement not passed */
	size_t			 ri;	/* for even_record() */
};

/*
 * The line that starts at ls, in *at; *cr is set if it ends in "\r".
 * Returns where its "\n" is, or len.
 */
static size_t
find_line(const char *text, size_t len, size_t ls, struct line_at *at,
    int *cr)
{
	size_t le = ls;

	while (le < len && text[le] != '\n')
		le++;
	at->start = ls;
	at->eol = le;
	*cr = 0;
	if (at->eol > ls && text[at->eol - 1] == '\r') {
		at->eol--;
		*cr = 1;
	}
	at->p = ls;
	while (at->p < at->eol && is_blank(text[at->p]))
		at->p++;
	at->end = at->eol;
	while (at->end > at->p && is_blank(text[at->end - 1]))
		at->end--;
	return le;
}

/* The line tidied, in *line: its indent, then its records evened out. */
static void
new_line(struct walk *w, const struct line_at *at, struct buf *line)
{
	const struct conf *c = w->c;
	const char *text = w->text;
	size_t p = at->p, k = w->k, after, o;
	int have = 0, level = 0;

	/* The statements that started before this line. */
	while (k < c->nstmt && c->stmt[k].start_off < p)
		k++;
	line->len = 0;
	put(line, "", 0);
	if (p < at->eol && k < c->nstmt && c->stmt[k].start_off == p) {
		level = w->v[k].level;
		have = 1;
	} else if (p < at->eol && text[p] == '#' && p > at->start && k > 0) {
		level = w->v[k - 1].inner;
		have = 1;
	}
	if (p == at->eol)
		;	/* blanks only: nothing stays */
	else if (have)
		put_indent(line, w->t, level);
	else
		put(line, text + at->start, p - at->start);
	for (after = p; after < at->end;) {
		while (k < c->nstmt && c->stmt[k].start_off < after)
			k++;
		if (k < c->nstmt && c->stmt[k].start_off == after &&
		    (o = even_record(text, at->end, &c->stmt[k], c, &w->ri,
		    line)) != 0) {
			after = o;
			k++;
			continue;
		}
		/* Up to the next statement on the line, or the end. */
		if (k < c->nstmt && c->stmt[k].start_off == after)
			k++;
		o = after + 1;
		while (o < at->end && !(k < c->nstmt &&
		    c->stmt[k].start_off == o))
			o++;
		put(line, text + after, o - after);
		after = o;
	}
	w->k = k;
}

/* What changed on the line: its indent, a record, its end; or "". */
static void
describe_change(const char *text, const struct line_at *at,
    const struct buf *line, char *what, size_t size)
{
	char was[32], now[32];
	size_t ls = at->start, p = at->p, end = at->end, eol = at->eol, ni;

	what[0] = '\0';
	ni = p == eol ? 0 : strspn(line->s, " \t");
	if (p < eol && (ni != p - ls || memcmp(line->s, text + ls, ni) != 0)) {
		tidy_describe(text + ls, p - ls, was, sizeof(was));
		tidy_describe(line->s, ni, now, sizeof(now));
		if (p == ls)
			snprintf(what, size, "not indented, now %s", now);
		else
			snprintf(what, size, "indented %s, now %s", was, now);
	}
	if (line->len - ni != end - p ||
	    memcmp(line->s + ni, text + p, end - p) != 0)
		snprintf(what + strlen(what), size - strlen(what),
		    "%sblanks in the record evened out", what[0] ? "; " : "");
	if (p == eol ? eol > ls : end < eol)
		snprintf(what + strlen(what), size - strlen(what),
		    "%sblanks at the end go", what[0] ? "; " : "");
}

int
tidy_run(const char *text, size_t len, const struct conf *c, struct tidy *t)
{
	struct walk w;
	struct info *v;
	struct buf b, line;
	size_t ls = 0, ln = 1;

	memset(&b, 0, sizeof(b));
	memset(&line, 0, sizeof(line));
	if ((v = classify(text, c, &t->zone_level)) == NULL)
		return -1;
	find_unit(text, c, v, t);
	put(&b, "", 0);
	memset(&w, 0, sizeof(w));
	w.text = text;
	w.c = c;
	w.v = v;
	w.t = t;

	while (ls < len) {
		struct line_at at;
		char what[TIDY_WHAT_LEN];
		size_t le;
		int cr;

		le = find_line(text, len, ls, &at, &cr);
		new_line(&w, &at, &line);
		if (line.oom) {
			b.oom = 1;
			break;
		}
		describe_change(text, &at, &line, what, sizeof(what));
		if (what[0] != '\0' && add_change(t, ln, what) == -1) {
			b.oom = 1;
			break;
		}
		put(&b, line.s, line.len);
		if (cr)
			put(&b, "\r", 1);
		if (le < len)
			put(&b, "\n", 1);
		ls = le + 1;
		ln++;
	}
	free(line.s);
	free(v);
	if (b.oom) {
		free(b.s);
		errno = ENOMEM;
		return -1;
	}
	t->text = b.s;
	t->len = b.len;
	return 0;
}

void
tidy_free(struct tidy *t)
{
	free(t->text);
	free(t->change);
	memset(t, 0, sizeof(*t));
}

int
tidy_only_blanks(const char *a, size_t alen, const char *b, size_t blen)
{
	size_t i = 0, j = 0;

	for (;;) {
		while (i < alen && is_blank(a[i]))
			i++;
		while (j < blen && is_blank(b[j]))
			j++;
		if (i == alen || j == blen)
			return i == alen && j == blen;
		if (a[i++] != b[j++])
			return 0;
	}
}
