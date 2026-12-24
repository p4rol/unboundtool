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
 * Unit tests for unboundtool fix: each step on a small file, with the
 * default answers and with others, giving the whole new text.  Every run
 * also checks that the new text reads without problems, has the records it
 * should, and keeps every other statement, and the idempotence test that a
 * second run changes nothing.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "conf.h"
#include "fix.h"

static int checks, failures;

#define CHECK(c) do {							\
	checks++;							\
	if (!(c)) {							\
		failures++;						\
		fprintf(stderr, "%s:%d: failed: %s\n", __FILE__,	\
		    __LINE__, #c);					\
	}								\
} while (0)

#define HOME	"server:\nlocal-zone: \"home.arpa\" static\n"
#define QMAX	16

static struct conf *
parse(const char *text, size_t len)
{
	struct conf *c = calloc(1, sizeof(*c));

	if (c == NULL || conf_parse(text, len, c) == -1) {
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

struct run {
	char	*text;		/* the new text, or a copy of the old */
	size_t	 nch;
	size_t	 nq;
	int	 kind[QMAX];	/* of each question, in the order asked */
	int	 why[QMAX];
	size_t	 nleft;
	int	 left[QMAX];
};

/*
 * fix on text, answering the questions with ans[] in order, then with
 * their defaults; with -t if ttls.
 */
static void
run(const char *text, int ttls, const size_t *ans, size_t nans,
    struct run *r)
{
	struct conf *c = parse(text, strlen(text)), *nc;
	struct fix f;
	struct fix_result res;
	size_t used = 0, step, i, n;

	memset(r, 0, sizeof(*r));
	CHECK(c->problems_total == 0);
	if (fix_init(&f, c, text, strlen(text)) == -1) {
		perror("fix_init");
		exit(1);
	}
	fix_copies(&f);
	for (step = 0; step < 3; step++) {
		struct fix_question qs[QMAX];

		if (step == 2 && ttls)
			fix_ttls(&f);
		n = step == 0 ? fix_ask_addresses(&f) : step == 1 ?
		    fix_ask_reverse(&f) : fix_ask_missing(&f);
		CHECK(n <= QMAX);
		if (n > QMAX)
			n = QMAX;
		memcpy(qs, f.q, n * sizeof(*qs));
		for (i = 0; i < n; i++) {
			size_t a = used < nans ? ans[used++] :
			    fix_default(&qs[i]);

			if (r->nq < QMAX) {
				r->kind[r->nq] = qs[i].kind;
				r->why[r->nq++] = qs[i].why;
			}
			fix_answer(&f, &qs[i], a);
		}
	}
	if (ttls)
		fix_ttls(&f);
	for (i = 0; i < f.nleft && i < QMAX; i++)
		r->left[i] = f.left[i].what;
	r->nleft = f.nleft;
	CHECK(!f.oom);
	if (fix_build(&f, &res) == -1) {
		CHECK(!"fix_build failed");
		r->text = strdup(text);
		fix_free(&f);
		done(c);
		return;
	}
	r->nch = res.nch;
	if (res.nch == 0) {
		r->text = strdup(text);
	} else {
		char why[CHECK_MSG_LEN + 64];
		int ok;

		r->text = strdup(res.text);
		nc = parse(res.text, res.len);
		CHECK((ok = fix_verify(c, nc, &res, why, sizeof(why))) == 1);
		if (ok != 1)
			fprintf(stderr, "  fix_verify: %s\n", why);
		CHECK(nc->problems_total == 0);
		CHECK(nc->nrec == c->nrec - res.removed + res.added);
		CHECK(conf_same_except(c, res.skip_old, res.nskip_old, nc,
		    res.skip_new, res.nskip_new));
		CHECK(res.nskip_old == res.removed + res.rewritten);
		CHECK(res.nskip_new == res.added + res.rewritten);
		for (i = 1; i < res.nch; i++)
			CHECK(res.ch[i - 1].off <= res.ch[i].off);
		done(nc);
	}
	fix_result_free(&res);
	fix_free(&f);
	done(c);
}

/* The new text is want; if not, both are shown. */
static int
gives(const struct run *r, const char *want)
{
	if (strcmp(r->text, want) == 0)
		return 1;
	fprintf(stderr, "--- wanted:\n%s--- got:\n%s---\n", want, r->text);
	return 0;
}

static void
finish(struct run *r)
{
	free(r->text);
}

/* A second run with the default answers changes nothing. */
static void
stable(const char *text, int ttls)
{
	struct run a, b;

	run(text, ttls, NULL, 0, &a);
	run(a.text, ttls, NULL, 0, &b);
	CHECK(b.nch == 0);
	if (b.nch != 0)
		fprintf(stderr, "  second run of:\n%s  changed it to:\n%s",
		    a.text, b.text);
	finish(&a);
	finish(&b);
}

/* A common case: no reverse records; each goes on the line below its host. */
static void
test_add_together(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"  # the NAS\n"
	    "\tlocal-data: \"www.home.arpa 10800 CNAME pi.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 2 && r.nq == 0 && r.nleft == 0);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 10800 pi.home.arpa\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"  # the NAS\n"
	    "\tlocal-data-ptr: \"192.168.10.5 nas.home.arpa\"\n"
	    "\tlocal-data: \"www.home.arpa 10800 CNAME pi.home.arpa\"\n"));
	finish(&r);
}

/* A file that keeps them apart: among them, in address order. */
static void
test_add_apart(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"a.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"b.home.arpa A 192.168.10.6\"\n"
	    "\tlocal-data: \"c.home.arpa A 192.168.10.7\"\n"
	    "\tlocal-data: \"d.home.arpa A 192.168.10.20\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 a.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.20 d.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 2);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"a.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"b.home.arpa A 192.168.10.6\"\n"
	    "\tlocal-data: \"c.home.arpa A 192.168.10.7\"\n"
	    "\tlocal-data: \"d.home.arpa A 192.168.10.20\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 a.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.6 b.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.7 c.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.20 d.home.arpa\"\n"));
	finish(&r);
}

/*
 * No reverse record where check would not note one: loopback and 0/8,
 * a name that is no host name, a zone that ignores its records, no zone,
 * an address whose reverse zone unbound does not make.  Two hosts on one
 * line get theirs on the next, in address order.
 */
static void
test_add_skipped(void)
{
	struct run r;

	run(HOME
	    "local-zone: \"blocked.home.arpa\" always_nxdomain\n"
	    "\tlocal-data: \"lo.home.arpa A 127.0.0.2\"\n"
	    "\tlocal-data: \"zero.home.arpa A 0.0.0.0\"\n"
	    "\tlocal-data: \"my_nas.home.arpa A 192.168.10.6\"\n"
	    "\tlocal-data: \"x.blocked.home.arpa A 192.168.10.7\"\n"
	    "\tlocal-data: \"nas.home.arap A 192.168.10.8\"\n"
	    "\tlocal-data: \"pub.home.arpa A 93.184.216.34\"\n"
	    "\tlocal-data: \"a.home.arpa A 192.168.10.10\" "
	    "local-data: \"b.home.arpa A 192.168.10.9\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 2);
	CHECK(gives(&r, HOME
	    "local-zone: \"blocked.home.arpa\" always_nxdomain\n"
	    "\tlocal-data: \"lo.home.arpa A 127.0.0.2\"\n"
	    "\tlocal-data: \"zero.home.arpa A 0.0.0.0\"\n"
	    "\tlocal-data: \"my_nas.home.arpa A 192.168.10.6\"\n"
	    "\tlocal-data: \"x.blocked.home.arpa A 192.168.10.7\"\n"
	    "\tlocal-data: \"nas.home.arap A 192.168.10.8\"\n"
	    "\tlocal-data: \"pub.home.arpa A 93.184.216.34\"\n"
	    "\tlocal-data: \"a.home.arpa A 192.168.10.10\" "
	    "local-data: \"b.home.arpa A 192.168.10.9\"\n"
	    "\tlocal-data-ptr: \"192.168.10.9 b.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.10 a.home.arpa\"\n"));
	finish(&r);

	/* Without unbound's own reverse zones there is nowhere to put one. */
	run("server:\nunblock-lan-zones: yes\n"
	    "local-zone: \"home.arpa\" static\n"
	    "\tlocal-data: \"a.home.arpa A 192.168.10.9\"\n", 0, NULL, 0, &r);
	CHECK(r.nch == 0);
	finish(&r);

	/* Nor for the network or broadcast address of a network it serves. */
	run("server:\n\taccess-control: 192.168.10.0/24 allow\n"
	    "local-zone: \"home.arpa\" static\n"
	    "\tlocal-data: \"bc.home.arpa A 192.168.10.255\"\n"
	    "\tlocal-data: \"net.home.arpa A 192.168.10.0\"\n", 0, NULL, 0, &r);
	CHECK(r.nch == 0);
	finish(&r);

	/* A file without a final line break gets one first. */
	run(HOME "\tlocal-data: \"a.home.arpa A 192.168.10.9\"", 0, NULL, 0,
	    &r);
	CHECK(gives(&r, HOME "\tlocal-data: \"a.home.arpa A 192.168.10.9\"\n"
	    "\tlocal-data-ptr: \"192.168.10.9 a.home.arpa\"\n"));
	finish(&r);
}

/* Copies go, the first stays, whatever their form. */
static void
test_copies(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 10800 pi.home.arpa\"\n"
	    "\tlocal-data: \"PI.home.arpa. 3600 A 192.168.10.2\"\n"
	    "\tlocal-data: \"pi.home.arpa TXT hello\"\n"
	    "\tlocal-data: \"pi.home.arpa TXT hello\"\n"
	    "\tlocal-data: '2.10.168.192.in-addr.arpa PTR pi.home.arpa.'\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 3 && r.nq == 0);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 10800 pi.home.arpa\"\n"
	    "\tlocal-data: \"pi.home.arpa TXT hello\"\n"));
	finish(&r);
}

/*
 * A reverse record naming another host than the one at its address takes
 * its name, in its own form, with its quotes, TTL, class and comment.
 */
static void
test_rename(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"nas.home.arpa 10800 A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: '192.168.10.5  10800 old.home.arpa'   # was\n"
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"2.10.168.192.in-addr.arpa. 60 IN PTR "
	    "raspberry.home.arpa.\"\n", 0, NULL, 0, &r);
	CHECK(r.nch == 2 && r.nq == 0);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"nas.home.arpa 10800 A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: '192.168.10.5 10800 nas.home.arpa'   # was\n"
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"2.10.168.192.in-addr.arpa. 60 IN PTR "
	    "pi.home.arpa\"\n"));
	finish(&r);

	/*
	 * Regression: a reverse record took the name of the host at its
	 * address even where that is no host name, which check then found
	 * wrong on the new line, and fix stopped.  Only host names will do.
	 */
	run(HOME
	    "\tlocal-data: \"my_nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 old.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 0 && r.nq == 0);
	finish(&r);
	run(HOME
	    "\tlocal-data: \"my_nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 old.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nq == 0);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"my_nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 nas.home.arpa\"\n"));
	finish(&r);

	/* Several hosts there: asked which; by default it stays. */
	run(HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 old.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nq == 1 && r.kind[0] == FIX_Q_RENAME && r.nch == 0);
	finish(&r);
	run(HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 old.home.arpa\"\n",
	    0, (const size_t[]){ 2 }, 1, &r);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 bento.home.arpa\"\n"));
	finish(&r);
}

/* Reverse records for addresses no A record has: asked, removed by default. */
static const char *const STALE = HOME
    "\tlocal-data: \"nas.home.arpa A 192.168.10.30\"\n"
    "\tlocal-data-ptr: \"192.168.10.30 nas.home.arpa\"\n"
    "\tlocal-data-ptr: \"192.168.10.9 nas.home.arpa\"\n"
    "\tlocal-data-ptr: \"192.168.10.10 gone.home.arpa\"\n"
    "\tlocal-data-ptr: \"192.168.10.11 router.example.net\"\n";

static void
test_stale(void)
{
	struct run r;

	run(STALE, 0, NULL, 0, &r);
	CHECK(r.nq == 2 && r.kind[0] == FIX_Q_REMOVE &&
	    r.why[0] == FIX_STALE && r.kind[1] == FIX_Q_REMOVE &&
	    r.why[1] == FIX_ORPHAN);
	CHECK(r.nleft == 1 && r.left[0] == FIX_LEFT_OUTSIDE);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.30\"\n"
	    "\tlocal-data-ptr: \"192.168.10.30 nas.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.11 router.example.net\"\n"));
	finish(&r);

	run(STALE, 0, (const size_t[]){ 0, 0 }, 2, &r);
	CHECK(r.nch == 0);
	finish(&r);
}

/* A second reverse record beside one naming the host: asked, removed. */
static void
test_second(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"srv.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 pi.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 srv.home.arpa\"\n"
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nq == 1 && r.kind[0] == FIX_Q_REMOVE &&
	    r.why[0] == FIX_SECOND);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"srv.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 srv.home.arpa\"\n"
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"));
	finish(&r);
}

/*
 * Several reverse records, none naming the host: asked which stays (by
 * default all); the one kept takes the host's name.
 */
static void
test_keep_ptr(void)
{
	static const char *const two = HOME
	    "\tlocal-data: \"srv.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 a.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 b.home.arpa\"\n";
	struct run r;

	run(two, 0, NULL, 0, &r);
	CHECK(r.nq == 1 && r.kind[0] == FIX_Q_KEEP_PTR && r.nch == 0);
	finish(&r);
	run(two, 0, (const size_t[]){ 2 }, 1, &r);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"srv.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 srv.home.arpa\"\n"));
	finish(&r);
}

/* A name with two addresses: asked; one that goes takes its PTR along. */
static const char *const TWO_ADDRESSES = HOME
    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"
    "\tlocal-data: \"pi.home.arpa A 192.168.10.20\"\n"
    "\tlocal-data-ptr: \"192.168.10.20 pi.home.arpa\"\n"
    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n";

static void
test_addresses(void)
{
	struct run r;

	run(TWO_ADDRESSES, 0, NULL, 0, &r);
	CHECK(r.nq == 1 && r.kind[0] == FIX_Q_ADDRESS && r.nch == 1);
	finish(&r);
	run(TWO_ADDRESSES, 0, (const size_t[]){ 1 }, 1, &r);
	CHECK(r.nch == 3);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 nas.home.arpa\"\n"));
	finish(&r);
}

/* An address with two names and no reverse record: asked which, or none. */
static void
test_missing_choice(void)
{
	static const char *const shared = HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n";
	struct run r;

	run(shared, 0, NULL, 0, &r);
	CHECK(r.nq == 1 && r.kind[0] == FIX_Q_MISSING && r.nch == 0);
	finish(&r);
	run(shared, 0, (const size_t[]){ 2 }, 1, &r);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 bento.home.arpa\"\n"));
	finish(&r);
}

/* -t: the TTL most of the zone has; a reverse record added takes it too. */
static void
test_ttls(void)
{
	static const char *const mixed = HOME
	    "\tlocal-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"b.home.arpa 10800 A 192.168.10.3\"\n"
	    "\tlocal-data: \"c.home.arpa A 192.168.10.4\"\n";
	struct run r;

	run(mixed, 1, NULL, 0, &r);
	CHECK(r.nch == 4);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 10800 a.home.arpa\"\n"
	    "\tlocal-data: \"b.home.arpa 10800 A 192.168.10.3\"\n"
	    "\tlocal-data-ptr: \"192.168.10.3 10800 b.home.arpa\"\n"
	    "\tlocal-data: \"c.home.arpa 10800 A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 10800 c.home.arpa\"\n"));
	finish(&r);

	/* Without -t, TTLs stay. */
	run(mixed, 0, NULL, 0, &r);
	CHECK(r.nch == 3 && strstr(r.text, "\"c.home.arpa A") != NULL &&
	    strstr(r.text, "\"192.168.10.4 c.home.arpa\"") != NULL);
	finish(&r);

	/*
	 * Regression: the reverse records added were not counted, so the one
	 * already there kept its TTL against the two new ones, and a second
	 * fix -t changed it.  Now one run does it.
	 */
	run(HOME
	    "\tlocal-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"b.home.arpa 10800 A 192.168.10.3\"\n"
	    "\tlocal-data: \"c.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 c.home.arpa\"\n", 1, NULL, 0, &r);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 10800 a.home.arpa\"\n"
	    "\tlocal-data: \"b.home.arpa 10800 A 192.168.10.3\"\n"
	    "\tlocal-data-ptr: \"192.168.10.3 10800 b.home.arpa\"\n"
	    "\tlocal-data: \"c.home.arpa 10800 A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 10800 c.home.arpa\"\n"));
	finish(&r);
	stable(HOME
	    "\tlocal-data: \"a.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"b.home.arpa 10800 A 192.168.10.3\"\n"
	    "\tlocal-data: \"c.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 c.home.arpa\"\n", 1);

	/*
	 * Regression: a record with a problem of its own (here an address
	 * under two names) given the zone's TTL was taken for a new problem
	 * on a changed line, and fix stopped.  It has no more than before.
	 */
	run(HOME
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"bento.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"srv.home.arpa 10800 A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 10800 srv.home.arpa\"\n",
	    1, NULL, 0, &r);
	CHECK(r.nch == 1 && strstr(r.text,
	    "\"bento.home.arpa 10800 A 192.168.10.2\"") != NULL);
	finish(&r);
}

/* A record fix cannot rewrite as written is left, and said so. */
static void
test_not_rewritable(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 old\\\\.x.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 0 && r.nleft == 1 && r.left[0] == FIX_LEFT_WRITTEN);
	finish(&r);
}

/*
 * Regression: in a file that keeps its reverse records apart, a new one
 * whose place was after a removed one, inside the lines removed, went
 * there and overlapped them (fix_build refused).  Its place is now found
 * among the records that stay; fix_build also moves such a line to where
 * the removed lines start.
 */
static void
test_add_where_removed(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"a.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"g.home.arpa A 192.168.10.7\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 a.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 gone.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.9 gone2.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.20 x.example.net\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 3);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"a.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"g.home.arpa A 192.168.10.7\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 a.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.7 g.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.20 x.example.net\"\n"));
	finish(&r);
}

/*
 * Regression: the only reverse record of the file, one that goes, made fix
 * take the file for one that keeps them apart, and put the new ones before
 * it.  With none staying, each goes on the line below its host.
 */
static void
test_layout_of_what_stays(void)
{
	struct run r;

	run(HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.9 gone.home.arpa\"\n",
	    0, NULL, 0, &r);
	CHECK(r.nch == 3);
	CHECK(gives(&r, HOME
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.2\"\n"
	    "\tlocal-data-ptr: \"192.168.10.2 pi.home.arpa\"\n"
	    "\tlocal-data: \"nas.home.arpa A 192.168.10.5\"\n"
	    "\tlocal-data-ptr: \"192.168.10.5 nas.home.arpa\"\n"));
	finish(&r);
}

/* With the default answers, a second run finds nothing more to do. */
static void
test_stable(void)
{
	static const char *const messy = HOME
	    "local-zone: \"lab.home.arpa\" transparent\n"
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"pi.home.arpa 10800 A 192.168.10.2\"\n"
	    "\tlocal-data: \"pi.home.arpa A 192.168.10.20\"\n"
	    "\tlocal-data: \"bento.home.arpa 10800 A 192.168.10.20\"\n"
	    "\tlocal-data: \"srv.lab.home.arpa A 192.168.10.4\"\n"
	    "\tlocal-data-ptr: \"192.168.10.4 old.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.9 gone.home.arpa\"\n"
	    "\tlocal-data-ptr: \"192.168.10.11 router.example.net\"\n"
	    "\tlocal-data: \"nas.home.arpa 300 A 192.168.10.5\"\n";

	stable(messy, 0);
	stable(messy, 1);
	stable(STALE, 0);
	stable(TWO_ADDRESSES, 0);
}

int
main(void)
{
	test_add_together();
	test_add_apart();
	test_add_skipped();
	test_copies();
	test_rename();
	test_stale();
	test_second();
	test_keep_ptr();
	test_addresses();
	test_missing_choice();
	test_ttls();
	test_not_rewritable();
	test_add_where_removed();
	test_layout_of_what_stays();
	test_stable();
	if (failures > 0) {
		fprintf(stderr, "test_fix: %d of %d checks failed\n", failures,
		    checks);
		return 1;
	}
	printf("test_fix: %d checks passed\n", checks);
	return 0;
}
