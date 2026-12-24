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
 * unboundtool.h: what the commands share.
 */
#ifndef UNBOUNDTOOL_H
#define UNBOUNDTOOL_H

#include <stddef.h>
#include <stdio.h>

#include "conf.h"
#include "imported.h"

#define UNBOUNDTOOL_VERSION	"0.9.1"
#define MAX_FILE_SIZE		((size_t)256 * 1024 * 1024)
/* Other paths are given only by the tests (make test-signal). */
#ifndef DEFAULT_CONF
#define DEFAULT_CONF		"/var/unbound/etc/unbound.conf"
#endif
#ifndef CHECKCONF
#define CHECKCONF		"/usr/sbin/unbound-checkconf"
#endif

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))
#else
#define PRINTF_LIKE(f, a)
#endif

typedef void usage_fn(FILE *);

_Noreturn void	die(const char *, ...) PRINTF_LIKE(1, 2);
_Noreturn void	die_usage(usage_fn *, const char *, ...) PRINTF_LIKE(2, 3);

/* Open a file for reading, or exit with a message. */
FILE	*open_file(const char *name);

/*
 * For a command that only reads: from here, see only the directory of file,
 * where unboundtool import keeps its file too, and run only run (unless
 * NULL).  Before the first file is opened.
 */
void	unveil_reading(const char *file, const char *run);

/* After the last file is open and the last program run: pledge("stdio"). */
void	 drop_rpath(void);

/* Read all of f, at most MAX_FILE_SIZE bytes, or exit with a message. */
char	*read_all(FILE *f, const char *name, size_t *len);

/*
 * Read and parse an open file, then close it; exit with a message if that
 * fails.  Free the result with conf_free(), then free().
 */
struct conf	*load_conf(FILE *f, const char *name);

/*
 * One line per problem on standard error, then a count of the rest; lines
 * of a merged conf's imported file are given as that file's.
 */
void	 print_problems(const char *name, const struct conf *c);

/*
 * Go through the includes of c: the include-toplevel: of a file that
 * import wrote is read into *imp; every other include is a problem of c,
 * "not read", as is an include of import's file that is not
 * include-toplevel:, and import's file having problems of its own.
 * Returns 1 if imp was filled; free it with imported_file_free().
 */
int	 read_includes(struct conf *c, struct imported_file *imp);

/*
 * Run a program without a shell, its standard output thrown away and its
 * standard error left as ours.  Its exit status, or -1.
 */
int	 run_quiet(const char *path, char *const argv[]);
/* The same with its standard output shown. */
int	 run_shown(const char *path, char *const argv[]);

/*
 * Hold SIGHUP, SIGINT and SIGTERM until release_signals(), while files
 * change.  A program run meanwhile gets them as usual.
 */
void	 hold_signals(void);
void	 release_signals(void);

/*
 * One answer from standard input, blanks trimmed; def if it is empty.
 * Returns NULL at the end of the input.  Answers that do not come from a
 * terminal are shown after the question, as a terminal would show them.
 */
char	*ask(const char *question, const char *def);
/* A question answered y or yes; anything else, or no answer, is no. */
int	 ask_yes(const char *question);
/*
 * A question whose empty answer is yes: 1 for yes, 0 for n or no; other
 * answers are asked again.  At the end of the input it stops.
 */
int	 ask_yes_default(const char *question);
/* "Stopped: nothing was changed." and exit 1. */
_Noreturn void	stopped(void);

const char	*plural(size_t n, const char *one, const char *many);

void	usage_add(FILE *);
int	cmd_add(int, char *[]);
void	usage_check(FILE *);
int	cmd_check(int, char *[]);
void	usage_fix(FILE *);
int	cmd_fix(int, char *[]);
void	usage_hosts(FILE *);
int	cmd_hosts(int, char *[]);
void	usage_import(FILE *);
int	cmd_import(int, char *[]);
void	usage_remove(FILE *);
int	cmd_remove(int, char *[]);
void	usage_tidy(FILE *);
int	cmd_tidy(int, char *[]);

#endif
