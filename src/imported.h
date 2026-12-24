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
 * imported.h: the file "unboundtool import" writes, which unbound.conf
 * includes, and what goes in it: hosts(5) lines read from another tool,
 * such as "dhcptool export hosts", as A and reverse records.
 *
 * The file starts with a header of comment lines, the first saying who
 * wrote it and the last holding a checksum of the rest, so that a file
 * changed by hand is never replaced without asking.  Then a "server:"
 * line and the records, in address order.  Nothing but import writes it.
 */
#ifndef IMPORTED_H
#define IMPORTED_H

#include <stddef.h>
#include <stdint.h>

#include "add.h"
#include "conf.h"

#define IMPORTED_BASENAME	"imported-hosts.conf"
#define IMPORTED_FIRST_LINE	"# Written by unboundtool import."
#define IMPORTED_WHY_LEN	(2 * CONF_NAME_MAX + 128)

/* Did import write this text: does its first line say so? */
int	imported_is_ours(const char *text, size_t len);

/* Is the text as import wrote it: does the checksum match the rest? */
int	imported_intact(const char *text, size_t len);

/* A host read from hosts(5) lines. */
struct imported_host {
	char		name[CONF_NAME_MAX + 2];	/* as given */
	uint32_t	ip;
	size_t		line;
};

struct imported_input {
	struct imported_host	*v;		/* in input order */
	size_t			 n;
	size_t			 cap;
	size_t			 ipv6;		/* lines left out: IPv6 */
	struct conf_problem	 problems[CONF_PROBLEMS_MAX];
	size_t			 nproblems;
	size_t			 problems_total;
};

/*
 * Read "ADDRESS NAME" lines, as hosts(5) has them: "#" starts a comment,
 * blank lines are skipped, blanks or tabs between the fields.  IPv6
 * addresses are counted and left out.  A line that is not an IPv4 address
 * and one name (aliases are not taken) is a problem; the caller takes
 * nothing then.  in must be zeroed.  0, or -1 with errno set.
 */
int	imported_read_hosts(const char *text, size_t len,
	    struct imported_input *in);
void	imported_input_free(struct imported_input *in);

/* What becomes of one host of the input. */
struct imported_entry {
	struct add_entry	 e;	/* the name in full, the TTL, ptr */
	size_t			 line;	/* of the input */
	int			 left_out;
	char			 why[IMPORTED_WHY_LEN];	/* left out or no ptr */
	/* An A record of the main file with the same name and address. */
	const struct conf_rec	*dup;
};

struct imported_plan {
	struct imported_entry	*v;	/* written ones in address order */
	size_t			 n;
	size_t			 written;
	size_t			 left;		/* left out */
	size_t			 repeats;	/* the same host twice: once */
};

/*
 * The plan for the hosts of in, in zone (an index in main->zone) with the
 * TTL given: names as add takes them ("pi" is "pi.home.arpa"); each name
 * once with each address; left out, with why, a name that is not a host
 * name or not in zone, or that main gives another address or a CNAME.
 * Each address gets a reverse record (the first host with it), unless
 * main has one naming another host or no zone would answer it.  out must
 * be zeroed.  0, or -1 with errno set.
 */
int	imported_plan(const struct conf *main, size_t zone, uint32_t ttl,
	    int has_ttl, const struct imported_input *in,
	    struct imported_plan *out);
void	imported_plan_free(struct imported_plan *p);

/*
 * The file for the plan's written hosts, malloc'd, with its length.  NULL
 * if memory runs out.
 */
char	*imported_build(const struct imported_plan *p, size_t *len);

/*
 * A record of imp (import's file, read) with this owner name, any case, or
 * NULL; and an A record or reverse record for this address.
 */
const struct conf_rec	*imported_find_name(const struct conf *imp,
			    const char *name);
const struct conf_rec	*imported_find_ip(const struct conf *imp,
			    uint32_t ip);

/* The file unboundtool import writes, as unbound.conf includes it. */
struct imported_file {
	char		 path[CONF_PATH_MAX + 1];	/* as it is named */
	size_t		 incl;		/* its include in c->incl */
	char		*text;
	size_t		 len;
	int		 intact;	/* as import wrote it */
	struct conf	*conf;
};

void	imported_file_free(struct imported_file *imp);

/* Why a command does not touch what (a name or address) of imp's r. */
void	imported_why(char *buf, size_t size, const char *what,
	    const struct imported_file *imp, const struct conf_rec *r);

#endif
