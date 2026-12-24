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
 * add.c: what "unboundtool add" needs, apart from asking.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
#include "conf.h"
#include "text.h"

/* Zone types whose local data unbound answers with. */
static const char *const data_types[] = {
	"static", "transparent", "typetransparent", "deny", "refuse",
	"inform", "inform_deny",
};

#define NELEM(a)	(sizeof(a) / sizeof((a)[0]))

static int
reverse_zone(const char *name)
{
	return text_name_in(name, "in-addr.arpa") ||
	    text_name_in(name, "ip6.arpa");
}

size_t
add_zones(const struct conf *c, size_t *out, size_t max)
{
	size_t i, j, k, n = 0;

	for (i = 0; i < c->nzone; i++) {
		const struct conf_zone *z = &c->zone[i];
		int ok = 0;

		if (!conf_zone_real(z) || reverse_zone(z->name))
			continue;
		for (k = 0; k < NELEM(data_types); k++)
			ok |= strcmp(z->type, data_types[k]) == 0;
		/* Given twice, unbound keeps the first. */
		for (j = 0; j < i; j++)
			if (conf_zone_real(&c->zone[j]) &&
			    text_casecmp(c->zone[j].name, z->name) == 0)
				ok = 0;
		if (ok) {
			if (n < max)
				out[n] = i;
			n++;
		}
	}
	return n;
}

static size_t
count_a(const struct conf *c, size_t zone)
{
	size_t i, n = 0;

	for (i = 0; i < c->nrec; i++)
		if (c->rec[i].zone == (ptrdiff_t)zone &&
		    strcmp(c->rec[i].type, "A") == 0)
			n++;
	return n;
}

size_t
add_default_zone(const struct conf *c, const size_t *zones, size_t n)
{
	size_t i, best = 0, most = 0;

	for (i = 0; i < n; i++) {
		size_t k = count_a(c, zones[i]);

		if (i == 0 || k > most) {
			best = zones[i];
			most = k;
		}
	}
	return best;
}

int
add_check_zone(const struct conf *c, const size_t *zones, size_t n,
    const char *answer, size_t *zone, char *why, size_t whysz)
{
	char name[CONF_NAME_MAX + 2];
	size_t i, k, len = strlen(answer);

	if (len > 0 && strspn(answer, "0123456789") == len) {
		if ((k = text_number(answer, n)) != 0) {
			*zone = zones[k - 1];
			return 0;
		}
	} else if (len > 0 && len < sizeof(name)) {
		memcpy(name, answer, len + 1);
		if (len > 1 && name[len - 1] == '.')
			name[len - 1] = '\0';
		for (i = 0; i < n; i++)
			if (text_casecmp(c->zone[zones[i]].name, name) == 0) {
				*zone = zones[i];
				return 0;
			}
	}
	snprintf(why, whysz, "give the number or the name of a zone above");
	return -1;
}

/* The closest real local-zone above name, or -1. */
static ptrdiff_t
closest_zone(const struct conf *c, const char *name)
{
	ptrdiff_t best = -1;
	size_t i;

	for (i = 0; i < c->nzone; i++)
		if (conf_zone_real(&c->zone[i]) &&
		    text_name_in(name, c->zone[i].name) && (best == -1 ||
		    strlen(c->zone[i].name) > strlen(c->zone[best].name)))
			best = (ptrdiff_t)i;
	return best;
}

int
add_check_name(const struct conf *c, size_t zone, const char *answer,
    char *full, size_t fullsz, char *why, size_t whysz)
{
	const struct conf_zone *z = &c->zone[zone];
	char a[CONF_NAME_MAX + 2], shown[CONF_NAME_MAX + 1];
	size_t i, n = strlen(answer);
	ptrdiff_t at;
	int absolute = 0;

	text_vis(shown, sizeof(shown), answer);
	if (n == 0) {
		snprintf(why, whysz, "a name is needed");
		return -1;
	}
	if (n >= sizeof(a)) {
		snprintf(why, whysz, "longer than a DNS name");
		return -1;
	}
	memcpy(a, answer, n + 1);
	if (n > 1 && a[n - 1] == '.') {
		a[--n] = '\0';
		absolute = 1;
	}
	if (text_name_in(a, z->name))
		snprintf(full, fullsz, "%s", a);
	else if (absolute) {
		snprintf(why, whysz, "%s is not in %s", shown, z->name);
		return -1;
	} else if (n + 1 + strlen(z->name) > CONF_NAME_MAX ||
	    n + 1 + strlen(z->name) >= fullsz) {
		snprintf(why, whysz, "%s.%s is longer than a DNS name", shown,
		    z->name);
		return -1;
	} else
		snprintf(full, fullsz, "%s.%s", a, z->name);
	if (!text_host_name_ok(full)) {
		snprintf(why, whysz, "\"%s\" is not a host name: use letters, "
		    "digits and \"-\" between the dots", shown);
		return -1;
	}
	for (i = 0; i < c->nrec; i++)
		if (text_casecmp(c->rec[i].name, full) == 0) {
			snprintf(why, whysz, "%s is already in the file "
			    "(line %zu)", full, c->rec[i].place.line);
			return -1;
		}
	at = closest_zone(c, full);
	if (at != (ptrdiff_t)zone && at >= 0) {
		snprintf(why, whysz, "%s would be in local-zone %s (line %zu), "
		    "not in %s", full, c->zone[at].name,
		    c->zone[at].place.line, z->name);
		return -1;
	}
	return 0;
}

int
add_check_ip(const struct conf *c, const char *answer, uint32_t *ip,
    char *why, size_t whysz)
{
	char shown[64], a[TEXT_IP_BUFSZ];
	size_t i;

	if (text_parse_ip(answer, ip) == -1) {
		text_vis(shown, sizeof(shown), answer);
		snprintf(why, whysz, "\"%s\" is not an IPv4 address, such as "
		    "192.168.1.20", shown);
		return -1;
	}
	text_format_ip(*ip, a, sizeof(a));
	if (!text_host_ip(*ip)) {
		snprintf(why, whysz, "%s is not an address for a host", a);
		return -1;
	}
	for (i = 0; i < c->nrec; i++)
		if (strcmp(c->rec[i].type, "A") == 0 && c->rec[i].ip == *ip) {
			snprintf(why, whysz, "%s has it already (line %zu)",
			    c->rec[i].name, c->rec[i].place.line);
			return -1;
		}
	return 0;
}

const struct conf_rec *
add_reverse_of(const struct conf *c, uint32_t ip)
{
	size_t i;

	for (i = 0; i < c->nrec; i++)
		if (strcmp(c->rec[i].type, "PTR") == 0 && c->rec[i].has_ip &&
		    c->rec[i].ip == ip)
			return &c->rec[i];
	return NULL;
}

int
add_default_ttl(const struct conf *c, size_t zone, uint32_t *ttl,
    int *has_ttl)
{
	size_t i, j, best = 0;
	int found = 0;

	/* Few records per zone: counting each against all is enough. */
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		size_t n = 0;

		if (r->zone != (ptrdiff_t)zone)
			continue;
		for (j = 0; j < c->nrec; j++)
			if (c->rec[j].zone == (ptrdiff_t)zone &&
			    c->rec[j].has_ttl == r->has_ttl &&
			    c->rec[j].ttl == r->ttl)
				n++;
		if (!found || n > best) {
			best = n;
			*ttl = r->ttl;
			*has_ttl = r->has_ttl;
			found = 1;
		}
	}
	return found ? 0 : -1;
}

int
add_check_ttl(const char *answer, uint32_t *ttl, int *has_ttl, char *why,
    size_t whysz)
{
	char shown[64];

	if (strcmp(answer, "-") == 0) {
		*has_ttl = 0;
		*ttl = CONF_DEFAULT_TTL;
		return 0;
	}
	if (conf_parse_ttl(answer, ttl) == 0 && *ttl <= 2147483647) {
		*has_ttl = 1;
		return 0;
	}
	text_vis(shown, sizeof(shown), answer);
	snprintf(why, whysz, "\"%s\" is not a TTL: give seconds, such as "
	    "3600, or - for none", shown);
	return -1;
}

static size_t
line_start(const char *text, size_t off)
{
	while (off > 0 && text[off - 1] != '\n')
		off--;
	return off;
}

/* The spot just after the line where a statement ends. */
static void
after_line(const char *text, size_t len, size_t end, struct add_spot *s)
{
	const char *nl = end < len ? memchr(text + end, '\n', len - end) : NULL;

	s->newline_first = 0;
	if (nl != NULL)
		s->off = (size_t)(nl - text) + 1;
	else {
		s->off = len;
		s->newline_first = len > 0 && text[len - 1] != '\n';
	}
}

static void
spot_after(const char *text, size_t len, const struct conf_rec *r,
    struct add_spot *s)
{
	after_line(text, len, r->place.end_off, s);
	s->after = r;
	s->before = NULL;
}

static void
spot_before(const char *text, size_t len, const struct conf_rec *r,
    struct add_spot *s)
{
	if (!r->place.first) {
		spot_after(text, len, r, s);
		return;
	}
	s->off = line_start(text, r->place.start_off);
	s->newline_first = 0;
	s->after = NULL;
	s->before = r;
}

static void
set_indent(struct add_spot *s, const char *indent)
{
	snprintf(s->indent, sizeof(s->indent), "%s", indent);
}

/* A reverse record for r's address starting on the line at off. */
static const struct conf_rec *
ptr_at(const char *text, const struct conf *c, uint32_t ip, size_t off)
{
	size_t i;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *p = &c->rec[i];

		if (p->kind == CONF_LOCAL_DATA_PTR && p->has_ip &&
		    p->ip == ip && p->place.first &&
		    line_start(text, p->place.start_off) == off)
			return p;
	}
	return NULL;
}

/* The indent of the first record of the file that starts its line. */
static const char *
any_indent(const struct conf *c, const struct conf_zone *z, char *buf,
    size_t size)
{
	size_t i;

	for (i = 0; i < c->nrec; i++)
		if (c->rec[i].place.first)
			return c->rec[i].place.indent;
	snprintf(buf, size, "%s\t", z->place.indent);
	return buf;
}

static void
place_a(const char *text, size_t len, const struct conf *c,
    const struct add_entry *e, struct add_spot *s)
{
	const struct conf_zone *z = &c->zone[e->zone];
	const struct conf_rec *lower = NULL, *lowest = NULL, *last = NULL, *p;
	char buf[CONF_INDENT_MAX + 1];
	size_t i;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (r->kind != CONF_LOCAL_DATA || r->zone != (ptrdiff_t)e->zone)
			continue;
		last = r;
		if (strcmp(r->type, "A") != 0)
			continue;
		if (r->ip < e->ip && (lower == NULL || r->ip >= lower->ip))
			lower = r;
		if (lowest == NULL || r->ip < lowest->ip)
			lowest = r;
	}
	if (lower != NULL) {
		spot_after(text, len, lower, s);
		/* Its reverse record stays with it. */
		while (!s->newline_first &&
		    (p = ptr_at(text, c, lower->ip, s->off)) != NULL)
			after_line(text, len, p->place.end_off, s);
		set_indent(s, lower->place.first ? lower->place.indent :
		    any_indent(c, z, buf, sizeof(buf)));
	} else if (lowest != NULL) {
		spot_before(text, len, lowest, s);
		set_indent(s, lowest->place.first ? lowest->place.indent :
		    any_indent(c, z, buf, sizeof(buf)));
	} else if (last != NULL) {
		spot_after(text, len, last, s);
		set_indent(s, last->place.first ? last->place.indent :
		    any_indent(c, z, buf, sizeof(buf)));
	} else {
		after_line(text, len, z->place.end_off, s);
		s->after = s->before = NULL;
		set_indent(s, any_indent(c, z, buf, sizeof(buf)));
	}
}

/*
 * Is a reverse record on the line just below an A record for its address?
 * Records marked in gone (if not NULL) do not count.
 */
static int
paired(const struct conf *c, const struct conf_rec *p,
    const unsigned char *gone)
{
	size_t i;

	if (!p->place.first || p->place.line < 2)
		return 0;
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if ((gone == NULL || !gone[i]) && strcmp(r->type, "A") == 0 &&
		    r->ip == p->ip && r->place.line + 1 == p->place.line)
			return 1;
	}
	return 0;
}

/*
 * If the file keeps its reverse records apart from the A records: 1, with
 * s set to where the one for ip goes among them, in address order.  0 if
 * it keeps them on the line below their A records, or has none.  Records
 * marked in gone (if not NULL) do not count.
 */
static int
ptr_apart(const char *text, size_t len, const struct conf *c, uint32_t ip,
    const char *indent, const unsigned char *gone, struct add_spot *s)
{
	const struct conf_rec *lower = NULL, *lowest = NULL;
	size_t i, nptr = 0;
	int together = 0;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (r->kind != CONF_LOCAL_DATA_PTR || !r->has_ip ||
		    (gone != NULL && gone[i]))
			continue;
		nptr++;
		together |= paired(c, r, gone);
		if (r->ip < ip && (lower == NULL || r->ip >= lower->ip))
			lower = r;
		if (lowest == NULL || r->ip < lowest->ip)
			lowest = r;
	}
	if (nptr == 0 || together)
		return 0;
	if (lower != NULL) {
		spot_after(text, len, lower, s);
		set_indent(s, lower->place.first ? lower->place.indent :
		    indent);
	} else {
		spot_before(text, len, lowest, s);
		set_indent(s, lowest->place.first ? lowest->place.indent :
		    indent);
	}
	return 1;
}

void
add_find_place(const char *text, size_t len, const struct conf *c,
    const struct add_entry *e, struct add_place *p)
{
	memset(p, 0, sizeof(*p));
	place_a(text, len, c, e, &p->a);
	if (!e->ptr || !ptr_apart(text, len, c, e->ip, p->a.indent, NULL,
	    &p->ptr))
		return;
	/* The same spot: one block, the A record first. */
	p->ptr_apart = p->ptr.off != p->a.off;
}

void
add_find_ptr_spot(const char *text, size_t len, const struct conf *c,
    const struct conf_rec *a, const unsigned char *gone, struct add_spot *s)
{
	char buf[CONF_INDENT_MAX + 1];
	const char *indent;

	memset(s, 0, sizeof(*s));
	if (a->place.first)
		indent = a->place.indent;
	else if (a->zone >= 0)
		indent = any_indent(c, &c->zone[a->zone], buf, sizeof(buf));
	else
		indent = "\t";
	if (ptr_apart(text, len, c, a->ip, indent, gone, s))
		return;
	spot_after(text, len, a, s);
	set_indent(s, indent);
}

void
add_line_a(const struct add_entry *e, const char *indent, char *buf,
    size_t size)
{
	char ip[TEXT_IP_BUFSZ], ttl[16] = "";

	text_format_ip(e->ip, ip, sizeof(ip));
	if (e->has_ttl)
		snprintf(ttl, sizeof(ttl), " %lu", (unsigned long)e->ttl);
	snprintf(buf, size, "%slocal-data: \"%s%s A %s\"", indent, e->name,
	    ttl, ip);
}

void
add_line_ptr(const struct add_entry *e, const char *indent, char *buf,
    size_t size)
{
	char ip[TEXT_IP_BUFSZ], ttl[16] = "";

	text_format_ip(e->ip, ip, sizeof(ip));
	if (e->has_ttl)
		snprintf(ttl, sizeof(ttl), " %lu", (unsigned long)e->ttl);
	snprintf(buf, size, "%slocal-data-ptr: \"%s%s %s\"", indent, ip, ttl,
	    e->name);
}

/* Add s to buf, which holds *w bytes; cut to fit, always terminated. */
static void
append(char *buf, size_t size, size_t *w, const char *s)
{
	size_t n = strlen(s);

	if (n > size - 1 - *w)
		n = size - 1 - *w;
	memcpy(buf + *w, s, n);
	*w += n;
	buf[*w] = '\0';
}

char *
add_insert(const char *text, size_t len, const struct add_entry *e,
    const struct add_place *p, size_t *outlen)
{
	char a[2 * ADD_LINE_MAX + 4], b[ADD_LINE_MAX + 2], line[ADD_LINE_MAX];
	const char *first, *second = NULL;
	size_t off1, off2 = 0, w = 0, alen, blen = 0, cap;
	char *out;

	alen = 0;
	if (p->a.newline_first)
		append(a, sizeof(a), &alen, "\n");
	add_line_a(e, p->a.indent, line, sizeof(line));
	append(a, sizeof(a), &alen, line);
	append(a, sizeof(a), &alen, "\n");
	if (e->ptr && !p->ptr_apart) {
		add_line_ptr(e, p->a.indent, line, sizeof(line));
		append(a, sizeof(a), &alen, line);
		append(a, sizeof(a), &alen, "\n");
	}
	b[0] = '\0';
	if (e->ptr && p->ptr_apart) {
		if (p->ptr.newline_first)
			append(b, sizeof(b), &blen, "\n");
		add_line_ptr(e, p->ptr.indent, line, sizeof(line));
		append(b, sizeof(b), &blen, line);
		append(b, sizeof(b), &blen, "\n");
	}

	/* In text order; at the same spot, the A record first. */
	first = a;
	off1 = p->a.off;
	if (blen > 0) {
		second = b;
		off2 = p->ptr.off;
		if (off2 < off1) {
			first = b;
			second = a;
			off2 = off1;
			off1 = p->ptr.off;
		}
	}
	cap = len + alen + blen + 1;
	if ((out = malloc(cap)) == NULL)
		return NULL;
	memcpy(out, text, off1);
	w = off1;
	memcpy(out + w, first, strlen(first));
	w += strlen(first);
	if (second != NULL) {
		memcpy(out + w, text + off1, off2 - off1);
		w += off2 - off1;
		memcpy(out + w, second, strlen(second));
		w += strlen(second);
		memcpy(out + w, text + off2, len - off2);
		w += len - off2;
	} else {
		memcpy(out + w, text + off1, len - off1);
		w += len - off1;
	}
	out[w] = '\0';
	*outlen = w;
	return out;
}
