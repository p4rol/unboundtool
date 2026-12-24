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
 * unboundtool check: test unbound.conf(5) with unbound-checkconf, then
 * find mistakes among its local zones and records that unbound loads
 * without a word.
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

#include "check.h"
#include "conf.h"
#include "hosts.h"
#include "unboundtool.h"

void
usage_check(FILE *f)
{
	fputs("unboundtool check [-D] [-f file]\n", f);
}

static const char help_text[] =
    "\n"
    "Test an unbound.conf(5) file with unbound-checkconf, then find\n"
    "mistakes among its local zones and records, those of the file\n"
    "unboundtool import writes included.\n"
    "\n"
    "  -D       do not run unbound-checkconf\n"
    "  -f file  read file instead of " DEFAULT_CONF "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_check(stdout);
	fputs(help_text, stdout);
}

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(const char **file, int *no_test, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:h")) != -1) {
		switch (ch) {
		case 'D':
			*no_test = 1;
			break;
		case 'f':
			*file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case ':':
			die_usage(usage_check, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_check, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_check, "unexpected argument \"%s\"",
		    argv[optind]);
	return 0;
}

/*
 * unbound's own test, unless -D: what it says comes first.  1 if it
 * refuses the file.
 */
static int
run_checkconf(const char *file, int no_test, int have_cc)
{
	char *const argv_cc[] = { "unbound-checkconf",
	    (char *)(uintptr_t)file, NULL };

	if (no_test)
		return 0;
	if (!have_cc) {
		printf("%s is not here, so the file is not tested with it.\n",
		    CHECKCONF);
		return 0;
	}
	if (run_quiet(CHECKCONF, argv_cc) == 0)
		return 0;
	printf("%s: unbound-checkconf refused this file: its messages are "
	    "above.\n", file);
	return 1;
}

/* What check found, each on the line of the file it is in. */
static void
print_findings(const char *file, const struct conf *view,
    const struct imported_file *imp, const struct findings *found)
{
	size_t i;

	for (i = 0; i < found->n; i++) {
		size_t line = found->v[i].line;

		if (conf_line_imported(view, line))
			printf("%s:%zu: ", imp->path,
			    line - view->import_after);
		else
			printf("%s:%zu: ", file, line);
		printf("%s%s\n", found->v[i].note ? "note: " : "",
		    found->v[i].msg);
	}
}

/* What the last line counts. */
struct check_counts {
	size_t	records;
	int	have_imp;
	size_t	imported;	/* of the records */
	size_t	zones;
	size_t	problems;	/* reading the file */
	size_t	mistakes;	/* found */
	size_t	notes;
};

/*
 * "Record types: 33 A, 33 PTR", on a line of its own so that the summary
 * after it stays as it was before 0.8.1.
 */
static void
record_types(const struct conf *view)
{
	struct hosts_counts k;

	memset(&k, 0, sizeof(k));
	if (hosts_count_all(view, &k) == -1)
		die("%s", strerror(errno));
	fputs("Record types: ", stdout);
	if (k.n == 0)
		fputs("none", stdout);
	else
		hosts_types(stdout, &k);
	putchar('\n');
	hosts_counts_free(&k);
}

/* "66 records (64 imported), 1 local-zone: no problems found". */
static void
summary(const struct check_counts *n)
{
	printf("%zu %s", n->records, plural(n->records, "record", "records"));
	if (n->have_imp)
		printf(" (%zu imported)", n->imported);
	printf(", %zu %s", n->zones, plural(n->zones, "local-zone",
	    "local-zones"));
	if (n->problems > 0)
		printf(": %zu %s reading the file, and", n->problems,
		    plural(n->problems, "problem", "problems"));
	else
		fputc(':', stdout);
	if (n->mistakes == 0)
		printf(" no problems found");
	else
		printf(" %zu %s found", n->mistakes,
		    plural(n->mistakes, "problem", "problems"));
	if (n->problems > 0)
		printf(" in what was read");
	if (n->notes > 0)
		printf(", and %zu %s", n->notes,
		    plural(n->notes, "note", "notes"));
	putchar('\n');
}

int
cmd_check(int argc, char *argv[])
{
	struct conf *c, *view, *merged = NULL;
	struct findings found;
	struct imported_file imp;
	struct check_counts n;
	const char *file = DEFAULT_CONF;
	FILE *f;
	size_t i;
	int no_test = 0, refused, changed = 0, have_cc;

	if (options(&file, &no_test, argc, argv) == 1)
		return 0;
	/* Before unveil, which makes access(2) refuse what execv(2) may run. */
	have_cc = !no_test && access(CHECKCONF, X_OK) == 0;
	unveil_reading(file, have_cc ? CHECKCONF : NULL);
	f = open_file(file);
	c = load_conf(f, file);
	memset(&n, 0, sizeof(n));
	n.have_imp = read_includes(c, &imp);
	refused = run_checkconf(file, no_test, have_cc);
	drop_rpath();

	/* The records of import's file are checked with the file's own. */
	view = c;
	if (n.have_imp) {
		if ((merged = calloc(1, sizeof(*merged))) == NULL ||
		    conf_merge(c, file, imp.conf, imp.path, merged) == -1)
			die("%s", strerror(errno));
		view = merged;
		n.imported = imp.conf->nrec;
	}

	/* What could not be read comes next: the checks miss it. */
	print_problems(file, view);
	memset(&found, 0, sizeof(found));
	if (check_run(view, &found) == -1)
		die("%s", strerror(errno));
	if (n.have_imp && !imp.intact) {
		changed = 1;
		printf("%s:%zu: %s was changed since unboundtool import wrote "
		    "it: the next import puts it back\n", file,
		    c->incl[imp.incl].line, imp.path);
	}
	print_findings(file, view, &imp, &found);

	n.records = view->nrec;
	for (i = 0; i < c->nzone; i++)
		n.zones += conf_zone_real(&c->zone[i]);
	n.problems = view->problems_total;
	n.mistakes = found.n - found.notes + (size_t)refused +
	    (size_t)changed;
	n.notes = found.notes;
	record_types(view);
	summary(&n);
	if (fflush(stdout) == EOF || ferror(stdout))
		die("standard output: %s", strerror(errno));

	check_free(&found);
	if (merged != NULL) {
		conf_free(merged);
		free(merged);
	}
	imported_file_free(&imp);
	conf_free(c);
	free(c);
	return n.mistakes > 0 || n.problems > 0;
}
