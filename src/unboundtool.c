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
 * unboundtool: add, list, check, fix, import, remove and tidy the local
 * zones and records in an OpenBSD unbound.conf(5).
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <sys/wait.h>

#include <errno.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "imported.h"
#include "save.h"
#include "text.h"
#include "unboundtool.h"

#define READ_ONLY	"stdio rpath unveil"
/* check runs unbound-checkconf, then drops to "stdio". */
#define CHECK_PROMISES	"stdio rpath proc exec unveil"
/*
 * add, fix, import, remove and tidy write the file and run
 * unbound-checkconf (and rcctl); they unveil and then narrow these.  fix
 * -n, import -n and tidy -n drop to "stdio".
 */
#define WRITES		"stdio rpath wpath cpath fattr chown proc exec unveil"

static const struct command {
	const char	*name;
	int		(*run)(int, char *[]);
	usage_fn	*usage;
	const char	*promises;	/* pledge(2) before it runs */
} commands[] = {
	{ "add",	cmd_add,	usage_add,	WRITES },
	{ "check",	cmd_check,	usage_check,	CHECK_PROMISES },
	{ "fix",	cmd_fix,	usage_fix,	WRITES },
	{ "hosts",	cmd_hosts,	usage_hosts,	READ_ONLY },
	{ "import",	cmd_import,	usage_import,	WRITES },
	{ "remove",	cmd_remove,	usage_remove,	WRITES },
	{ "tidy",	cmd_tidy,	usage_tidy,	WRITES },
};

#define NCOMMANDS	(sizeof(commands) / sizeof(commands[0]))

static void
usage(FILE *f)
{
	size_t i;

	for (i = 0; i < NCOMMANDS; i++) {
		fputs(i == 0 ? "usage: " : "       ", f);
		commands[i].usage(f);
	}
	fputs("       unboundtool -h | -V\n", f);
}

static const char help_text[] =
    "\n"
    "Add, list, check, fix, import, remove and tidy the local zones and\n"
    "records of OpenBSD unbound(8).\n"
    "\n"
    "  add      add a host and its reverse record to\n"
    "           " DEFAULT_CONF ", asking for its\n"
    "           details\n"
    "  check    find mistakes in " DEFAULT_CONF "\n"
    "  fix      put right the records check finds wrong in\n"
    "           " DEFAULT_CONF ", adding missing\n"
    "           reverse records\n"
    "  hosts    list the local-data and local-data-ptr records in\n"
    "           " DEFAULT_CONF "\n"
    "  import   keep hosts listed by another tool, such as dhcptool,\n"
    "           in a file of their own that unbound.conf includes\n"
    "  remove   remove a host and its reverse record from\n"
    "           " DEFAULT_CONF "\n"
    "  tidy     lay out " DEFAULT_CONF " evenly\n"
    "\n"
    "Run \"unboundtool COMMAND -h\" for the options of a command.\n";

static void
help(void)
{
	usage(stdout);
	fputs(help_text, stdout);
}

static void vwarn_prefixed(const char *, va_list) PRINTF_LIKE(1, 0);

static void
vwarn_prefixed(const char *fmt, va_list ap)
{
	fputs("unboundtool: ", stderr);
	vfprintf(stderr, fmt, ap);
	fputc('\n', stderr);
}

void
die(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vwarn_prefixed(fmt, ap);
	va_end(ap);
	exit(1);
}

void
die_usage(usage_fn *u, const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vwarn_prefixed(fmt, ap);
	va_end(ap);
	if (u == usage)
		usage(stderr);
	else {
		fputs("usage: ", stderr);
		u(stderr);
	}
	exit(1);
}

FILE *
open_file(const char *name)
{
	FILE *f;

	if ((f = fopen(name, "r")) == NULL)
		die("%s: %s", name, strerror(errno));
	return f;
}

void
unveil_reading(const char *file, const char *run)
{
#ifdef __OpenBSD__
	char dir[PATH_MAX];

	if (save_dir_of(file, dir, sizeof(dir)) == -1)
		die("%s: %s", file, strerror(errno));
	if (unveil(dir, "r") == -1 ||
	    (run != NULL && unveil(run, "x") == -1) || unveil(NULL, NULL) == -1)
		die("unveil: %s", strerror(errno));
	if (pledge(run != NULL ? "stdio rpath proc exec" : "stdio rpath",
	    NULL) == -1)
		die("pledge: %s", strerror(errno));
#else
	(void)file;
	(void)run;
#endif
}

void
drop_rpath(void)
{
#ifdef __OpenBSD__
	if (pledge("stdio", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
}

char *
read_all(FILE *f, const char *name, size_t *len)
{
	char *buf = NULL, *nbuf;
	size_t cap = 0, n = 0, r;

	for (;;) {
		size_t want;

		if (n == cap) {
			/* One byte over the limit tells full from too long. */
			size_t ncap = cap ? cap * 2 : 65536;

			if (cap > MAX_FILE_SIZE)
				die("%s: larger than 256 MB", name);
			if (ncap > MAX_FILE_SIZE + 1)
				ncap = MAX_FILE_SIZE + 1;
			if ((nbuf = realloc(buf, ncap)) == NULL)
				die("%s: %s", name, strerror(errno));
			buf = nbuf;
			cap = ncap;
		}
		want = cap - n;
		r = fread(buf + n, 1, want, f);
		n += r;
		if (r < want) {
			if (ferror(f))
				die("%s: %s", name, strerror(errno));
			break;
		}
	}
	*len = n;
	return buf;
}

struct conf *
load_conf(FILE *f, const char *name)
{
	struct conf *c;
	char *buf;
	size_t len;

	buf = read_all(f, name, &len);
	fclose(f);
	/* struct conf holds its problems inline: keep it off the stack. */
	if ((c = calloc(1, sizeof(*c))) == NULL)
		die("%s", strerror(errno));
	if (conf_parse(buf, len, c) == -1)
		die("%s: %s", name, strerror(errno));
	free(buf);
	return c;
}

/* Is the file at path one import wrote?  Its text in *text if so. */
static int
read_if_ours(const char *path, char **text, size_t *len)
{
	char head[64];
	size_t n;
	FILE *f;

	if ((f = fopen(path, "r")) == NULL)
		return 0;
	n = fread(head, 1, sizeof(head), f);
	if (!imported_is_ours(head, n)) {
		fclose(f);
		return 0;
	}
	rewind(f);
	*text = read_all(f, path, len);
	fclose(f);
	return 1;
}

int
read_includes(struct conf *c, struct imported_file *imp)
{
	char shown[CONF_NAME_MAX + 1];
	size_t i;
	int found = 0;

	memset(imp, 0, sizeof(*imp));
	for (i = 0; i < c->nincl; i++) {
		const struct conf_include *in = &c->incl[i];
		char *text;
		size_t len;

		text_vis(shown, sizeof(shown), in->path);
		if (in->too_long || !read_if_ours(in->path, &text, &len)) {
			conf_add_problem(c, in->line, "include: \"%s\" is not "
			    "read: its records are left out", shown);
			continue;
		}
		if (!in->toplevel) {
			conf_add_problem(c, in->line, "\"%s\" is the file "
			    "unboundtool import writes: include it with "
			    "include-toplevel:, as import does", shown);
			free(text);
			continue;
		}
		if (found) {
			conf_add_problem(c, in->line, "\"%s\" is a second file "
			    "written by unboundtool import: only the first is "
			    "read (line %zu)", shown, c->incl[imp->incl].line);
			free(text);
			continue;
		}
		found = 1;
		imp->incl = i;
		snprintf(imp->path, sizeof(imp->path), "%s", in->path);
		imp->text = text;
		imp->len = len;
		imp->intact = imported_intact(text, len);
		if ((imp->conf = calloc(1, sizeof(*imp->conf))) == NULL ||
		    conf_parse(text, len, imp->conf) == -1)
			die("%s: %s", in->path, strerror(errno));
		if (imp->conf->problems_total > 0)
			conf_add_problem(c, in->line, "\"%s\" has problems; "
			    "\"unboundtool check\" lists them", shown);
	}
	return found;
}

void
print_problems(const char *name, const struct conf *c)
{
	size_t i;

	for (i = 0; i < c->nproblems; i++) {
		size_t line = c->problems[i].line;

		if (conf_line_imported(c, line))
			fprintf(stderr, "unboundtool: %s:%zu: %s\n",
			    c->import_name, line - c->import_after,
			    c->problems[i].msg);
		else
			fprintf(stderr, "unboundtool: %s:%zu: %s\n", name, line,
			    c->problems[i].msg);
	}
	if (c->problems_total > c->nproblems)
		fprintf(stderr, "unboundtool: %s: %zu more problems not "
		    "shown\n", name, c->problems_total - c->nproblems);
}

/*
 * Signals that would stop unboundtool half-way through changing its files
 * are held while it changes them, and act once the files are whole again.
 */
static sigset_t	 unheld;
static int	 holding;

void
hold_signals(void)
{
	sigset_t s;

	sigemptyset(&s);
	sigaddset(&s, SIGHUP);
	sigaddset(&s, SIGINT);
	sigaddset(&s, SIGTERM);
	if (sigprocmask(SIG_BLOCK, &s, &unheld) == 0)
		holding = 1;
}

void
release_signals(void)
{
	if (holding) {
		holding = 0;
		sigprocmask(SIG_SETMASK, &unheld, NULL);
	}
}

int
run_shown(const char *path, char *const argv[])
{
	pid_t pid;
	int status;

	fflush(stdout);
	fflush(stderr);
	if ((pid = fork()) == -1)
		return -1;
	if (pid == 0) {
		/* The program can be stopped while unboundtool holds on. */
		release_signals();
		execv(path, argv);
		fprintf(stderr, "unboundtool: %s: %s\n", path, strerror(errno));
		_exit(127);
	}
	while (waitpid(pid, &status, 0) == -1)
		if (errno != EINTR)
			return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

int
run_quiet(const char *path, char *const argv[])
{
	char buf[512];
	pid_t pid;
	int fd[2], status;

	fflush(stdout);
	fflush(stderr);
	if (pipe(fd) == -1)
		return -1;
	if ((pid = fork()) == -1) {
		close(fd[0]);
		close(fd[1]);
		return -1;
	}
	if (pid == 0) {
		release_signals();
		close(fd[0]);
		if (dup2(fd[1], STDOUT_FILENO) == -1)
			_exit(127);
		close(fd[1]);
		execv(path, argv);
		fprintf(stderr, "unboundtool: %s: %s\n", path, strerror(errno));
		_exit(127);
	}
	close(fd[1]);
	/* Its standard output is read and dropped, so it never blocks. */
	for (;;) {
		ssize_t r = read(fd[0], buf, sizeof(buf));

		if (r == 0 || (r == -1 && errno != EINTR))
			break;
	}
	close(fd[0]);
	while (waitpid(pid, &status, 0) == -1)
		if (errno != EINTR)
			return -1;
	return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

#define ANSWER_MAX	1024

char *
ask(const char *question, const char *def)
{
	static char *line;
	static size_t cap;
	ssize_t n;
	char *p;

	if (def != NULL && def[0] != '\0')
		printf("%s [%s]: ", question, def);
	else
		printf("%s: ", question);
	fflush(stdout);
	if ((n = getline(&line, &cap, stdin)) == -1) {
		putchar('\n');
		return NULL;
	}
	while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r' ||
	    line[n - 1] == ' ' || line[n - 1] == '\t'))
		line[--n] = '\0';
	/* Answers from a file or pipe: show them, as a terminal would. */
	if (!isatty(STDIN_FILENO)) {
		char shown[64];

		text_vis(shown, sizeof(shown), line);
		printf("%s\n", shown);
	}
	for (p = line; *p == ' ' || *p == '\t'; p++)
		;
	if (*p == '\0' && def != NULL)
		return (char *)(uintptr_t)def;
	if (strlen(p) > ANSWER_MAX)
		p[ANSWER_MAX] = '\0';
	return p;
}

static int
is_yes(const char *a)
{
	return strcmp(a, "y") == 0 || strcmp(a, "Y") == 0 ||
	    strcmp(a, "yes") == 0 || strcmp(a, "Yes") == 0;
}

int
ask_yes(const char *question)
{
	char *a = ask(question, NULL);

	return a != NULL && is_yes(a);
}

int
ask_yes_default(const char *question)
{
	for (;;) {
		char *a = ask(question, NULL);

		if (a == NULL)
			stopped();
		if (a[0] == '\0' || is_yes(a))
			return 1;
		if (strcmp(a, "n") == 0 || strcmp(a, "N") == 0 ||
		    strcmp(a, "no") == 0 || strcmp(a, "No") == 0)
			return 0;
		printf("  Not accepted: answer y or n.\n");
	}
}

void
stopped(void)
{
	printf("Stopped: nothing was changed.\n");
	exit(1);
}

const char *
plural(size_t n, const char *one, const char *many)
{
	return n == 1 ? one : many;
}

int
main(int argc, char *argv[])
{
	size_t i;

	for (i = 0; argc >= 2 && i < NCOMMANDS; i++)
		if (strcmp(argv[1], commands[i].name) == 0) {
#ifdef __OpenBSD__
			if (pledge(commands[i].promises, NULL) == -1)
				die("pledge: %s", strerror(errno));
#endif
			return commands[i].run(argc - 1, argv + 1);
		}
#ifdef __OpenBSD__
	if (pledge("stdio", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
	if (argc < 2)
		die_usage(usage, "no command given");
	if (strcmp(argv[1], "-h") == 0 && argc == 2) {
		help();
		return 0;
	}
	if (strcmp(argv[1], "-V") == 0 && argc == 2) {
		puts("unboundtool " UNBOUNDTOOL_VERSION);
		return 0;
	}
	if (argv[1][0] == '-')
		die_usage(usage, "unknown option \"%s\": give the command "
		    "first", argv[1]);
	die_usage(usage, "unknown command \"%s\"", argv[1]);
}
