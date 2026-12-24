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
 * remove.h: find a host and take its records out of unbound.conf.
 *
 * A host is an A record; with it go its copies (same name and address) and
 * the reverse records of its address that name it.  A reverse record whose
 * address has no A record naming its host can be removed on its own.
 *
 * A record alone on its line goes with the line, a comment after it on
 * that line, and, for the host's A record, comment lines directly above it
 * (no blank line between).  Where that leaves two blank lines together,
 * one goes too.  A record sharing its line with another statement goes
 * alone, with the blanks after it.  Nothing else in the text changes.
 */
#ifndef REMOVE_H
#define REMOVE_H

#include <stddef.h>

#include "conf.h"

#define REMOVE_RECS_MAX	64	/* records of one host */

/*
 * The hosts to choose from, in file order: each A record but its later
 * copies, then each reverse record that names no host with an A record
 * for its address.  At most max go to out; returns how many there are.
 */
size_t	remove_hosts(const struct conf *c, const struct conf_rec **out,
	    size_t max);

/*
 * Which of the n hosts in v answer to query: a name (full, or without its
 * zone; any case) or an IPv4 address.  Their indexes go to out, at most
 * max; returns how many match.
 */
size_t	remove_match(const struct conf *c, const struct conf_rec *const *v,
	    size_t n, const char *query, size_t *out, size_t max);

/* The records that go with host h, in file order, at most max. */
size_t	remove_records(const struct conf *c, const struct conf_rec *h,
	    const struct conf_rec **out, size_t max);

/* What goes: len bytes at off, lines first..last of the old text. */
struct remove_span {
	size_t	off;
	size_t	len;
	size_t	first_line;
	size_t	last_line;
	int	part;		/* only part of a line */
};

/*
 * The spans for the n records in recs (in file order), of which host takes
 * the comments above it.  Spans that touch are joined.  Returns how many,
 * at most n.
 */
size_t	remove_spans(const char *text, size_t len,
	    const struct conf_rec *const *recs, size_t n,
	    const struct conf_rec *host, struct remove_span *out);

/* The text without the spans; malloc'd, its length in *outlen. */
char	*remove_apply(const char *text, size_t len,
	    const struct remove_span *sp, size_t n, size_t *outlen);

#endif
