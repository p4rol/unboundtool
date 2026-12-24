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
# A Ctrl-C while unboundtool changes its files takes effect only once they
# are whole: the new ones in place with their backups, or the old ones
# back. tests/unboundtool-signal runs tests/sigparent in place of
# unbound-checkconf and rcctl, and takes tests/signal-work/unbound.conf for
# the file unbound reads; sigparent sends SIGINT to unboundtool while it
# waits for them. Until 0.7.2 unboundtool stopped there, leaving its
# temporary files, or the new files after a failed reload.
set -u
prog=./tests/unboundtool-signal
work=tests/signal-work
conf=$work/unbound.conf
fail=0
problem() { printf 'test_signal: %s\n' "$*" >&2; fail=1; }

rm -rf "$work"
mkdir "$work"
trap 'rm -rf "$work"' EXIT

cat >"$work/untidy.conf" <<'EOF'
server:
	interface: 192.168.10.1
	access-control: 192.168.10.0/24 allow

	local-zone: "home.arpa" static
		local-data: "pi.home.arpa 10800 A 192.168.10.2"
		local-data-ptr: "192.168.10.2 10800 pi.home.arpa"
	local-data: "nas.home.arpa 10800 A 192.168.10.5"
	local-data-ptr: "192.168.10.5 10800 nas.home.arpa"
EOF
printf '192.168.10.9\tpixel-01\n' >"$work/hosts"

temps() { ls -a "$work" | grep -c '^\.unboundtool\.'; }

# SIGINT while unbound-checkconf tests the new file: the save goes on.
cp "$work/untidy.conf" "$conf"
"$prog" tidy -y -f "$conf" >"$work/out" 2>&1
[ $? -ne 0 ] || problem "tidy: not stopped by SIGINT after saving"
cmp -s "$conf" "$work/untidy.conf" && problem "tidy: the file was not saved"
[ "$(ls "$work" | grep -c '^unbound\.conf\..*\.bak$')" = 1 ] ||
    problem "tidy: no backup"
[ "$(temps)" = 0 ] || problem "tidy: temporary file left"
rm -f "$work"/unbound.conf.*.bak

# SIGINT while unbound-checkconf tests both files of import: both are saved.
cp "$work/untidy.conf" "$conf"
"$prog" import -y -f "$PWD/$conf" "$work/hosts" >"$work/out" 2>&1 </dev/null
[ -f "$work/imported-hosts.conf" ] || problem "import: no imported file"
grep -q '^include-toplevel:' "$conf" || problem "import: no include line"
[ "$(temps)" = 0 ] || problem "import: temporary file left"
rm -f "$work"/unbound.conf.*.bak "$work/imported-hosts.conf"

# SIGINT while rcctl reloads unbound, which fails: the old file goes back.
cp "$work/untidy.conf" "$conf"
printf 'y\n' | "$prog" remove -y -D -f "$conf" nas >"$work/out" 2>&1
cmp -s "$conf" "$work/untidy.conf" ||
    problem "remove: the old file is not back after the failed reload"
grep -q 'is back as it was' "$work/out" ||
    problem "remove: did not say the old file is back"
[ "$(temps)" = 0 ] || problem "remove: temporary file left"

if [ "$fail" != 0 ]; then
	cat "$work/out" >&2
	exit 1
fi
echo "test_signal: 3 passed"
