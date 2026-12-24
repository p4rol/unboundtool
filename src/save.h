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
 * save.h: replace unbound.conf safely, for the commands that change it.
 *
 * save_open() runs before any question: it refuses at once if the file
 * cannot be changed, reads it, and on OpenBSD unveils only what is needed
 * and pledges.  save_replace() tests the new text with unbound-checkconf,
 * checks that nobody changed the file meanwhile, keeps the old one as
 * FILE.YYYY-MM-DD-HHMMSS.bak (never deleted) and puts the new one in place
 * with rename(2).  Each exits with a message, after changing nothing, if a
 * step fails.  SIGHUP, SIGINT and SIGTERM wait while the files change, and
 * while save_reload() reloads unbound and puts the old files back if it
 * must; the programs run meanwhile can still be stopped.
 */
#ifndef SAVE_H
#define SAVE_H

#include <sys/stat.h>

#include <limits.h>
#include <stddef.h>

#if defined(__GNUC__) || defined(__clang__)
#define PRINTF_LIKE(f, a) __attribute__((format(printf, f, a)))
#else
#define PRINTF_LIKE(f, a)
#endif

/* Another path is given only by the tests (make test-signal). */
#ifndef SAVE_RCCTL
#define SAVE_RCCTL	"/usr/sbin/rcctl"
#endif

struct save_extra;

struct save {
	const char	*file;
	char		 dir[PATH_MAX];
	struct stat	 st;		/* mode and owner to keep */
	int		 is_default;	/* the file unbound reads */
	int		 have_checkconf; /* found before unveil hid it */
	char		*text;		/* the file as read */
	size_t		 len;
	char		 backup[PATH_MAX];	/* set by save_replace() */
	struct save_extra *extra;	/* saved with it, or NULL */
};

/*
 * A second file saved with the first, in the same directory: the file
 * unboundtool import writes, which the first includes.
 */
struct save_extra {
	const char	*file;
	int		 exists;
	struct stat	 st;		/* its own; if new, the first file's */
	char		*text;		/* as read; NULL if new */
	size_t		 len;
	char		 backup[PATH_MAX];	/* if it existed and changed */
	int		 written;	/* by save_both() */
	/*
	 * For save_both(): its new text, and where the first file's new
	 * text names it: the value of the include, quotes and all.
	 */
	const char	*new_text;
	size_t		 new_len;
	size_t		 inc_off;
	size_t		 inc_len;
};

/* Open file for changing by the command cmd. */
void	save_open(struct save *sv, const char *file, const char *cmd);
void	save_replace(struct save *sv, const char *text, size_t len,
	    int no_test);

/*
 * After save_open(): open file, which must be in sv's directory, to be
 * saved with it by save_both(); it need not exist yet.
 */
void	save_extra_open(struct save *sv, struct save_extra *x,
	    const char *file);

/*
 * Save the extra file's new text, and the first file's, mtext, with it
 * when main_changes.  Before either changes, unbound-checkconf tests mtext
 * with its include pointing at the extra file's new text; then both files
 * must be as read, old versions are kept as backups, and each is put in
 * place with rename(2), the extra file first.  Exits with a message,
 * after changing nothing, if a step fails.
 */
void	save_both(struct save *sv, const char *mtext, size_t mlen,
	    int main_changes, int no_test);

/* Is unbound running?  (rcctl check unbound) */
int	save_running(void);

/*
 * rcctl reload unbound.  Returns 0; if unbound does not reload, puts the
 * old file back (and the extra file's, or takes a new one away), restarts
 * unbound with it and exits.
 */
int	save_reload(struct save *sv);

/*
 * After saving: for the file unbound reads, with unbound running, ask
 * whether to reload it (default no); then say done.  Otherwise say why
 * it is not offered.
 */
void	save_offer_reload(struct save *sv, const char *done);

/* snprintf(), or -1 with ENAMETOOLONG when the name does not fit. */
int	save_name(char *buf, size_t size, const char *fmt, ...)
	    PRINTF_LIKE(3, 4);
/* The directory of path, or -1 with ENAMETOOLONG. */
int	save_dir_of(const char *path, char *dir, size_t size);

#endif
