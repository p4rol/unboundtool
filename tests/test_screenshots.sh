#!/bin/sh
#
# Copyright (c) 2026 p4rol
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# The screenshots in docs/screenshots show what the program prints now:
# tools/screenshots.sh draws them again, and each must be the same, byte
# for byte.  After a change to what a command prints, run make screenshots
# and look at the new pictures before committing them.
#
# usage: sh tests/test_screenshots.sh path/to/unboundtool
# Skipped where /usr/sbin/unbound-checkconf is not installed, as check
# then prints a line about it.

set -u

if [ $# -ne 1 ]; then
	echo "usage: sh tests/test_screenshots.sh path/to/unboundtool" >&2
	exit 2
fi
if [ ! -x /usr/sbin/unbound-checkconf ]; then
	echo "test_screenshots: skipped, no /usr/sbin/unbound-checkconf here"
	exit 0
fi
top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
tmp=$(mktemp -d "${TMPDIR:-/tmp}/unboundtool-shots-test.XXXXXXXX") || exit 1
trap 'rm -rf "$tmp"' EXIT

sh "$top/tools/screenshots.sh" "$1" "$tmp" || exit 1
fail=0 n=0
for new in "$tmp"/*.svg; do
	name=$(basename "$new")
	n=$((n + 1))
	if ! cmp -s "$new" "$top/docs/screenshots/$name"; then
		echo "test_screenshots: docs/screenshots/$name is out of date:" \
		    "run make screenshots" >&2
		diff -u "$top/docs/screenshots/$name" "$new" >&2
		fail=$((fail + 1))
	fi
done
for old in "$top"/docs/screenshots/*.svg; do
	[ -e "$tmp/$(basename "$old")" ] || {
		echo "test_screenshots: $old is not made by" \
		    "tools/screenshots.sh" >&2
		fail=$((fail + 1))
	}
done
[ "$fail" -eq 0 ] || exit 1
echo "test_screenshots: $n pictures match the program"
