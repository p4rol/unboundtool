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
 * hosts.h: choose, order, count and print the local-data records.
 */
#ifndef HOSTS_H
#define HOSTS_H

#include <stddef.h>
#include <stdio.h>

#include "conf.h"

#define HOSTS_BY_NAME	0	/* name; reverse records last, by address */
#define HOSTS_BY_IP	1	/* IPv4 address; records without one last */

/*
 * The records of c in the given order; ties go by file order.  *out is
 * NULL when there are none.  Returns 0, or -1 if memory runs out.
 */
int	hosts_sort(const struct conf *c, int order,
	    const struct conf_rec ***out, size_t *nout);

/*
 * The table shows names without their zone, and a reverse record by its
 * address; the CSV has the full names.  Return 0, or -1 if memory runs
 * out.
 */
int	hosts_table(FILE *f, const struct conf *c,
	    const struct conf_rec *const *v, size_t n);
int	hosts_csv(FILE *f, const struct conf *c,
	    const struct conf_rec *const *v, size_t n);

#define HOSTS_TYPES_MAX	16

/* Which records to show: every record when both lists are empty. */
struct hosts_filter {
	/* Record types, upper case, each once. */
	char		 type[HOSTS_TYPES_MAX][CONF_TYPE_MAX + 1];
	size_t		 ntype;
	/* Names and IPv4 addresses, as hosts_match() reads them. */
	char *const	*query;
	size_t		 nquery;
};

/*
 * Add the record types of a list such as "A,ptr" to f.  Returns 0, or -1
 * with a message in msg: a word that is not a record type, or more than
 * HOSTS_TYPES_MAX types.
 */
int	hosts_add_types(struct hosts_filter *f, const char *list, char *msg,
	    size_t size);

/*
 * Does query, a name or an IPv4 address, match r?  An address matches
 * the A and reverse records of that address.  A name, with or without a
 * zone it is in, matches the records it owns, and the reverse and CNAME
 * records that point to it.  Case and a final dot do not count.
 */
int	hosts_match(const struct conf *c, const struct conf_rec *r,
	    const char *query);

/*
 * Keep, in order, the records of v that f shows, and return how many.
 * hits, with room for f->nquery counts, gets the number of kept records
 * that each query matches.
 */
size_t	hosts_filter(const struct conf *c, const struct hosts_filter *f,
	    const struct conf_rec **v, size_t n, size_t *hits);

/* The records of one type. */
struct hosts_count {
	char	type[CONF_TYPE_MAX + 1];
	size_t	records;
	size_t	imported;
};

/* The records of each type, by type name, and all of them. */
struct hosts_counts {
	struct hosts_count	*v;
	size_t			 n;
	size_t			 cap;
	size_t			 records;
	size_t			 imported;
};

/*
 * Count the records of v by type into k, which must be zeroed and is
 * freed with hosts_counts_free().  Returns 0, or -1 if memory runs out.
 */
int	hosts_count(const struct conf *c, const struct conf_rec *const *v,
	    size_t n, struct hosts_counts *k);
/* The same for every record of c. */
int	hosts_count_all(const struct conf *c, struct hosts_counts *k);
void	hosts_counts_free(struct hosts_counts *k);

/* "33 A, 33 PTR": each type with its records, by type name; "" if none. */
void	hosts_types(FILE *f, const struct hosts_counts *k);

/* "66 records (64 imported): 33 A, 33 PTR", with a newline. */
void	hosts_totals(FILE *f, const struct conf *c,
	    const struct hosts_counts *k);

/*
 * The counts as a table with a last row Total, or as CSV.  Each has the
 * column Imported when the imported file is read.  Return 0.
 */
int	hosts_summary(FILE *f, const struct conf *c,
	    const struct hosts_counts *k);
int	hosts_summary_csv(FILE *f, const struct conf *c,
	    const struct hosts_counts *k);

#endif
