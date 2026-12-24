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
 * text.h: names, addresses and safe output, shared by the commands.
 */
#ifndef TEXT_H
#define TEXT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define TEXT_IP_BUFSZ	16	/* "255.255.255.255" */

/* ASCII only, so that nothing depends on the locale. */
int	text_lower(int c);
int	text_casecmp(const char *a, const char *b);
/* Names as people expect them: like text_casecmp, but "." before "-". */
int	text_name_cmp(const char *a, const char *b);

/*
 * An IPv4 address as inet_pton(3) reads it: four decimal numbers from 0 to
 * 255, no leading zeros.  Returns 0 and sets *ip (host byte order), or -1.
 */
int	text_parse_ip(const char *s, uint32_t *ip);
int	text_parse_ip_len(const char *s, size_t len, uint32_t *ip);
void	text_format_ip(uint32_t ip, char *buf, size_t size);

/*
 * Is ip an address a host may have: not in 0/8 or 127/8, and not
 * multicast or above (224 and up)?
 */
int	text_host_ip(uint32_t ip);

/* "d.c.b.a.in-addr.arpa" for a.b.c.d. */
void	text_reverse_name(uint32_t ip, char *buf, size_t size);

/*
 * The address an "in-addr.arpa" name stands for: exactly four labels from
 * 0 to 255, any case, with or without the final dot.  0 and *ip, or -1.
 */
int	text_reverse_ip(const char *name, uint32_t *ip);

/*
 * Is name equal to zone, or below it?  Names are compared without case and
 * without a final dot; the zone "" is the root, above every name.
 */
int	text_name_in(const char *name, const char *zone);

/*
 * An answer that is a whole number from 1 to n, in digits only (no blanks
 * or sign), or 0 for any other answer.
 */
size_t	text_number(const char *s, size_t n);

/* Is name a host name: labels of letters, digits and "-", 1-63 long? */
int	text_host_name_ok(const char *name);

/*
 * Copy s into buf so that it prints as one ASCII line: other bytes, and
 * "\" itself, become "\xHH" or "\\".  The copy is cut to fit, ending in
 * "...".
 */
void	text_vis(char *buf, size_t size, const char *s);

/* One CSV field (RFC 4180), quoted if it needs to be; printed with vis. */
void	text_csv_field(FILE *f, const char *s);

#endif
