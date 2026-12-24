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
 * imported.c: the file "unboundtool import" writes, and what goes in it.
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

#include "compat.h"
#include "add.h"
#include "conf.h"
#include "imported.h"
#include "text.h"
#include "mem.h"

#define CHECK_PREFIX	"# check "
#define SHOW_MAX	(CONF_NAME_MAX + 1)

static const char header[] =
    IMPORTED_FIRST_LINE "  Do not change it here: the next import\n"
    "# replaces it.  Change the hosts where they come from, then import\n"
    "# them again, such as: dhcptool export hosts | doas unboundtool import\n";

/* FNV-1a, 64 bits. */
static uint64_t
fnv(const char *s, size_t n)
{
	uint64_t h = 14695981039346656037ULL;
	size_t i;

	for (i = 0; i < n; i++) {
		h ^= (unsigned char)s[i];
		h *= 1099511628211ULL;
	}
	return h;
}

int
imported_is_ours(const char *text, size_t len)
{
	size_t n = strlen(IMPORTED_FIRST_LINE);

	return len >= n && memcmp(text, IMPORTED_FIRST_LINE, n) == 0;
}

int
imported_intact(const char *text, size_t len)
{
	size_t off = 0, n = strlen(CHECK_PREFIX);
	char want[32];

	if (!imported_is_ours(text, len))
		return 0;
	/* The comment lines at the top; the checksum is the last of them. */
	while (off < len && text[off] == '#') {
		const char *nl = memchr(text + off, '\n', len - off);
		size_t end = nl ? (size_t)(nl - text) + 1 : len;

		if (end - off > n && memcmp(text + off, CHECK_PREFIX, n) == 0) {
			snprintf(want, sizeof(want), "%016llx\n",
			    (unsigned long long)fnv(text + end, len - end));
			return end - off - n == strlen(want) &&
			    memcmp(text + off + n, want, strlen(want)) == 0 &&
			    (end == len || text[end] != '#');
		}
		off = end;
	}
	return 0;
}

static void in_problem(struct imported_input *, size_t, const char *, ...)
#if defined(__GNUC__) || defined(__clang__)
    __attribute__((format(printf, 3, 4)))
#endif
    ;

static void
in_problem(struct imported_input *in, size_t line, const char *fmt, ...)
{
	va_list ap;

	in->problems_total++;
	if (in->nproblems == CONF_PROBLEMS_MAX)
		return;
	in->problems[in->nproblems].line = line;
	va_start(ap, fmt);
	vsnprintf(in->problems[in->nproblems].msg,
	    sizeof(in->problems[0].msg), fmt, ap);
	va_end(ap);
	in->nproblems++;
}

static int
blank(int ch)
{
	return ch == ' ' || ch == '\t' || ch == '\r';
}

int
imported_read_hosts(const char *text, size_t len, struct imported_input *in)
{
	size_t off = 0, line = 0;

	while (off < len) {
		const char *nl = memchr(text + off, '\n', len - off);
		size_t end = nl ? (size_t)(nl - text) : len, i, nf = 0;
		const char *f[3];
		size_t fl[3];
		char addr[64], shown[SHOW_MAX];
		uint32_t ip;

		line++;
		for (i = off; i < end && text[i] != '#'; ) {
			size_t s;

			while (i < end && blank((unsigned char)text[i]))
				i++;
			if (i == end || text[i] == '#')
				break;
			s = i;
			while (i < end && !blank((unsigned char)text[i]) &&
			    text[i] != '#')
				i++;
			if (nf < 3) {
				f[nf] = text + s;
				fl[nf] = i - s;
			}
			nf++;
		}
		off = end + 1;
		if (nf == 0)
			continue;
		if (fl[0] < sizeof(addr)) {
			memcpy(addr, f[0], fl[0]);
			addr[fl[0]] = '\0';
		} else
			addr[0] = '\0';
		if (memchr(f[0], ':', fl[0]) != NULL) {
			in->ipv6++;
			continue;
		}
		if (memchr(f[0], '\0', fl[0]) != NULL ||
		    text_parse_ip(addr, &ip) == -1) {
			text_vis(shown, sizeof(shown), addr[0] ? addr : "...");
			in_problem(in, line, "\"%s\" is not an IPv4 address",
			    shown);
			continue;
		}
		if (nf == 1) {
			in_problem(in, line, "%s has no name", addr);
			continue;
		}
		if (nf > 2) {
			in_problem(in, line, "%s has more than one name: "
			    "aliases are not imported", addr);
			continue;
		}
		if (fl[1] > CONF_NAME_MAX + 1 ||
		    memchr(f[1], '\0', fl[1]) != NULL) {
			in_problem(in, line, "the name of %s is longer than a "
			    "DNS name", addr);
			continue;
		}
		if (mem_grow(&in->v, &in->cap, in->n, sizeof(*in->v),
		    64) == -1)
			return -1;
		memcpy(in->v[in->n].name, f[1], fl[1]);
		in->v[in->n].name[fl[1]] = '\0';
		in->v[in->n].ip = ip;
		in->v[in->n].line = line;
		in->n++;
	}
	return 0;
}

void
imported_input_free(struct imported_input *in)
{
	free(in->v);
	in->v = NULL;
	in->n = in->cap = 0;
}

/*
 * The full name for n in zone z, as add takes an answer: "pi" and
 * "pi.home.arpa" in home.arpa are both "pi.home.arpa".  0, or -1 with why.
 */
static int
full_name(const struct conf *c, const struct conf_zone *z, const char *n,
    char *full, size_t size, char *why, size_t whysz)
{
	char a[CONF_NAME_MAX + 2], shown[SHOW_MAX];
	const char *at, *type;
	size_t len = strlen(n);
	int absolute = 0;

	text_vis(shown, sizeof(shown), n);
	snprintf(a, sizeof(a), "%s", n);
	if (len > 1 && a[len - 1] == '.') {
		a[--len] = '\0';
		absolute = 1;
	}
	if (text_name_in(a, z->name))
		snprintf(full, size, "%s", a);
	else if (absolute) {
		snprintf(why, whysz, "%s is not in %s", shown, z->name);
		return -1;
	} else if (len + 1 + strlen(z->name) > CONF_NAME_MAX) {
		snprintf(why, whysz, "%s.%s is longer than a DNS name", shown,
		    z->name);
		return -1;
	} else
		snprintf(full, size, "%s.%s", a, z->name);
	if (!text_host_name_ok(full)) {
		snprintf(why, whysz, "\"%s\" is not a host name: letters, "
		    "digits and \"-\" between the dots", shown);
		return -1;
	}
	at = conf_name_zone(c, full, &type);
	if (at == NULL || text_casecmp(at, z->name) != 0) {
		snprintf(why, whysz, "%s would be in %s %s, not in %s", full,
		    at == NULL ? "no zone" : "zone", at == NULL ? "" : at,
		    z->name);
		return -1;
	}
	return 0;
}

static int
by_address(const void *a, const void *b)
{
	const struct imported_entry *x = a, *y = b;
	int r;

	if (x->left_out != y->left_out)
		return x->left_out ? 1 : -1;
	if (x->e.ip != y->e.ip)
		return x->e.ip < y->e.ip ? -1 : 1;
	if ((r = text_name_cmp(x->e.name, y->e.name)) != 0)
		return r;
	return x->line < y->line ? -1 : x->line > y->line;
}

static int
is_type(const struct conf_rec *r, const char *type)
{
	return r->kind == CONF_LOCAL_DATA && strcmp(r->type, type) == 0;
}

/* Does main give the name another address, or a CNAME?  Why, if so. */
static int
taken_elsewhere(const struct conf *c, struct imported_entry *x)
{
	const struct conf_rec *other = NULL;
	char ip[TEXT_IP_BUFSZ];
	size_t i;

	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];

		if (text_casecmp(r->name, x->e.name) != 0)
			continue;
		if (is_type(r, "CNAME")) {
			snprintf(x->why, sizeof(x->why), "it is a CNAME in the "
			    "file (line %zu)", r->place.line);
			return 1;
		}
		if (is_type(r, "A") && r->has_ip) {
			if (r->ip == x->e.ip) {
				if (x->dup == NULL)
					x->dup = r;
			} else if (other == NULL)
				other = r;
		}
	}
	if (other != NULL && x->dup == NULL) {
		text_format_ip(other->ip, ip, sizeof(ip));
		snprintf(x->why, sizeof(x->why), "the file gives it %s (line "
		    "%zu)", ip, other->place.line);
		return 1;
	}
	return 0;
}

int
imported_plan(const struct conf *main, size_t zone, uint32_t ttl,
    int has_ttl, const struct imported_input *in, struct imported_plan *out)
{
	const struct conf_zone *z = &main->zone[zone];
	size_t i, j;

	if (in->n > 0 && (out->v = calloc(in->n, sizeof(*out->v))) == NULL)
		return -1;
	for (i = 0; i < in->n; i++) {
		struct imported_entry *x = &out->v[out->n];
		int repeat = 0;

		memset(x, 0, sizeof(*x));
		x->line = in->v[i].line;
		x->e.zone = zone;
		x->e.ip = in->v[i].ip;
		x->e.ttl = ttl;
		x->e.has_ttl = has_ttl;
		if (full_name(main, z, in->v[i].name, x->e.name,
		    sizeof(x->e.name), x->why, sizeof(x->why)) == -1) {
			text_vis(x->e.name, sizeof(x->e.name), in->v[i].name);
			x->left_out = 1;
		} else if (taken_elsewhere(main, x))
			x->left_out = 1;
		/* The same name and address twice: once. */
		for (j = 0; j < out->n && !x->left_out; j++)
			if (!out->v[j].left_out && out->v[j].e.ip == x->e.ip &&
			    text_casecmp(out->v[j].e.name, x->e.name) == 0)
				repeat = 1;
		if (repeat) {
			out->repeats++;
			continue;
		}
		out->n++;
	}

	/* The reverse records: one an address, where one can go. */
	for (i = 0; i < out->n; i++) {
		struct imported_entry *x = &out->v[i];
		char ip[TEXT_IP_BUFSZ];
		int first = 1;

		if (x->left_out)
			continue;
		text_format_ip(x->e.ip, ip, sizeof(ip));
		for (j = 0; j < i && first; j++)
			if (!out->v[j].left_out && out->v[j].e.ip == x->e.ip) {
				first = 0;
				snprintf(x->why, sizeof(x->why), "the reverse "
				    "record for %s names %s", ip,
				    out->v[j].e.name);
			}
		if (!first)
			continue;
		if (conf_reverse_zone(main, x->e.ip) == NULL) {
			snprintf(x->why, sizeof(x->why), "no zone would answer "
			    "a reverse record for %s", ip);
			continue;
		}
		x->e.ptr = 1;
		for (j = 0; j < main->nrec; j++) {
			const struct conf_rec *r = &main->rec[j];

			if (r->kind == CONF_LOCAL_DATA_PTR && r->has_ip &&
			    r->ip == x->e.ip &&
			    text_casecmp(r->data, x->e.name) != 0) {
				x->e.ptr = 0;
				snprintf(x->why, sizeof(x->why), "the file's "
				    "reverse record for %s names %s (line %zu)",
				    ip, r->data, r->place.line);
				break;
			}
		}
	}

	for (i = 0; i < out->n; i++) {
		if (out->v[i].left_out)
			out->left++;
		else
			out->written++;
	}
	if (out->n > 1)
		qsort(out->v, out->n, sizeof(*out->v), by_address);
	return 0;
}

void
imported_plan_free(struct imported_plan *p)
{
	free(p->v);
	p->v = NULL;
	p->n = p->written = p->left = p->repeats = 0;
}

static int
put(char **buf, size_t *len, size_t *cap, const char *s)
{
	size_t n = strlen(s);

	if (mem_room(buf, cap, *len, n) == -1)
		return -1;
	memcpy(*buf + *len, s, n + 1);
	*len += n;
	return 0;
}

char *
imported_build(const struct imported_plan *p, size_t *len)
{
	char *body = NULL, *out = NULL, line[ADD_LINE_MAX + 2], sum[64];
	size_t blen = 0, bcap = 0, olen = 0, ocap = 0, i;

	if (put(&body, &blen, &bcap, "server:\n") == -1)
		goto fail;
	for (i = 0; i < p->n; i++) {
		const struct imported_entry *x = &p->v[i];

		if (x->left_out)
			continue;
		add_line_a(&x->e, "\t", line, sizeof(line));
		if (strlcat(line, "\n", sizeof(line)) >= sizeof(line))
			goto fail;
		if (put(&body, &blen, &bcap, line) == -1)
			goto fail;
		if (!x->e.ptr)
			continue;
		add_line_ptr(&x->e, "\t", line, sizeof(line));
		if (strlcat(line, "\n", sizeof(line)) >= sizeof(line))
			goto fail;
		if (put(&body, &blen, &bcap, line) == -1)
			goto fail;
	}
	snprintf(sum, sizeof(sum), CHECK_PREFIX "%016llx\n",
	    (unsigned long long)fnv(body, blen));
	if (put(&out, &olen, &ocap, header) == -1 ||
	    put(&out, &olen, &ocap, sum) == -1 ||
	    put(&out, &olen, &ocap, body) == -1)
		goto fail;
	free(body);
	*len = olen;
	return out;
fail:
	free(body);
	free(out);
	return NULL;
}

const struct conf_rec *
imported_find_name(const struct conf *imp, const char *name)
{
	size_t i;

	for (i = 0; i < imp->nrec; i++)
		if (imp->rec[i].kind == CONF_LOCAL_DATA &&
		    text_casecmp(imp->rec[i].name, name) == 0)
			return &imp->rec[i];
	return NULL;
}

const struct conf_rec *
imported_find_ip(const struct conf *imp, uint32_t ip)
{
	size_t i;

	for (i = 0; i < imp->nrec; i++) {
		const struct conf_rec *r = &imp->rec[i];

		if (r->has_ip && r->ip == ip && (strcmp(r->type, "A") == 0 ||
		    r->kind == CONF_LOCAL_DATA_PTR))
			return r;
	}
	return NULL;
}

void
imported_file_free(struct imported_file *imp)
{
	if (imp->conf != NULL) {
		conf_free(imp->conf);
		free(imp->conf);
	}
	free(imp->text);
	memset(imp, 0, sizeof(*imp));
}

void
imported_why(char *buf, size_t size, const char *what,
    const struct imported_file *imp, const struct conf_rec *r)
{
	char shown[CONF_NAME_MAX + 1];

	text_vis(shown, sizeof(shown), what);
	snprintf(buf, size, "%s is in %s (line %zu), which unboundtool import "
	    "writes: change it where the hosts come from, then import them "
	    "again", shown, imp->path, r->place.line);
}
