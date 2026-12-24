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
 * Unit tests for the unbound.conf reader: unbound's lexer rules, the
 * records it keeps, the zones they fall in, and what it reports.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "keywords.h"
#include "text.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

#define IP(a, b, c, d)	((uint32_t)(a) << 24 | (uint32_t)(b) << 16 | \
			    (uint32_t)(c) << 8 | (uint32_t)(d))

static struct conf *
parse(const char *text)
{
	struct conf *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, strlen(text), c) == -1) {
		perror("parse");
		exit(1);
	}
	return c;
}

static void
done(struct conf *c)
{
	conf_free(c);
	free(c);
}

static void
dump(const struct conf *c)
{
	size_t i;

	for (i = 0; i < c->nproblems; i++)
		fprintf(stderr, "  problem at %zu: %s\n", c->problems[i].line,
		    c->problems[i].msg);
}

static int
has_problem(const struct conf *c, size_t line, const char *part)
{
	size_t i;

	for (i = 0; i < c->nproblems; i++)
		if (c->problems[i].line == line &&
		    strstr(c->problems[i].msg, part) != NULL)
			return 1;
	dump(c);
	return 0;
}

/* The layout of a home file: one zone, records indented under it. */
static void
test_home(void)
{
	struct conf *c = parse(
	    "# This file lives in /var/unbound/etc/unbound.conf\n"
	    "\n"
	    "server:\n"
	    "        interface: 192.168.10.1\n"
	    "        access-control: 192.168.10.0/24 allow\n"
	    "        tls-cert-bundle: \"/etc/ssl/cert.pem\"\n"
	    "\n"
	    "# home.arpa is the domain to align with RFC8375\n"
	    "local-zone: \"home.arpa\" static \n"
	    "        local-data: \"firewall.home.arpa  10800 A 192.168.10.1\"\n"
	    "        local-data: \"pi-zero.home.arpa 10800 A 192.168.10.3\"\n"
	    "\n"
	    "forward-zone:\n"
	    "    name: .\n"
	    "    forward-tls-upstream: yes\n"
	    "    forward-addr: 8.8.8.8@853#dns.google\n"
	    "    # forward-addr: 10.9.9.10@853#dns.quad9.net       #<--- x\n"
	    "\n"
	    "# EOF \n");

	CHECK(c->problems_total == 0);
	dump(c);
	CHECK(c->nzone == 1);
	CHECK(strcmp(c->zone[0].name, "home.arpa") == 0);
	CHECK(strcmp(c->zone[0].type, "static") == 0);
	CHECK(c->zone[0].place.line == 9);
	CHECK(c->zone[0].place.first && c->zone[0].place.indent[0] == '\0');
	CHECK(c->nrec == 2);
	if (c->nrec == 2) {
		const struct conf_rec *r = &c->rec[0];

		CHECK(r->kind == CONF_LOCAL_DATA);
		CHECK(strcmp(r->name, "firewall.home.arpa") == 0);
		CHECK(strcmp(r->type, "A") == 0);
		CHECK(strcmp(r->data, "192.168.10.1") == 0);
		CHECK(r->has_ip && r->ip == IP(192, 168, 10, 1));
		CHECK(r->has_ttl && r->ttl == 10800);
		CHECK(r->zone == 0);
		CHECK(r->place.line == 10);
		CHECK(r->place.first &&
		    strcmp(r->place.indent, "        ") == 0);
		CHECK(c->rec[1].place.line == 11);
		CHECK(c->rec[1].ip == IP(192, 168, 10, 3));
	}
	CHECK(c->nlines == 20);
	done(c);
}

/* Where a statement starts and ends, for editing it later. */
static void
test_places(void)
{
	const char *text =
	    "server:\n"
	    "\tlocal-data: 'a.example A 10.0.0.1' # comment\n"
	    "  local-zone: example. static "
	    "local-data: \"b.example A 10.0.0.2\"\n";
	struct conf *c = parse(text);
	const char *start;

	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 2 && c->nzone == 1);
	if (c->nrec == 2 && c->nzone == 1) {
		start = strstr(text, "local-data: 'a");
		CHECK(c->rec[0].place.start_off == (size_t)(start - text));
		CHECK(c->rec[0].place.end_off ==
		    (size_t)(strstr(text, "' #") + 1 - text));
		CHECK(strcmp(c->rec[0].place.indent, "\t") == 0);
		CHECK(c->zone[0].place.first);
		CHECK(strcmp(c->zone[0].place.indent, "  ") == 0);
		CHECK(strcmp(c->zone[0].name, "example") == 0);
		CHECK(!c->rec[1].place.first);
		CHECK(c->rec[1].place.line == 3);
		CHECK(c->rec[1].place.end_off == strlen(text) - 1);
		CHECK(c->rec[0].zone == 0 && c->rec[1].zone == 0);
	}
	done(c);
}

/* Line breaks do not end a statement: values may follow on later lines. */
static void
test_values_on_later_lines(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-data:\n"
	    "\n"
	    "   # a comment between\n"
	    "   \"a.example A 10.0.0.1\"\n"
	    "local-zone: example\n"
	    "  static\n");

	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 1 && c->nzone == 1);
	if (c->nrec == 1)
		CHECK(c->rec[0].place.line == 2);
	if (c->nzone == 1)
		CHECK(strcmp(c->zone[0].type, "static") == 0);
	done(c);
}

/*
 * A local-zone without its type takes the next keyword as the type, as in
 * unbound, and the record after it is lost.
 */
static void
test_missing_zone_type(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-zone: \"home.arpa\"\n"
	    "local-data: \"pi.home.arpa A 10.0.0.1\"\n");

	CHECK(c->nzone == 0);
	CHECK(has_problem(c, 2, "\"local-data:\" is not a zone type"));
	CHECK(has_problem(c, 3, "stray '\"'"));
	CHECK(c->nrec == 0);
	done(c);
}

static void
test_keywords(void)
{
	const struct keyword *k;
	struct conf *c;

	k = keyword_find("local-zone", 10);
	CHECK(k != NULL && k->nargs == 2);
	k = keyword_find("server", 6);
	CHECK(k != NULL && k->nargs == 0);
	CHECK(keyword_find("local-zon", 9) == NULL);
	CHECK(keyword_find("local-zonex", 11) == NULL);
	CHECK(keyword_find("server\0x", 8) == NULL);

	/* Keywords are case-sensitive; a word needs its colon. */
	c = parse("server:\nLocal-Data: \"a A 10.0.0.1\"\nverbosity 1\n");
	CHECK(has_problem(c, 2, "\"Local-Data:\" is not a keyword"));
	CHECK(has_problem(c, 3, "\"verbosity\" is not a keyword"));
	CHECK(c->nrec == 0);
	done(c);

	c = parse("server:\n\tno-such-option: yes\n");
	CHECK(has_problem(c, 2, "\"no-such-option:\" is not a keyword"));
	done(c);

	/* "server:interface: x": no blank needed after a colon. */
	c = parse("server:local-data:\"a.test A 10.0.0.1\"\n");
	CHECK(c->problems_total == 0 && c->nrec == 1);
	done(c);
}

static void
test_clauses(void)
{
	struct conf *c;

	c = parse("local-data: \"a.test A 10.0.0.1\"\nserver:\n");
	CHECK(has_problem(c, 1, "comes before any clause"));
	CHECK(c->nrec == 0);
	done(c);

	/* After forward-zone:, local-data is refused by unbound. */
	c = parse("server:\nforward-zone:\n  name: .\n"
	    "  local-data: \"a.test A 10.0.0.1\"\n");
	CHECK(has_problem(c, 4, "inside \"forward-zone:\""));
	CHECK(c->nrec == 0);
	done(c);

	/* A view's own local data is left alone; server: may come back. */
	c = parse("server:\nview:\n  name: v\n"
	    "  local-data: \"a.test A 10.0.0.1\"\n"
	    "server:\n  local-data: \"b.test A 10.0.0.2\"\n");
	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 1 && strcmp(c->rec[0].name, "b.test") == 0);
	done(c);
}

static void
test_quotes(void)
{
	struct conf *c;

	/* "#" inside quotes is not a comment; "\" keeps the next character. */
	c = parse("server:\nlocal-data: 'x.test TXT \"a#b\\'c\"'\n");
	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 1 && strcmp(c->rec[0].data, "\"a#b\\'c\"") == 0);
	done(c);

	/* No closing quote on the line: the statement is lost, not the rest. */
	c = parse("server:\nlocal-data: \"a.test A 10.0.0.1\n"
	    "local-data: \"b.test A 10.0.0.2\"\n");
	CHECK(has_problem(c, 2, "no closing \""));
	CHECK(c->nrec == 1 && strcmp(c->rec[0].name, "b.test") == 0);
	done(c);

	c = parse("server:\nlocal-data: \"a.test A 10.0.0.1");
	CHECK(has_problem(c, 2, "ends inside a quoted value"));
	CHECK(c->nrec == 0);
	done(c);

	c = parse("server:\nlocal-data:\n");
	CHECK(has_problem(c, 2, "wants 1 value, and the file ends after 0"));
	done(c);

	/* An unquoted value is one word. */
	c = parse("server:\nlocal-zone: test. static\n");
	CHECK(c->problems_total == 0 && c->nzone == 1);
	done(c);
}

static void
test_records(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-data: \"a.test A 10.0.0.1\"\n"		/* 2 */
	    "local-data: \"b.test. 1h IN A 10.0.0.2\"\n"	/* 3 */
	    "local-data: \"c.test IN 300 a 10.0.0.3\"\n"	/* 4 */
	    "local-data: \"d.test 1d2h aaaa 2001:db8::1\"\n"	/* 5 */
	    "local-data: \"e.test CNAME  a.test.\"\n"		/* 6 */
	    "local-data: '3.0.0.10.in-addr.arpa. PTR c.test.'\n"	/* 7 */
	    "local-data: \"f.test MX 10 mail.test\"\n");	/* 8 */
	const struct conf_rec *r = c->rec;

	CHECK(c->problems_total == 0);
	dump(c);
	CHECK(c->nrec == 7);
	if (c->nrec != 7) {
		done(c);
		return;
	}
	CHECK(!r[0].has_ttl && r[0].ttl == CONF_DEFAULT_TTL);
	CHECK(strcmp(r[1].name, "b.test") == 0 && r[1].ttl == 3600 &&
	    r[1].ip == IP(10, 0, 0, 2));
	CHECK(r[2].has_ttl && r[2].ttl == 300 && strcmp(r[2].type, "A") == 0);
	CHECK(r[3].ttl == 93600 && strcmp(r[3].type, "AAAA") == 0 &&
	    strcmp(r[3].addr, "2001:db8::1") == 0 && !r[3].has_ip);
	CHECK(strcmp(r[4].type, "CNAME") == 0 &&
	    strcmp(r[4].data, "a.test.") == 0);
	CHECK(strcmp(r[5].type, "PTR") == 0 && r[5].has_ip &&
	    r[5].ip == IP(10, 0, 0, 3) && strcmp(r[5].data, "c.test") == 0 &&
	    strcmp(r[5].addr, "10.0.0.3") == 0);
	CHECK(strcmp(r[6].data, "10 mail.test") == 0);
	done(c);
}

static void
test_bad_records(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-data: \"a.test A 10.0.0\"\n"
	    "local-data: \"b.test A 10.0.0.01\"\n"
	    "local-data: \"c.test A 10.0.0.1 10.0.0.2\"\n"
	    "local-data: \"d.test 10x A 10.0.0.1\"\n"
	    "local-data: \"e.test A\"\n"
	    "local-data: \"f.test\"\n"
	    "local-data: \"\"\n"
	    "local-data-ptr: \"10.0.0.300 g.test\"\n"
	    "local-data-ptr: \"10.0.0.1\"\n"
	    "local-zone: test. sometimes\n"
	    "local-zone: \"\" static\n");

	CHECK(c->nrec == 0 && c->nzone == 0);
	CHECK(has_problem(c, 2, "\"10.0.0\" is not an IPv4 address"));
	CHECK(has_problem(c, 3, "\"10.0.0.01\" is not an IPv4 address"));
	CHECK(has_problem(c, 4, "is not an IPv4 address"));
	CHECK(has_problem(c, 5, "\"10x\" is not a TTL"));
	CHECK(has_problem(c, 6, "e.test A has no data"));
	CHECK(has_problem(c, 7, "f.test has no record type"));
	CHECK(has_problem(c, 8, "empty"));
	CHECK(has_problem(c, 9, "\"10.0.0.300\" is not an IP address"));
	CHECK(has_problem(c, 10, "wants an address and a name"));
	CHECK(has_problem(c, 11, "\"sometimes\" is not a zone type"));
	CHECK(has_problem(c, 12, "no zone name"));
	done(c);
}

static void
test_ptr(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"
	    "local-data-ptr: \"192.168.10.3 300 pi-zero.home.arpa.\"\n"
	    "local-data-ptr: \"2001:db8::1 v6.home.arpa\"\n");
	const struct conf_rec *r = c->rec;

	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 3);
	if (c->nrec != 3) {
		done(c);
		return;
	}
	CHECK(r[0].kind == CONF_LOCAL_DATA_PTR);
	CHECK(strcmp(r[0].name, "2.10.168.192.in-addr.arpa") == 0);
	CHECK(strcmp(r[0].type, "PTR") == 0);
	CHECK(strcmp(r[0].data, "pi.home.arpa") == 0);
	CHECK(r[0].has_ip && r[0].ip == IP(192, 168, 10, 2));
	CHECK(!r[0].has_ttl && r[0].ttl == CONF_DEFAULT_TTL);
	CHECK(r[1].has_ttl && r[1].ttl == 300 &&
	    strcmp(r[1].data, "pi-zero.home.arpa") == 0);
	CHECK(!r[2].has_ip && strcmp(r[2].addr, "2001:db8::1") == 0);
	CHECK(strcmp(r[2].name, "1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0."
	    "0.0.8.b.d.0.1.0.0.2.ip6.arpa") == 0);
	/* Reverse records of private addresses are in unbound's own zone. */
	CHECK(r[0].zone == -1);
	CHECK(conf_rec_zone(c, &r[0]) != NULL &&
	    strcmp(conf_rec_zone(c, &r[0]), "168.192.in-addr.arpa") == 0);
	CHECK(conf_rec_zone(c, &r[2]) != NULL &&
	    strcmp(conf_rec_zone(c, &r[2]), "8.b.d.0.1.0.0.2.ip6.arpa") == 0);
	done(c);
}

static void
test_zones(void)
{
	struct conf *c;
	const char *z;

	/* The closest zone above a name; nodefault is not a zone. */
	c = parse(
	    "server:\n"
	    "local-zone: test static\n"
	    "local-zone: lab.test transparent\n"
	    "local-zone: off.test nodefault\n"
	    "local-data: \"a.lab.test A 10.0.0.1\"\n"
	    "local-data: \"b.test A 10.0.0.2\"\n"
	    "local-data: \"c.off.test A 10.0.0.3\"\n"
	    "local-data: \"LAB.TEST A 10.0.0.4\"\n"
	    "local-data: \"x.example A 10.0.0.5\"\n");
	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 5 && c->nzone == 3);
	if (c->nrec == 5) {
		CHECK(c->rec[0].zone == 1);
		CHECK(c->rec[1].zone == 0);
		CHECK(c->rec[2].zone == 0);
		CHECK(c->rec[3].zone == 1);
		CHECK(c->rec[4].zone == -1);
		CHECK(conf_rec_zone(c, &c->rec[4]) == NULL);
	}
	CHECK(conf_zone_real(&c->zone[0]) && !conf_zone_real(&c->zone[2]));
	done(c);

	/* Default zones, and what turns them off. */
	c = parse("server:\n");
	z = conf_default_zone(c, "5.10.168.192.in-addr.arpa");
	CHECK(z != NULL && strcmp(z, "168.192.in-addr.arpa") == 0);
	z = conf_default_zone(c, "pi.home.arpa.");
	CHECK(z != NULL && strcmp(z, "home.arpa") == 0);
	z = conf_default_zone(c, "1.0.20.172.in-addr.arpa");
	CHECK(z != NULL && strcmp(z, "20.172.in-addr.arpa") == 0);
	CHECK(conf_default_zone(c, "1.0.32.172.in-addr.arpa") == NULL);
	CHECK(conf_default_zone(c, "www.example") == NULL);
	CHECK(conf_default_zone(c, "home.arpa.example") == NULL);
	done(c);

	c = parse("server:\nunblock-lan-zones: yes\n");
	CHECK(conf_default_zone(c, "5.10.168.192.in-addr.arpa") == NULL);
	CHECK(conf_default_zone(c, "pi.home.arpa") != NULL);
	done(c);

	c = parse("server:\nlocal-zone: \"168.192.in-addr.arpa.\" nodefault\n");
	CHECK(conf_default_zone(c, "5.10.168.192.in-addr.arpa") == NULL);
	done(c);

	/* A wider local-zone does not hide unbound's closer one. */
	c = parse("server:\nlocal-zone: arpa static\n"
	    "local-data-ptr: \"192.168.10.2 pi.home.arpa\"\n");
	CHECK(c->nrec == 1 && c->rec[0].zone == 0);
	if (c->nrec == 1) {
		z = conf_rec_zone(c, &c->rec[0]);
		CHECK(z != NULL && strcmp(z, "168.192.in-addr.arpa") == 0);
	}
	done(c);

	/* The root zone. */
	c = parse("server:\nlocal-zone: . static\n"
	    "local-data: \"a.example A 10.0.0.1\"\n");
	CHECK(c->nzone == 1 && c->zone[0].name[0] == '\0');
	CHECK(c->nrec == 1 && c->rec[0].zone == 0);
	done(c);
}

static void
test_include(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "include: \"/var/unbound/etc/more.conf\"\n"
	    "local-data:\n"
	    "include: other.conf\n"
	    " \"a.test A 10.0.0.1\"\n"
	    "include-toplevel: \"/etc/x/*.conf\"\n");
	static const char *const text =
	    "server:\n  local-data: \"a.test A 10.0.0.1\"\n"
	    "include-toplevel: \"/var/unbound/etc/imported-hosts.conf\"\n"
	    "local-data: \"b.test A 10.0.0.2\"\n"
	    "server:\nlocal-data: \"c.test A 10.0.0.3\"\n";

	/* The reader keeps them; the commands decide (read_includes()). */
	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 1);
	CHECK(c->nincl == 3);
	if (c->nincl == 3) {
		CHECK(strcmp(c->incl[0].path,
		    "/var/unbound/etc/more.conf") == 0);
		CHECK(c->incl[0].line == 2 && !c->incl[0].toplevel);
		CHECK(strcmp(c->incl[1].path, "other.conf") == 0);
		CHECK(c->incl[1].line == 4 && !c->incl[1].toplevel);
		CHECK(strcmp(c->incl[2].path, "/etc/x/*.conf") == 0);
		CHECK(c->incl[2].line == 6 && c->incl[2].toplevel);
	}
	done(c);

	/*
	 * include-toplevel: closes the clause, as unbound's
	 * VAR_FORCE_TOPLEVEL does: what follows needs one of its own.  The
	 * value's place is kept quotes and all, for a test copy to name
	 * another file there.
	 */
	c = parse(text);
	CHECK(c->nincl == 1 && c->nrec == 2);
	CHECK(has_problem(c, 4, "\"local-data:\" comes before any clause"));
	CHECK(c->problems_total == 1);
	if (c->nincl == 1) {
		const struct conf_include *in = &c->incl[0];

		CHECK(in->toplevel && in->line == 3);
		CHECK(in->value_len == strlen("\"/var/unbound/etc/"
		    "imported-hosts.conf\""));
		CHECK(strncmp(text + in->value_off, "\"/var/unbound/etc/"
		    "imported-hosts.conf\"\n", in->value_len + 1) == 0);
		CHECK(strncmp(text + in->start_off, "include-toplevel:",
		    17) == 0);
	}
	done(c);
}

/* Line numbers count "\n" only, so a CRLF file numbers lines as editors do. */
static void
test_crlf(void)
{
	struct conf *c = parse("server:\r\n\r\nlocal-data: \"a.test A "
	    "10.0.0.1\"\r\n");

	CHECK(c->problems_total == 0);
	CHECK(c->nrec == 1 && c->rec[0].place.line == 3);
	done(c);
}

static void
test_problem_limit(void)
{
	char text[4096];
	size_t i, w = 0;
	struct conf *c;

	w += (size_t)snprintf(text + w, sizeof(text) - w, "server:\n");
	for (i = 0; i < CONF_PROBLEMS_MAX + 5; i++)
		w += (size_t)snprintf(text + w, sizeof(text) - w,
		    "bad%zu:\n", i);
	c = parse(text);
	CHECK(c->nproblems == CONF_PROBLEMS_MAX);
	CHECK(c->problems_total == CONF_PROBLEMS_MAX + 5);
	done(c);
}

static void
test_text(void)
{
	uint32_t ip;
	char buf[64];

	CHECK(text_parse_ip("0.0.0.0", &ip) == 0 && ip == 0);
	CHECK(text_parse_ip("255.255.255.255", &ip) == 0 && ip == 0xffffffff);
	CHECK(text_parse_ip("256.0.0.1", &ip) == -1);
	CHECK(text_parse_ip("1.2.3.4.", &ip) == -1);
	CHECK(text_parse_ip("1.2.3", &ip) == -1);
	CHECK(text_parse_ip("1.2.3.0004", &ip) == -1);
	CHECK(text_parse_ip("", &ip) == -1);
	CHECK(text_reverse_ip("4.3.2.1.IN-ADDR.ARPA.", &ip) == 0 &&
	    ip == IP(1, 2, 3, 4));
	CHECK(text_reverse_ip("3.2.1.in-addr.arpa", &ip) == -1);
	CHECK(text_reverse_ip("4.3.2.1.in-addr.arpa.x", &ip) == -1);
	text_reverse_name(IP(192, 168, 10, 2), buf, sizeof(buf));
	CHECK(strcmp(buf, "2.10.168.192.in-addr.arpa") == 0);

	CHECK(text_name_in("pi.home.arpa", "home.arpa"));
	CHECK(text_name_in("PI.Home.Arpa.", "home.arpa."));
	CHECK(text_name_in("home.arpa", "home.arpa"));
	CHECK(!text_name_in("xhome.arpa", "home.arpa"));
	CHECK(!text_name_in("arpa", "home.arpa"));
	CHECK(text_name_in("anything", ""));

	CHECK(text_host_name_ok("pi-zero.home.arpa"));
	CHECK(text_host_name_ok("pi.home.arpa."));
	CHECK(!text_host_name_ok("my_pi.home.arpa"));
	CHECK(!text_host_name_ok("-pi.home.arpa"));
	CHECK(!text_host_name_ok("pi-.home.arpa"));
	CHECK(!text_host_name_ok("pi..home.arpa"));
	CHECK(!text_host_name_ok(""));

	CHECK(text_name_cmp("pi.home.arpa", "pi-zero.home.arpa") < 0);
	CHECK(text_name_cmp("bento.home.arpa", "bento-wifi.home.arpa") < 0);
	CHECK(text_name_cmp("pi", "pi.home") < 0);
	CHECK(text_name_cmp("Pi", "pi") == 0);
	CHECK(text_name_cmp("a", "b") < 0);

	text_vis(buf, sizeof(buf), "a\tb\\c\x7f");
	CHECK(strcmp(buf, "a\\x09b\\\\c\\x7f") == 0);
	text_vis(buf, 8, "abcdefghij");
	CHECK(strcmp(buf, "abcd...") == 0);
}

int
main(void)
{
	test_home();
	test_places();
	test_values_on_later_lines();
	test_missing_zone_type();
	test_keywords();
	test_clauses();
	test_quotes();
	test_records();
	test_bad_records();
	test_ptr();
	test_zones();
	test_include();
	test_crlf();
	test_problem_limit();
	test_text();
	printf("test_conf: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
