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
 * check.h: find mistakes among the local zones and records of
 * unbound.conf, beyond what unbound-checkconf refuses.
 */
#ifndef CHECK_H
#define CHECK_H

#include <stddef.h>

#include "conf.h"

#define CHECK_MSG_LEN	(3 * CONF_NAME_MAX + 256)

struct finding {
	size_t	line;		/* in unbound.conf */
	size_t	seq;		/* order found, for a stable sort */
	int	note;		/* worth knowing, not a mistake */
	char	msg[CHECK_MSG_LEN];
};

struct findings {
	struct finding	*v;	/* by line, then in the order found */
	size_t		 n;
	size_t		 cap;
	size_t		 notes;	/* of n */
};

/*
 * Check the zones and records in c.  f must be zeroed.  Returns 0, or -1
 * with errno set if memory runs out.
 */
int	check_run(const struct conf *c, struct findings *f);
void	check_free(struct findings *f);

#endif
