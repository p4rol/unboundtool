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
 * text.c: names, addresses and safe output, shared by the commands.
 */
#ifndef __OpenBSD__
#define _POSIX_C_SOURCE 200809L
#endif

#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "compat.h"
#include "text.h"

size_t
text_number(const char *s, size_t n)
{
	const char *why;
	long long v;

	if (s[0] == '\0' || s[strspn(s, "0123456789")] != '\0')
		return 0;
	v = strtonum(s, 1, n > LLONG_MAX ? LLONG_MAX : (long long)n, &why);
	return why == NULL ? (size_t)v : 0;
}

int
text_lower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

int
text_casecmp(const char *a, const char *b)
{
	for (;; a++, b++) {
		int x = text_lower((unsigned char)*a);
		int y = text_lower((unsigned char)*b);

		if (x != y)
			return x < y ? -1 : 1;
		if (x == 0)
			return 0;
	}
}

int
text_name_cmp(const char *a, const char *b)
{
	for (;; a++, b++) {
		int x = text_lower((unsigned char)*a);
		int y = text_lower((unsigned char)*b);

		if (x != y) {
			/* After the end, "." comes first: "pi" < "pi-zero". */
			if (x == '.' || y == '.')
				return x == '.' ? (y == 0 ? 1 : -1) :
				    (x == 0 ? -1 : 1);
			return x < y ? -1 : 1;
		}
		if (x == 0)
			return 0;
	}
}

int
text_parse_ip_len(const char *s, size_t len, uint32_t *ip)
{
	uint32_t v = 0;
	size_t i = 0;
	int part;

	for (part = 0; part < 4; part++) {
		unsigned int n = 0;
		size_t start = i;

		if (part > 0) {
			if (i >= len || s[i] != '.')
				return -1;
			start = ++i;
		}
		while (i < len && s[i] >= '0' && s[i] <= '9' && i - start < 3)
			n = n * 10 + (unsigned int)(s[i++] - '0');
		if (i == start || n > 255 || (s[start] == '0' && i - start > 1))
			return -1;
		v = v << 8 | n;
	}
	if (i != len)
		return -1;
	*ip = v;
	return 0;
}

int
text_parse_ip(const char *s, uint32_t *ip)
{
	return text_parse_ip_len(s, strlen(s), ip);
}

void
text_format_ip(uint32_t ip, char *buf, size_t size)
{
	snprintf(buf, size, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 0xff,
	    ip >> 8 & 0xff, ip & 0xff);
}

int
text_host_ip(uint32_t ip)
{
	uint32_t first = ip >> 24;

	return first != 0 && first != 127 && first < 224;
}

void
text_reverse_name(uint32_t ip, char *buf, size_t size)
{
	snprintf(buf, size, "%u.%u.%u.%u.in-addr.arpa", ip & 0xff,
	    ip >> 8 & 0xff, ip >> 16 & 0xff, ip >> 24);
}

int
text_reverse_ip(const char *name, uint32_t *ip)
{
	static const char suffix[] = "in-addr.arpa";
	size_t len = strlen(name), i, start = 0;
	uint32_t octet[4];
	int part;

	if (len > 0 && name[len - 1] == '.')
		len--;
	for (part = 0; part < 4; part++) {
		uint32_t n = 0;

		i = start;
		while (i < len && name[i] >= '0' && name[i] <= '9' &&
		    i - start < 3)
			n = n * 10 + (uint32_t)(name[i++] - '0');
		if (i == start || i >= len || name[i] != '.' || n > 255 ||
		    (name[start] == '0' && i - start > 1))
			return -1;
		octet[part] = n;
		start = i + 1;
	}
	if (len - start != sizeof(suffix) - 1)
		return -1;
	for (i = 0; i < sizeof(suffix) - 1; i++)
		if (text_lower((unsigned char)name[start + i]) != suffix[i])
			return -1;
	*ip = octet[3] << 24 | octet[2] << 16 | octet[1] << 8 | octet[0];
	return 0;
}

/* Length without a final dot ("." alone is the root, length 0). */
static size_t
name_len(const char *s)
{
	size_t n = strlen(s);

	if (n > 0 && s[n - 1] == '.')
		n--;
	return n;
}

int
text_name_in(const char *name, const char *zone)
{
	size_t n = name_len(name), z = name_len(zone), i;

	if (z == 0)
		return 1;
	if (n < z || (n > z && name[n - z - 1] != '.'))
		return 0;
	for (i = 0; i < z; i++)
		if (text_lower((unsigned char)name[n - z + i]) !=
		    text_lower((unsigned char)zone[i]))
			return 0;
	return 1;
}

int
text_host_name_ok(const char *name)
{
	size_t n = name_len(name), i, label = 0;

	if (n == 0 || n > 253)
		return 0;
	for (i = 0; i <= n; i++) {
		char c = i < n ? name[i] : '.';

		if (c == '.') {
			if (label == 0 || label > 63 || name[i - 1] == '-' ||
			    name[i - label] == '-')
				return 0;
			label = 0;
		} else if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
		    (c >= '0' && c <= '9') || c == '-')
			label++;
		else
			return 0;
	}
	return 1;
}

void
text_vis(char *buf, size_t size, const char *s)
{
	size_t w = 0;

	if (size == 0)
		return;
	for (; *s != '\0'; s++) {
		unsigned char c = (unsigned char)*s;
		char one[5];
		size_t n;

		if (c == '\\')
			n = (size_t)snprintf(one, sizeof(one), "\\\\");
		else if (c >= 0x20 && c < 0x7f) {
			one[0] = (char)c;
			one[1] = '\0';
			n = 1;
		} else
			n = (size_t)snprintf(one, sizeof(one), "\\x%02x", c);
		if (w + n >= size) {
			/* Cut: room for "..." and the NUL. */
			if (size >= 4) {
				while (w + 4 > size)
					w--;
				memcpy(buf + w, "...", 3);
				w += 3;
			}
			break;
		}
		memcpy(buf + w, one, n);
		w += n;
	}
	buf[w < size ? w : size - 1] = '\0';
}

void
text_csv_field(FILE *f, const char *s)
{
	char shown[1024];
	const char *p;

	text_vis(shown, sizeof(shown), s);
	if (strpbrk(shown, ",\"\r\n") == NULL && shown[0] != ' ' &&
	    (shown[0] == '\0' || shown[strlen(shown) - 1] != ' ')) {
		fputs(shown, f);
		return;
	}
	fputc('"', f);
	for (p = shown; *p != '\0'; p++) {
		if (*p == '"')
			fputc('"', f);
		fputc(*p, f);
	}
	fputc('"', f);
}
