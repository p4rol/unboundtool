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
 * tidy.h: lay out unbound.conf evenly.
 *
 * Only blanks change:
 *  - A line that starts with a clause keyword, such as "server:", is not
 *    indented; other statements are one level in.  Records are one level
 *    deeper than the local-zone line they follow, and local-zone lines keep
 *    the level most of them have (none, or one).  A level is the indent
 *    most statements one level in already have (a tab if none do).
 *  - An indented comment line is indented as the statements after the one
 *    above it; a comment at the start of its line stays there.
 *  - In a record unbound reads word by word, the words are set one blank
 *    apart, with none inside the quotes at either end, and one blank after
 *    its keyword.
 *  - Blanks at the ends of lines go.
 * A line that goes on with a statement from the line before keeps its
 * indent.  Lines are not added, removed or joined.
 */
#ifndef TIDY_H
#define TIDY_H

#include <stddef.h>

#include "conf.h"

#define TIDY_WHAT_LEN	128

struct tidy_change {
	size_t	first;		/* lines first..last changed the same way */
	size_t	last;
	char	what[TIDY_WHAT_LEN];
};

struct tidy {
	char			*text;		/* the tidied text */
	size_t			 len;
	char			 unit[CONF_INDENT_MAX + 1];	/* one level */
	char			 unit_desc[32];	/* "a tab", "8 spaces" */
	int			 zone_level;	/* local-zone lines: 0 or 1 */
	struct tidy_change	*change;
	size_t			 nchange;
	size_t			 change_cap;
	size_t			 nlines;	/* lines that change */
};

/*
 * Tidy text, which c was read from without problems.  t must be zeroed.
 * Returns 0, or -1 with errno set if memory runs out.
 */
int	tidy_run(const char *text, size_t len, const struct conf *c,
	    struct tidy *t);
void	tidy_free(struct tidy *t);

/*
 * Do a and b differ only in blanks (spaces and tabs), line for line?  The
 * check tidy's caller makes before saving.
 */
int	tidy_only_blanks(const char *a, size_t alen, const char *b,
	    size_t blen);

/* "a tab", "8 spaces", "a tab and 2 spaces"; "no indent" for "". */
void	tidy_describe(const char *indent, size_t n, char *buf, size_t size);

#endif
