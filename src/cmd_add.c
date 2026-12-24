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
 * unboundtool add: add a host to unbound.conf(5), with its reverse record,
 * asking for what it needs.
 *
 * Every answer is checked against the file; one that is refused is asked
 * for again with the reason.  The new file must read back cleanly, add no
 * check problems and pass unbound-checkconf before it replaces the old one,
 * which is kept with the date in its name (save.c).  The last step offers
 * to reload unbound.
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

#include "add.h"
#include "check.h"
#include "conf.h"
#include "imported.h"
#include "save.h"
#include "text.h"
#include "unboundtool.h"

#define ZONES_MAX	64

void
usage_add(FILE *f)
{
	fputs("unboundtool add [-Dy] [-f file] [-i address] [-n name] "
	    "[-t ttl] [-z zone]\n", f);
}

static const char help_text[] =
    "\n"
    "Add a host to an unbound.conf(5) file, with its reverse record,\n"
    "asking for what is not given, then offer to reload unbound.\n"
    "\n"
    "  -D          do not test the new file with unbound-checkconf\n"
    "  -y          take the default answers, and add it without\n"
    "              asking first\n"
    "  -f file     change file instead of\n"
    "              " DEFAULT_CONF "\n"
    "  -i address  its IPv4 address\n"
    "  -n name     its name, with or without the zone\n"
    "  -t ttl      its TTL in seconds, or - for none\n"
    "  -z zone     the local-zone it goes in\n"
    "  -h          show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_add(stdout);
	fputs(help_text, stdout);
}

/*
 * The answer to try before asking: a value given with an option, or with
 * -y the default.  NULL means ask.
 */
static char *
first_answer(const char *given, int take_default, const char *def)
{
	if (given != NULL)
		return (char *)(uintptr_t)given;
	if (take_default && def != NULL && def[0] != '\0')
		return (char *)(uintptr_t)def;
	return NULL;
}

static void
refused(const char *why)
{
	printf("  Not accepted: %s.\n", why);
}

static size_t
records_in(const struct conf *c, size_t zone)
{
	size_t i, n = 0;

	for (i = 0; i < c->nrec; i++)
		n += c->rec[i].zone == (ptrdiff_t)zone;
	return n;
}

static void
list_zones(const struct conf *c, const size_t *zones, size_t n)
{
	size_t i;

	printf("Zones:\n\n");
	for (i = 0; i < n; i++) {
		const struct conf_zone *z = &c->zone[zones[i]];
		size_t k = records_in(c, zones[i]);

		printf("  %3zu  %-24s line %zu, %zu %s\n", i + 1, z->name,
		    z->place.line, k, k == 1 ? "record" : "records");
	}
	putchar('\n');
}

/* With more than one zone, or one given with -z: which. */
static size_t
pick_zone(const struct conf *c, const size_t *zones, size_t n,
    const char *given, int take_default)
{
	char why[ADD_WHY_LEN], q[64], d[16], *a;
	size_t i, zone, def = add_default_zone(c, zones, n);
	int listed = 0;

	if (n == 1 && given == NULL)
		return zones[0];
	for (i = 0; i < n; i++)
		if (zones[i] == def)
			snprintf(d, sizeof(d), "%zu", i + 1);
	snprintf(q, sizeof(q), "Zone, 1 to %zu or its name", n);
	a = first_answer(given, take_default, d);
	for (;;) {
		/* The list comes before the first question or refusal. */
		if (a == NULL && !listed) {
			list_zones(c, zones, n);
			listed = 1;
		}
		if (a == NULL && (a = ask(q, d)) == NULL)
			stopped();
		if (add_check_zone(c, zones, n, a, &zone, why,
		    sizeof(why)) == 0)
			return zone;
		if (!listed) {
			list_zones(c, zones, n);
			listed = 1;
		}
		refused(why);
		a = NULL;
	}
}

/* The line numbers of the new records in the new file. */
static const struct conf_rec *
find_new(const struct conf *nc, const struct add_entry *e, const char *type)
{
	size_t i;

	for (i = 0; i < nc->nrec; i++) {
		const struct conf_rec *r = &nc->rec[i];

		if (strcmp(r->type, type) == 0 && r->has_ip && r->ip == e->ip &&
		    text_casecmp(strcmp(type, "A") == 0 ? r->name : r->data,
		    e->name) == 0)
			return r;
	}
	return NULL;
}

/* A record as the place is told: a reverse record by its address. */
static const char *
label(const struct conf_rec *r, char *buf, size_t size)
{
	text_vis(buf, size, strcmp(r->type, "PTR") == 0 && r->addr[0] != '\0' ?
	    r->addr : r->name);
	return buf;
}

/* How the place is told: "after pi.home.arpa (line 12)". */
static void
tell_spot(const struct add_spot *s)
{
	char buf[CONF_NAME_MAX + 1];

	if (s->after != NULL)
		printf("after %s (line %zu)", label(s->after, buf, sizeof(buf)),
		    s->after->place.line);
	else if (s->before != NULL)
		printf("before %s (line %zu)", label(s->before, buf,
		    sizeof(buf)), s->before->place.line);
	else
		printf("after the local-zone line");
}

/* One run of add: the options, the file, and the records as they are made. */
struct add_run {
	const char		*file;
	const char		*opt_ip;
	const char		*opt_name;
	const char		*opt_ttl;
	const char		*opt_zone;
	int			 no_test;
	int			 no_ask;
	struct save		 sv;
	struct conf		*c;
	struct imported_file	 imp;
	struct add_entry	 e;
	struct add_place	 place;
	char			 ip[TEXT_IP_BUFSZ];	/* e.ip as text */
	struct conf		*nc;		/* the new text, read */
	const struct conf_rec	*na;		/* the new A record in nc */
	const struct conf_rec	*np;		/* its reverse one, or NULL */
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct add_run *r, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:hi:n:t:yz:")) != -1) {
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
		case 'i':
			r->opt_ip = optarg;
			break;
		case 'n':
			r->opt_name = optarg;
			break;
		case 't':
			r->opt_ttl = optarg;
			break;
		case 'y':
			r->no_ask = 1;
			break;
		case 'z':
			r->opt_zone = optarg;
			break;
		case ':':
			die_usage(usage_add, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_add, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_add, "unexpected argument \"%s\"",
		    argv[optind]);
	return 0;
}

/* The file, which must have no problems, and the file import wrote. */
static void
load(struct add_run *r)
{
	save_open(&r->sv, r->file, "add");
	if ((r->c = calloc(1, sizeof(*r->c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(r->sv.text, r->sv.len, r->c) == -1)
		die("%s: %s", r->file, strerror(errno));
	read_includes(r->c, &r->imp);
	if (r->c->problems_total > 0) {
		print_problems(r->file, r->c);
		die("%s has problems: fix them before adding a host", r->file);
	}
}

/* The zone, then the name in it; not one import's file has. */
static void
ask_name(struct add_run *r)
{
	const struct conf_rec *ir;
	size_t zones[ZONES_MAX], nzones;
	char why[ADD_WHY_LEN], q[CONF_NAME_MAX + 64], *a;

	nzones = add_zones(r->c, zones, ZONES_MAX);
	if (nzones == 0)
		die("%s has no local-zone for host names, such as\n"
		    "    local-zone: \"home.arpa\" static\n"
		    "add one under server: first", r->file);
	if (nzones > ZONES_MAX)
		nzones = ZONES_MAX;
	r->e.zone = pick_zone(r->c, zones, nzones, r->opt_zone, r->no_ask);
	snprintf(q, sizeof(q), "Host name (in %s)", r->c->zone[r->e.zone].name);
	a = first_answer(r->opt_name, r->no_ask, NULL);
	for (;;) {
		if (a == NULL && (a = ask(q, NULL)) == NULL)
			stopped();
		if (add_check_name(r->c, r->e.zone, a, r->e.name,
		    sizeof(r->e.name), why, sizeof(why)) == 0) {
			if (r->imp.conf == NULL || (ir = imported_find_name(
			    r->imp.conf, r->e.name)) == NULL)
				return;
			imported_why(why, sizeof(why), r->e.name, &r->imp, ir);
		}
		refused(why);
		a = NULL;
	}
}

/* The address; not one import's file has. */
static void
ask_ip(struct add_run *r)
{
	const struct conf_rec *ir;
	char why[ADD_WHY_LEN], *a;

	a = first_answer(r->opt_ip, r->no_ask, NULL);
	for (;;) {
		if (a == NULL && (a = ask("IP address", NULL)) == NULL)
			stopped();
		if (add_check_ip(r->c, a, &r->e.ip, why, sizeof(why)) == 0) {
			if (r->imp.conf == NULL || (ir = imported_find_ip(
			    r->imp.conf, r->e.ip)) == NULL)
				break;
			text_format_ip(r->e.ip, r->ip, sizeof(r->ip));
			imported_why(why, sizeof(why), r->ip, &r->imp, ir);
		}
		refused(why);
		a = NULL;
	}
	text_format_ip(r->e.ip, r->ip, sizeof(r->ip));
}

/* The TTL: the default is what most records of the zone have. */
static void
ask_ttl(struct add_run *r)
{
	char why[ADD_WHY_LEN], def[32], *a;
	uint32_t ttl;
	int has_ttl;

	snprintf(def, sizeof(def), "-");
	if (add_default_ttl(r->c, r->e.zone, &ttl, &has_ttl) == 0 && has_ttl)
		snprintf(def, sizeof(def), "%lu", (unsigned long)ttl);
	a = first_answer(r->opt_ttl, r->no_ask, def);
	for (;;) {
		if (a == NULL && (a = ask("TTL in seconds (- for none: unbound "
		    "then uses 3600)", def)) == NULL)
			stopped();
		if (add_check_ttl(a, &r->e.ttl, &r->e.has_ttl, why,
		    sizeof(why)) == 0)
			return;
		refused(why);
		a = NULL;
	}
}

/* The reverse record, unless the address has one. */
static void
ask_ptr(struct add_run *r)
{
	const struct conf_rec *ptr;
	char name[CONF_NAME_MAX + 1];

	if ((ptr = add_reverse_of(r->c, r->e.ip)) == NULL) {
		r->e.ptr = r->no_ask ? 1 :
		    ask_yes_default("Also add the reverse record "
		    "(local-data-ptr)? [Y/n]");
		return;
	}
	text_vis(name, sizeof(name), ptr->data);
	printf("  %s already has a reverse record (line %zu), naming "
	    "%s,\n  so none is added.\n", r->ip, ptr->place.line, name);
}

/* The new records must add no problems on their own lines. */
static void
check_new(const struct add_run *r)
{
	struct findings found;
	size_t i;
	int bad = 0;

	memset(&found, 0, sizeof(found));
	if (check_run(r->nc, &found) == -1)
		die("%s", strerror(errno));
	for (i = 0; i < found.n; i++)
		if (!found.v[i].note && (found.v[i].line == r->na->place.line ||
		    (r->np != NULL && found.v[i].line == r->np->place.line))) {
			printf("  %s\n", found.v[i].msg);
			bad = 1;
		}
	check_free(&found);
	if (bad)
		die("the new lines would have the problems above: nothing was "
		    "changed");
}

/*
 * The new text, with its length in *len: it must read back cleanly, with
 * the new records in the zone, and add no problems.
 */
static char *
new_text(struct add_run *r, size_t *len)
{
	struct conf *nc;
	char *text;

	add_find_place(r->sv.text, r->sv.len, r->c, &r->e, &r->place);
	if ((text = add_insert(r->sv.text, r->sv.len, &r->e, &r->place,
	    len)) == NULL)
		die("%s", strerror(errno));
	if ((nc = r->nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(text, *len, nc) == -1)
		die("%s", strerror(errno));
	r->na = find_new(nc, &r->e, "A");
	r->np = r->e.ptr ? find_new(nc, &r->e, "PTR") : NULL;
	if (nc->problems_total > 0 ||
	    nc->nrec != r->c->nrec + 1 + (size_t)r->e.ptr || r->na == NULL ||
	    (r->e.ptr && r->np == NULL) ||
	    r->na->zone != (ptrdiff_t)r->e.zone) {
		print_problems("the new file", nc);
		die("the new lines would not read back: nothing was changed");
	}
	check_new(r);
	return text;
}

/* Where the lines go, and, without -y, whether to add them. */
static void
show_place(const struct add_run *r)
{
	const struct conf_zone *z = &r->c->zone[r->e.zone];
	char line[ADD_LINE_MAX];

	printf("\nIt goes in local-zone %s (line %zu), ", z->name,
	    z->place.line);
	tell_spot(&r->place.a);
	if (r->place.ptr_apart) {
		printf(",\nand the reverse record among the others, ");
		tell_spot(&r->place.ptr);
	}
	printf(":\n\n");
	add_line_a(&r->e, "", line, sizeof(line));
	printf("  %4zu  %s\n", r->na->place.line, line);
	if (r->np != NULL) {
		add_line_ptr(&r->e, "", line, sizeof(line));
		printf("  %4zu  %s\n", r->np->place.line, line);
	}
	if (!r->no_ask) {
		char q[PATH_MAX + 32];

		putchar('\n');
		snprintf(q, sizeof(q), "Add %s to %s? [y/N]",
		    r->np != NULL ? "them" : "it", r->file);
		if (!ask_yes(q))
			stopped();
	}
}

int
cmd_add(int argc, char *argv[])
{
	struct add_run r;
	char done[CONF_NAME_MAX + 64], *text;
	size_t len;

	memset(&r, 0, sizeof(r));
	r.file = DEFAULT_CONF;
	if (options(&r, argc, argv) == 1)
		return 0;
	load(&r);
	ask_name(&r);
	ask_ip(&r);
	ask_ttl(&r);
	ask_ptr(&r);
	text = new_text(&r, &len);
	show_place(&r);

	save_replace(&r.sv, text, len, r.no_test);
	printf("\nAdded %s (%s)%s to %s.\n", r.e.name, r.ip,
	    r.np != NULL ? " and its reverse record" : "", r.file);
	printf("The previous version is %s.\n", r.sv.backup);
	snprintf(done, sizeof(done), "unbound answers for %s now.", r.e.name);
	save_offer_reload(&r.sv, done);

	free(text);
	free(r.sv.text);
	conf_free(r.nc);
	free(r.nc);
	imported_file_free(&r.imp);
	conf_free(r.c);
	free(r.c);
	return 0;
}
