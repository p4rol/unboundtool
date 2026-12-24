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
 * unboundtool import: keep hosts that another tool lists, as hosts(5)
 * lines, in a file of their own that unbound.conf(5) includes:
 *
 *	dhcptool export hosts | doas unboundtool import
 *
 * The file is written whole each time, from the lines alone, and never by
 * hand: its first line says so and its header holds a checksum of the
 * rest, so that changes made there are not lost without asking.  The
 * hand-kept unbound.conf is changed only to include the file, once, and,
 * if asked, to take out hosts it already has that the file now holds.
 * Both new files are tested together with unbound-checkconf before either
 * replaces its old version, which is kept with the date in its name.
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
#include "conf.h"
#include "imported.h"
#include "remove.h"
#include "save.h"
#include "text.h"
#include "unboundtool.h"

#define SHOW_MAX	(CONF_NAME_MAX + 1)
#define ZONES_MAX	64
#define INCLUDE_NOTE	"# The hosts unboundtool import writes:\n"

void
usage_import(FILE *f)
{
	fputs("unboundtool import [-DEny] [-f file] [-o file] [-z zone] "
	    "[hosts]\n", f);
}

static const char help_text[] =
    "\n"
    "Keep the hosts listed as hosts(5) lines, \"ADDRESS NAME\", in a file\n"
    "of their own that an unbound.conf(5) file includes, with a reverse\n"
    "record for each address, then offer to reload unbound.  The lines\n"
    "come from the file hosts, or from standard input, such as:\n"
    "\n"
    "    dhcptool export hosts | doas unboundtool import\n"
    "\n"
    "  -D       do not test the new files with unbound-checkconf\n"
    "  -E       take an empty list, which leaves the file with no hosts\n"
    "  -n       only show what would change\n"
    "  -y       change the files without asking first\n"
    "  -f file  include from file instead of " DEFAULT_CONF "\n"
    "  -o file  write the hosts to file instead of " IMPORTED_BASENAME "\n"
    "           next to it\n"
    "  -z zone  put names without a dot in zone\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_import(stdout);
	fputs(help_text, stdout);
}

/* The default file for the hosts: next to unbound.conf.  0, or -1. */
static int
default_target(const char *file, char *buf, size_t size)
{
	char dir[PATH_MAX];

	if (strchr(file, '/') == NULL)
		return save_name(buf, size, "%s", IMPORTED_BASENAME);
	if (save_dir_of(file, dir, sizeof(dir)) == -1)
		return -1;
	return save_name(buf, size, "%s%s%s", dir,
	    strcmp(dir, "/") == 0 ? "" : "/", IMPORTED_BASENAME);
}

/* An A record of the old file for name and ip, or NULL. */
static const struct conf_rec *
old_has(const struct conf *old, const char *name, uint32_t ip)
{
	size_t i;

	if (old == NULL)
		return NULL;
	for (i = 0; i < old->nrec; i++) {
		const struct conf_rec *r = &old->rec[i];

		if (r->kind == CONF_LOCAL_DATA && strcmp(r->type, "A") == 0 &&
		    r->has_ip && r->ip == ip &&
		    text_casecmp(r->name, name) == 0)
			return r;
	}
	return NULL;
}

static int
plan_has(const struct imported_plan *p, const char *name, uint32_t ip)
{
	size_t i;

	for (i = 0; i < p->n; i++)
		if (!p->v[i].left_out && p->v[i].e.ip == ip &&
		    text_casecmp(p->v[i].e.name, name) == 0)
			return 1;
	return 0;
}

/* What the file gains and loses, host by host; how many lines that is. */
static size_t
show_changes(const struct conf *old, const struct imported_plan *p)
{
	char name[SHOW_MAX], ip[TEXT_IP_BUFSZ];
	size_t i, shown = 0;

	for (i = 0; i < p->n; i++) {
		const struct imported_entry *x = &p->v[i];

		if (x->left_out || old_has(old, x->e.name, x->e.ip) != NULL)
			continue;
		text_format_ip(x->e.ip, ip, sizeof(ip));
		text_vis(name, sizeof(name), x->e.name);
		printf("  + %-15s  %s\n", ip, name);
		shown++;
	}
	for (i = 0; old != NULL && i < old->nrec; i++) {
		const struct conf_rec *r = &old->rec[i];

		if (r->kind != CONF_LOCAL_DATA || strcmp(r->type, "A") != 0 ||
		    !r->has_ip || plan_has(p, r->name, r->ip))
			continue;
		text_format_ip(r->ip, ip, sizeof(ip));
		text_vis(name, sizeof(name), r->name);
		printf("  - %-15s  %s\n", ip, name);
		shown++;
	}
	return shown;
}

static void
show_left(const struct imported_plan *p)
{
	char name[SHOW_MAX], ip[TEXT_IP_BUFSZ], why[IMPORTED_WHY_LEN];
	size_t i;
	int told = 0;

	for (i = 0; i < p->n; i++) {
		const struct imported_entry *x = &p->v[i];

		if (!x->left_out)
			continue;
		if (!told++)
			printf("\nLeft out:\n");
		text_format_ip(x->e.ip, ip, sizeof(ip));
		text_vis(name, sizeof(name), x->e.name);
		text_vis(why, sizeof(why), x->why);
		printf("  %s (%s), input line %zu: %s\n", name, ip, x->line,
		    why);
	}
	told = 0;
	for (i = 0; i < p->n; i++) {
		const struct imported_entry *x = &p->v[i];

		if (x->left_out || x->e.ptr)
			continue;
		if (!told++)
			printf("\nWithout a reverse record:\n");
		text_vis(name, sizeof(name), x->e.name);
		text_vis(why, sizeof(why), x->why);
		printf("  %s: %s\n", name, why);
	}
}

static int
by_off(const void *a, const void *b)
{
	const struct remove_span *x = a, *y = b;

	return x->off < y->off ? -1 : x->off > y->off;
}

/* text with the include line added at its end, malloc'd. */
static char *
with_include(const char *text, size_t len, const char *target,
    size_t *outlen)
{
	size_t n = len + strlen(target) + 128;
	char *out;
	int w;

	if ((out = malloc(n)) == NULL)
		return NULL;
	memcpy(out, text, len);
	w = snprintf(out + len, n - len, "%s\n" INCLUDE_NOTE
	    "include-toplevel: \"%s\"\n",
	    len > 0 && text[len - 1] != '\n' ? "\n" : "", target);
	*outlen = len + (size_t)w;
	return out;
}

/* One run of import: the options, the files, and what it will do. */
struct import_run {
	const char		*file;		/* unbound.conf, -f */
	const char		*hosts_file;	/* or NULL */
	const char		*opt_out;	/* -o */
	const char		*opt_zone;	/* -z */
	int			 no_test;
	int			 allow_empty;
	int			 dry;
	int			 no_ask;

	/* The hosts. */
	const char		*from;		/* hosts_file, or stdin */
	struct imported_input	 in;

	/* unbound.conf, and the file it includes that import wrote. */
	struct save		 sv;
	char			*text;
	size_t			 len;
	struct conf		*c;
	struct imported_file	 imp;
	int			 have_imp;

	/* The file the hosts go in: as it is, and as it will be. */
	char			 target[CONF_PATH_MAX + 1];
	struct save_extra	 x;
	struct conf		*old;		/* NULL if new */
	struct conf		*oldown;	/* old, when read here */
	char			*oldtext;
	size_t			 oldlen;
	int			 intact;	/* as import wrote it */
	size_t			 zone;
	uint32_t		 ttl;		/* of the zone's records */
	int			 has_ttl;
	struct imported_plan	 plan;
	char			*newtext;
	size_t			 newlen;
	int			 file_changes;

	/* unbound.conf as it will be. */
	int			 need_include;
	const struct conf_rec	**dups;		/* written there too */
	size_t			 ndup;
	const struct conf_rec	**gone;		/* the dups to remove */
	size_t			 ngone;
	char			*mtext;		/* text, or a new text */
	size_t			 mlen;
	size_t			*skip;		/* where records went */
	size_t			 nskip;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct import_run *r, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":DEf:hno:yz:")) != -1) {
		switch (ch) {
		case 'D':
			r->no_test = 1;
			break;
		case 'E':
			r->allow_empty = 1;
			break;
		case 'f':
			r->file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 'n':
			r->dry = 1;
			break;
		case 'o':
			r->opt_out = optarg;
			break;
		case 'y':
			r->no_ask = 1;
			break;
		case 'z':
			r->opt_zone = optarg;
			break;
		case ':':
			die_usage(usage_import, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_import, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		r->hosts_file = argv[optind++];
	if (optind < argc)
		die_usage(usage_import, "unexpected argument \"%s\"",
		    argv[optind]);
	if (r->dry && r->no_ask)
		die_usage(usage_import, "-n and -y cannot be combined");
	return 0;
}

/*
 * The hosts, first: nothing is opened for writing if they are wrong.
 * When they come in on the terminal, the answers do too.
 */
static void
read_hosts(struct import_run *r)
{
	int from_stdin;
	char *input;
	size_t inlen, i;

	from_stdin = r->hosts_file == NULL || strcmp(r->hosts_file, "-") == 0;
	r->from = from_stdin ? "standard input" : r->hosts_file;
	if (from_stdin) {
		if (isatty(STDIN_FILENO))
			die("give the hosts on standard input, such as:\n    "
			    "dhcptool export hosts | doas unboundtool import");
		input = read_all(stdin, r->from, &inlen);
	} else {
		FILE *f = open_file(r->hosts_file);

		input = read_all(f, r->from, &inlen);
		fclose(f);
	}
	if (imported_read_hosts(input, inlen, &r->in) == -1)
		die("%s", strerror(errno));
	free(input);
	if (r->in.problems_total > 0) {
		for (i = 0; i < r->in.nproblems; i++)
			fprintf(stderr, "unboundtool: %s:%zu: %s\n", r->from,
			    r->in.problems[i].line, r->in.problems[i].msg);
		if (r->in.problems_total > r->in.nproblems)
			fprintf(stderr, "unboundtool: %s: %zu more problems "
			    "not shown\n", r->from,
			    r->in.problems_total - r->in.nproblems);
		die("%s has lines that are not hosts: nothing was changed",
		    r->from);
	}
	if (r->in.n == 0 && !r->allow_empty)
		die("%s lists no hosts: nothing was changed (-E takes an empty "
		    "list, which leaves no imported hosts)", r->from);
	if (from_stdin && !r->dry && !r->no_ask &&
	    freopen("/dev/tty", "r", stdin) == NULL)
		die("no terminal to ask on: -y changes the files without "
		    "asking, -n only shows what would change");
}

/*
 * unbound.conf and the file it includes that import wrote.  Problems in
 * that file do not stop import, which replaces it.
 */
static void
read_conf(struct import_run *r)
{
	size_t before;

	if (r->dry) {
		FILE *f = open_file(r->file);

		r->text = read_all(f, r->file, &r->len);
		fclose(f);
	} else {
		save_open(&r->sv, r->file, "import");
		r->text = r->sv.text;
		r->len = r->sv.len;
	}
	if ((r->c = calloc(1, sizeof(*r->c))) == NULL ||
	    conf_parse(r->text, r->len, r->c) == -1)
		die("%s: %s", r->file, strerror(errno));
	before = r->c->problems_total;
	r->have_imp = read_includes(r->c, &r->imp);
	if (before > 0 || r->c->problems_total > before +
	    (size_t)(r->have_imp && r->imp.conf->problems_total > 0)) {
		print_problems(r->file, r->c);
		die("%s has problems: fix them before importing hosts",
		    r->file);
	}
}

/*
 * Without an include yet, the file for the hosts: -o, or one next to
 * unbound.conf.  If it is there, import must have written it.
 */
static void
read_new_target(struct import_run *r)
{
	FILE *f;
	int named;

	if (r->opt_out != NULL)
		named = save_name(r->target, sizeof(r->target), "%s",
		    r->opt_out);
	else
		named = default_target(r->file, r->target, sizeof(r->target));
	if (named == -1 || strlen(r->target) >= CONF_PATH_MAX ||
	    strpbrk(r->target, "\"\\\n\r") != NULL)
		die("%s cannot be named in %s", r->target, r->file);
	if ((f = fopen(r->target, "r")) == NULL) {
		if (errno != ENOENT)
			die("%s: %s", r->target, strerror(errno));
		return;
	}
	r->oldtext = read_all(f, r->target, &r->oldlen);
	fclose(f);
	if (!imported_is_ours(r->oldtext, r->oldlen))
		die("%s is there, and unboundtool import did not write it: "
		    "nothing was changed", r->target);
	if ((r->oldown = calloc(1, sizeof(*r->oldown))) == NULL ||
	    conf_parse(r->oldtext, r->oldlen, r->oldown) == -1)
		die("%s: %s", r->target, strerror(errno));
	r->old = r->oldown;
	r->intact = imported_intact(r->oldtext, r->oldlen) &&
	    r->oldown->problems_total == 0;
}

/* Where the hosts go: the file it includes, or one next to it. */
static void
find_target(struct import_run *r)
{
	if (r->have_imp) {
		snprintf(r->target, sizeof(r->target), "%s", r->imp.path);
		if (r->opt_out != NULL && strcmp(r->opt_out, r->target) != 0)
			die("%s already includes %s, which import wrote: -o "
			    "names another file", r->file, r->target);
		r->old = r->imp.conf;
		r->oldtext = r->imp.text;
		r->oldlen = r->imp.len;
		r->intact = r->imp.intact && r->imp.conf->problems_total == 0;
	} else
		read_new_target(r);
	if (!r->dry && r->sv.is_default && r->target[0] != '/')
		die("%s is read by unbound from its own directory: give the "
		    "file for the hosts as a full path", r->target);
	if (!r->dry)
		save_extra_open(&r->sv, &r->x, r->target);
	else
		drop_rpath();
}

/* The zone for names without one: -z, or the default. */
static size_t
choose_zone(const struct import_run *r)
{
	size_t zones[ZONES_MAX], nzones, zone, i, w = 0;
	char why[ADD_WHY_LEN], name[SHOW_MAX], list[512] = "";

	nzones = add_zones(r->c, zones, ZONES_MAX);
	if (nzones == 0)
		die("%s has no local-zone for host names, such as\n"
		    "    local-zone: \"home.arpa\" static\n"
		    "add one under server: first", r->file);
	if (nzones > ZONES_MAX)
		nzones = ZONES_MAX;
	if (r->opt_zone == NULL)
		return add_default_zone(r->c, zones, nzones);
	if (add_check_zone(r->c, zones, nzones, r->opt_zone, &zone, why,
	    sizeof(why)) == 0)
		return zone;
	for (i = 0; i < nzones && w < sizeof(list); i++)
		w += (size_t)snprintf(list + w, sizeof(list) - w, "%s%s",
		    i > 0 ? ", " : "", r->c->zone[zones[i]].name);
	text_vis(name, sizeof(name), r->opt_zone);
	die("-z %s: not a local-zone of %s for host names; it has %s", name,
	    r->file, list);
}

/*
 * The TTL of the zone's records in both files: once its hosts have moved
 * to the imported file, the hand-kept one may have none left, and the TTL
 * must not change with that.
 */
static void
zone_ttl(struct import_run *r)
{
	struct conf m;
	int rv;

	memset(&m, 0, sizeof(m));
	if (r->old != NULL &&
	    conf_merge(r->c, r->file, r->old, r->target, &m) == -1)
		die("%s", strerror(errno));
	rv = add_default_ttl(r->old != NULL ? &m : r->c, r->zone, &r->ttl,
	    &r->has_ttl);
	conf_free(&m);
	if (rv == -1) {
		r->ttl = CONF_DEFAULT_TTL;
		r->has_ttl = 0;
	}
}

/* The new file of hosts, and the hosts also written by hand. */
static void
make_plan(struct import_run *r)
{
	size_t i;

	r->zone = choose_zone(r);
	zone_ttl(r);
	if (imported_plan(r->c, r->zone, r->ttl, r->has_ttl, &r->in,
	    &r->plan) == -1 ||
	    (r->newtext = imported_build(&r->plan, &r->newlen)) == NULL)
		die("%s", strerror(errno));
	r->file_changes = r->oldtext == NULL || r->oldlen != r->newlen ||
	    memcmp(r->oldtext, r->newtext, r->newlen) != 0;
	r->need_include = !r->have_imp;
	if ((r->dups = calloc(r->plan.n + 1, sizeof(*r->dups))) == NULL ||
	    (r->gone = calloc(r->plan.n + 1, sizeof(*r->gone))) == NULL)
		die("%s", strerror(errno));
	for (i = 0; i < r->plan.n; i++)
		if (!r->plan.v[i].left_out && r->plan.v[i].dup != NULL)
			r->dups[r->ndup++] = r->plan.v[i].dup;
}

/* What was read, and the zone and TTL the names get. */
static void
show_input(const struct import_run *r)
{
	const struct imported_plan *p = &r->plan;

	printf("%zu %s from %s", r->in.n, plural(r->in.n, "host", "hosts"),
	    r->from);
	if (r->in.ipv6 > 0)
		printf(", and %zu IPv6 %s left out", r->in.ipv6,
		    plural(r->in.ipv6, "address", "addresses"));
	printf(".\nNames without a dot go in %s", r->c->zone[r->zone].name);
	if (r->has_ttl)
		printf(", with TTL %lu.\n", (unsigned long)r->ttl);
	else
		printf(", with no TTL (unbound gives %d).\n",
		    CONF_DEFAULT_TTL);
	if (p->repeats > 0)
		printf("%zu %s twice in the input: written once.\n",
		    p->repeats, plural(p->repeats, "host is", "hosts are"));
	putchar('\n');
}

/* What becomes of both files. */
static void
show_plan(const struct import_run *r)
{
	const struct imported_plan *p = &r->plan;
	char name[SHOW_MAX], ip[TEXT_IP_BUFSZ];
	size_t i;

	show_input(r);
	if (r->oldtext == NULL)
		printf("%s is new: %zu %s.\n", r->target, p->written,
		    plural(p->written, "host", "hosts"));
	else if (!r->file_changes)
		printf("%s already holds these %zu %s.\n", r->target,
		    p->written, plural(p->written, "host", "hosts"));
	else {
		printf("%s changes, to %zu %s:\n", r->target, p->written,
		    plural(p->written, "host", "hosts"));
		if (show_changes(r->old, p) == 0)
			printf("  the same hosts, written differently (their "
			    "TTL, reverse records or header)\n");
	}
	if (r->oldtext == NULL)
		show_changes(NULL, p);
	show_left(p);
	if (r->oldtext != NULL && !r->intact && r->file_changes) {
		printf("\n%s was changed since import wrote it, or has "
		    "problems: those changes are lost.\n", r->target);
		if (r->no_ask)
			die("not with -y: run import without it to replace %s",
			    r->target);
	}
	if (r->need_include)
		printf("\n%s gets these lines at its end:\n\n  %s"
		    "  include-toplevel: \"%s\"\n", r->file, INCLUDE_NOTE,
		    r->target);
	if (r->ndup == 0)
		return;
	printf("\n%zu of these %s also written by hand in %s.\n"
	    "unbound answers the same with both, but a host that changes or "
	    "goes later\nwould stay behind there:\n", r->ndup,
	    plural(r->ndup, "hosts is", "hosts are"), r->file);
	for (i = 0; i < r->ndup; i++) {
		text_format_ip(r->dups[i]->ip, ip, sizeof(ip));
		text_vis(name, sizeof(name), r->dups[i]->name);
		printf("  %-15s  %s (line %zu)\n", ip, name,
		    r->dups[i]->place.line);
	}
}

/* Which hand-written copies go, one by one; with -y, all. */
static void
ask_copies(struct import_run *r)
{
	char name[SHOW_MAX], q[PATH_MAX + 64];
	size_t i;

	for (i = 0; i < r->ndup; i++) {
		if (!r->no_ask) {
			if (i == 0)
				putchar('\n');
			text_vis(name, sizeof(name), r->dups[i]->name);
			snprintf(q, sizeof(q), "Remove %s from %s? [Y/n]", name,
			    r->file);
			if (!ask_yes_default(q))
				continue;
		}
		r->gone[r->ngone++] = r->dups[i];
	}
}

/*
 * The text without the records of the hosts in gone (and what goes with
 * them, as remove takes it), in mtext.  Their records' offsets go to
 * skip, for conf_same_statements().  -1 if memory runs out.
 */
static int
remove_copies(struct import_run *r)
{
	struct remove_span *sp, *one;
	const struct conf_rec *recs[REMOVE_RECS_MAX];
	size_t i, j, k, n, nsp = 0, w, max = r->ngone * REMOVE_RECS_MAX + 1;

	if ((sp = calloc(max, sizeof(*sp))) == NULL ||
	    (r->skip = calloc(max, sizeof(*r->skip))) == NULL) {
		free(sp);
		return -1;
	}
	for (i = 0; i < r->ngone; i++) {
		n = remove_records(r->c, r->gone[i], recs, REMOVE_RECS_MAX);
		for (j = 0; j < n; j++) {
			for (k = 0; k < r->nskip; k++)
				if (r->skip[k] == recs[j]->place.start_off)
					break;
			if (k == r->nskip)
				r->skip[r->nskip++] = recs[j]->place.start_off;
		}
		one = sp + nsp;
		nsp += remove_spans(r->text, r->len, recs, n, r->gone[i], one);
	}
	/* Spans of different hosts may touch or share a blank line: join. */
	qsort(sp, nsp, sizeof(*sp), by_off);
	for (i = 1, w = 0; i < nsp; i++) {
		size_t end = sp[w].off + sp[w].len;

		if (sp[i].off <= end) {
			if (sp[i].off + sp[i].len > end)
				sp[w].len = sp[i].off + sp[i].len - sp[w].off;
			if (sp[i].last_line > sp[w].last_line)
				sp[w].last_line = sp[i].last_line;
		} else
			sp[++w] = sp[i];
	}
	if (nsp > 0)
		nsp = w + 1;
	r->mtext = remove_apply(r->text, r->len, sp, nsp, &r->mlen);
	free(sp);
	return r->mtext == NULL ? -1 : 0;
}

/*
 * unbound.conf as it will be: hosts out, the include in; nothing else
 * changes.  Also where its include names the file of hosts.
 */
static void
new_conf(struct import_run *r)
{
	struct conf *nc;
	size_t i;

	r->mtext = r->text;
	r->mlen = r->len;
	if (r->ngone > 0 && remove_copies(r) == -1)
		die("%s", strerror(errno));
	if (r->need_include) {
		char *t = with_include(r->mtext, r->mlen, r->target, &r->mlen);

		if (t == NULL)
			die("%s", strerror(errno));
		if (r->mtext != r->text)
			free(r->mtext);
		r->mtext = t;
	}
	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(r->mtext, r->mlen, nc) == -1)
		die("%s", strerror(errno));
	if (nc->problems_total > 0 || nc->nrec + r->nskip != r->c->nrec ||
	    !conf_same_statements(r->c, nc, r->skip, r->nskip)) {
		print_problems("the new file", nc);
		die("the change to %s would touch more than those hosts: "
		    "nothing was changed", r->file);
	}
	for (i = 0; i < nc->nincl; i++)
		if (nc->incl[i].toplevel &&
		    strcmp(nc->incl[i].path, r->target) == 0)
			break;
	if (i == nc->nincl)
		die("the new %s does not include %s: nothing was changed",
		    r->file, r->target);
	r->x.inc_off = nc->incl[i].value_off;
	r->x.inc_len = nc->incl[i].value_len;
	conf_free(nc);
	free(nc);
}

/* Without -y ask first; then save both files and offer to reload. */
static void
write_files(struct import_run *r)
{
	const struct imported_plan *p = &r->plan;
	char q[PATH_MAX + 64];
	int main_changes = r->mtext != r->text;

	if (!r->no_ask) {
		putchar('\n');
		if (main_changes || r->need_include)
			snprintf(q, sizeof(q), "Write %s and change %s? [y/N]",
			    r->target, r->file);
		else
			snprintf(q, sizeof(q), "Write %s? [y/N]", r->target);
		if (!ask_yes(q))
			stopped();
	}
	r->x.new_text = r->newtext;
	r->x.new_len = r->newlen;
	save_both(&r->sv, r->mtext, r->mlen, main_changes, r->no_test);
	printf("\n%s %s: %zu %s.\n", r->oldtext == NULL ? "Wrote" : "Replaced",
	    r->target, p->written, plural(p->written, "host", "hosts"));
	if (r->x.exists)
		printf("The previous version is %s.\n", r->x.backup);
	if (main_changes) {
		if (r->ngone > 0)
			printf("Took %zu %s out of %s.\n", r->ngone,
			    plural(r->ngone, "host", "hosts"), r->file);
		if (r->need_include)
			printf("%s now includes %s.\n", r->file, r->target);
		printf("The previous version of %s is %s.\n", r->file,
		    r->sv.backup);
	}
	save_offer_reload(&r->sv, "unbound answers for the imported hosts.");
}

/*
 * After the plan is shown: nothing to do, or with -n nothing done (1);
 * else the copies to remove, and the files written.
 */
static int
change(struct import_run *r)
{
	char q[PATH_MAX + 64];

	if (!r->file_changes && !r->need_include && r->ndup == 0) {
		printf("\nNothing to change.\n");
		return 0;
	}
	if (r->dry) {
		printf("\nNothing was changed (-n).\n");
		return 1;
	}
	ask_copies(r);
	if (!r->file_changes && !r->need_include && r->ngone == 0) {
		printf("\nNothing was changed.\n");
		return 0;
	}
	if (!r->intact && r->file_changes && !r->no_ask) {
		snprintf(q, sizeof(q), "\nReplace %s, losing the changes made "
		    "to it? [y/N]", r->target);
		if (!ask_yes(q))
			stopped();
	}
	new_conf(r);
	write_files(r);
	return 0;
}

int
cmd_import(int argc, char *argv[])
{
	struct import_run r;
	int rv;

	memset(&r, 0, sizeof(r));
	r.file = DEFAULT_CONF;
	r.intact = 1;
	if (options(&r, argc, argv) == 1)
		return 0;
	read_hosts(&r);
	read_conf(&r);
	find_target(&r);
	make_plan(&r);
	show_plan(&r);
	rv = change(&r);

	if (r.mtext != r.text)
		free(r.mtext);
	free(r.newtext);
	free(r.dups);
	free(r.gone);
	free(r.skip);
	imported_plan_free(&r.plan);
	imported_input_free(&r.in);
	if (r.oldown != NULL) {
		conf_free(r.oldown);
		free(r.oldown);
		free(r.oldtext);
	}
	imported_file_free(&r.imp);
	conf_free(r.c);
	free(r.c);
	free(r.text);
	return rv;
}
