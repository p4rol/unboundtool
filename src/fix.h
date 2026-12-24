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
 * fix.h: put right the records of unbound.conf that check finds wrong,
 * where the file shows what is meant, and ask where it does not.
 *
 * The steps run in this order, each on what the steps before left:
 *  1. fix_copies(): a record given twice keeps its first copy.
 *  2. fix_ask_addresses(): a name with several addresses; asked which
 *     stays (default: all).  An address that goes takes the reverse
 *     records naming the host with it.
 *  3. fix_ask_reverse(): each address's reverse records against its A
 *     records.  A reverse record naming another host than the one A record
 *     at its address is renamed to it; one whose address no A record has
 *     is asked about (default: remove it), as is a second one for an
 *     address whose first names its host.  Where neither the file nor a
 *     default tells, it asks which (default: as it is).  A reverse record
 *     naming a host outside every local zone is left as it is.
 *  4. fix_ttls() (only if asked for): records take the TTL more than half
 *     of the records in their zone have.
 *  5. fix_ask_missing(): a host without a reverse record gets one, where
 *     check notes it, with the TTL its host has by now; an address with
 *     several names is asked which (default: none).
 *  6. fix_ttls() again (if step 4 ran): the reverse records added count in
 *     their zones, and take the TTL most of them have too.
 * Then fix_build() makes the new text and the list of changes.
 *
 * Nothing here asks or prints: the questions come back to the caller,
 * which answers each with fix_answer() before the next step.
 */
#ifndef FIX_H
#define FIX_H

#include <stddef.h>
#include <stdint.h>

#include "add.h"
#include "conf.h"

#define FIX_OPTS_MAX	16	/* choices in one question */
#define FIX_STMT_MAX	(CONF_DATA_MAX + CONF_NAME_MAX + 64)

/* Why a record goes. */
#define FIX_STAYS		0
#define FIX_COPY		1	/* ref: the copy that stays */
#define FIX_OTHER_ADDRESS	2	/* ref: the name's address that stays */
#define FIX_WITH_HOST		3	/* ref: the A record it named, gone */
#define FIX_STALE		4	/* ref: its host's A record elsewhere */
#define FIX_ORPHAN		5	/* names a host with no A record */
#define FIX_SECOND		6	/* ref: the reverse record that stays */
#define FIX_NOT_KEPT		7	/* ref: the reverse record that stays */

struct fix_rec {
	int		why;		/* FIX_STAYS, or why it goes */
	size_t		ref;		/* a record the reason points at */
	ptrdiff_t	target;		/* reverse record: the A record whose
					   name it takes, or -1 */
	int		set_ttl;	/* takes ttl */
	uint32_t	ttl;
	size_t		ttl_have;	/* records in its zone with ttl */
	size_t		ttl_of;		/* records in its zone */
	int		asked;		/* changed by an answer */
};

/* A reverse record to add, for the A record a. */
struct fix_add {
	size_t		a;
	uint32_t	ttl;
	int		has_ttl;
	int		asked;
	struct add_spot	spot;
};

/* What is left as it is, and why: shown, not changed. */
#define FIX_LEFT_OUTSIDE	0	/* rec names a host in no zone */
#define FIX_LEFT_WRITTEN	1	/* rec is written so it cannot be
					   rewritten: ref is its new host */
#define FIX_LEFT_MANY		2	/* too many choices to ask about */

struct fix_left {
	int	what;
	size_t	rec;
	size_t	ref;
};

/* Questions. */
#define FIX_Q_ADDRESS	0	/* name with several addresses: which stays
				   (0: all) */
#define FIX_Q_REMOVE	1	/* remove rec, why: 1 yes (default), 0 no */
#define FIX_Q_KEEP_PTR	2	/* reverse records of one address: which
				   stays (0: all) */
#define FIX_Q_RENAME	3	/* which host rec names (0: as it is) */
#define FIX_Q_MISSING	4	/* address with several names and no
				   reverse record: which (0: none) */

struct fix_question {
	int	kind;
	size_t	rec;			/* FIX_Q_REMOVE, FIX_Q_RENAME */
	int	why;			/* FIX_Q_REMOVE: FIX_STALE, ... */
	size_t	ref;			/* FIX_Q_REMOVE: as fix_rec.ref */
	size_t	opt[FIX_OPTS_MAX];	/* records to choose from */
	size_t	nopt;
};

struct fix {
	const struct conf	*c;
	const char		*text;
	size_t			 len;
	struct fix_rec		*r;		/* one per record of c */
	unsigned char		*gone;		/* one per record: it goes */
	struct fix_add		*add;
	size_t			 nadd;
	size_t			 add_cap;
	struct fix_left		*left;
	size_t			 nleft;
	size_t			 left_cap;
	struct fix_question	*q;		/* of the last step */
	size_t			 nq;
	size_t			 q_cap;
	int			 oom;
};

/* What changes, in the order of the old text. */
#define FIX_REMOVE	0
#define FIX_REWRITE	1
#define FIX_ADD		2

struct fix_change {
	int	kind;
	size_t	rec;		/* removed, rewritten; FIX_ADD: the A record */
	size_t	add;		/* FIX_ADD: index in fix.add */
	size_t	off;		/* where in the old text */
	size_t	new_line;	/* FIX_REWRITE, FIX_ADD: line in the new text */
	char	stmt[FIX_STMT_MAX];	/* FIX_REWRITE, FIX_ADD: the new one */
};

struct fix_result {
	char			*text;
	size_t			 len;
	struct fix_change	*ch;
	size_t			 nch;
	size_t			 removed;	/* records */
	size_t			 added;
	size_t			 rewritten;
	size_t			*skip_old;	/* statements gone, rewritten */
	size_t			 nskip_old;
	size_t			*skip_new;	/* statements new, rewritten */
	size_t			 nskip_new;
};

/*
 * Start on text, which c was read from without problems.  Returns 0, or
 * -1 with errno set if memory runs out.
 */
int	fix_init(struct fix *f, const struct conf *c, const char *text,
	    size_t len);
void	fix_free(struct fix *f);

/* The steps; those that ask return how many questions are in f->q. */
void	fix_copies(struct fix *f);
size_t	fix_ask_addresses(struct fix *f);
size_t	fix_ask_reverse(struct fix *f);
void	fix_ttls(struct fix *f);
size_t	fix_ask_missing(struct fix *f);

/* A question's default answer, and an answer (0 to nopt). */
size_t	fix_default(const struct fix_question *q);
void	fix_answer(struct fix *f, const struct fix_question *q, size_t answer);

/* Is a record written so that fix can rewrite it? */
int	fix_rewritable(const char *text, const struct conf_rec *r);

/*
 * The new text and its changes.  Returns 0, or -1 with errno set (ENOMEM,
 * or EINVAL if two changes would overlap, which is a bug).
 */
int	fix_build(struct fix *f, struct fix_result *res);
void	fix_result_free(struct fix_result *res);

/*
 * Does nc, read from res->text, hold what it should: no problem reading
 * it, the records of c less those removed and with those added, every other
 * statement as it was, no check problem on an added line and no more on a
 * rewritten line than it had?  1 if so; 0 if not, with why set; -1 with
 * errno set if memory runs out.
 */
int	fix_verify(const struct conf *c, const struct conf *nc,
	    const struct fix_result *res, char *why, size_t whysz);

#endif
