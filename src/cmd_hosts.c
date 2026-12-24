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
 * unboundtool hosts: list the local-data and local-data-ptr records in an
 * unbound.conf(5), or those of some names, addresses or record types.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "conf.h"
#include "hosts.h"
#include "text.h"
#include "unboundtool.h"

void
usage_hosts(FILE *f)
{
	fputs("unboundtool hosts [-cis] [-f file] [-t types] "
	    "[name | address ...]\n", f);
}

static const char help_text[] =
    "\n"
    "List the local-data and local-data-ptr records in an\n"
    "unbound.conf(5) file, and in the file unboundtool import writes\n"
    "if it includes that.  A last line counts the records of each type.\n"
    "Names and IPv4 addresses limit the list to their records.\n"
    "\n"
    "  -c        write CSV instead of a table\n"
    "  -i        sort by IP address instead of name\n"
    "  -s        count the records of each type, and list none\n"
    "  -f file   read file instead of " DEFAULT_CONF "\n"
    "  -t types  list only these record types, such as A,PTR\n"
    "  -h        show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_hosts(stdout);
	fputs(help_text, stdout);
}

struct hosts_opts {
	const char		*file;
	int			 csv;
	int			 order;
	int			 summary;
	struct hosts_filter	 filter;
};

/* Read the options into o.  Returns 1 if -h was given. */
static int
options(struct hosts_opts *o, int argc, char *argv[])
{
	char msg[128];
	int ch, i;

	memset(o, 0, sizeof(*o));
	o->file = DEFAULT_CONF;
	o->order = HOSTS_BY_NAME;
	while ((ch = getopt(argc, argv, ":cf:hist:")) != -1) {
		switch (ch) {
		case 'c':
			o->csv = 1;
			break;
		case 'f':
			o->file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 'i':
			o->order = HOSTS_BY_IP;
			break;
		case 's':
			o->summary = 1;
			break;
		case 't':
			if (hosts_add_types(&o->filter, optarg, msg,
			    sizeof(msg)) == -1)
				die_usage(usage_hosts, "-t: %s", msg);
			break;
		case ':':
			die_usage(usage_hosts, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_hosts, "unknown option -%c", optopt);
			break;
		}
	}
	for (i = optind; i < argc; i++)
		if (argv[i][0] == '\0')
			die_usage(usage_hosts, "an empty name");
	o->filter.query = argv + optind;
	o->filter.nquery = (size_t)(argc - optind);
	return 0;
}

/* "A, AAAA or PTR ", or "" without -t. */
static void
types_text(const struct hosts_filter *f, char *buf, size_t size)
{
	size_t i, len = 0;

	buf[0] = '\0';
	for (i = 0; i < f->ntype && len < size; i++) {
		snprintf(buf + len, size - len, "%s%s", i == 0 ? "" :
		    i + 1 == f->ntype ? " or " : ", ", f->type[i]);
		len += strlen(buf + len);
	}
	if (f->ntype > 0 && len < size)
		snprintf(buf + len, size - len, " ");
}

/*
 * A message for each name or address with no record in the list, and for
 * -t alone when the list is empty.  Returns how many.
 */
static int
report_misses(const struct hosts_filter *f, const size_t *hits, size_t n)
{
	char types[HOSTS_TYPES_MAX * (CONF_TYPE_MAX + 4) + 1];
	char shown[4 * CONF_NAME_MAX + 1];
	size_t i;
	uint32_t ip;
	int misses = 0;

	types_text(f, types, sizeof(types));
	for (i = 0; i < f->nquery; i++) {
		if (hits[i] > 0)
			continue;
		text_vis(shown, sizeof(shown), f->query[i]);
		fprintf(stderr, "unboundtool: %s: no %srecord has this %s\n",
		    shown, types, text_parse_ip(f->query[i], &ip) == 0 ?
		    "address" : "name");
		misses++;
	}
	if (f->nquery == 0 && f->ntype > 0 && n == 0) {
		fprintf(stderr, "unboundtool: no %srecord was found\n", types);
		misses++;
	}
	return misses;
}

/* The list, or the counts with -s; then the misses. */
static int
show(const struct hosts_opts *o, const struct conf *view)
{
	const struct conf_rec **v;
	struct hosts_counts k;
	size_t n, *hits;
	int rv, misses;

	if (hosts_sort(view, o->order, &v, &n) == -1)
		die("%s", strerror(errno));
	if ((hits = calloc(o->filter.nquery + 1, sizeof(*hits))) == NULL)
		die("%s", strerror(errno));
	n = hosts_filter(view, &o->filter, v, n, hits);
	memset(&k, 0, sizeof(k));
	if (hosts_count(view, v, n, &k) == -1)
		die("%s", strerror(errno));
	if (o->summary)
		rv = o->csv ? hosts_summary_csv(stdout, view, &k) :
		    hosts_summary(stdout, view, &k);
	else
		rv = o->csv ? hosts_csv(stdout, view, v, n) :
		    hosts_table(stdout, view, v, n);
	if (rv == -1)
		die("%s", strerror(errno));
	if (!o->summary && !o->csv) {
		putchar('\n');
		hosts_totals(stdout, view, &k);
	}
	if (fflush(stdout) == EOF || ferror(stdout))
		die("standard output: %s", strerror(errno));
	misses = report_misses(&o->filter, hits, n);
	hosts_counts_free(&k);
	free(hits);
	free(v);
	return misses;
}

int
cmd_hosts(int argc, char *argv[])
{
	struct hosts_opts o;
	struct conf *c, *view, *merged = NULL;
	struct imported_file imp;
	FILE *f;
	int misses, rv;

	if (options(&o, argc, argv) == 1)
		return 0;
	unveil_reading(o.file, NULL);
	f = open_file(o.file);
	c = load_conf(f, o.file);
	view = c;
	if (read_includes(c, &imp)) {
		if ((merged = calloc(1, sizeof(*merged))) == NULL ||
		    conf_merge(c, o.file, imp.conf, imp.path, merged) == -1)
			die("%s", strerror(errno));
		view = merged;
	}
	drop_rpath();

	misses = show(&o, view);
	print_problems(o.file, view);
	rv = view->problems_total > 0 || misses > 0;
	if (merged != NULL) {
		conf_free(merged);
		free(merged);
	}
	imported_file_free(&imp);
	conf_free(c);
	free(c);
	return rv;
}
