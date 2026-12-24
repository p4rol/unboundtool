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
 * Unit tests for unboundtool check: each check, with a file that must give
 * the finding and one that must not.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "conf.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

/* A zone on line 2; records follow from line 3. */
#define HOME	"server:\nlocal-zone: \"home.arpa\" static\n"

static struct conf *conf_of;

#define NO_REVERSE	"has no reverse record: unboundtool fix "

/* All the findings for text. */
static struct findings *
run_all(const char *text)
{
	struct conf *c = calloc(1, sizeof(*c));
	struct findings *f = calloc(1, sizeof(*f));

	if (c == NULL || f == NULL || conf_parse(text, strlen(text), c) == -1 ||
	    check_run(c, f) == -1) {
		perror("run");
		exit(1);
	}
	if (c->problems_total != 0)
		fprintf(stderr, "  read problem at %zu: %s\n",
		    c->problems[0].line, c->problems[0].msg);
	CHECK(c->problems_total == 0);
	conf_of = c;
	return f;
}

/*
 * The findings without the notes for hosts without a reverse record,
 * which most of these files have: the tests of the other checks.
 */
static struct findings *
run(const char *text)
{
	struct findings *f = run_all(text);
	size_t i, k = 0;

	for (i = 0; i < f->n; i++) {
		if (f->v[i].note && strstr(f->v[i].msg, NO_REVERSE) != NULL) {
			f->notes--;
			continue;
		}
		f->v[k++] = f->v[i];
	}
	f->n = k;
	return f;
}

static void
dump(const struct findings *f)
{
	size_t i;

	for (i = 0; i < f->n; i++)
		fprintf(stderr, "  finding at %zu%s: %s\n", f->v[i].line,
		    f->v[i].note ? " (note)" : "", f->v[i].msg);
}

static void
done(struct findings *f)
{
	check_free(f);
	free(f);
	conf_free(conf_of);
	free(conf_of);
}

/* Exactly n findings, and the i-th is on line and says part. */
static int
has(const struct findings *f, size_t i, size_t line, const char *part)
{
	if (i < f->n && f->v[i].line == line &&
	    strstr(f->v[i].msg, part) != NULL)
		return 1;
	dump(f);
	return 0;
}

static void
test_clean(void)
{
	struct findings *f = run(HOME
	    "local-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "local-data: \"pi-zero.home.arpa 10800 A 192.168.10.3\"\n"
	    "local-data-ptr: \"192.168.10.2 10800 pi.home.arpa\"\n"
	    "local-data: \"www.home.arpa 10800 CNAME pi.home.arpa\"\n"
	    "local-data: \"pi.home.arpa 10800 TXT hello\"\n");

	CHECK(f->n == 0);
	dump(f);
	done(f);
}

static void
test_zone_twice(void)
{
	struct findings *f = run(HOME "local-zone: HOME.ARPA. transparent\n"
	    "local-zone: lab.home.arpa transparent\n");

	CHECK(f->n == 1);
	CHECK(has(f, 0, 3, "local-zone \"HOME.ARPA\" is already on line 2"));
	done(f);
}

static void
test_same_record(void)
{
	struct findings *f = run(HOME
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"PI.home.arpa. A 192.168.10.2\"\n"
	    "local-data: \"pi.home.arpa TXT a\"\n"
	    "local-data: \"pi.home.arpa TXT b\"\n");

	CHECK(f->n == 1);
	CHECK(has(f, 0, 4, "PI.home.arpa A: the same record is on line 3"));
	done(f);
}

static void
test_two_addresses(void)
{
	struct findings *f = run(HOME
	    "local-data: \"pi.home.arpa A 192.168.10.9\"\n"
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"pi.home.arpa A 192.168.10.5\"\n");

	/* Each told against the first in the file, not the lowest. */
	CHECK(f->n == 2);
	CHECK(has(f, 0, 4, "pi.home.arpa has a second address, 192.168.10.2, "
	    "besides 192.168.10.9 on line 3"));
	CHECK(has(f, 1, 5, "192.168.10.5, besides 192.168.10.9 on line 3"));
	done(f);
}

static void
test_shared_address(void)
{
	struct findings *f = run(HOME
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"bento.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"srv.home.arpa A 192.168.10.4\"\n");

	CHECK(f->n == 1);
	CHECK(has(f, 0, 4, "192.168.10.2 is also the address of pi.home.arpa "
	    "on line 3"));
	done(f);
}

static void
test_reverse(void)
{
	struct findings *f = run(HOME
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "local-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"		/* 4 */
	    "local-data-ptr: \"192.168.10.3 gone.home.arpa\"\n"	/* 5 */
	    "local-data-ptr: \"192.168.10.4 pi.home.arpa\"\n"		/* 6 */
	    "local-data-ptr: \"192.168.10.2 PI.HOME.ARPA.\"\n"	/* 7 */
	    "local-data-ptr: \"192.168.10.2 other.home.arpa\"\n"	/* 8 */
	    "local-data: \"other.home.arpa A 192.168.10.8\"\n"	/* 9 */
	    "local-data: '7.10.168.192.in-addr.arpa "
	    "PTR x.home.arpa'\n"); /* 10 */

	CHECK(f->n == 6);
	CHECK(has(f, 0, 5, "the reverse record for 192.168.10.3 names "
	    "gone.home.arpa, which has no A record"));
	CHECK(has(f, 1, 6, "the reverse record for 192.168.10.4 names "
	    "pi.home.arpa, whose address is 192.168.10.2 (line 3)"));
	/* Names are the same in any case, with or without the final dot. */
	CHECK(has(f, 2, 7, "192.168.10.2 PTR: the same record is on line 4"));
	CHECK(has(f, 3, 8, "192.168.10.2 has a second reverse record, naming "
	    "other.home.arpa; the one on line 4 names pi.home.arpa"));
	CHECK(has(f, 4, 8, "names other.home.arpa, whose address is "
	    "192.168.10.8 (line 9)"));
	CHECK(has(f, 5, 10, "192.168.10.7 names x.home.arpa, which has no A"));
	done(f);
}

static void
test_no_zone(void)
{
	struct findings *f = run(HOME
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"pi.home.arap A 192.168.10.3\"\n"
	    "local-data: \"pi.lan A 192.168.10.4\"\n"
	    "local-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"
	    "local-data-ptr: \"8.8.8.8 pi.home.arpa\"\n");

	/* 192.168.x is in unbound's own zone; 8.8.8.8 is not. */
	CHECK(f->n == 4);
	CHECK(has(f, 0, 4, "pi.home.arap is in no local-zone"));
	CHECK(has(f, 1, 5, "pi.lan is in no local-zone"));
	CHECK(has(f, 2, 7, "names pi.home.arpa, whose address is"));
	CHECK(has(f, 3, 7, "the reverse record for 8.8.8.8 is in no "
	    "local-zone"));
	done(f);

	/* Without its local-zone, home.arpa is still unbound's own zone. */
	f = run("server:\nlocal-data: \"pi.home.arpa A 192.168.10.2\"\n");
	CHECK(f->n == 0);
	dump(f);
	done(f);
}

static void
test_host_names(void)
{
	struct findings *f = run(HOME
	    "local-data: \"my_pi.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"_sip._tcp.home.arpa SRV 0 0 5060 pi.home.arpa\"\n"
	    "local-data: \"pi.home.arpa A 192.168.10.3\"\n"
	    "local-data-ptr: \"192.168.10.3 pi-.home.arpa\"\n");

	CHECK(f->n == 3);
	CHECK(has(f, 0, 3, "\"my_pi.home.arpa\" is not a host name"));
	CHECK(has(f, 1, 6, "names pi-.home.arpa, which has no A record"));
	CHECK(has(f, 2, 6, "the reverse record names \"pi-.home.arpa\", "
	    "which is not a host name"));
	done(f);
}

static void
test_ttl_notes(void)
{
	struct findings *f;

	f = run(HOME
	    "local-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "local-data: \"b.home.arpa A 192.168.10.3\"\n"
	    "local-data: \"c.home.arpa 10800 A 192.168.10.4\"\n"
	    "local-data-ptr: \"192.168.10.2 300 a.home.arpa\"\n");
	/* The reverse record is in another zone, alone there. */
	CHECK(f->n == 1 && f->notes == 1);
	CHECK(has(f, 0, 4, "b.home.arpa A has TTL 3600, while 2 of the 3 "
	    "records in home.arpa have 10800"));
	CHECK(f->n == 1 && f->v[0].note);
	done(f);

	/* No TTL most records share: nothing to say. */
	f = run(HOME
	    "local-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "local-data: \"b.home.arpa A 192.168.10.3\"\n");
	CHECK(f->n == 0);
	done(f);
}

/* Findings come by line, whatever order they were found in. */
static void
test_order(void)
{
	struct findings *f = run(HOME
	    "local-data: \"x.lan A 192.168.10.9\"\n"
	    "local-data: \"pi.home.arpa A 192.168.10.9\"\n"
	    "local-zone: home.arpa static\n");
	size_t i;

	CHECK(f->n == 3);
	for (i = 1; i < f->n; i++)
		CHECK(f->v[i - 1].line <= f->v[i].line);
	done(f);
}

/*
 * A note for each host without a reverse record, once for copies; none
 * where the file has one in any form, where check finds the host wrong,
 * where its zone ignores it, or where a reverse record would be in no zone.
 */
static void
test_no_reverse(void)
{
	struct findings *f = run_all(HOME
	    "local-zone: \"blocked.home.arpa\" always_nxdomain\n"
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"		/* 4 */
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"		/* 5 */
	    "local-data: \"nas.home.arpa A 192.168.10.5\"\n"		/* 6 */
	    "local-data-ptr: \"192.168.10.5 nas.home.arpa\"\n"
	    "local-data: \"srv.home.arpa A 192.168.10.4\"\n"		/* 8 */
	    "local-data: '4.10.168.192.in-addr.arpa PTR srv.home.arpa'\n"
	    "local-data: \"lo.home.arpa A 127.0.0.2\"\n"
	    "local-data: \"my_pi.home.arpa A 192.168.10.6\"\n"	/* 11 */
	    "local-data: \"x.blocked.home.arpa A 192.168.10.7\"\n"	/* 12 */
	    "local-data: \"pub.home.arpa A 93.184.216.34\"\n"
	    "local-data: \"pi.home.arap A 192.168.10.8\"\n");	/* 14 */
	size_t i, notes = 0;

	for (i = 0; i < f->n; i++)
		if (strstr(f->v[i].msg, NO_REVERSE) != NULL) {
			CHECK(f->v[i].note);
			CHECK(has(f, i, 4, "pi.home.arpa (192.168.10.2) "
			    NO_REVERSE "adds one"));
			notes++;
		}
	CHECK(notes == 1);
	CHECK(f->n == 5);	/* also: copy, name, ignored, no zone */
	done(f);

	/* Without unbound's own reverse zones, nowhere to put one. */
	f = run_all("server:\nunblock-lan-zones: yes\n"
	    "local-zone: \"home.arpa\" static\n"
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n");
	CHECK(f->n == 0);
	dump(f);
	done(f);

	/* With a reverse zone of the file's own, there is. */
	f = run_all("server:\nunblock-lan-zones: yes\n"
	    "local-zone: \"home.arpa\" static\n"
	    "local-zone: \"10.168.192.in-addr.arpa\" static\n"
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n");
	CHECK(f->n == 1 && has(f, 0, 5, NO_REVERSE));
	done(f);

	/* An address with two names: fix asks which name it gives. */
	f = run_all(HOME
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "local-data: \"bento.home.arpa A 192.168.10.2\"\n");
	CHECK(f->n == 3);
	CHECK(has(f, 0, 3, "pi.home.arpa (192.168.10.2) " NO_REVERSE
	    "asks which name it gives"));
	CHECK(has(f, 2, 4, "bento.home.arpa (192.168.10.2) " NO_REVERSE
	    "asks which name it gives"));
	done(f);
}

/* Records in a zone whose type ignores them. */
static void
test_ignored(void)
{
	struct findings *f = run(HOME
	    "local-zone: \"ads.home.arpa\" always_nxdomain\n"
	    "local-zone: \"lab.home.arpa\" always_transparent\n"
	    "local-zone: \"ok.home.arpa\" redirect\n"
	    "local-data: \"x.ads.home.arpa A 192.168.10.9\"\n"	/* 6 */
	    "local-data: \"lab.home.arpa TXT hello\"\n"		/* 7 */
	    "local-data: \"ok.home.arpa A 192.168.10.10\"\n"
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n");

	CHECK(f->n == 2);
	CHECK(has(f, 0, 6, "x.ads.home.arpa A is in local-zone ads.home.arpa "
	    "(line 3), which is always_nxdomain: unbound ignores the records "
	    "in it"));
	CHECK(has(f, 1, 7, "which is always_transparent"));
	done(f);
}

/* Hosts against the networks access-control lets ask. */
static void
test_networks(void)
{
	static const char *const nets =
	    "server:\n"
	    "\taccess-control: 192.168.10.0/24 allow\n"		/* 2 */
	    "\taccess-control: 10.1.0.0/16 refuse\n"
	    "\taccess-control: 127.0.0.0/8 allow\n"
	    "\taccess-control: \"10.8.0.1/24\" allow_snoop\n"	/* 5 */
	    "\taccess-control: ::1 allow\n"
	    "local-zone: \"home.arpa\" static\n";
	struct findings *f;
	char text[2048];

	snprintf(text, sizeof(text), "%s"
	    "local-data: \"pi.home.arpa A 192.168.10.2\"\n"		/* 8 */
	    "local-data: \"bc.home.arpa A 192.168.10.255\"\n"		/* 9 */
	    "local-data: \"net.home.arpa A 10.8.0.0\"\n"		/* 10 */
	    "local-data: \"far.home.arpa A 10.1.0.5\"\n"		/* 11 */
	    "local-data: \"lo.home.arpa A 127.0.0.2\"\n"
	    "local-data: \"vpn.home.arpa A 10.8.0.6\"\n", nets);
	f = run(text);
	CHECK(f->n == 3);
	CHECK(has(f, 0, 9, "192.168.10.255, the address of bc.home.arpa, is "
	    "the broadcast address of 192.168.10.0/24 (line 2), not a "
	    "host's"));
	CHECK(has(f, 1, 10, "10.8.0.0, the address of net.home.arpa, is the "
	    "network address of 10.8.0.0/24 (line 5)"));
	CHECK(has(f, 2, 11, "10.1.0.5, the address of far.home.arpa, is "
	    "outside the networks access-control lets ask (192.168.10.0/24, "
	    "10.8.0.0/24): is it right?"));
	CHECK(f->n == 3 && f->v[2].note && !f->v[0].note && !f->v[1].note);
	done(f);

	/* No access-control of its own: unbound lets only this host ask. */
	f = run(HOME "local-data: \"far.home.arpa A 10.1.0.5\"\n");
	CHECK(f->n == 0);
	done(f);
}

/* An address unbound listens on that no host has. */
static void
test_interfaces(void)
{
	struct findings *f = run(
	    "server:\n"
	    "\tinterface: 192.168.10.1\n"
	    "\tinterface: 192.168.11.1@5353\n"			/* 3 */
	    "\tinterface: 127.0.0.1\n"
	    "\tinterface: 0.0.0.0\n"
	    "\tinterface: em0\n"
	    "\tinterface: 192.168.11.1\n"
	    "local-zone: \"home.arpa\" static\n"
	    "local-data: \"firewall.home.arpa A 192.168.10.1\"\n");

	CHECK(f->n == 1);
	CHECK(has(f, 0, 3, "192.168.11.1, an address unbound listens on, has "
	    "no A record: give this machine a name with unboundtool add"));
	CHECK(f->n == 1 && f->v[0].note);
	done(f);

	/* No A records at all: not this file's business. */
	f = run("server:\n\tinterface: 192.168.10.1\n");
	CHECK(f->n == 0);
	done(f);
}

int
main(void)
{
	test_no_reverse();
	test_ignored();
	test_networks();
	test_interfaces();
	test_clean();
	test_zone_twice();
	test_same_record();
	test_two_addresses();
	test_shared_address();
	test_reverse();
	test_no_zone();
	test_host_names();
	test_ttl_notes();
	test_order();
	printf("test_check: %d checks, %d failed\n", checks, failures);
	return failures != 0;
}
