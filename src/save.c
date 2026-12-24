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
 * save.c: replace unbound.conf safely, for the commands that change it.
 */
#ifndef __OpenBSD__
#define _XOPEN_SOURCE 700
#endif

#include <sys/stat.h>

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "save.h"
#include "unboundtool.h"

/* The longest names a save makes from a file's. */
#define TEMP_NAME	"/.unboundtool.XXXXXXXXXX"
#define BACKUP_LONGEST	".YYYY-MM-DD-HHMMSS-9.bak"

int
save_name(char *buf, size_t size, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(buf, size, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= size) {
		errno = ENAMETOOLONG;
		return -1;
	}
	return 0;
}

static int
write_all(int fd, const char *buf, size_t len)
{
	while (len > 0) {
		ssize_t w = write(fd, buf, len);

		if (w == -1) {
			if (errno == EINTR)
				continue;
			return -1;
		}
		buf += w;
		len -= (size_t)w;
	}
	return 0;
}

int
save_dir_of(const char *path, char *dir, size_t size)
{
	const char *slash = strrchr(path, '/');

	if (slash == NULL)
		return save_name(dir, size, ".");
	if (slash == path)
		return save_name(dir, size, "/");
	return save_name(dir, size, "%.*s", (int)(slash - path), path);
}

/* Do the backup and temporary names of file, in dir, fit in PATH_MAX? */
static void
names_fit(const char *file, const char *dir)
{
	char name[PATH_MAX];

	if (save_name(name, sizeof(name), "%s" TEMP_NAME, dir) == -1 ||
	    save_name(name, sizeof(name), "%s" BACKUP_LONGEST, file) == -1)
		die("%s: the path is too long to keep a backup next to it; "
		    "nothing was changed", file);
}

/* A new file in dir holding buf, with st's mode and owner. */
static int
write_temp(const char *dir, const char *buf, size_t len,
    const struct stat *st, char *path, size_t size)
{
	int fd;

	if (save_name(path, size, "%s" TEMP_NAME, dir) == -1 ||
	    (fd = mkstemp(path)) == -1)
		return -1;
	if (write_all(fd, buf, len) == -1 ||
	    fchmod(fd, st->st_mode & 07777) == -1 ||
	    (fchown(fd, st->st_uid, st->st_gid) == -1 && geteuid() == 0) ||
	    fsync(fd) == -1) {
		int e = errno;

		close(fd);
		unlink(path);
		errno = e;
		return -1;
	}
	return close(fd);
}

/* The previous version, as FILE.YYYY-MM-DD-HHMMSS.bak, never replaced. */
static int
write_backup(const char *file, const char *buf, size_t len,
    const struct stat *st, char *path, size_t size)
{
	char stamp[32];
	struct tm tm;
	time_t now = time(NULL);
	int fd = -1, i, n;

	localtime_r(&now, &tm);
	strftime(stamp, sizeof(stamp), "%Y-%m-%d-%H%M%S", &tm);
	for (i = 1; i <= 9 && fd == -1; i++) {
		if (i == 1)
			n = save_name(path, size, "%s.%s.bak", file, stamp);
		else
			n = save_name(path, size, "%s.%s-%d.bak", file, stamp,
			    i);
		if (n == -1)
			return -1;
		fd = open(path, O_WRONLY | O_CREAT | O_EXCL,
		    st->st_mode & 0777);
		if (fd == -1 && errno != EEXIST)
			return -1;
	}
	if (fd == -1)
		return -1;
	if (write_all(fd, buf, len) == -1 ||
	    (fchown(fd, st->st_uid, st->st_gid) == -1 && geteuid() == 0) ||
	    fsync(fd) == -1) {
		int e = errno;

		close(fd);
		unlink(path);
		errno = e;
		return -1;
	}
	return close(fd);
}

static void
sync_dir(const char *dir)
{
	int fd;

	if ((fd = open(dir, O_RDONLY)) != -1) {
		fsync(fd);
		close(fd);
	}
}

static int
is_default_conf(const char *file)
{
	char a[PATH_MAX], b[PATH_MAX];

	return realpath(file, a) != NULL && realpath(DEFAULT_CONF, b) != NULL &&
	    strcmp(a, b) == 0;
}

void
save_open(struct save *sv, const char *file, const char *cmd)
{
	FILE *f;

	memset(sv, 0, sizeof(*sv));
	sv->file = file;
	/* Find out now, not after the questions, if the file can change. */
	if (save_dir_of(file, sv->dir, sizeof(sv->dir)) == -1)
		die("%s: the path is too long to keep a backup next to it; "
		    "nothing was changed", file);
	names_fit(file, sv->dir);
	if (access(file, W_OK) == -1 || access(sv->dir, W_OK) == -1) {
		/* Only for permissions is root the answer. */
		if (errno == EACCES || errno == EPERM)
			die("cannot change %s: %s; run unboundtool %s as root, "
			    "with doas", file, strerror(errno), cmd);
		die("%s: %s", file, strerror(errno));
	}
	sv->is_default = is_default_conf(file);
	/* After unveil, access(2) refuses even what execv(2) may run. */
	sv->have_checkconf = access(CHECKCONF, X_OK) == 0;
	tzset();
	f = open_file(file);
	if (fstat(fileno(f), &sv->st) == -1)
		die("%s: %s", file, strerror(errno));
#ifdef __OpenBSD__
	if (unveil(sv->dir, "rwc") == -1 || unveil(CHECKCONF, "x") == -1 ||
	    unveil(SAVE_RCCTL, "x") == -1 || unveil(NULL, NULL) == -1)
		die("unveil: %s", strerror(errno));
	if (pledge("stdio rpath wpath cpath fattr chown proc exec", NULL) == -1)
		die("pledge: %s", strerror(errno));
#endif
	sv->text = read_all(f, file, &sv->len);
	fclose(f);
}

void
save_replace(struct save *sv, const char *text, size_t len, int no_test)
{
	char tmp[PATH_MAX], *again;
	size_t alen;
	FILE *f;

	/* From here, the file is whole when unboundtool stops. */
	hold_signals();

	/* Test the new file with unbound-checkconf, next to the old one. */
	if (write_temp(sv->dir, text, len, &sv->st, tmp, sizeof(tmp)) == -1)
		die("%s: %s", sv->dir, strerror(errno));
	if (!no_test) {
		char *const test[] = { "unbound-checkconf", tmp, NULL };

		/* If it is here, only its "yes" lets the file in. */
		if (!sv->have_checkconf)
			printf("%s is not here, so the new file is not tested "
			    "with it.\n", CHECKCONF);
		else if (run_quiet(CHECKCONF, test) != 0) {
			unlink(tmp);
			die("unbound-checkconf refused the new file, or could "
			    "not be run: nothing was changed");
		}
	}

	/* Nobody may have changed the file while the questions were asked. */
	f = open_file(sv->file);
	again = read_all(f, sv->file, &alen);
	fclose(f);
	if (alen != sv->len || memcmp(again, sv->text, sv->len) != 0) {
		unlink(tmp);
		die("%s changed while you were answering: nothing was changed; "
		    "run the command again", sv->file);
	}
	free(again);

	if (write_backup(sv->file, sv->text, sv->len, &sv->st, sv->backup,
	    sizeof(sv->backup)) == -1) {
		unlink(tmp);
		die("cannot keep the previous version of %s: %s; nothing was "
		    "changed", sv->file, strerror(errno));
	}
	if (rename(tmp, sv->file) == -1) {
		int err = errno;

		unlink(tmp);
		unlink(sv->backup);
		die("cannot replace %s: %s; nothing was changed", sv->file,
		    strerror(err));
	}
	sync_dir(sv->dir);
	release_signals();
}

/* Read file into *text; 0, or -1 if it is not there (errno ENOENT). */
static int
read_file(const char *file, char **text, size_t *len, struct stat *st)
{
	FILE *f;

	if ((f = fopen(file, "r")) == NULL)
		return -1;
	if (st != NULL && fstat(fileno(f), st) == -1)
		die("%s: %s", file, strerror(errno));
	*text = read_all(f, file, len);
	fclose(f);
	return 0;
}

void
save_extra_open(struct save *sv, struct save_extra *x, const char *file)
{
	char dir[PATH_MAX], a[PATH_MAX], b[PATH_MAX];

	memset(x, 0, sizeof(*x));
	x->file = file;
	if (save_dir_of(file, dir, sizeof(dir)) == -1)
		die("%s: the path is too long to keep a backup next to it; "
		    "nothing was changed", file);
	names_fit(file, dir);
	if (realpath(dir, a) == NULL || realpath(sv->dir, b) == NULL ||
	    strcmp(a, b) != 0)
		die("%s must be in the same directory as %s", file, sv->file);
	if (read_file(file, &x->text, &x->len, &x->st) == 0)
		x->exists = 1;
	else if (errno == ENOENT)
		x->st = sv->st;
	else
		die("%s: %s", file, strerror(errno));
	if (x->exists && access(file, W_OK) == -1)
		die("cannot change %s: %s", file, strerror(errno));
	sv->extra = x;
}

/* Is file still as read: the same text, or still not there? */
static int
unchanged(const char *file, int exists, const char *text, size_t len)
{
	char *again;
	size_t alen;
	int same;

	if (read_file(file, &again, &alen, NULL) == -1)
		return !exists && errno == ENOENT;
	same = exists && alen == len && memcmp(again, text, len) == 0;
	free(again);
	return same;
}

/* Put the extra file back as it was: its old text, or not there. */
static int
restore_extra(struct save *sv, struct save_extra *x)
{
	char tmp[PATH_MAX];

	if (!x->exists)
		return unlink(x->file) == -1 && errno != ENOENT ? -1 : 0;
	if (write_temp(sv->dir, x->text, x->len, &x->st, tmp,
	    sizeof(tmp)) == -1)
		return -1;
	if (rename(tmp, x->file) == -1) {
		unlink(tmp);
		return -1;
	}
	return 0;
}

/*
 * unbound-checkconf on the first file's new text, mtext, with its include
 * naming xtmp, which holds the extra file's new text.  Exits, removing
 * xtmp, if it refuses them.
 */
static void
test_both(struct save *sv, const char *mtext, size_t mlen, const char *xtmp)
{
	struct save_extra *x = sv->extra;
	size_t plen = strlen(xtmp), tlen = mlen - x->inc_len + plen + 2;
	char mtmp[PATH_MAX], *t;
	char *const test[] = { "unbound-checkconf", mtmp, NULL };
	int rv;

	if (!sv->have_checkconf) {
		printf("%s is not here, so the new files are not tested with "
		    "it.\n", CHECKCONF);
		return;
	}
	if (x->inc_off + x->inc_len > mlen || (t = malloc(tlen)) == NULL) {
		unlink(xtmp);
		die("%s", strerror(ENOMEM));
	}
	memcpy(t, mtext, x->inc_off);
	t[x->inc_off] = '"';
	memcpy(t + x->inc_off + 1, xtmp, plen);
	t[x->inc_off + 1 + plen] = '"';
	memcpy(t + x->inc_off + plen + 2, mtext + x->inc_off + x->inc_len,
	    mlen - x->inc_off - x->inc_len);
	if (write_temp(sv->dir, t, tlen, &sv->st, mtmp, sizeof(mtmp)) == -1) {
		unlink(xtmp);
		die("%s: %s", sv->dir, strerror(errno));
	}
	free(t);
	rv = run_quiet(CHECKCONF, test);
	unlink(mtmp);
	if (rv != 0) {
		unlink(xtmp);
		die("unbound-checkconf refused the new files, or could not be "
		    "run: nothing was changed");
	}
}

/*
 * The backups of the first file, if it changes, and of the extra file, if
 * it was there.  Exits, removing xtmp and any backup made, if one fails.
 */
static void
keep_backups(struct save *sv, int main_changes, const char *xtmp)
{
	struct save_extra *x = sv->extra;
	int err;

	if (main_changes && write_backup(sv->file, sv->text, sv->len, &sv->st,
	    sv->backup, sizeof(sv->backup)) == -1) {
		unlink(xtmp);
		die("cannot keep the previous version of %s: %s; nothing was "
		    "changed", sv->file, strerror(errno));
	}
	if (x->exists && write_backup(x->file, x->text, x->len, &x->st,
	    x->backup, sizeof(x->backup)) == -1) {
		err = errno;
		unlink(xtmp);
		if (main_changes)
			unlink(sv->backup);
		die("cannot keep the previous version of %s: %s; nothing was "
		    "changed", x->file, strerror(err));
	}
}

/*
 * Put the first file's new text in place, after the extra file's.  If
 * that fails, the extra file goes back as it was, and the backups go.
 */
static void
replace_main(struct save *sv, const char *mtext, size_t mlen)
{
	struct save_extra *x = sv->extra;
	char mtmp[PATH_MAX];
	int err = 0;

	if (write_temp(sv->dir, mtext, mlen, &sv->st, mtmp,
	    sizeof(mtmp)) == -1)
		err = errno;
	else if (rename(mtmp, sv->file) == -1) {
		err = errno;
		unlink(mtmp);
	}
	if (err == 0)
		return;
	if (restore_extra(sv, x) == -1)
		die("cannot replace %s: %s; and %s could not be put back: its "
		    "previous version is %s", sv->file, strerror(err), x->file,
		    x->exists ? x->backup : "none");
	unlink(sv->backup);
	if (x->exists)
		unlink(x->backup);
	die("cannot replace %s: %s; nothing was changed", sv->file,
	    strerror(err));
}

void
save_both(struct save *sv, const char *mtext, size_t mlen, int main_changes,
    int no_test)
{
	struct save_extra *x = sv->extra;
	char xtmp[PATH_MAX];

	/* From here, both files are whole when unboundtool stops. */
	hold_signals();
	if (write_temp(sv->dir, x->new_text, x->new_len, &x->st, xtmp,
	    sizeof(xtmp)) == -1)
		die("%s: %s", sv->dir, strerror(errno));
	if (!no_test)
		test_both(sv, mtext, mlen, xtmp);

	/* Nobody may have changed either while the questions were asked. */
	if (!unchanged(sv->file, 1, sv->text, sv->len) ||
	    !unchanged(x->file, x->exists, x->text, x->len)) {
		unlink(xtmp);
		die("%s or %s changed while you were answering: nothing was "
		    "changed; run the command again", sv->file, x->file);
	}

	keep_backups(sv, main_changes, xtmp);
	if (rename(xtmp, x->file) == -1) {
		int err = errno;

		unlink(xtmp);
		if (main_changes)
			unlink(sv->backup);
		if (x->exists)
			unlink(x->backup);
		die("cannot replace %s: %s; nothing was changed", x->file,
		    strerror(err));
	}
	x->written = 1;
	if (main_changes)
		replace_main(sv, mtext, mlen);
	sync_dir(sv->dir);
	release_signals();
}

int
save_running(void)
{
	char *const check[] = { "rcctl", "check", "unbound", NULL };

	return run_quiet(SAVE_RCCTL, check) == 0;
}

void
save_offer_reload(struct save *sv, const char *done)
{
	putchar('\n');
	if (!sv->is_default)
		printf("unbound reads %s, not %s,\nso it was not reloaded.\n",
		    DEFAULT_CONF, sv->file);
	else if (!save_running())
		printf("unbound is not running: it reads the new file when it "
		    "starts.\n");
	else {
		printf("unbound reads its file when it starts or reloads.\n");
		if (!ask_yes("Reload it now with rcctl reload unbound? [y/N]"))
			printf("Reload it later with: doas rcctl reload "
			    "unbound\n");
		else if (save_reload(sv) == 0)
			printf("%s\n", done);
	}
}

int
save_reload(struct save *sv)
{
	char tmp[PATH_MAX];
	char *const reload[] = { "rcctl", "reload", "unbound", NULL };
	char *const restart[] = { "rcctl", "restart", "unbound", NULL };

	/* If unbound fails, the old files go back before unboundtool stops. */
	hold_signals();
	if (run_shown(SAVE_RCCTL, reload) == 0 && save_running()) {
		release_signals();
		return 0;
	}
	printf("unbound did not reload with the new file.\n");
	if (write_temp(sv->dir, sv->text, sv->len, &sv->st, tmp,
	    sizeof(tmp)) == -1 || rename(tmp, sv->file) == -1) {
		fprintf(stderr, "unboundtool: could not put %s back: %s; the "
		    "previous version is %s\n", sv->file, strerror(errno),
		    sv->backup);
		exit(1);
	}
	if (sv->extra != NULL && sv->extra->written &&
	    restore_extra(sv, sv->extra) == -1) {
		fprintf(stderr, "unboundtool: could not put %s back: %s; the "
		    "previous version is %s\n", sv->extra->file,
		    strerror(errno), sv->extra->exists ? sv->extra->backup :
		    "none: remove it");
		exit(1);
	}
	sync_dir(sv->dir);
	if (sv->extra != NULL && sv->extra->written)
		printf("%s and %s are back as they were, and unbound is "
		    "restarted with them:\n", sv->file, sv->extra->file);
	else
		printf("%s is back as it was, and unbound is restarted with "
		    "it:\n", sv->file);
	run_shown(SAVE_RCCTL, restart);
	exit(1);
}
