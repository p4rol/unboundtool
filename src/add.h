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
 * add.h: what "unboundtool add" needs, apart from asking: which zones a
 * host may go in, checks of each answer, where the new lines go and the
 * text with them in.
 */
#ifndef ADD_H
#define ADD_H

#include <stddef.h>
#include <stdint.h>

#include "conf.h"
#include "text.h"

#define ADD_WHY_LEN	(2 * CONF_NAME_MAX + 128)
#define ADD_LINE_MAX	(CONF_INDENT_MAX + CONF_NAME_MAX + 64)

/*
 * add_line_a() and add_line_ptr() always fit in ADD_LINE_MAX bytes: the
 * indent, the keyword and quotes, an address, a TTL of up to 10 digits, the
 * name, blanks and the NUL.
 */
_Static_assert(ADD_LINE_MAX >= CONF_INDENT_MAX +
    sizeof("local-data-ptr: \"\"") - 1 + TEXT_IP_BUFSZ - 1 + 11 + 3 +
    CONF_NAME_MAX + 1, "ADD_LINE_MAX is too small for a record");

struct add_entry {
	size_t		zone;		/* index in c->zone */
	char		name[CONF_NAME_MAX + 1];	/* full, no final dot */
	uint32_t	ip;
	uint32_t	ttl;
	int		has_ttl;	/* else the line gives none */
	int		ptr;		/* add local-data-ptr too */
};

/*
 * The zones a host may go in: real local-zones that are not reverse zones
 * and answer with their data (static, transparent, typetransparent, deny,
 * refuse, inform, inform_deny).  Their indexes in c->zone, in file order,
 * at most max; returns how many there are.
 */
size_t	add_zones(const struct conf *c, size_t *out, size_t max);

/* Among those, the one with the most A records; the first on a tie. */
size_t	add_default_zone(const struct conf *c, const size_t *zones, size_t n);

/* Which of zones the answer names, by name or by its number from 1. */
int	add_check_zone(const struct conf *c, const size_t *zones, size_t n,
	    const char *answer, size_t *zone, char *why, size_t whysz);

/*
 * The full name for an answer: "nas" or "nas.home.arpa" in zone home.arpa
 * are both "nas.home.arpa".  It must be a host name that is in no record
 * yet and whose closest local-zone is the chosen one.  0, or -1 with why.
 */
int	add_check_name(const struct conf *c, size_t zone, const char *answer,
	    char *full, size_t fullsz, char *why, size_t whysz);

/* An IPv4 address for a host that no A record has yet.  0, or -1. */
int	add_check_ip(const struct conf *c, const char *answer, uint32_t *ip,
	    char *why, size_t whysz);

/* The reverse record the file already has for ip, or NULL. */
const struct conf_rec	*add_reverse_of(const struct conf *c, uint32_t ip);

/*
 * The TTL most records in the zone are written with: 0 with *ttl set and
 * *has_ttl telling whether they give one at all; -1 if the zone has no
 * records.
 */
int	add_default_ttl(const struct conf *c, size_t zone, uint32_t *ttl,
	    int *has_ttl);

/* A TTL answer: one unbound reads, or "-" for none.  0, or -1 with why. */
int	add_check_ttl(const char *answer, uint32_t *ttl, int *has_ttl,
	    char *why, size_t whysz);

/* Where new lines go: the start of a line, or the end of the text. */
struct add_spot {
	size_t			 off;
	int			 newline_first;	/* the text has no "\n" there */
	char			 indent[CONF_INDENT_MAX + 1];
	const struct conf_rec	*after;		/* the record before, or NULL */
	const struct conf_rec	*before;	/* the record after, or NULL */
};

struct add_place {
	struct add_spot	a;		/* the local-data line */
	int		ptr_apart;	/* the reverse record goes elsewhere */
	struct add_spot	ptr;		/* then: where */
};

/*
 * Where e's lines go in text, which c was read from.  The A record goes
 * among the zone's A records in address order: after the one with the
 * next lower address, and after a reverse record on the line just below
 * it.  The reverse record goes on the line after it, unless the file keeps
 * its reverse records apart from the A records; then it goes among them in
 * address order.
 */
void	add_find_place(const char *text, size_t len, const struct conf *c,
	    const struct add_entry *e, struct add_place *p);

/*
 * Where the reverse record for the A record a, already in text, goes: on
 * the line after a, unless the file keeps its reverse records apart; then
 * among them in address order, as add_find_place() puts them.  Records
 * marked in gone (one byte per record of c; NULL for none) are left out,
 * as they are about to go.
 */
void	add_find_ptr_spot(const char *text, size_t len, const struct conf *c,
	    const struct conf_rec *a, const unsigned char *gone,
	    struct add_spot *s);

/* The two lines, without their line breaks. */
void	add_line_a(const struct add_entry *e, const char *indent, char *buf,
	    size_t size);
void	add_line_ptr(const struct add_entry *e, const char *indent, char *buf,
	    size_t size);

/* The new text, malloc'd; NULL if memory runs out. */
char	*add_insert(const char *text, size_t len, const struct add_entry *e,
	    const struct add_place *p, size_t *outlen);

#endif
