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
# hosts and check see only the directory of the file they read (unveil(2)
# on OpenBSD): a file that import wrote, included from another directory,
# is not read, but reported. One in the same directory is read. Until 0.7.2
# they could read any file while they parsed, before pledge("stdio").
set -u
prog=${1:-./unboundtool}
fail=0
problem() { printf 'test_unveil: %s\n' "$*" >&2; fail=1; }

if [ "$(uname -s)" != OpenBSD ]; then
	echo "test_unveil: skipped (not OpenBSD)"
	exit 0
fi

base=$(mktemp -d /tmp/unboundtool-unveil.XXXXXXXXXX) || exit 1
trap 'rm -rf "$base"' EXIT
mkdir "$base/conf" "$base/other"

conf() {
	printf 'server:\n\tlocal-zone: "home.arpa" static\n'
	printf '\tlocal-data: "pi.home.arpa 10800 A 192.168.10.2"\n'
}

# A file import wrote, next to a conf in "other".
conf >"$base/other/unbound.conf"
printf '192.168.10.9\tpixel-01\n' >"$base/hosts"
"$prog" import -D -y -f "$base/other/unbound.conf" "$base/hosts" \
    >/dev/null 2>&1 </dev/null || problem "import failed"
[ -f "$base/other/imported-hosts.conf" ] || problem "import wrote no file"

# In the same directory: read.
"$prog" hosts -f "$base/other/unbound.conf" >"$base/out" 2>&1
grep -q pixel-01 "$base/out" || problem "hosts: the file next to it was not read"

# From another directory: not read, and said so.
conf >"$base/conf/unbound.conf"
printf 'include-toplevel: "%s"\n' "$base/other/imported-hosts.conf" \
    >>"$base/conf/unbound.conf"
for cmd in "hosts" "check -D"; do
	$prog $cmd -f "$base/conf/unbound.conf" >"$base/out" 2>&1
	grep -q pixel-01 "$base/out" &&
	    problem "$cmd: read a file outside the directory"
	grep -q 'is not read: its records are left out' "$base/out" ||
	    problem "$cmd: did not say the include is not read: $(cat "$base/out")"
done

[ "$fail" = 0 ] || exit 1
echo "test_unveil: 3 passed"
