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
 * unboundtool tidy: lay out unbound.conf(5) evenly.
 *
 * Only blanks change (tidy.c).  Before the new text is saved it must have
 * the same lines once blanks are set aside, read without problems, and
 * hold the same statements as unbound reads them; it is then saved as add
 * saves (save.c).  The meaning does not change, so unbound need not reload.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "conf.h"
#include "save.h"
#include "tidy.h"
#include "unboundtool.h"

void
usage_tidy(FILE *f)
{
	fputs("unboundtool tidy [-Dny] [-f file]\n", f);
}

static const char help_text[] =
    "\n"
    "Lay out an unbound.conf(5) file evenly: statements one level in\n"
    "from their clause, records one level in from their local-zone,\n"
    "using the indent most of the file already uses; blanks in\n"
    "records evened out and blanks at the ends of lines removed.\n"
    "Only blanks change.\n"
    "\n"
    "  -D       do not test the new file with unbound-checkconf\n"
    "  -n       only show what would change (exit 1 if anything would)\n"
    "  -y       save without asking first\n"
    "  -f file  tidy file instead of " DEFAULT_CONF "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_tidy(stdout);
	fputs(help_text, stdout);
}

static void
show(const char *file, const struct tidy *t)
{
	size_t i;

	printf("%s: one level is %s, as most statements have it;\n"
	    "local-zone lines are %s, their records one level in.\n", file,
	    t->unit_desc, t->zone_level ? "one level in" : "not indented");
	printf("%zu line%s change%s:\n\n", t->nlines,
	    t->nlines == 1 ? "" : "s", t->nlines == 1 ? "s" : "");
	for (i = 0; i < t->nchange; i++) {
		const struct tidy_change *ch = &t->change[i];

		if (ch->first == ch->last)
			printf("  line %zu: %s\n", ch->first, ch->what);
		else
			printf("  lines %zu-%zu: %s\n", ch->first, ch->last,
			    ch->what);
	}
	putchar('\n');
}

static int
same_records(const struct conf *a, const struct conf *b)
{
	size_t i;

	if (a->nrec != b->nrec || a->nzone != b->nzone)
		return 0;
	for (i = 0; i < a->nrec; i++) {
		const struct conf_rec *x = &a->rec[i], *y = &b->rec[i];

		if (strcmp(x->name, y->name) != 0 ||
		    strcmp(x->type, y->type) != 0 ||
		    strcmp(x->data, y->data) != 0 || x->ttl != y->ttl ||
		    x->has_ttl != y->has_ttl || x->ip != y->ip ||
		    x->zone != y->zone)
			return 0;
	}
	return 1;
}

/* The options of tidy. */
struct tidy_opts {
	const char	*file;
	int		 no_test;
	int		 dry;
	int		 no_ask;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct tidy_opts *o, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:hny")) != -1) {
		switch (ch) {
		case 'D':
			o->no_test = 1;
			break;
		case 'f':
			o->file = optarg;
			break;
		case 'h':
			help();
			return 1;
		case 'n':
			o->dry = 1;
			break;
		case 'y':
			o->no_ask = 1;
			break;
		case ':':
			die_usage(usage_tidy, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_tidy, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_tidy, "unexpected argument \"%s\"",
		    argv[optind]);
	if (o->dry && o->no_ask)
		die_usage(usage_tidy, "-n and -y cannot be combined");
	return 0;
}

/*
 * The file, with its length in *len.  -n only reads, so it needs neither
 * root nor the write sandbox; else save_open() opens it in *sv.
 */
static char *
read_text(const struct tidy_opts *o, struct save *sv, size_t *len)
{
	char *text;

	if (o->dry) {
		FILE *f = open_file(o->file);

		text = read_all(f, o->file, len);
		fclose(f);
		return text;
	}
	save_open(sv, o->file, "tidy");
	*len = sv->len;
	return sv->text;
}

/* The file read; it must have no problems. */
static struct conf *
parse_clean(const struct tidy_opts *o, const char *text, size_t len)
{
	struct conf *c;
	struct imported_file imp;

	if ((c = calloc(1, sizeof(*c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(text, len, c) == -1)
		die("%s: %s", o->file, strerror(errno));
	/* Only the other includes matter here: they are problems. */
	read_includes(c, &imp);
	imported_file_free(&imp);
	if (o->dry)
		drop_rpath();
	if (c->problems_total > 0) {
		print_problems(o->file, c);
		die("%s has problems: fix them before tidying it", o->file);
	}
	return c;
}

/* Only blanks may differ from text, and unbound must read the same file. */
static void
check_same(const char *file, const char *text, size_t len,
    const struct tidy *t, const struct conf *c)
{
	struct conf *nc;

	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(t->text, t->len, nc) == -1)
		die("%s", strerror(errno));
	if (!tidy_only_blanks(text, len, t->text, t->len) ||
	    nc->problems_total != 0 || !same_records(c, nc) ||
	    !conf_same_statements(c, nc, NULL, 0))
		die("tidying %s would change more than blanks: nothing was "
		    "changed (please report this)", file);
	conf_free(nc);
	free(nc);
}

int
cmd_tidy(int argc, char *argv[])
{
	struct tidy_opts o = { DEFAULT_CONF, 0, 0, 0 };
	struct conf *c;
	struct tidy t;
	struct save sv;
	char *text;
	size_t len;

	if (options(&o, argc, argv) == 1)
		return 0;
	text = read_text(&o, &sv, &len);
	c = parse_clean(&o, text, len);
	memset(&t, 0, sizeof(t));
	if (tidy_run(text, len, c, &t) == -1)
		die("%s", strerror(errno));
	if (t.nlines == 0)
		printf("%s is already tidy.\n", o.file);
	else {
		check_same(o.file, text, len, &t, c);
		show(o.file, &t);
		if (o.dry)
			return 1;
		if (!o.no_ask) {
			char q[PATH_MAX + 32];

			snprintf(q, sizeof(q), "Save the tidied %s? [y/N]",
			    o.file);
			if (!ask_yes(q))
				stopped();
		}
		save_replace(&sv, t.text, t.len, o.no_test);
		printf("\nTidied %s.\nThe previous version is %s.\n", o.file,
		    sv.backup);
		printf("\nOnly blanks changed, so unbound does not need to "
		    "reload.\n");
	}

	tidy_free(&t);
	conf_free(c);
	free(c);
	free(text);
	return 0;
}
