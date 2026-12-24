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
# A file whose backup or temporary name would not fit in PATH_MAX (1024 on
# OpenBSD) is refused before any question, and nothing changes. Until
# 0.7.2 the backup was kept under a name cut short, without ".bak".
set -u
prog=${1:-./unboundtool}
fail=0
problem() { printf 'test_paths: %s\n' "$*" >&2; fail=1; }

base=$(mktemp -d /tmp/unboundtool-paths.XXXXXXXXXX) || exit 1
trap 'rm -rf "$base"' EXIT

untidy() {
	printf 'server:\n\tlocal-zone: "home.arpa" static\n'
	printf '\t\t\tlocal-data: "pi.home.arpa 10800 A 192.168.10.2"\n'
}

# A directory such that DIR/unbound.conf is LEN bytes long.
deep() {
	want=$1
	dir=$base
	while [ $((${#dir} + 1 + 200 + 13)) -le "$want" ]; do
		dir=$dir/$(printf '%0200d' 0 | tr 0 d)
	done
	rest=$((want - ${#dir} - 1 - 13))
	[ "$rest" -gt 0 ] && dir=$dir/$(printf "%0${rest}d" 0 | tr 0 e)
	mkdir -p "$dir" && printf '%s\n' "$dir"
}

# A short path: tidy saves, with a backup.
mkdir "$base/short"
untidy >"$base/short/unbound.conf"
"$prog" tidy -y -D -f "$base/short/unbound.conf" >/dev/null 2>&1 ||
    problem "tidy failed on a short path"
[ "$(ls "$base/short" | grep -c '\.bak$')" = 1 ] ||
    problem "no backup on a short path"

# 1010 bytes: the file fits, its backup name (24 bytes more) does not.
dir=$(deep 1010)
untidy >"$dir/unbound.conf"
untidy >"$base/want"
"$prog" tidy -y -D -f "$dir/unbound.conf" >"$base/out" 2>&1
[ $? = 1 ] || problem "tidy did not refuse a path of 1010 bytes"
grep -q 'the path is too long to keep a backup next to it' "$base/out" ||
    problem "no message for a path of 1010 bytes: $(cat "$base/out")"
cmp -s "$dir/unbound.conf" "$base/want" || problem "the long file changed"
[ "$(ls -a "$dir" | grep -vc '^\.\{1,2\}$')" = 1 ] ||
    problem "files were left next to the long file: $(ls -a "$dir")"

[ "$fail" = 0 ] || exit 1
echo "test_paths: 2 passed"
