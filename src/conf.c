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
 * conf.c: read the local zones and local data of an unbound.conf(5) file,
 * following the rules of unbound's lexer (util/configlexer.lex):
 *
 *  - Outside a statement, blanks and line breaks are skipped, "#" starts a
 *    comment to the end of the line, and a word followed by ":" must be a
 *    keyword.  Keywords are case-sensitive.
 *  - A keyword is followed by a fixed number of values, which may be on
 *    later lines.  A value is quoted with " or ', or is a run of characters
 *    other than blanks, line breaks and quotes; "\" keeps the next
 *    character in either.  A line break inside quotes is an error and ends
 *    the statement.
 *  - "include:" and "include-toplevel:" name another file; this reader does
 *    not follow them, but keeps them in c->incl for the commands, which
 *    read the file unboundtool import writes and report the others.
 *    "include-toplevel:" closes the clause that is open.
 *
 * The values of local-data are records in zone-file form, read as unbound
 * reads them (sldns_str2wire_rr_buf with no origin): the owner, then a TTL
 * and a class in either order, both optional, then the type and its data.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <sys/socket.h>

#include <arpa/inet.h>

#include <errno.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "keywords.h"
#include "text.h"
#include "mem.h"

#define ARGS_MAX	4	/* values kept; the most a keyword takes is 3 */
#define VALUE_MAX	4096	/* longest value read in full */
#define TOKENS_MAX	64	/* words of one record */

#define CLAUSE_NONE	0
#define CLAUSE_SERVER	1
#define CLAUSE_VIEW	2
#define CLAUSE_OTHER	3

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))
#else
#define PRINTF_LIKE(f, a)
#endif

struct arg {
	const char	*s;
	size_t		 len;
};

struct lex {
	const char	*buf;
	size_t		 len;
	size_t		 off;
	size_t		 line;
	int		 clause;
	const char	*clause_name;
	int		 oom;		/* memory ran out */
	struct conf	*c;
};

/* The local-zone types unbound 1.26.1 accepts (configparser.y). */
static const char *const zone_types[] = {
	"always_deny", "always_nodata", "always_null", "always_nxdomain",
	"always_refuse", "always_transparent", "block_a", "block_a_wdata",
	"block_aaaa", "block_aaaa_wdata", "deny", "inform", "inform_deny",
	"inform_redirect", "ipset", "nodefault", "noview", "redirect", "refuse",
	"static", "transparent", "typetransparent",
};

/*
 * The zones unbound makes by itself (services/localzone.c, util/as112.c),
 * without the final dot.  AS112 zones are left out with
 * "unblock-lan-zones: yes".
 */
static const char *const default_zones[] = {
	"localhost",
	"127.in-addr.arpa",
	("1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0."
	    "0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.ip6.arpa"),
	"test", "invalid", "onion", "home.arpa", "resolver.arpa",
	"service.arpa",
};
static const char *const as112_zones[] = {
	"10.in-addr.arpa",
	"16.172.in-addr.arpa", "17.172.in-addr.arpa", "18.172.in-addr.arpa",
	"19.172.in-addr.arpa", "20.172.in-addr.arpa", "21.172.in-addr.arpa",
	"22.172.in-addr.arpa", "23.172.in-addr.arpa", "24.172.in-addr.arpa",
	"25.172.in-addr.arpa", "26.172.in-addr.arpa", "27.172.in-addr.arpa",
	"28.172.in-addr.arpa", "29.172.in-addr.arpa", "30.172.in-addr.arpa",
	"31.172.in-addr.arpa",
	"168.192.in-addr.arpa",
	"0.in-addr.arpa",
	"64.100.in-addr.arpa", "65.100.in-addr.arpa", "66.100.in-addr.arpa",
	"67.100.in-addr.arpa", "68.100.in-addr.arpa", "69.100.in-addr.arpa",
	"70.100.in-addr.arpa", "71.100.in-addr.arpa", "72.100.in-addr.arpa",
	"73.100.in-addr.arpa", "74.100.in-addr.arpa", "75.100.in-addr.arpa",
	"76.100.in-addr.arpa", "77.100.in-addr.arpa", "78.100.in-addr.arpa",
	"79.100.in-addr.arpa", "80.100.in-addr.arpa", "81.100.in-addr.arpa",
	"82.100.in-addr.arpa", "83.100.in-addr.arpa", "84.100.in-addr.arpa",
	"85.100.in-addr.arpa", "86.100.in-addr.arpa", "87.100.in-addr.arpa",
	"88.100.in-addr.arpa", "89.100.in-addr.arpa", "90.100.in-addr.arpa",
	"91.100.in-addr.arpa", "92.100.in-addr.arpa", "93.100.in-addr.arpa",
	"94.100.in-addr.arpa", "95.100.in-addr.arpa", "96.100.in-addr.arpa",
	"97.100.in-addr.arpa", "98.100.in-addr.arpa", "99.100.in-addr.arpa",
	"100.100.in-addr.arpa", "101.100.in-addr.arpa", "102.100.in-addr.arpa",
	"103.100.in-addr.arpa", "104.100.in-addr.arpa", "105.100.in-addr.arpa",
	"106.100.in-addr.arpa", "107.100.in-addr.arpa", "108.100.in-addr.arpa",
	"109.100.in-addr.arpa", "110.100.in-addr.arpa", "111.100.in-addr.arpa",
	"112.100.in-addr.arpa", "113.100.in-addr.arpa", "114.100.in-addr.arpa",
	"115.100.in-addr.arpa", "116.100.in-addr.arpa", "117.100.in-addr.arpa",
	"118.100.in-addr.arpa", "119.100.in-addr.arpa", "120.100.in-addr.arpa",
	"121.100.in-addr.arpa", "122.100.in-addr.arpa", "123.100.in-addr.arpa",
	"124.100.in-addr.arpa", "125.100.in-addr.arpa", "126.100.in-addr.arpa",
	"127.100.in-addr.arpa",
	"254.169.in-addr.arpa",
	"2.0.192.in-addr.arpa",
	"100.51.198.in-addr.arpa",
	"113.0.203.in-addr.arpa",
	"255.255.255.255.in-addr.arpa",
	("0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0."
	    "0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.ip6.arpa"),
	"d.f.ip6.arpa",
	"8.e.f.ip6.arpa", "9.e.f.ip6.arpa", "a.e.f.ip6.arpa", "b.e.f.ip6.arpa",
	"8.b.d.0.1.0.0.2.ip6.arpa",
};

#define NELEM(a)	(sizeof(a) / sizeof((a)[0]))

static int
by_keyword(const void *key, const void *elem)
{
	const struct arg *a = key;
	const struct keyword *k = elem;
	int r = strncmp(a->s, k->name, a->len);

	if (r != 0)
		return r;
	return k->name[a->len] == '\0' ? 0 : -1;
}

const struct keyword *
keyword_find(const char *word, size_t len)
{
	struct arg a;

	if (memchr(word, '\0', len) != NULL)
		return NULL;
	a.s = word;
	a.len = len;
	return bsearch(&a, keywords, nkeywords, sizeof(keywords[0]),
	    by_keyword);
}

static void problem(struct conf *, size_t, const char *, ...)
    PRINTF_LIKE(3, 4);

static void
problem(struct conf *c, size_t line, const char *fmt, ...)
{
	va_list ap;

	if (c->nproblems < CONF_PROBLEMS_MAX) {
		struct conf_problem *p = &c->problems[c->nproblems++];

		p->line = line;
		va_start(ap, fmt);
		vsnprintf(p->msg, sizeof(p->msg), fmt, ap);
		va_end(ap);
	}
	c->problems_total++;
}

/* An argument, made safe to show in a message. */
static const char *
shown(const struct arg *a, char *buf, size_t size)
{
	char tmp[CONF_NAME_MAX + 1];
	size_t n = a->len < sizeof(tmp) - 1 ? a->len : sizeof(tmp) - 1;

	memcpy(tmp, a->s, n);
	tmp[n] = '\0';
	text_vis(buf, size, tmp);
	return buf;
}

/* Copy a word, without a final dot unless it is all there is; -1 if long. */
static int
copy_name(char *dst, size_t size, const char *s, size_t len)
{
	if (len > 1 && s[len - 1] == '.')
		len--;
	else if (len == 1 && s[0] == '.')
		len = 0;
	if (len >= size)
		return -1;
	memcpy(dst, s, len);
	dst[len] = '\0';
	return 0;
}

static int
is_blank(char ch)
{
	return ch == ' ' || ch == '\t';
}

/* Unquoted value characters: not blanks, line breaks or quotes. */
static int
value_char(char ch)
{
	return ch != ' ' && ch != '\t' && ch != '\n' && ch != '\r' &&
	    ch != '"' && ch != '\'';
}

/*
 * The end of a run of value characters from off; with no_colon, ":" ends
 * it too.  "\" takes the next character, unless that is a line break.
 */
static size_t
scan_word(const struct lex *lx, size_t off, int no_colon)
{
	while (off < lx->len) {
		char ch = lx->buf[off];

		if (ch == '\\') {
			if (off + 1 >= lx->len || lx->buf[off + 1] == '\n')
				break;
			off += 2;
			continue;
		}
		if (!value_char(ch) || (no_colon && ch == ':'))
			break;
		off++;
	}
	return off;
}

static void
skip_comment(struct lex *lx)
{
	while (lx->off < lx->len && lx->buf[lx->off] != '\n')
		lx->off++;
}

/*
 * Skip blanks, comments and line breaks.  Returns 0 at the next token, or
 * -1 at the end of the text.
 */
static int
skip_space(struct lex *lx)
{
	while (lx->off < lx->len) {
		char ch = lx->buf[lx->off];

		if (is_blank(ch) || ch == '\r')
			lx->off++;
		else if (ch == '\n') {
			lx->line++;
			lx->off++;
		} else if (ch == '#')
			skip_comment(lx);
		else
			return 0;
	}
	return -1;
}

/*
 * One value at lx->off, after skip_space().  Returns 1 with *a set, 0 if
 * there was nothing to take (a stray "\", reported), or -1 if the
 * statement ends: a quoted value with no end, reported.
 */
static int
read_value(struct lex *lx, struct arg *a)
{
	char ch = lx->buf[lx->off];
	size_t end;

	if (ch == '"' || ch == '\'') {
		size_t start = ++lx->off;

		while (lx->off < lx->len && lx->buf[lx->off] != ch &&
		    lx->buf[lx->off] != '\n' && lx->buf[lx->off] != '\r') {
			if (lx->buf[lx->off] == '\\' && lx->off + 1 < lx->len &&
			    lx->buf[lx->off + 1] != '\n' &&
			    lx->buf[lx->off + 1] != '\r')
				lx->off++;
			lx->off++;
		}
		if (lx->off >= lx->len) {
			problem(lx->c, lx->line, "the file ends inside a "
			    "quoted value");
			return -1;
		}
		if (lx->buf[lx->off] != ch) {
			problem(lx->c, lx->line, "a quoted value has no "
			    "closing %c on its line", ch);
			return -1;
		}
		a->s = lx->buf + start;
		a->len = lx->off - start;
		lx->off++;
		return 1;
	}
	end = scan_word(lx, lx->off, 0);
	if (end == lx->off) {
		problem(lx->c, lx->line, "stray \"\\\"");
		lx->off++;
		return 0;
	}
	a->s = lx->buf + lx->off;
	a->len = end - lx->off;
	lx->off = end;
	return 1;
}

static int
word_is(const struct arg *a, const char *w)
{
	return a->len == strlen(w) && memcmp(a->s, w, a->len) == 0;
}

static int grow(void **, size_t *, size_t, size_t);

/*
 * "include: FILE" or "include-toplevel: FILE", its keyword at start: kept
 * in c->incl, not followed.  include-toplevel: closes the open clause, as
 * unbound's VAR_FORCE_TOPLEVEL does.
 */
static void
read_include(struct lex *lx, size_t line, size_t start, int toplevel)
{
	struct conf *c = lx->c;
	struct conf_include *in;
	struct arg a;
	size_t at, n;
	int quoted;

	if (toplevel)
		lx->clause = CLAUSE_NONE;
	if (skip_space(lx) == -1) {
		problem(c, line, "the file ends after \"%s\"", toplevel ?
		    "include-toplevel:" : "include:");
		return;
	}
	at = lx->off;
	quoted = lx->buf[at] == '"' || lx->buf[at] == '\'';
	if (read_value(lx, &a) != 1)
		return;
	if (grow((void **)&c->incl, &c->incl_cap, c->nincl,
	    sizeof(*c->incl)) == -1) {
		lx->oom = 1;
		return;
	}
	in = &c->incl[c->nincl++];
	memset(in, 0, sizeof(*in));
	n = a.len;
	if (n > CONF_PATH_MAX) {
		n = CONF_PATH_MAX;
		in->too_long = 1;
	}
	memcpy(in->path, a.s, n);
	in->path[n] = '\0';
	if (memchr(a.s, '\0', a.len) != NULL)
		in->too_long = 1;	/* cannot be named: never read */
	in->toplevel = toplevel;
	in->line = line;
	in->start_off = start;
	in->value_off = at;
	in->value_len = a.len + (quoted ? 2 : 0);
}

/* mem_grow(), with the new elements zeroed. */
static int
grow(void **v, size_t *cap, size_t n, size_t size)
{
	size_t old = *cap;

	if (mem_grow(v, cap, n, size, 16) == -1)
		return -1;
	memset((char *)*v + old * size, 0, (*cap - old) * size);
	return 0;
}

static void
set_place(const struct lex *lx, struct conf_place *p, size_t line,
    size_t start, size_t end)
{
	size_t bol = start, n;

	p->line = line;
	p->start_off = start;
	p->end_off = end;
	while (bol > 0 && lx->buf[bol - 1] != '\n')
		bol--;
	p->first = 1;
	for (n = bol; n < start; n++)
		if (!is_blank(lx->buf[n]))
			p->first = 0;
	n = start - bol;
	if (!p->first || n > CONF_INDENT_MAX)
		n = p->first ? CONF_INDENT_MAX : 0;
	memcpy(p->indent, lx->buf + bol, n);
	p->indent[n] = '\0';
}

static void
add_zone(struct lex *lx, const struct arg *a, size_t line, size_t start)
{
	struct conf *c = lx->c;
	struct conf_zone *z;
	char buf[CONF_NAME_MAX + 1];
	size_t i;

	for (i = 0; i < NELEM(zone_types); i++)
		if (word_is(&a[1], zone_types[i]))
			break;
	if (i == NELEM(zone_types)) {
		problem(c, line, "local-zone: \"%s\" is not a zone type",
		    shown(&a[1], buf, sizeof(buf)));
		return;
	}
	if (a[0].len == 0) {
		problem(c, line, "local-zone: no zone name");
		return;
	}
	if (grow((void **)&c->zone, &c->zone_cap, c->nzone, sizeof(*z)) == -1) {
		lx->oom = 1;
		return;
	}
	z = &c->zone[c->nzone];
	memset(z, 0, sizeof(*z));
	if (copy_name(z->name, sizeof(z->name), a[0].s, a[0].len) == -1) {
		problem(c, line, "local-zone: \"%s\" is longer than a DNS name",
		    shown(&a[0], buf, sizeof(buf)));
		return;
	}
	memcpy(z->type, zone_types[i], strlen(zone_types[i]) + 1);
	set_place(lx, &z->place, line, start, lx->off);
	c->nzone++;
}

/* Split s into words at blanks; returns how many, at most max. */
static size_t
split(char *s, char **w, size_t max)
{
	size_t n = 0;

	for (;;) {
		while (is_blank(*s))
			s++;
		if (*s == '\0' || n == max)
			return n;
		w[n++] = s;
		while (*s != '\0' && !is_blank(*s))
			s++;
		if (*s != '\0')
			*s++ = '\0';
	}
}

/* A TTL as sldns reads one: numbers, each with an optional s/m/h/d/w. */
int
conf_parse_ttl(const char *s, uint32_t *ttl)
{
	uint64_t total = 0;

	if (*s < '0' || *s > '9')
		return -1;
	while (*s != '\0') {
		uint64_t n = 0, unit = 1;

		if (*s < '0' || *s > '9')
			return -1;
		while (*s >= '0' && *s <= '9') {
			n = n * 10 + (uint64_t)(*s++ - '0');
			if (n > UINT32_MAX)
				return -1;
		}
		switch (text_lower((unsigned char)*s)) {
		case 's': unit = 1; s++; break;
		case 'm': unit = 60; s++; break;
		case 'h': unit = 3600; s++; break;
		case 'd': unit = 86400; s++; break;
		case 'w': unit = 604800; s++; break;
		case '\0': break;
		default: return -1;
		}
		total += n * unit;
		if (total > UINT32_MAX)
			return -1;
	}
	*ttl = (uint32_t)total;
	return 0;
}

int
conf_is_class(const char *s)
{
	static const char *const classes[] = { "IN", "CH", "HS", "CS",
	    "NONE", "ANY" };
	size_t i;

	for (i = 0; i < NELEM(classes); i++)
		if (text_casecmp(s, classes[i]) == 0)
			return 1;
	if (text_lower((unsigned char)s[0]) == 'c' &&
	    text_lower((unsigned char)s[1]) == 'l' &&
	    text_lower((unsigned char)s[2]) == 'a' &&
	    text_lower((unsigned char)s[3]) == 's' &&
	    text_lower((unsigned char)s[4]) == 's' &&
	    s[5] >= '0' && s[5] <= '9')
		return 1;
	return 0;
}

/*
 * The TTL and class among w[*i..n-1], in either order, each at most once;
 * *i moves past them.  Returns 0, or -1 if w[*i] starts with a digit but
 * is not a TTL.
 */
static int
ttl_and_class(char **w, size_t n, size_t *i, struct conf_rec *r)
{
	int has_class = 0;

	while (*i < n) {
		if (!r->has_ttl && w[*i][0] >= '0' && w[*i][0] <= '9') {
			if (conf_parse_ttl(w[*i], &r->ttl) == -1)
				return -1;
			r->has_ttl = 1;
		} else if (!has_class && conf_is_class(w[*i]))
			has_class = 1;
		else
			break;
		(*i)++;
	}
	return 0;
}

static void
join(char *dst, size_t size, char **w, size_t n)
{
	size_t i, used = 0;

	dst[0] = '\0';
	for (i = 0; i < n && used + 1 < size; i++)
		used += (size_t)snprintf(dst + used, size - used, "%s%s",
		    i ? " " : "", w[i]);
}

static int
type_ok(const char *s)
{
	size_t i;

	if (s[0] == '\0' || strlen(s) > CONF_TYPE_MAX)
		return 0;
	for (i = 0; s[i] != '\0'; i++)
		if (!((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' &&
		    s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9')))
			return 0;
	return 1;
}

/* A PTR's data: the name it points to, without the final dot. */
static void
ptr_target(char *dst, size_t size, const char *w)
{
	if (copy_name(dst, size, w, strlen(w)) == -1)
		snprintf(dst, size, "%s", w);
}

static struct conf_rec *
new_rec(struct lex *lx, int kind)
{
	struct conf *c = lx->c;
	struct conf_rec *r;

	if (grow((void **)&c->rec, &c->rec_cap, c->nrec, sizeof(*r)) == -1) {
		lx->oom = 1;
		return NULL;
	}
	r = &c->rec[c->nrec];
	memset(r, 0, sizeof(*r));
	r->kind = kind;
	r->ttl = CONF_DEFAULT_TTL;
	r->zone = -1;
	return r;
}

/* "local-data: RR". */
static void
add_data(struct lex *lx, const struct arg *a, size_t line, size_t start)
{
	char text[VALUE_MAX + 1], shown_buf[CONF_NAME_MAX + 1], *w[TOKENS_MAX];
	struct conf_rec *r;
	size_t n, i = 1, k;

	if (a->len > VALUE_MAX) {
		problem(lx->c, line, "local-data: longer than %d characters",
		    VALUE_MAX);
		return;
	}
	memcpy(text, a->s, a->len);
	text[a->len] = '\0';
	n = split(text, w, TOKENS_MAX);
	if (n == 0) {
		problem(lx->c, line, "local-data: empty");
		return;
	}
	if ((r = new_rec(lx, CONF_LOCAL_DATA)) == NULL)
		return;
	text_vis(shown_buf, sizeof(shown_buf), w[0]);
	if (copy_name(r->name, sizeof(r->name), w[0], strlen(w[0])) == -1) {
		problem(lx->c, line, "local-data: \"%s\" is longer than a DNS "
		    "name", shown_buf);
		return;
	}
	if (ttl_and_class(w, n, &i, r) == -1) {
		problem(lx->c, line, "local-data: %s: \"%s\" is not a TTL",
		    shown_buf, w[i]);
		return;
	}
	if (i == n || !type_ok(w[i])) {
		problem(lx->c, line, "local-data: %s has no record type",
		    shown_buf);
		return;
	}
	for (k = 0; w[i][k] != '\0'; k++)
		r->type[k] = (char)(w[i][k] >= 'a' && w[i][k] <= 'z' ?
		    w[i][k] - 'a' + 'A' : w[i][k]);
	r->type[k] = '\0';
	i++;
	if (i == n) {
		problem(lx->c, line, "local-data: %s %s has no data", shown_buf,
		    r->type);
		return;
	}
	join(r->data, sizeof(r->data), w + i, n - i);
	if (strcmp(r->type, "A") == 0) {
		if (n - i != 1 || text_parse_ip(w[i], &r->ip) == -1) {
			char d[CONF_NAME_MAX + 1];

			text_vis(d, sizeof(d), r->data);
			problem(lx->c, line, "local-data: %s: \"%s\" is not an "
			    "IPv4 address", shown_buf, d);
			return;
		}
		r->has_ip = 1;
	} else if (strcmp(r->type, "PTR") == 0) {
		ptr_target(r->data, sizeof(r->data), w[i]);
		if (text_reverse_ip(r->name, &r->ip) == 0) {
			r->has_ip = 1;
			text_format_ip(r->ip, r->addr, sizeof(r->addr));
		}
	} else if (strcmp(r->type, "AAAA") == 0)
		snprintf(r->addr, sizeof(r->addr), "%s", w[i]);
	set_place(lx, &r->place, line, start, lx->off);
	lx->c->nrec++;
}

/* "d.c.b.a...ip6.arpa" for an IPv6 address. */
static void
reverse6(const unsigned char *a, char *buf, size_t size)
{
	static const char hex[] = "0123456789abcdef";
	size_t w = 0;
	int i;

	for (i = 15; i >= 0 && w + 4 < size; i--) {
		buf[w++] = hex[a[i] & 0x0f];
		buf[w++] = '.';
		buf[w++] = hex[a[i] >> 4];
		buf[w++] = '.';
	}
	snprintf(buf + w, size - w, "ip6.arpa");
}

/* "local-data-ptr: ADDRESS [TTL] NAME". */
static void
add_ptr(struct lex *lx, const struct arg *a, size_t line, size_t start)
{
	char text[VALUE_MAX + 1], shown_buf[CONF_NAME_MAX + 1], *w[TOKENS_MAX];
	unsigned char a6[16];
	struct conf_rec *r;
	size_t n, i = 1;

	if (a->len > VALUE_MAX) {
		problem(lx->c, line, "local-data-ptr: longer than %d "
		    "characters", VALUE_MAX);
		return;
	}
	memcpy(text, a->s, a->len);
	text[a->len] = '\0';
	n = split(text, w, TOKENS_MAX);
	if (n < 2) {
		problem(lx->c, line, "local-data-ptr: wants an address and a "
		    "name");
		return;
	}
	if ((r = new_rec(lx, CONF_LOCAL_DATA_PTR)) == NULL)
		return;
	text_vis(shown_buf, sizeof(shown_buf), w[0]);
	if (text_parse_ip(w[0], &r->ip) == 0) {
		r->has_ip = 1;
		text_reverse_name(r->ip, r->name, sizeof(r->name));
	} else if (strchr(w[0], ':') != NULL &&
	    inet_pton(AF_INET6, w[0], a6) == 1)
		reverse6(a6, r->name, sizeof(r->name));
	else {
		problem(lx->c, line, "local-data-ptr: \"%s\" is not an IP "
		    "address", shown_buf);
		return;
	}
	snprintf(r->addr, sizeof(r->addr), "%s", w[0]);
	if (ttl_and_class(w, n - 1, &i, r) == -1 || i != n - 1) {
		problem(lx->c, line, "local-data-ptr: %s: \"%s\" is not a TTL",
		    shown_buf, w[i]);
		return;
	}
	memcpy(r->type, "PTR", 4);
	ptr_target(r->data, sizeof(r->data), w[n - 1]);
	set_place(lx, &r->place, line, start, lx->off);
	lx->c->nrec++;
}

/* A value copied to buf and cut at the first ch, if any; -1 if too long. */
static int
copy_cut(char *buf, size_t size, const struct arg *a, char ch)
{
	char *p;

	if (a->len >= size)
		return -1;
	memcpy(buf, a->s, a->len);
	buf[a->len] = '\0';
	if ((p = strchr(buf, ch)) != NULL)
		*p = '\0';
	return 0;
}

/* Actions of access-control that let a client ask. */
static const char *const allow_actions[] = {
	"allow", "allow_cookie", "allow_setrd", "allow_snoop",
};

/* "access-control: NETBLOCK ACTION": an IPv4 network that may ask. */
static void
add_net(struct lex *lx, const struct arg *a, size_t line)
{
	struct conf *c = lx->c;
	struct conf_net *n;
	char buf[64];
	const char *slash;
	uint32_t ip, mask;
	long prefix = 32;
	size_t i;

	for (i = 0; i < NELEM(allow_actions); i++)
		if (word_is(&a[1], allow_actions[i]))
			break;
	if (i == NELEM(allow_actions) || copy_cut(buf, sizeof(buf), &a[0],
	    '/') == -1 || text_parse_ip(buf, &ip) == -1)
		return;
	if ((slash = memchr(a[0].s, '/', a[0].len)) != NULL) {
		size_t k, n0 = a[0].len - (size_t)(slash + 1 - a[0].s);

		if (n0 == 0 || n0 > 2)
			return;
		prefix = 0;
		for (k = 0; k < n0; k++) {
			if (slash[1 + k] < '0' || slash[1 + k] > '9')
				return;
			prefix = prefix * 10 + (slash[1 + k] - '0');
		}
		if (prefix > 32)
			return;
	}
	mask = prefix == 0 ? 0 : 0xffffffffU << (32 - prefix);
	ip &= mask;
	if (prefix >= 8 && ip >> 24 == 127)
		return;
	if (grow((void **)&c->net, &c->net_cap, c->nnet, sizeof(*n)) == -1) {
		lx->oom = 1;
		return;
	}
	n = &c->net[c->nnet++];
	n->net = ip;
	n->prefix = (int)prefix;
	n->line = line;
}

/* "interface: ADDRESS[@PORT]": an IPv4 address unbound listens on. */
static void
add_iface(struct lex *lx, const struct arg *a, size_t line)
{
	struct conf *c = lx->c;
	struct conf_iface *f;
	char buf[64];
	uint32_t ip;

	if (copy_cut(buf, sizeof(buf), &a[0], '@') == -1 ||
	    text_parse_ip(buf, &ip) == -1)
		return;
	if (grow((void **)&c->iface, &c->iface_cap, c->niface,
	    sizeof(*f)) == -1) {
		lx->oom = 1;
		return;
	}
	f = &c->iface[c->niface++];
	f->ip = ip;
	f->line = line;
}

/* FNV-1a over the values, with a step between them. */
static uint64_t
hash_values(const struct arg *a, int n)
{
	uint64_t h = 14695981039346656037ULL;
	int i;
	size_t j;

	for (i = 0; i < n; i++) {
		for (j = 0; j < a[i].len; j++) {
			h ^= (unsigned char)a[i].s[j];
			h *= 1099511628211ULL;
		}
		/* The end of a value counts too: "ab" "c" is not "a" "bc". */
		h *= 1099511628211ULL;
	}
	return h;
}

int
conf_value_simple(const char *s, size_t len)
{
	size_t i;

	for (i = 0; i < len; i++)
		if (strchr("\"'\\;()", s[i]) != NULL || s[i] == '\0')
			return 0;
	return 1;
}

/*
 * A record unbound reads word by word, as sldns does: blanks between the
 * words do not count.  Not so with quotes, escapes, comments or brackets
 * in it.
 */
static int
record_simple(const struct keyword *k, const struct arg *a, int n)
{
	return n == 1 && (strcmp(k->name, "local-data") == 0 ||
	    strcmp(k->name, "local-data-ptr") == 0) &&
	    conf_value_simple(a[0].s, a[0].len);
}

/* FNV-1a over the words of a value, with a step between them. */
static uint64_t
hash_words(const struct arg *a)
{
	uint64_t h = 14695981039346656037ULL;
	size_t j = 0;

	for (;;) {
		while (j < a->len && is_blank(a->s[j]))
			j++;
		if (j == a->len)
			break;
		while (j < a->len && !is_blank(a->s[j])) {
			h ^= (unsigned char)a->s[j++];
			h *= 1099511628211ULL;
		}
		h *= 1099511628211ULL;
	}
	return h;
}

static void
add_stmt(struct lex *lx, const struct keyword *k, const struct arg *a,
    int n, size_t start, size_t line)
{
	struct conf *c = lx->c;
	struct conf_stmt *s;

	if (grow((void **)&c->stmt, &c->stmt_cap, c->nstmt, sizeof(*s)) == -1) {
		lx->oom = 1;
		return;
	}
	s = &c->stmt[c->nstmt++];
	s->keyword = k->name;
	s->hash = record_simple(k, a, n) ? hash_words(&a[0]) :
	    hash_values(a, n < ARGS_MAX ? n : ARGS_MAX);
	s->start_off = start;
	s->line = line;
}

static void
statement(struct lex *lx, const struct keyword *k, size_t start, size_t line)
{
	struct arg a[ARGS_MAX];
	int got = 0;

	while (got < k->nargs) {
		struct arg v;
		int r;

		if (skip_space(lx) == -1) {
			problem(lx->c, line, "%s: wants %d %s, and the file "
			    "ends after %d", k->name, k->nargs,
			    k->nargs == 1 ? "value" : "values", got);
			return;
		}
		/* As in unbound, include: is a directive even here. */
		if (lx->buf[lx->off] != '"' && lx->buf[lx->off] != '\'') {
			size_t end = scan_word(lx, lx->off, 0);

			v.s = lx->buf + lx->off;
			v.len = end - lx->off;
			if (word_is(&v, "include:") ||
			    word_is(&v, "include-toplevel:")) {
				size_t l = lx->line, at = lx->off;

				lx->off = end;
				read_include(lx, l, at,
				    word_is(&v, "include-toplevel:"));
				if (lx->oom)
					return;
				continue;
			}
		}
		if ((r = read_value(lx, &v)) == -1)
			return;
		if (r == 1) {
			if (got < ARGS_MAX)
				a[got] = v;
			got++;
		}
	}

	add_stmt(lx, k, a, got, start, line);
	if (k->nargs == 0) {
		lx->clause = strcmp(k->name, "server") == 0 ? CLAUSE_SERVER :
		    strcmp(k->name, "view") == 0 ? CLAUSE_VIEW : CLAUSE_OTHER;
		lx->clause_name = k->name;
		return;
	}
	if (lx->clause == CLAUSE_NONE) {
		problem(lx->c, line, "\"%s:\" comes before any clause such as "
		    "\"server:\"", k->name);
		return;
	}
	/* A view has local data of its own, which this tool leaves alone. */
	if (lx->clause == CLAUSE_VIEW)
		return;
	if (lx->clause != CLAUSE_SERVER) {
		if (strncmp(k->name, "local-", 6) == 0)
			problem(lx->c, line, "\"%s:\" is inside \"%s:\", which "
			    "does not take it: move it under \"server:\"",
			    k->name, lx->clause_name);
		return;
	}
	if (strcmp(k->name, "local-zone") == 0)
		add_zone(lx, a, line, start);
	else if (strcmp(k->name, "local-data") == 0)
		add_data(lx, a, line, start);
	else if (strcmp(k->name, "local-data-ptr") == 0)
		add_ptr(lx, a, line, start);
	else if (strcmp(k->name, "unblock-lan-zones") == 0)
		lx->c->unblock_lan_zones = word_is(&a[0], "yes");
	else if (strcmp(k->name, "access-control") == 0)
		add_net(lx, a, line);
	else if (strcmp(k->name, "interface") == 0)
		add_iface(lx, a, line);
}

static int
cmp_off(const void *a, const void *b)
{
	size_t x = *(const size_t *)a, y = *(const size_t *)b;

	return x < y ? -1 : x > y;
}

/* A sorted copy of n offsets, or NULL if memory runs out. */
static size_t *
sorted(const size_t *v, size_t n)
{
	size_t *s;

	if ((s = malloc((n ? n : 1) * sizeof(*s))) == NULL)
		return NULL;
	if (n > 0)
		memcpy(s, v, n * sizeof(*s));
	qsort(s, n, sizeof(*s), cmp_off);
	return s;
}

/* Is off among the n sorted offsets in s? */
static int
among(const size_t *s, size_t n, size_t off)
{
	size_t lo = 0, hi = n;

	while (lo < hi) {
		size_t mid = lo + (hi - lo) / 2;

		if (s[mid] < off)
			lo = mid + 1;
		else
			hi = mid;
	}
	return lo < n && s[lo] == off;
}

int
conf_same_except(const struct conf *a, const size_t *skip_a, size_t na,
    const struct conf *b, const size_t *skip_b, size_t nb)
{
	size_t *sa, *sb, i, j = 0;
	int same = 1;

	if ((sa = sorted(skip_a, na)) == NULL ||
	    (sb = sorted(skip_b, nb)) == NULL) {
		free(sa);
		return 0;
	}
	for (i = 0; i < a->nstmt && same; i++) {
		if (among(sa, na, a->stmt[i].start_off))
			continue;
		while (j < b->nstmt && among(sb, nb, b->stmt[j].start_off))
			j++;
		if (j == b->nstmt || a->stmt[i].keyword != b->stmt[j].keyword ||
		    a->stmt[i].hash != b->stmt[j].hash)
			same = 0;
		j++;
	}
	while (same && j < b->nstmt && among(sb, nb, b->stmt[j].start_off))
		j++;
	same = same && j == b->nstmt;
	free(sa);
	free(sb);
	return same;
}

int
conf_same_statements(const struct conf *a, const struct conf *b,
    const size_t *skip, size_t n)
{
	return conf_same_except(a, skip, n, b, NULL, 0);
}

int
conf_net_has(const struct conf_net *n, uint32_t ip)
{
	uint32_t mask = n->prefix == 0 ? 0 : 0xffffffffU << (32 - n->prefix);

	return (ip & mask) == n->net;
}

const struct conf_net *
conf_net_edge(const struct conf *c, uint32_t ip)
{
	size_t i;

	for (i = 0; i < c->nnet; i++) {
		const struct conf_net *n = &c->net[i];

		if (n->prefix < 8 || n->prefix > 30 || !conf_net_has(n, ip))
			continue;
		if (ip == n->net || ip == (n->net | (0xffffffffU >> n->prefix)))
			return n;
	}
	return NULL;
}

int
conf_zone_serves(const char *type)
{
	return strncmp(type, "always_", 7) != 0;
}

const char *
conf_name_zone(const struct conf *c, const char *name, const char **type)
{
	const char *d = conf_default_zone(c, name);
	ptrdiff_t best = -1;
	size_t i;

	for (i = 0; i < c->nzone; i++)
		if (conf_zone_real(&c->zone[i]) &&
		    text_name_in(name, c->zone[i].name) && (best == -1 ||
		    strlen(c->zone[i].name) > strlen(c->zone[best].name)))
			best = (ptrdiff_t)i;
	if (best == -1 ||
	    (d != NULL && strlen(d) > strlen(c->zone[best].name))) {
		*type = "static";
		return d;
	}
	*type = c->zone[best].type;
	return c->zone[best].name;
}

const char *
conf_reverse_zone(const struct conf *c, uint32_t ip)
{
	char name[CONF_NAME_MAX + 1];
	const char *z, *type;

	text_reverse_name(ip, name, sizeof(name));
	if ((z = conf_name_zone(c, name, &type)) == NULL ||
	    !conf_zone_serves(type))
		return NULL;
	return z;
}

int
conf_zone_real(const struct conf_zone *z)
{
	return strcmp(z->type, "nodefault") != 0;
}

/* Does the file make unbound leave out the default zone d? */
static int
default_off(const struct conf *c, const char *d)
{
	size_t i;

	for (i = 0; i < c->nzone; i++)
		if (text_casecmp(c->zone[i].name, d) == 0)
			return 1;
	return 0;
}

const char *
conf_rec_zone(const struct conf *c, const struct conf_rec *r)
{
	const char *d = conf_default_zone(c, r->name);
	const char *z = r->zone >= 0 ? c->zone[r->zone].name : NULL;

	if (z == NULL || (d != NULL && strlen(d) > strlen(z)))
		return d;
	return z;
}

const char *
conf_default_zone(const struct conf *c, const char *name)
{
	size_t i;

	for (i = 0; i < NELEM(default_zones); i++)
		if (text_name_in(name, default_zones[i]) &&
		    !default_off(c, default_zones[i]))
			return default_zones[i];
	if (c->unblock_lan_zones)
		return NULL;
	for (i = 0; i < NELEM(as112_zones); i++)
		if (text_name_in(name, as112_zones[i]) &&
		    !default_off(c, as112_zones[i]))
			return as112_zones[i];
	return NULL;
}

/* The closest real local-zone above each record. */
static void
find_zones(struct conf *c)
{
	size_t i, j;

	for (i = 0; i < c->nrec; i++) {
		struct conf_rec *r = &c->rec[i];
		size_t best = 0;

		r->zone = -1;
		for (j = 0; j < c->nzone; j++) {
			const struct conf_zone *z = &c->zone[j];

			if (!conf_zone_real(z) || !text_name_in(r->name,
			    z->name))
				continue;
			if (r->zone == -1 || strlen(z->name) > best) {
				r->zone = (ptrdiff_t)j;
				best = strlen(z->name);
			}
		}
	}
}

int
conf_parse(const char *buf, size_t len, struct conf *c)
{
	struct lex lx;
	size_t i;

	memset(&lx, 0, sizeof(lx));
	lx.buf = buf;
	lx.len = len;
	lx.line = 1;
	lx.c = c;
	c->nlines = 1;
	for (i = 0; i < len; i++)
		if (buf[i] == '\n')
			c->nlines++;

	while (skip_space(&lx) == 0) {
		size_t start = lx.off, end = scan_word(&lx, lx.off, 1);
		struct arg w;
		const struct keyword *k;
		char shown_buf[CONF_NAME_MAX + 1];

		w.s = buf + start;
		w.len = end - start;
		if (w.len == 0) {
			char ch = buf[lx.off];

			if (ch == '"')
				problem(c, lx.line, "stray '\"'");
			else
				problem(c, lx.line, "stray \"%c\"", ch);
			lx.off++;
			continue;
		}
		lx.off = end;
		if (end >= len || buf[end] != ':') {
			problem(c, lx.line, "\"%s\" is not a keyword: a "
			    "keyword ends in \":\"", shown(&w, shown_buf,
			    sizeof(shown_buf)));
			continue;
		}
		lx.off++;
		if (word_is(&w, "include") || word_is(&w, "include-toplevel")) {
			read_include(&lx, lx.line, start,
			    word_is(&w, "include-toplevel"));
			if (lx.oom) {
				find_zones(c);
				errno = ENOMEM;
				return -1;
			}
			continue;
		}
		if ((k = keyword_find(w.s, w.len)) == NULL) {
			problem(c, lx.line, "\"%s:\" is not a keyword of "
			    "unbound.conf", shown(&w, shown_buf,
			    sizeof(shown_buf)));
			continue;
		}
		statement(&lx, k, start, lx.line);
		if (lx.oom) {
			find_zones(c);
			errno = ENOMEM;
			return -1;
		}
	}
	find_zones(c);
	return 0;
}

void
conf_free(struct conf *c)
{
	free(c->zone);
	free(c->rec);
	free(c->stmt);
	free(c->net);
	free(c->iface);
	free(c->incl);
	c->incl = NULL;
	c->nincl = c->incl_cap = 0;
	c->net = NULL;
	c->iface = NULL;
	c->nnet = c->net_cap = c->niface = c->iface_cap = 0;
	c->stmt = NULL;
	c->nstmt = c->stmt_cap = 0;
	c->zone = NULL;
	c->rec = NULL;
	c->nzone = c->nrec = 0;
	c->zone_cap = c->rec_cap = 0;
}

void
conf_add_problem(struct conf *c, size_t line, const char *fmt, ...)
{
	struct conf_problem p;
	va_list ap;
	size_t i;

	c->problems_total++;
	p.line = line;
	va_start(ap, fmt);
	vsnprintf(p.msg, sizeof(p.msg), fmt, ap);
	va_end(ap);
	/* After every stored problem on the same line or before it. */
	for (i = c->nproblems; i > 0 && c->problems[i - 1].line > line; i--)
		;
	if (i == CONF_PROBLEMS_MAX)
		return;
	if (c->nproblems == CONF_PROBLEMS_MAX)
		c->nproblems--;		/* the last one makes room */
	memmove(&c->problems[i + 1], &c->problems[i],
	    (c->nproblems - i) * sizeof(c->problems[0]));
	c->problems[i] = p;
	c->nproblems++;
}

static int
copy_array(void **out, const void *in, size_t n, size_t size)
{
	*out = NULL;
	if (n == 0)
		return 0;
	if ((*out = calloc(n, size)) == NULL)
		return -1;
	memcpy(*out, in, n * size);
	return 0;
}

int
conf_merge(const struct conf *main, const char *main_name,
    const struct conf *imp, const char *imp_name, struct conf *out)
{
	size_t i;

	if (copy_array((void **)&out->zone, main->zone, main->nzone,
	    sizeof(*main->zone)) == -1 ||
	    copy_array((void **)&out->net, main->net, main->nnet,
	    sizeof(*main->net)) == -1 ||
	    copy_array((void **)&out->iface, main->iface, main->niface,
	    sizeof(*main->iface)) == -1)
		return -1;
	out->nzone = out->zone_cap = main->nzone;
	out->nnet = out->net_cap = main->nnet;
	out->niface = out->iface_cap = main->niface;
	out->nrec = main->nrec + imp->nrec;
	if (out->nrec > 0) {
		if ((out->rec = calloc(out->nrec, sizeof(*out->rec))) == NULL)
			return -1;
		memcpy(out->rec, main->rec, main->nrec * sizeof(*main->rec));
		memcpy(out->rec + main->nrec, imp->rec,
		    imp->nrec * sizeof(*imp->rec));
	}
	out->rec_cap = out->nrec;
	for (i = main->nrec; i < out->nrec; i++)
		out->rec[i].place.line += main->nlines;
	out->unblock_lan_zones = main->unblock_lan_zones;
	out->nlines = main->nlines + imp->nlines;
	out->import_after = main->nlines;
	out->import_name = imp_name;
	out->main_name = main_name;
	for (i = 0; i < main->nproblems; i++)
		conf_add_problem(out, main->problems[i].line, "%s",
		    main->problems[i].msg);
	for (i = 0; i < imp->nproblems; i++)
		conf_add_problem(out, imp->problems[i].line + main->nlines,
		    "%s", imp->problems[i].msg);
	out->problems_total = main->problems_total + imp->problems_total;
	find_zones(out);
	return 0;
}

int
conf_line_imported(const struct conf *c, size_t line)
{
	return c->import_after > 0 && line > c->import_after;
}

void
conf_where(const struct conf *c, size_t line, char *buf, size_t size)
{
	if (conf_line_imported(c, line))
		snprintf(buf, size, "line %zu of %s", line - c->import_after,
		    c->import_name);
	else if (c->import_after > 0)
		snprintf(buf, size, "line %zu of %s", line, c->main_name);
	else
		snprintf(buf, size, "line %zu", line);
}
