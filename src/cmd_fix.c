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
 * unboundtool fix: put right the records of unbound.conf(5) that check
 * finds wrong, asking where the file does not show what is meant (fix.c).
 *
 * The changes are shown and asked about.  The new file must read back
 * without problems, hold every other statement unchanged and in order,
 * give no check problem on a new or rewritten line and pass
 * unbound-checkconf before it replaces the old one, which is kept with the
 * date in its name (save.c).  The last step offers to reload unbound.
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

#include "check.h"
#include "conf.h"
#include "fix.h"
#include "save.h"
#include "text.h"
#include "unboundtool.h"

#define SHOW_MAX	(CONF_NAME_MAX + 1)

void
usage_fix(FILE *f)
{
	fputs("unboundtool fix [-Dnty] [-f file]\n", f);
}

static const char help_text[] =
    "\n"
    "Put right the records of an unbound.conf(5) file that check finds\n"
    "wrong: copies go, and reverse records are added, renamed or\n"
    "removed to match the A records.  Where the file does not show\n"
    "what is meant, it asks.  Then it offers to reload unbound.\n"
    "\n"
    "  -D       do not test the new file with unbound-checkconf\n"
    "  -n       only show what would change, taking the default\n"
    "           answers (exit 1 if anything would)\n"
    "  -t       also give records the TTL most records in their zone\n"
    "           have\n"
    "  -y       take the default answers, and save without asking\n"
    "           first\n"
    "  -f file  change file instead of " DEFAULT_CONF "\n"
    "  -h       show this help\n";

static void
help(void)
{
	fputs("usage: ", stdout);
	usage_fix(stdout);
	fputs(help_text, stdout);
}

static const char *
vis(const char *s, char *buf)
{
	text_vis(buf, SHOW_MAX, s);
	return buf;
}

static const char *
ip_of(uint32_t ip, char *buf)
{
	text_format_ip(ip, buf, TEXT_IP_BUFSZ);
	return buf;
}

/* A statement as written in the old text, on one line. */
static void
show_stmt(const char *text, const struct conf_rec *r, const char *mark)
{
	char part[1024], line[1100];
	size_t n = r->place.end_off - r->place.start_off;

	snprintf(part, sizeof(part), "%.*s", (int)(n < 1000 ? n : 1000),
	    text + r->place.start_off);
	text_vis(line, sizeof(line), part);
	printf("      %s %s\n", mark, line);
}

/* One choice of a list: number, name, address, line. */
static void
option(size_t k, const char *name, uint32_t ip, size_t line)
{
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ];

	printf("  %4zu  %-28s %-15s  line %zu\n", k, vis(name, n1),
	    ip_of(ip, a1), line);
}

static void
list_choices(const struct conf *c, const struct fix_question *q, int by_data)
{
	size_t i;

	putchar('\n');
	for (i = 0; i < q->nopt; i++) {
		const struct conf_rec *r = &c->rec[q->opt[i]];

		option(i + 1, by_data ? r->data : r->name, r->ip,
		    r->place.line);
	}
	putchar('\n');
}

/* The question, up to where the answer goes. */
static void
tell_question(const struct fix *f, const struct fix_question *q)
{
	const struct conf *c = f->c;
	const struct conf_rec *r = &c->rec[q->rec], *ref = &c->rec[q->ref];
	char n1[SHOW_MAX], n2[SHOW_MAX], a1[TEXT_IP_BUFSZ], a2[TEXT_IP_BUFSZ];

	putchar('\n');
	switch (q->kind) {
	case FIX_Q_ADDRESS:
		printf("%s has %zu addresses, and unbound gives out each in "
		    "turn:\n", vis(r->name, n1), q->nopt);
		list_choices(c, q, 0);
		break;
	case FIX_Q_REMOVE:
		if (q->why == FIX_STALE)
			printf("Line %zu: the reverse record for %s names %s,\n"
			    "whose address is %s (line %zu); no A record has "
			    "%s:\n\n", r->place.line, ip_of(r->ip, a1),
			    vis(r->data, n1), ip_of(ref->ip, a2),
			    ref->place.line, a1);
		else if (q->why == FIX_ORPHAN)
			printf("Line %zu: the reverse record for %s names %s,\n"
			    "which has no A record:\n\n", r->place.line,
			    ip_of(r->ip, a1), vis(r->data, n1));
		else
			printf("Line %zu: %s has a second reverse record, "
			    "naming %s;\nthe one on line %zu names %s, whose "
			    "address it is:\n\n", r->place.line,
			    ip_of(r->ip, a1), vis(r->data, n1), ref->place.line,
			    vis(ref->data, n2));
		show_stmt(f->text, r, " ");
		putchar('\n');
		break;
	case FIX_Q_KEEP_PTR:
		printf("%s has %zu reverse records, and none or more than one "
		    "names a host\nwith that address:\n", ip_of(r->ip, a1),
		    q->nopt);
		list_choices(c, q, 1);
		break;
	case FIX_Q_RENAME:
		printf("Line %zu: the reverse record for %s names %s, but %s\n"
		    "is the address of these hosts:\n", r->place.line,
		    ip_of(r->ip, a1), vis(r->data, n1), a1);
		list_choices(c, q, 0);
		break;
	case FIX_Q_MISSING:
		printf("%s is the address of these hosts, and has no reverse "
		    "record:\n", ip_of(r->ip, a1));
		list_choices(c, q, 0);
		break;
	}
}

static const char *
question_text(const struct fix_question *q, char *buf, size_t size)
{
	switch (q->kind) {
	case FIX_Q_ADDRESS:
		snprintf(buf, size, "Which address stays: 1 to %zu, or a for "
		    "all", q->nopt);
		break;
	case FIX_Q_KEEP_PTR:
		snprintf(buf, size, "Which one stays: 1 to %zu, or a for all",
		    q->nopt);
		break;
	case FIX_Q_RENAME:
		snprintf(buf, size, "Which host should it name: 1 to %zu, or n "
		    "to leave it as it is", q->nopt);
		break;
	default:
		snprintf(buf, size, "Which host should its reverse record "
		    "name: 1 to %zu, or n for none", q->nopt);
		break;
	}
	return buf;
}

/* What the default answer does, for -n and -y. */
static const char *
default_text(const struct fix_question *q)
{
	switch (q->kind) {
	case FIX_Q_REMOVE:
		return "remove it";
	case FIX_Q_ADDRESS:
	case FIX_Q_KEEP_PTR:
		return "all stay";
	case FIX_Q_RENAME:
		return "it stays as it is";
	default:
		return "none is added";
	}
}

static size_t
get_answer(const struct fix_question *q)
{
	char text[128];
	const char *none = q->kind == FIX_Q_ADDRESS ||
	    q->kind == FIX_Q_KEEP_PTR ? "a" : "n";
	char *a;
	size_t k;

	if (q->kind == FIX_Q_REMOVE)
		return ask_yes_default("Remove it? [Y/n]") ? 1 : 0;
	question_text(q, text, sizeof(text));
	for (;;) {
		if ((a = ask(text, none)) == NULL)
			stopped();
		if (strcmp(a, none) == 0 || strcmp(a, none[0] == 'a' ? "all" :
		    "no") == 0)
			return 0;
		if ((k = text_number(a, q->nopt)) > 0)
			return k;
		printf("  Not accepted: give a number from 1 to %zu, or %s.\n",
		    q->nopt, none);
	}
}

/* Ask the questions of one step, or take their defaults. */
static void
ask_all(struct fix *f, size_t n, int no_ask)
{
	struct fix_question *qs;
	size_t i;

	if (n == 0)
		return;
	/* Answers may add to f; keep the questions apart. */
	if ((qs = malloc(n * sizeof(*qs))) == NULL)
		die("%s", strerror(errno));
	memcpy(qs, f->q, n * sizeof(*qs));
	for (i = 0; i < n; i++) {
		size_t answer;

		tell_question(f, &qs[i]);
		if (no_ask) {
			answer = fix_default(&qs[i]);
			printf("Taking the default: %s.\n",
			    default_text(&qs[i]));
		} else
			answer = get_answer(&qs[i]);
		fix_answer(f, &qs[i], answer);
	}
	free(qs);
}

/* Why a record goes. */
static void
tell_removed(const struct fix *f, const struct conf_rec *r)
{
	const struct conf *c = f->c;
	const struct fix_rec *fr = &f->r[r - c->rec];
	const struct conf_rec *ref = &c->rec[fr->ref];
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ];

	printf("  line %zu: remove it: ", r->place.line);
	switch (fr->why) {
	case FIX_COPY:
		printf("the same record is on line %zu", ref->place.line);
		if (ref->ttl != r->ttl)
			printf(", with TTL %lu, which unbound gives out",
			    (unsigned long)ref->ttl);
		break;
	case FIX_OTHER_ADDRESS:
		printf("%s keeps %s (line %zu)", vis(ref->name, n1),
		    ip_of(ref->ip, a1), ref->place.line);
		break;
	case FIX_WITH_HOST:
		printf("it names %s at %s, which goes (line %zu)",
		    vis(ref->name, n1), ip_of(ref->ip, a1), ref->place.line);
		break;
	case FIX_STALE:
		printf("it names %s, whose address is %s (line %zu)",
		    vis(r->data, n1), ip_of(ref->ip, a1), ref->place.line);
		break;
	case FIX_ORPHAN:
		printf("it names %s, which has no A record", vis(r->data, n1));
		break;
	case FIX_SECOND:
		printf("the reverse record on line %zu names %s, whose "
		    "address it is", ref->place.line, vis(ref->data, n1));
		break;
	default:
		printf("the reverse record for %s on line %zu stays",
		    ip_of(ref->ip, a1), ref->place.line);
		break;
	}
	printf("%s\n", fr->asked ? " (asked)" : "");
}

static void
tell_changed(const struct fix *f, const struct conf_rec *r)
{
	const struct conf *c = f->c;
	const struct fix_rec *fr = &f->r[r - c->rec];
	char n1[SHOW_MAX], n2[SHOW_MAX], a1[TEXT_IP_BUFSZ];

	printf("  line %zu: change it: ", r->place.line);
	if (fr->target >= 0)
		printf("%s is the address of %s, not of %s", ip_of(r->ip, a1),
		    vis(c->rec[fr->target].name, n1), vis(r->data, n2));
	if (fr->target >= 0 && fr->set_ttl)
		printf("; ");
	if (fr->set_ttl) {
		const char *z = conf_rec_zone(c, r);

		printf("TTL %lu, as %zu of the %zu records in %s have",
		    (unsigned long)fr->ttl, fr->ttl_have, fr->ttl_of,
		    vis(z != NULL ? z : "", n1));
	}
	printf("%s\n", fr->asked ? " (asked)" : "");
}

static void
tell_added(const struct fix *f, const struct fix_add *a)
{
	const struct conf_rec *r = &f->c->rec[a->a];
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ];

	if (a->spot.before != NULL)
		printf("  before line %zu: ", a->spot.before->place.line);
	else if (a->spot.after != NULL)
		printf("  after line %zu: ", a->spot.after->place.line);
	else
		printf("  at the end: ");
	printf("add the reverse record for %s (%s)%s\n", vis(r->name, n1),
	    ip_of(r->ip, a1), a->asked ? " (asked)" : "");
}

static void
part(const char **sep, size_t n, const char *what)
{
	if (n == 0)
		return;
	printf("%s%zu %s %s", *sep, n, plural(n, "record", "records"), what);
	*sep = ", ";
}

static void
show_changes(const char *file, const struct fix *f,
    const struct fix_result *res)
{
	const struct conf *c = f->c;
	const char *sep = "";
	size_t i;

	printf("\n%s: ", file);
	part(&sep, res->removed, "to remove");
	part(&sep, res->rewritten, "to change");
	part(&sep, res->added, "to add");
	printf(":\n\n");
	for (i = 0; i < res->nch; i++) {
		const struct fix_change *ch = &res->ch[i];
		const struct conf_rec *r = &c->rec[ch->rec];
		char line[FIX_STMT_MAX + 64];

		switch (ch->kind) {
		case FIX_REMOVE:
			tell_removed(f, r);
			show_stmt(f->text, r, "-");
			break;
		case FIX_REWRITE:
			tell_changed(f, r);
			show_stmt(f->text, r, "-");
			text_vis(line, sizeof(line), ch->stmt);
			printf("      + %s\n", line);
			break;
		default:
			tell_added(f, &f->add[ch->add]);
			text_vis(line, sizeof(line), ch->stmt);
			printf("      + %s\n", line);
			break;
		}
	}
}

/* What fix leaves as it is, and why. */
static void
show_left(const struct fix *f)
{
	const struct conf *c = f->c;
	char n1[SHOW_MAX], a1[TEXT_IP_BUFSZ];
	size_t i;

	if (f->nleft == 0)
		return;
	printf("\nLeft as they are:\n\n");
	for (i = 0; i < f->nleft; i++) {
		const struct fix_left *l = &f->left[i];
		const struct conf_rec *r = &c->rec[l->rec];

		printf("  line %zu: ", r->place.line);
		if (l->what == FIX_LEFT_OUTSIDE)
			printf("the reverse record for %s names %s, which is "
			    "in no zone of this file\n", ip_of(r->ip, a1),
			    vis(r->data, n1));
		else if (l->what == FIX_LEFT_WRITTEN)
			printf("the reverse record for %s should name %s, but "
			    "fix cannot rewrite it as it is written\n",
			    ip_of(r->ip, a1), vis(c->rec[l->ref].name, n1));
		else
			printf("too many records to choose from: put it right "
			    "by hand\n");
	}
}

/* How many problems check finds, not counting notes. */
static size_t
problems(const struct conf *c)
{
	struct findings found;
	size_t count;

	memset(&found, 0, sizeof(found));
	if (check_run(c, &found) == -1)
		die("%s", strerror(errno));
	count = found.n - found.notes;
	check_free(&found);
	return count;
}

static void
tell_remaining(size_t n)
{
	if (n > 0)
		printf("\nunboundtool check still finds %zu %s that fix leaves "
		    "to you.\n", n, plural(n, "problem", "problems"));
}

/* The options of fix. */
struct fix_opts {
	const char	*file;
	int		 no_test;
	int		 dry;
	int		 no_ask;
	int		 ttls;
};

/* The options; 1 if -h asked for the help, which is shown. */
static int
options(struct fix_opts *o, int argc, char *argv[])
{
	int ch;

	while ((ch = getopt(argc, argv, ":Df:hnty")) != -1) {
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
		case 't':
			o->ttls = 1;
			break;
		case 'y':
			o->no_ask = 1;
			break;
		case ':':
			die_usage(usage_fix, "option -%c needs a value",
			    optopt);
			break;
		default:
			die_usage(usage_fix, "unknown option -%c", optopt);
			break;
		}
	}
	if (optind < argc)
		die_usage(usage_fix, "unexpected argument \"%s\"",
		    argv[optind]);
	if (o->dry && o->no_ask)
		die_usage(usage_fix, "-n and -y cannot be combined");
	return 0;
}

/*
 * The file, with its length in *len.  -n only reads, so it needs neither
 * root nor the write sandbox; else save_open() opens it in *sv.
 */
static char *
read_text(const struct fix_opts *o, struct save *sv, size_t *len)
{
	char *text;

	if (o->dry) {
		FILE *fp = open_file(o->file);

		text = read_all(fp, o->file, len);
		fclose(fp);
		return text;
	}
	save_open(sv, o->file, "fix");
	*len = sv->len;
	return sv->text;
}

/* The file read; it must have no problems. */
static struct conf *
parse_clean(const struct fix_opts *o, const char *text, size_t len)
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
		die("%s has problems reading it: put them right by hand first",
		    o->file);
	}
	return c;
}

/* What to change: the copies, then the answers to each kind of question. */
static void
decide(struct fix *f, const struct fix_opts *o, struct fix_result *res)
{
	int take_default = o->dry || o->no_ask;

	fix_copies(f);
	ask_all(f, fix_ask_addresses(f), take_default);
	ask_all(f, fix_ask_reverse(f), take_default);
	if (o->ttls)
		fix_ttls(f);
	ask_all(f, fix_ask_missing(f), take_default);
	if (o->ttls)
		fix_ttls(f);
	if (f->oom || fix_build(f, res) == -1)
		die("%s", errno == EINVAL ? "two changes would overlap: "
		    "nothing was changed (please report this)" :
		    strerror(ENOMEM));
}

/*
 * The new text, read: it must read back cleanly, with every other
 * statement as it was, and no new problem on an added or rewritten line.
 */
static struct conf *
verify_new(const char *file, const struct conf *c,
    const struct fix_result *res)
{
	struct conf *nc;
	char why[CHECK_MSG_LEN + 64];

	if ((nc = calloc(1, sizeof(*nc))) == NULL ||
	    conf_parse(res->text, res->len, nc) == -1)
		die("%s", strerror(errno));
	switch (fix_verify(c, nc, res, why, sizeof(why))) {
	case -1:
		die("%s", strerror(errno));
		break;
	case 0:
		die("the new %s would be wrong: %s; nothing was changed "
		    "(please report this)", file, why);
		break;
	}
	return nc;
}

int
cmd_fix(int argc, char *argv[])
{
	struct fix_opts o = { DEFAULT_CONF, 0, 0, 0, 0 };
	struct conf *c, *nc;
	struct fix f;
	struct fix_result res;
	struct save sv;
	char *text;
	size_t len;

	if (options(&o, argc, argv) == 1)
		return 0;
	text = read_text(&o, &sv, &len);
	c = parse_clean(&o, text, len);
	if (fix_init(&f, c, text, len) == -1)
		die("%s", strerror(errno));
	decide(&f, &o, &res);
	if (res.nch == 0) {
		printf("\nNothing to change in %s.\n", o.file);
		show_left(&f);
		tell_remaining(problems(c));
		fix_free(&f);
		conf_free(c);
		free(c);
		free(text);
		return 0;
	}
	nc = verify_new(o.file, c, &res);
	show_changes(o.file, &f, &res);
	show_left(&f);
	tell_remaining(problems(nc));
	if (o.dry)
		return 1;
	if (!o.no_ask) {
		char q[PATH_MAX + 32];

		putchar('\n');
		snprintf(q, sizeof(q), "Make these changes to %s? [y/N]",
		    o.file);
		if (!ask_yes(q))
			stopped();
	}

	save_replace(&sv, res.text, res.len, o.no_test);
	printf("\nSaved the changes to %s.\n", o.file);
	printf("The previous version is %s.\n", sv.backup);
	save_offer_reload(&sv, "unbound gives out the fixed records now.");

	fix_result_free(&res);
	fix_free(&f);
	conf_free(nc);
	free(nc);
	conf_free(c);
	free(c);
	free(text);
	return 0;
}
