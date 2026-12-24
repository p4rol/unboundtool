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
 * conf.h: read the local zones and local data of an unbound.conf(5) file.
 *
 * The reader follows the tokens of unbound's own lexer (configlexer.lex),
 * not the lines: each keyword takes a fixed number of values, quoted or not,
 * and line breaks do not end a statement.  It keeps the "local-zone",
 * "local-data" and "local-data-ptr" statements of the server: clauses, and
 * notes "unblock-lan-zones", which decides some of the zones unbound makes
 * by itself, and the IPv4 networks of "access-control" and addresses of
 * "interface", which tell where the local hosts are.  Everything else is
 * checked only as far as the lexer goes: known keywords with the right
 * number of values.
 */
#ifndef CONF_H
#define CONF_H

#include <stddef.h>
#include <stdint.h>

#define CONF_NAME_MAX		253	/* a DNS name, without the final dot */
#define CONF_TYPE_MAX		15	/* "local-zone" type or record type */
#define CONF_DATA_MAX		511	/* record data kept */
#define CONF_ADDR_MAX		63	/* an address as written */
#define CONF_INDENT_MAX		32	/* leading blanks kept for a line */
#define CONF_PROBLEMS_MAX	20
#define CONF_MSG_LEN		(2 * CONF_NAME_MAX + 128)

#define CONF_DEFAULT_TTL	3600	/* unbound's, when a record has none */

struct conf_problem {
	size_t	line;
	char	msg[CONF_MSG_LEN];
};

/* Where a statement is in the text, for changing it later. */
struct conf_place {
	size_t	line;		/* of its keyword */
	size_t	start_off;	/* its keyword */
	size_t	end_off;	/* just after its last value */
	int	first;		/* the keyword is first on its line */
	char	indent[CONF_INDENT_MAX + 1];	/* before it, if first */
};

/* "local-zone: NAME TYPE" in a server: clause. */
struct conf_zone {
	/* The name, with no final dot. */
	char			name[CONF_NAME_MAX + 1];
	char			type[CONF_TYPE_MAX + 1];
	struct conf_place	place;
};

#define CONF_LOCAL_DATA		0
#define CONF_LOCAL_DATA_PTR	1

/* "local-data: RR" or "local-data-ptr: ADDRESS NAME" in a server: clause. */
struct conf_rec {
	int			kind;		/* CONF_LOCAL_DATA... */
	/* The owner, with no final dot. */
	char			name[CONF_NAME_MAX + 1];
	uint32_t		ttl;		/* or CONF_DEFAULT_TTL */
	int			has_ttl;
	char			type[CONF_TYPE_MAX + 1];	/* upper case */
	/* The data, its words one space apart. */
	char			data[CONF_DATA_MAX + 1];
	/*
	 * The IPv4 address it is about: the data of an A record, or the
	 * address the owner of a PTR record stands for.
	 */
	uint32_t		ip;
	int			has_ip;
	/* The address as written, for a PTR or AAAA record; else "". */
	char			addr[CONF_ADDR_MAX + 1];
	ptrdiff_t		zone;		/* closest local-zone, or -1 */
	struct conf_place	place;
};

/*
 * Every statement read in full, of any keyword, as a fingerprint: what it
 * says, not how it is laid out.  Commands that change the file compare
 * these to know that nothing else changed.
 */
struct conf_stmt {
	const char	*keyword;	/* from keywords[] */
	uint64_t	 hash;		/* of its values, as read */
	size_t		 start_off;	/* its keyword */
	size_t		 line;
};

/*
 * An IPv4 network that "access-control:" in a server: clause lets ask
 * (allow, allow_setrd, allow_snoop or allow_cookie), other than in 127/8.
 */
struct conf_net {
	uint32_t	net;		/* its first address */
	int		prefix;		/* 0 to 32 */
	size_t		line;
};

/* An IPv4 address that "interface:" in a server: clause listens on. */
struct conf_iface {
	uint32_t	ip;
	size_t		line;
};

#define CONF_PATH_MAX		1023	/* a path kept from include: */

/*
 * "include: FILE" or "include-toplevel: FILE", which the reader does not
 * follow: the commands decide which to read (unboundtool.c).
 */
struct conf_include {
	char	path[CONF_PATH_MAX + 1];	/* as written, no quotes */
	int	too_long;	/* the path was longer than kept */
	int	toplevel;	/* include-toplevel: */
	size_t	line;
	size_t	start_off;	/* its keyword */
	size_t	value_off;	/* its value as written, quotes included */
	size_t	value_len;
};

struct conf {
	struct conf_zone	*zone;		/* in file order */
	size_t			 nzone;
	size_t			 zone_cap;
	struct conf_net		*net;		/* in file order */
	size_t			 nnet;
	size_t			 net_cap;
	struct conf_iface	*iface;		/* in file order */
	size_t			 niface;
	size_t			 iface_cap;
	struct conf_rec		*rec;		/* in file order */
	size_t			 nrec;
	size_t			 rec_cap;
	struct conf_stmt	*stmt;		/* in file order */
	size_t			 nstmt;
	size_t			 stmt_cap;
	struct conf_include	*incl;		/* in file order */
	size_t			 nincl;
	size_t			 incl_cap;
	int			 unblock_lan_zones;
	size_t			 nlines;
	/*
	 * Set in a conf made by conf_merge(): records on lines after
	 * import_after come from import_name, at line - import_after; the
	 * others from main_name.
	 */
	size_t			 import_after;	/* 0: none */
	const char		*import_name;
	const char		*main_name;
	struct conf_problem	 problems[CONF_PROBLEMS_MAX];
	size_t			 nproblems;	/* stored in problems[] */
	size_t			 problems_total; /* including unstored ones */
};

/*
 * Parse len bytes of unbound.conf text into c, which must be zeroed.  A
 * statement that cannot be read is left out and described in c->problems;
 * parsing goes on after it.  Returns 0, or -1 with errno set if memory runs
 * out (c then holds what was read so far and must still be freed).
 */
int	conf_parse(const char *buf, size_t len, struct conf *c);
void	conf_free(struct conf *c);

/*
 * The zone unbound makes by itself that name falls in, unless the file
 * turns it off: such as "168.192.in-addr.arpa" or "home.arpa".  NULL if
 * none.
 */
const char	*conf_default_zone(const struct conf *c, const char *name);

/*
 * The zone a record is in: the closest of its local-zone and the zone
 * unbound makes by itself, or NULL if neither (unbound then makes a
 * transparent zone for it).
 */
const char	*conf_rec_zone(const struct conf *c, const struct conf_rec *r);

/*
 * A TTL as unbound reads one: seconds, or numbers each followed by s, m,
 * h, d or w, such as "1h30m".  Returns 0 with *ttl set, or -1.
 */
int	conf_parse_ttl(const char *s, uint32_t *ttl);

/*
 * Does b hold the statements of a, in order, except those of a whose
 * keyword starts at one of the n offsets in skip?  Layout and comments do
 * not count.
 */
int	conf_same_statements(const struct conf *a, const struct conf *b,
	    const size_t *skip, size_t n);

/*
 * The same, with statements of b left out too: those whose keyword starts
 * at one of the nb offsets in skip_b (what a change added or rewrote).
 */
int	conf_same_except(const struct conf *a, const size_t *skip_a,
	    size_t na, const struct conf *b, const size_t *skip_b, size_t nb);

/*
 * The zone name falls in: the closest real local-zone above it or the
 * zone unbound makes by itself, whichever is closer; NULL if neither.
 * *type is set to the zone's type ("static" for unbound's own).
 */
const char	*conf_name_zone(const struct conf *c, const char *name,
		    const char **type);

/*
 * Does unbound answer with the records in a zone of this type?  Not in
 * the always_ types, which ignore them.
 */
int	conf_zone_serves(const char *type);

/*
 * The zone unbound would answer a reverse record for ip from, or NULL if
 * none would (the record would make a transparent zone of its own).
 */
const char	*conf_reverse_zone(const struct conf *c, uint32_t ip);

/* Is ip in network n? */
int	conf_net_has(const struct conf_net *n, uint32_t ip);

/*
 * The first network of the file (a /8 to a /30) whose network or
 * broadcast address ip is, or NULL.
 */
const struct conf_net	*conf_net_edge(const struct conf *c, uint32_t ip);

/* Is s a class, such as "IN", as sldns reads one in a record? */
int	conf_is_class(const char *s);

/*
 * Is a record value one that unbound reads word by word, so that the
 * blanks between its words may change: no quotes, "\", ";" or brackets?
 */
int	conf_value_simple(const char *s, size_t len);

/* Is this zone type a real zone ("nodefault" only turns one off)? */
int	conf_zone_real(const struct conf_zone *z);

/* Add a problem to c, keeping the stored ones in line order. */
void	conf_add_problem(struct conf *c, size_t line, const char *fmt, ...)
#if defined(__GNUC__) || defined(__clang__)
	    __attribute__((format(printf, 3, 4)))
#endif
	    ;

/*
 * A conf with the zones and settings of main and the records of both,
 * those of imp after main's, their lines moved past main's last line and
 * their zones found among main's; the names name the files in messages
 * (conf_where()).  It is for reading only: offsets of imp's records point
 * into imp's text.  0, or -1 with errno set; out must be zeroed and is
 * freed with conf_free().
 */
int	conf_merge(const struct conf *main, const char *main_name,
	    const struct conf *imp, const char *imp_name, struct conf *out);

/* Is a line of a merged conf one of the imported file's? */
int	conf_line_imported(const struct conf *c, size_t line);

/*
 * "line 12"; in a merged conf, with the file it is in: "line 12 of
 * unbound.conf", "line 3 of imported-hosts.conf".
 */
void	conf_where(const struct conf *c, size_t line, char *buf, size_t size);

#endif
