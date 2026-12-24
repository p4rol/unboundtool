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
 * Unit tests for unboundtool add: the zones offered, the checks of each
 * answer, where the new lines go and the text with them in.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "add.h"
#include "check.h"
#include "conf.h"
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
	if (c->problems_total != 0)
		fprintf(stderr, "  read problem at %zu: %s\n",
		    c->problems[0].line, c->problems[0].msg);
	return c;
}

static void
done(struct conf *c)
{
	conf_free(c);
	free(c);
}

/* Like a home file: a zone at the start of a line, records indented. */
#define HOME								\
	"server:\n"							\
	"        interface: 192.168.10.1\n"				\
	"\n"								\
	"local-zone: \"home.arpa\" static \n"			/* 4 */	\
	"        local-data: \"firewall.home.arpa  10800 A 192.168.10.1\"\n" \
	"        local-data: \"pi.home.arpa  10800 A 192.168.10.2\"\n"	\
	"        local-data: \"pi-zero.home.arpa 10800 A 192.168.10.3\"\n" \
	"        local-data: \"bento.home.arpa  10800 A 192.168.10.8\"\n" \
	"\n"								\
	"forward-zone:\n"						\
	"    name: .\n"

static void
test_zones(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-zone: home.arpa static\n"			/* 0 */
	    "local-zone: 168.192.in-addr.arpa static\n"		/* 1: reverse */
	    "local-zone: ads.example always_nxdomain\n"		/* 2: no data */
	    "local-zone: off.example nodefault\n"		/* 3 */
	    "local-zone: lab.example transparent\n"		/* 4 */
	    "local-zone: HOME.ARPA. typetransparent\n"		/* 5: twice */
	    "local-data: \"a.lab.example A 10.0.0.1\"\n"
	    "local-data: \"b.lab.example A 10.0.0.2\"\n"
	    "local-data: \"c.home.arpa A 10.0.0.3\"\n");
	char why[ADD_WHY_LEN];
	size_t z[8], n, zone;

	n = add_zones(c, z, 8);
	CHECK(n == 2 && z[0] == 0 && z[1] == 4);
	CHECK(add_default_zone(c, z, n) == 4);
	CHECK(add_check_zone(c, z, n, "2", &zone, why, sizeof(why)) == 0 &&
	    zone == 4);
	CHECK(add_check_zone(c, z, n, "Home.Arpa.", &zone, why,
	    sizeof(why)) == 0 && zone == 0);
	CHECK(add_check_zone(c, z, n, "3", &zone, why, sizeof(why)) == -1);
	CHECK(add_check_zone(c, z, n, "0", &zone, why, sizeof(why)) == -1);
	CHECK(add_check_zone(c, z, n, "ads.example", &zone, why,
	    sizeof(why)) == -1);
	CHECK(add_check_zone(c, z, n, "", &zone, why, sizeof(why)) == -1);
	done(c);

	/* A tie goes to the first. */
	c = parse("server:\nlocal-zone: a.test static\n"
	    "local-zone: b.test static\n");
	n = add_zones(c, z, 8);
	CHECK(n == 2 && add_default_zone(c, z, n) == 0);
	done(c);
}

static void
test_names(void)
{
	struct conf *c = parse(HOME
	    "server:\n"
	    "local-zone: lab.home.arpa transparent\n"		/* 13 */
	    "local-data: \"www.home.arpa CNAME pi.home.arpa\"\n");
	char full[CONF_NAME_MAX + 1], why[ADD_WHY_LEN];
	char long_name[300];

	CHECK(add_check_name(c, 0, "nas", full, sizeof(full), why,
	    sizeof(why)) == 0 && strcmp(full, "nas.home.arpa") == 0);
	CHECK(add_check_name(c, 0, "nas.home.arpa", full, sizeof(full), why,
	    sizeof(why)) == 0 && strcmp(full, "nas.home.arpa") == 0);
	CHECK(add_check_name(c, 0, "nas.home.arpa.", full, sizeof(full), why,
	    sizeof(why)) == 0 && strcmp(full, "nas.home.arpa") == 0);
	CHECK(add_check_name(c, 0, "nas.cellar", full, sizeof(full), why,
	    sizeof(why)) == 0 && strcmp(full, "nas.cellar.home.arpa") == 0);
	CHECK(add_check_name(c, 0, "nas.example.", full, sizeof(full), why,
	    sizeof(why)) == -1 && strstr(why, "is not in home.arpa") != NULL);
	CHECK(add_check_name(c, 0, "my_nas", full, sizeof(full), why,
	    sizeof(why)) == -1 && strstr(why, "is not a host name") != NULL);
	CHECK(add_check_name(c, 0, "-nas", full, sizeof(full), why,
	    sizeof(why)) == -1);
	CHECK(add_check_name(c, 0, "", full, sizeof(full), why,
	    sizeof(why)) == -1 && strstr(why, "a name is needed") != NULL);
	/* Any record of the name, any case. */
	CHECK(add_check_name(c, 0, "PI", full, sizeof(full), why,
	    sizeof(why)) == -1 &&
	    strcmp(why, "PI.home.arpa is already in the file (line 6)") == 0);
	CHECK(add_check_name(c, 0, "www", full, sizeof(full), why,
	    sizeof(why)) == -1 && strstr(why, "(line 14)") != NULL);
	/* A name in a closer zone belongs there. */
	CHECK(add_check_name(c, 0, "x.lab", full, sizeof(full), why,
	    sizeof(why)) == -1 && strcmp(why, "x.lab.home.arpa would be in "
	    "local-zone lab.home.arpa (line 13), not in home.arpa") == 0);
	CHECK(add_check_name(c, 1, "x", full, sizeof(full), why,
	    sizeof(why)) == 0 && strcmp(full, "x.lab.home.arpa") == 0);
	memset(long_name, 'a', 250);
	long_name[250] = '\0';
	CHECK(add_check_name(c, 0, long_name, full, sizeof(full), why,
	    sizeof(why)) == -1 && strstr(why, "longer than") != NULL);
	done(c);

	/* The root zone takes any name as it is. */
	c = parse("server:\nlocal-zone: . static\n");
	CHECK(add_check_name(c, 0, "nas.example", full, sizeof(full), why,
	    sizeof(why)) == 0 && strcmp(full, "nas.example") == 0);
	done(c);
}

static void
test_addresses(void)
{
	struct conf *c = parse(HOME "server:\n"
	    "local-data-ptr: \"192.168.10.9 gone.home.arpa\"\n");
	char why[ADD_WHY_LEN];
	const struct conf_rec *p;
	uint32_t ip;

	CHECK(add_check_ip(c, "192.168.10.52", &ip, why, sizeof(why)) == 0 &&
	    ip == IP(192, 168, 10, 52));
	CHECK(add_check_ip(c, "192.168.10", &ip, why, sizeof(why)) == -1 &&
	    strstr(why, "is not an IPv4 address") != NULL);
	CHECK(add_check_ip(c, "192.168.010.1", &ip, why, sizeof(why)) == -1);
	CHECK(add_check_ip(c, "0.1.2.3", &ip, why, sizeof(why)) == -1 &&
	    strstr(why, "not an address for a host") != NULL);
	CHECK(add_check_ip(c, "127.0.0.1", &ip, why, sizeof(why)) == -1);
	CHECK(add_check_ip(c, "224.0.0.1", &ip, why, sizeof(why)) == -1);
	CHECK(add_check_ip(c, "255.255.255.255", &ip, why, sizeof(why)) == -1);
	CHECK(add_check_ip(c, "192.168.10.3", &ip, why, sizeof(why)) == -1 &&
	    strcmp(why, "pi-zero.home.arpa has it already (line 7)") == 0);
	/* A reverse record alone does not take the address. */
	CHECK(add_check_ip(c, "192.168.10.9", &ip, why, sizeof(why)) == 0);
	p = add_reverse_of(c, IP(192, 168, 10, 9));
	CHECK(p != NULL && strcmp(p->data, "gone.home.arpa") == 0);
	CHECK(add_reverse_of(c, IP(192, 168, 10, 2)) == NULL);
	done(c);
}

static void
test_ttls(void)
{
	struct conf *c = parse(
	    "server:\n"
	    "local-zone: a.test static\n"
	    "local-data: \"x.a.test 300 A 10.0.0.1\"\n"
	    "local-data: \"y.a.test 10800 A 10.0.0.2\"\n"
	    "local-data: \"z.a.test 10800 A 10.0.0.3\"\n"
	    "local-zone: b.test static\n"
	    "local-data: \"x.b.test A 10.0.0.4\"\n"
	    "local-data: \"y.b.test A 10.0.0.5\"\n"
	    "local-data: \"z.b.test 3600 A 10.0.0.6\"\n"
	    "local-zone: c.test static\n");
	char why[ADD_WHY_LEN];
	uint32_t ttl = 0;
	int has = 0;

	CHECK(add_default_ttl(c, 0, &ttl, &has) == 0 && has && ttl == 10800);
	/* Written without a TTL, though 3600 is the same to unbound. */
	CHECK(add_default_ttl(c, 1, &ttl, &has) == 0 && !has);
	CHECK(add_default_ttl(c, 2, &ttl, &has) == -1);
	done(c);

	CHECK(add_check_ttl("-", &ttl, &has, why, sizeof(why)) == 0 && !has &&
	    ttl == CONF_DEFAULT_TTL);
	CHECK(add_check_ttl("300", &ttl, &has, why, sizeof(why)) == 0 && has &&
	    ttl == 300);
	CHECK(add_check_ttl("1h", &ttl, &has, why, sizeof(why)) == 0 &&
	    ttl == 3600);
	CHECK(add_check_ttl("0", &ttl, &has, why, sizeof(why)) == 0 &&
	    ttl == 0);
	CHECK(add_check_ttl("2147483648", &ttl, &has, why, sizeof(why)) == -1);
	CHECK(add_check_ttl("soon", &ttl, &has, why, sizeof(why)) == -1 &&
	    strstr(why, "is not a TTL") != NULL);
	CHECK(add_check_ttl("", &ttl, &has, why, sizeof(why)) == -1);
}

/*
 * Add e to text; the result must read back without problems, with the
 * new lines at a_line (and ptr_line, unless 0), and check must find
 * nothing on them.  Returns the new text, to compare.
 */
static char *
added(const char *text, struct add_entry *e, size_t a_line, size_t ptr_line)
{
	struct conf *c = parse(text), *nc;
	struct add_place p;
	struct findings f;
	char *out;
	size_t len, i, a_at = 0, ptr_at = 0;

	CHECK(c->problems_total == 0);
	add_find_place(text, strlen(text), c, e, &p);
	out = add_insert(text, strlen(text), e, &p, &len);
	CHECK(out != NULL && strlen(out) == len);
	nc = parse(out);
	CHECK(nc->problems_total == 0);
	CHECK(nc->nrec == c->nrec + 1 + (size_t)e->ptr);
	for (i = 0; i < nc->nrec; i++) {
		const struct conf_rec *r = &nc->rec[i];

		if (strcmp(r->type, "A") == 0 && r->ip == e->ip &&
		    strcmp(r->name, e->name) == 0)
			a_at = r->place.line;
		if (r->kind == CONF_LOCAL_DATA_PTR && r->ip == e->ip &&
		    strcmp(r->data, e->name) == 0)
			ptr_at = r->place.line;
	}
	CHECK(a_at == a_line);
	CHECK(ptr_at == ptr_line);
	if (a_at != a_line || ptr_at != ptr_line)
		fprintf(stderr, "  A at %zu, PTR at %zu in:\n%s", a_at, ptr_at,
		    out);
	memset(&f, 0, sizeof(f));
	CHECK(check_run(nc, &f) == 0);
	for (i = 0; i < f.n; i++)
		if (!f.v[i].note && (f.v[i].line == a_at ||
		    f.v[i].line == ptr_at)) {
			fprintf(stderr, "  finding at %zu: %s\n", f.v[i].line,
			    f.v[i].msg);
			CHECK(0);
		}
	check_free(&f);
	done(nc);
	done(c);
	return out;
}

static struct add_entry
entry(size_t zone, const char *name, uint32_t ip, uint32_t ttl, int ptr)
{
	struct add_entry e;

	memset(&e, 0, sizeof(e));
	e.zone = zone;
	snprintf(e.name, sizeof(e.name), "%s", name);
	e.ip = ip;
	e.ttl = ttl;
	e.has_ttl = ttl != 0;
	e.ptr = ptr;
	return e;
}

static void
test_places(void)
{
	struct add_entry e;
	char *out;

	/* Between .3 and .8, as the file is in address order. */
	e = entry(0, "nas.home.arpa", IP(192, 168, 10, 5), 10800, 1);
	out = added(HOME, &e, 8, 9);
	CHECK(strstr(out,
	    "        local-data: \"pi-zero.home.arpa 10800 A 192.168.10.3\"\n"
	    "        local-data: \"nas.home.arpa 10800 A 192.168.10.5\"\n"
	    "        local-data-ptr: \"192.168.10.5 10800 nas.home.arpa\"\n"
	    "        local-data: \"bento.home.arpa") != NULL);
	free(out);

	/* Below every address: before the lowest. */
	e = entry(0, "low.home.arpa", IP(10, 0, 0, 1), 0, 0);
	out = added(HOME, &e, 5, 0);
	CHECK(strstr(out, "static \n        local-data: \"low.home.arpa A "
	    "10.0.0.1\"\n        local-data: \"firewall") != NULL);
	free(out);

	/* Above every address: after the highest, before the blank line. */
	e = entry(0, "top.home.arpa", IP(192, 168, 10, 99), 10800, 1);
	out = added(HOME, &e, 9, 10);
	CHECK(strstr(out, "192.168.10.8\"\n        local-data: \"top") != NULL);
	free(out);
}

/* Reverse records that follow their A records keep doing so. */
static void
test_paired(void)
{
	const char *text =
	    "server:\n"
	    "local-zone: \"home.arpa\" static\n"
	    "\tlocal-data: \"a.home.arpa A 10.0.0.1\"\n"
	    "\tlocal-data-ptr: \"10.0.0.1 a.home.arpa\"\n"
	    "\tlocal-data: \"c.home.arpa A 10.0.0.3\"\n"
	    "\tlocal-data-ptr: \"10.0.0.3 c.home.arpa\"\n";
	struct add_entry e = entry(0, "b.home.arpa", IP(10, 0, 0, 2), 0, 1);
	char *out = added(text, &e, 5, 6);

	CHECK(strstr(out, "a.home.arpa\"\n\tlocal-data: \"b.home.arpa A "
	    "10.0.0.2\"\n\tlocal-data-ptr: \"10.0.0.2 b.home.arpa\"\n"
	    "\tlocal-data: \"c.home") != NULL);
	free(out);
}

/* Reverse records kept apart get the new one among them. */
static void
test_ptr_apart(void)
{
	const char *text =
	    "server:\n"
	    "local-zone: \"home.arpa\" static\n"
	    "  local-data: \"a.home.arpa A 10.0.0.1\"\n"
	    "  local-data: \"c.home.arpa A 10.0.0.3\"\n"
	    "\n"
	    "# reverse\n"
	    "    local-data-ptr: \"10.0.0.1 a.home.arpa\"\n"
	    "    local-data-ptr: \"10.0.0.3 c.home.arpa\"\n";
	struct add_entry e = entry(0, "b.home.arpa", IP(10, 0, 0, 2), 0, 1);
	char *out = added(text, &e, 4, 9);

	CHECK(strstr(out, "    local-data-ptr: \"10.0.0.1 a.home.arpa\"\n"
	    "    local-data-ptr: \"10.0.0.2 b.home.arpa\"\n") != NULL);
	free(out);

	/* The lowest address: before the first. */
	e = entry(0, "z.home.arpa", IP(10, 0, 0, 0), 0, 1);
	out = added(text, &e, 3, 8);
	CHECK(strstr(out, "# reverse\n    local-data-ptr: \"10.0.0.0 "
	    "z.home.arpa\"\n") != NULL);
	free(out);
}

static void
test_empty_zone(void)
{
	struct add_entry e = entry(0, "a.test", IP(10, 0, 0, 1), 300, 1);
	char *out;

	/* After the local-zone line, indented like other records. */
	out = added("server:\n    local-data: \"x.other A 10.9.9.9\"\n"
	    "local-zone: test static\nforward-zone:\n  name: .\n", &e, 4, 5);
	CHECK(strstr(out, "local-zone: test static\n    local-data: \"a.test "
	    "300 A 10.0.0.1\"\n    local-data-ptr: \"10.0.0.1 300 a.test\"\n"
	    "forward-zone:") != NULL);
	free(out);

	/* No record anywhere: one tab more than the zone. */
	out = added("server:\nlocal-zone: test static", &e, 3, 4);
	CHECK(strcmp(out, "server:\nlocal-zone: test static\n"
	    "\tlocal-data: \"a.test 300 A 10.0.0.1\"\n"
	    "\tlocal-data-ptr: \"10.0.0.1 300 a.test\"\n") == 0);
	free(out);

	/* Only other types: after the last of them. */
	e = entry(0, "b.test", IP(10, 0, 0, 2), 0, 0);
	out = added("server:\nlocal-zone: test static\n"
	    " local-data: \"w.test CNAME a.test\"\n"
	    " local-data: \"t.test TXT hi\"\n"
	    "local-zone: other static\n", &e, 5, 0);
	CHECK(strstr(out, "hi\"\n local-data: \"b.test A 10.0.0.2\"\n"
	    "local-zone: other") != NULL);
	free(out);
}

/* A last line without a line break gets one before the new lines. */
static void
test_no_final_newline(void)
{
	struct add_entry e = entry(0, "b.test", IP(10, 0, 0, 2), 0, 1);
	char *out = added("server:\nlocal-zone: test static\n"
	    "local-data: \"a.test A 10.0.0.1\"", &e, 4, 5);

	CHECK(strcmp(out, "server:\nlocal-zone: test static\n"
	    "local-data: \"a.test A 10.0.0.1\"\n"
	    "local-data: \"b.test A 10.0.0.2\"\n"
	    "local-data-ptr: \"10.0.0.2 b.test\"\n") == 0);
	free(out);
}

/* A statement sharing its line: the new lines go after that line. */
static void
test_shared_line(void)
{
	struct add_entry e = entry(0, "b.test", IP(10, 0, 0, 2), 0, 0);
	char *out = added("server:\nlocal-zone: test static local-data: "
	    "\"a.test A 10.0.0.1\" # one line\nlocal-data: \"c.test A "
	    "10.0.0.3\"\n", &e, 3, 0);

	CHECK(strstr(out, "# one line\nlocal-data: \"b.test A 10.0.0.2\"\n"
	    "local-data: \"c.test") != NULL);
	free(out);
}

int
main(void)
{
	test_zones();
	test_names();
	test_addresses();
	test_ttls();
	test_places();
	test_paired();
	test_ptr_apart();
	test_empty_zone();
	test_no_final_newline();
	test_shared_line();
	printf("test_add: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
