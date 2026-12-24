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
 * unboundtool remove: take a host, with its reverse records, out of
 * unbound.conf(5).
 *
 * The host is given by name or address, or chosen from a list.  The lines
 * that go are shown and asked about; the new file must hold every other
 * statement unchanged and in order, and pass unbound-checkconf, before it
 * replaces the old one, which is kept with the date in its name (save.c).
 * The last step offers to reload unbound.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "conf.h"
#include "imported.h"
#include "remove.h"
#include "save.h"
#include "text.h"
#include "unboundtool.h"

#define SHOW_MAX	(CONF_NAME_MAX + 1)

void
usage_remove(FILE *f)
{
	fputs("unboundtool remove [-Dy] [-f file] [name | address]\n", f);
}

static const char help_text[] =
    "\n"
    "Remove a host and its reverse record from an unbound.conf(5)\n"
    "file, chosen from a list if not given, then offer to reload\n"
    "unbound.\n"
    "\n"
    "  -D       do not test the new file with unbound-checkconf\n"
    "  -y       remove it without asking first\n"
    "  -f file  change file instead of " DEFAULT_CONF "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_remove(stdout);
	fputs(help_text, stdout);
}

static void
refused(const char *why)
{
	printf("  Not accepted: %s.\n", why);
}

static int
is_a(const struct conf_rec *r)
{
	return strcmp(r->type, "A") == 0;
}

/* Does the host have a reverse record that goes with it? */
static int
with_reverse(const struct conf *c, const struct conf_rec *h)
{
	const struct conf_rec *v[REMOVE_RECS_MAX];
	size_t i, n = remove_records(c, h, v, REMOVE_RECS_MAX);

	for (i = 0; i < n; i++)
		if (!is_a(v[i]))
			return 1;
	return 0;
}

/* One line of a list: number, name, address, line. */
static void
list_line(const struct conf *c, size_t k, const struct conf_rec *h)
{
	char name[SHOW_MAX], ip[TEXT_IP_BUFSZ];

	text_format_ip(h->ip, ip, sizeof(ip));
	if (is_a(h)) {
		text_vis(name, sizeof(name), h->name);
		printf("  %4zu  %-28s %-15s  line %zu%s\n", k, name, ip,
		    h->place.line, with_reverse(c, h) ?
		    ", with its reverse record" : "");
	} else {
		text_vis(name, sizeof(name), h->data);
		printf("  %4zu  %-28s %-15s  line %zu, a reverse record "
		    "alone\n", k, name, ip, h->place.line);
	}
}

static void
list_hosts(const struct conf *c, const struct conf_rec *const *v, size_t n)
{
	size_t i;

	printf("Hosts:\n\n");
	for (i = 0; i < n; i++)
		list_line(c, i + 1, v[i]);
	putchar('\n');
}

/*
 * The host to remove: given on the command line, or chosen from the list.
 * Several that answer to one name or address are listed to choose from.
 */
/*
 * Is the answer a host of import's file?  Why it is not removed, if so:
 * the file says where its hosts come from.
 */
static int
in_imported(const struct conf *c, const struct imported_file *imp,
    const char *a, char *why, size_t whysz)
{
	struct conf m;
	struct conf_rec r;
	const struct conf_rec **v;
	size_t n, hit, i;
	int found = 0;

	if (imp->conf == NULL || imp->conf->nrec == 0)
		return 0;
	/* With the file's zones, so that "pi" is "pi.home.arpa". */
	memset(&m, 0, sizeof(m));
	if (conf_merge(c, "", imp->conf, imp->path, &m) == -1 ||
	    (v = calloc(m.nrec, sizeof(*v))) == NULL)
		die("%s", strerror(errno));
	n = remove_hosts(&m, v, m.nrec);
	for (i = 0, hit = 0; i < n; i++)
		if (conf_line_imported(&m, v[i]->place.line))
			v[hit++] = v[i];
	if (remove_match(&m, v, hit, a, &i, 1) > 0) {
		r = *v[i];
		r.place.line -= m.import_after;
		imported_why(why, whysz, a, imp, &r);
		found = 1;
	}
	free(v);
	conf_free(&m);
	return found;
}

static const struct conf_rec *
pick_host(const struct conf *c, const struct conf_rec **v, size_t n,
    const char *given, const struct imported_file *imp)
{
	char why[ADD_WHY_LEN + CONF_PATH_MAX], shown[SHOW_MAX], q[64], *a;
	size_t *hit, nhit, k, i;
	int listed = 0;

	if ((hit = calloc(n, sizeof(*hit))) == NULL)
		die("%s", strerror(errno));
	a = (char *)(uintptr_t)given;
	for (;;) {
		if (a == NULL) {
			if (!listed) {
				list_hosts(c, v, n);
				listed = 1;
			}
			if ((a = ask("Which host: its number, name or address",
			    NULL)) == NULL)
				stopped();
		}
		/* Numbers only once the list is shown. */
		if (listed && (k = text_number(a, n)) > 0) {
			free(hit);
			return v[k - 1];
		}
		nhit = remove_match(c, v, n, a, hit, n);
		if (nhit == 1) {
			const struct conf_rec *h = v[hit[0]];

			free(hit);
			return h;
		}
		if (nhit > 1)
			break;
		text_vis(shown, sizeof(shown), a);
		if (listed && a[0] >= '0' && a[0] <= '9' &&
		    strspn(a, "0123456789") == strlen(a))
			snprintf(why, sizeof(why), "the list goes from 1 to "
			    "%zu", n);
		else if (!in_imported(c, imp, a, why, sizeof(why)))
			snprintf(why, sizeof(why), "no host in the file "
			    "answers to \"%s\"", shown);
		if (!listed) {
			list_hosts(c, v, n);
			listed = 1;
		}
		refused(why);
		a = NULL;
	}

	printf("More than one answers to it:\n\n");
	for (i = 0; i < nhit; i++)
		list_line(c, i + 1, v[hit[i]]);
	putchar('\n');
	snprintf(q, sizeof(q), "Which of them, 1 to %zu", nhit);
	for (;;) {
		if ((a = ask(q, NULL)) == NULL)
			stopped();
		if ((k = text_number(a, nhit)) > 0) {
			const struct conf_rec *h = v[hit[k - 1]];

			free(hit);
			return h;
		}
		refused("give the number at the start of a line above");
	}
}

/* n bytes of a line, tabs as blanks to the next multiple of 8. */
static void
expand_tabs(char *buf, size_t size, const char *s, size_t n)
{
	size_t i, w = 0;

	for (i = 0; i < n && w + 1 < size; i++) {
		if (s[i] != '\t') {
			buf[w++] = s[i];
			continue;
		}
		do
			buf[w++] = ' ';
		while (w % 8 != 0 && w + 1 < size);
	}
	buf[w] = '\0';
}

/* The lines of the old text that a span covers, with their numbers. */
static void
show_span(const char *text, size_t len, const struct remove_span *sp)
{
	char line[1024], part[1024];
	size_t off = sp->off, ln = sp->first_line, n;

	while (off > 0 && text[off - 1] != '\n')
		off--;
	for (; ln <= sp->last_line && off < len; ln++) {
		for (n = 0; off + n < len && text[off + n] != '\n'; n++)
			;
		expand_tabs(part, sizeof(part), text + off, n);
		text_vis(line, sizeof(line), part);
		printf("  %4zu  %s\n", ln, line);
		off += n + 1;
	}
	if (sp->part) {
		size_t s = sp->off;

		/* The statement itself, without the blanks around it. */
		for (n = sp->len; n > 0 && (text[s] == ' ' || text[s] == '\t');
		    n--)
			s++;
		while (n > 0 && (text[s + n - 1] == ' ' ||
		    text[s + n - 1] == '\t'))
			n--;
		snprintf(part, sizeof(part), "%.*s", (int)(n < 1000 ? n : 1000),
		    text + s);
		text_vis(line, sizeof(line), part);
		printf("        only this part of it: %s\n", line);
	}
}

/* Records that stay but name the host: its other records, and CNAMEs. */
static void
tell_staying(const struct conf *c, const struct conf_rec *h,
    const struct conf_rec *const *gone, size_t ngone)
{
	char name[SHOW_MAX];
	size_t i, j;
	int told = 0;

	if (!is_a(h))
		return;
	for (i = 0; i < c->nrec; i++) {
		const struct conf_rec *r = &c->rec[i];
		int named = text_casecmp(r->name, h->name) == 0;
		int points = strcmp(r->type, "CNAME") == 0 &&
		    text_name_in(r->data, h->name) &&
		    strlen(r->data) <= strlen(h->name) + 1;

		for (j = 0; j < ngone; j++)
			if (gone[j] == r)
				named = points = 0;
		if (!named && !points)
			continue;
		text_vis(name, sizeof(name), r->name);
		/* A blank line before the first. */
		if (!told++)
			putchar('\n');
		printf("  Stays: %s %s (line %zu)%s.\n", name, r->type,
		    r->place.line, points ? ", which points to it" : "");
	}
}

/* One run of remove: the options, the file, and what goes. */
struct remove_run {
	const char		*file;
	const char		*given;		/* the host named, or NULL */
	int			 no_test;
	int			 no_ask;
	struct save		 sv;
	struct conf		*c;
	struct imported_file	 imp;
	const struct conf_rec	*h;		/* the host chosen */
	const struct conf_rec	*gone[REMOVE_RECS_MAX];
	size_t			 ngone;
	struct remove_span	 sp[REMOVE_RECS_MAX];
	size_t			 nsp;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct remove_run *r, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:hy")) != -1) {
		switch (ch) {
		case 'D':
			r->no_test = 1;
			break;
		case 'f':
			r->file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 'y':
			r->no_ask = 1;
			break;
		case ':':
			die_usage(usage_remove, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_remove, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		r->given = argv[optind++];
	if (optind < argc)
		die_usage(usage_remove, "unexpected argument \"%s\"",
		    argv[optind]);
	return 0;
}

/* The file, which must have no problems, and the file import wrote. */
static void
load(struct remove_run *r)
{
	save_open(&r->sv, r->file, "remove");
	if ((r->c = calloc(1, sizeof(*r->c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(r->sv.text, r->sv.len, r->c) == -1)
		die("%s: %s", r->file, strerror(errno));
	read_includes(r->c, &r->imp);
	if (r->c->problems_total > 0) {
		print_problems(r->file, r->c);
		die("%s has problems: fix them before removing a host",
		    r->file);
	}
}

/* The host: the one named, or one picked from the list. */
static void
choose(struct remove_run *r)
{
	const struct conf_rec **hosts;
	size_t nhosts;

	if ((hosts = calloc(r->c->nrec ? r->c->nrec : 1,
	    sizeof(*hosts))) == NULL)
		die("%s", strerror(errno));
	nhosts = remove_hosts(r->c, hosts, r->c->nrec);
	if (r->given != NULL && remove_match(r->c, hosts, nhosts, r->given,
	    NULL, 0) == 0) {
		char why[ADD_WHY_LEN + CONF_PATH_MAX];

		/* Given on the command line: no list, as no list holds it. */
		if (in_imported(r->c, &r->imp, r->given, why, sizeof(why)))
			die("%s", why);
	}
	if (nhosts == 0)
		die("%s has no host to remove", r->file);
	r->h = pick_host(r->c, hosts, nhosts, r->given, &r->imp);
	free(hosts);
}

/*
 * The text without the host's records and the lines that go with them,
 * with its length in *len.  Every other statement must stay as it was,
 * in order.
 */
static char *
new_text(struct remove_run *r, size_t *len)
{
	struct conf *nc;
	size_t i, skip[REMOVE_RECS_MAX];
	char *text;

	r->ngone = remove_records(r->c, r->h, r->gone, REMOVE_RECS_MAX);
	if (r->ngone == REMOVE_RECS_MAX)
		die("that host has too many records to remove at once");
	for (i = 0; i < r->ngone; i++)
		skip[i] = r->gone[i]->place.start_off;
	r->nsp = remove_spans(r->sv.text, r->sv.len, r->gone, r->ngone, r->h,
	    r->sp);
	if ((text = remove_apply(r->sv.text, r->sv.len, r->sp, r->nsp,
	    len)) == NULL)
		die("%s", strerror(errno));
	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(text, *len, nc) == -1)
		die("%s", strerror(errno));
	if (nc->problems_total > 0 || nc->nrec + r->ngone != r->c->nrec ||
	    !conf_same_statements(r->c, nc, skip, r->ngone)) {
		print_problems("the new file", nc);
		die("removing it would change more than its records: nothing "
		    "was changed");
	}
	conf_free(nc);
	free(nc);
	return text;
}

/* The lines that go and the records that stay; without -y, ask. */
static void
show_removal(const struct remove_run *r)
{
	size_t i;

	printf("\nThese lines go from %s:\n\n", r->file);
	for (i = 0; i < r->nsp; i++)
		show_span(r->sv.text, r->sv.len, &r->sp[i]);
	tell_staying(r->c, r->h, r->gone, r->ngone);
	if (!r->no_ask) {
		char q[PATH_MAX + 32];

		putchar('\n');
		snprintf(q, sizeof(q), "Remove %s from %s? [y/N]",
		    r->ngone > 1 ? "them" : "it", r->file);
		if (!ask_yes(q))
			stopped();
	}
}

/* After the save: what went, and the offer to reload unbound. */
static void
tell_removed(struct remove_run *r)
{
	char name[SHOW_MAX], ip[TEXT_IP_BUFSZ], done[SHOW_MAX + 64];
	size_t i, nptr = 0;

	for (i = 0; i < r->ngone; i++)
		nptr += !is_a(r->gone[i]);
	text_format_ip(r->h->ip, ip, sizeof(ip));
	text_vis(name, sizeof(name), is_a(r->h) ? r->h->name : r->h->data);
	if (is_a(r->h))
		printf("\nRemoved %s (%s)%s from %s.\n", name, ip, nptr == 0 ?
		    "" : nptr == 1 ? " and its reverse record" :
		    " and its reverse records", r->file);
	else
		printf("\nRemoved the reverse record for %s, naming %s, from "
		    "%s.\n", ip, name, r->file);
	printf("The previous version is %s.\n", r->sv.backup);
	snprintf(done, sizeof(done), "unbound no longer answers for %s.",
	    is_a(r->h) ? name : ip);
	save_offer_reload(&r->sv, done);
}

int
cmd_remove(int argc, char *argv[])
{
	struct remove_run r;
	char *text;
	size_t len;

	memset(&r, 0, sizeof(r));
	r.file = DEFAULT_CONF;
	if (options(&r, argc, argv) == 1)
		return 0;
	load(&r);
	choose(&r);
	text = new_text(&r, &len);
	show_removal(&r);
	save_replace(&r.sv, text, len, r.no_test);
	tell_removed(&r);

	free(text);
	imported_file_free(&r.imp);
	free(r.sv.text);
	conf_free(r.c);
	free(r.c);
	return 0;
}
