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
# unboundtool check runs unbound-checkconf where it is installed: a file
# that unboundtool reads without a problem but unbound refuses must fail
# the check, and -D must skip unbound-checkconf.  add, remove, tidy and fix
# test each new file with it before saving.  Its messages hold a time or a temporary file name,
# so this test looks for words rather than comparing output, as
# tests/run_cli.sh does.
#
# usage: sh tests/test_checkconf.sh path/to/unboundtool
# Skipped where /usr/sbin/unbound-checkconf is not installed.

set -u

if [ $# -ne 1 ]; then
	echo "usage: sh tests/test_checkconf.sh path/to/unboundtool" >&2
	exit 2
fi
if [ ! -x /usr/sbin/unbound-checkconf ]; then
	echo "test_checkconf: skipped, no /usr/sbin/unbound-checkconf here"
	exit 0
fi
bin=$1
tmp=$(mktemp -d "${TMPDIR:-/tmp}/unboundtool-checkconf.XXXXXXXX") || exit 2
trap 'rm -r "$tmp"' EXIT
fail=0
pass=0

# unboundtool does not look at port:, unbound wants a number there.
cat > "$tmp/bad.conf" <<'EOF'
server:
	port: not-a-number
local-zone: "home.arpa" static
	local-data: "pi.home.arpa 10800 A 192.168.10.2"
EOF
cat > "$tmp/good.conf" <<'EOF'
server:
	port: 53
local-zone: "home.arpa" static
	local-data: "pi.home.arpa 10800 A 192.168.10.2"
	local-data-ptr: "192.168.10.2 10800 pi.home.arpa"
EOF

expect() {	# name status file pattern(s): grep -E, "!" before one negates
	name=$1 want=$2 out=$3
	shift 3
	ok=1
	[ "$status" -eq "$want" ] || ok=0
	for p in "$@"; do
		case $p in
		!*)	grep -Eq -- "${p#!}" "$out" && ok=0 ;;
		*)	grep -Eq -- "$p" "$out" || ok=0 ;;
		esac
	done
	if [ $ok = 1 ]; then
		pass=$((pass + 1))
	else
		echo "FAIL $name (status $status, wanted $want):" >&2
		cat "$out" >&2
		fail=1
	fi
}

"$bin" check -f "$tmp/bad.conf" >"$tmp/out" 2>&1
status=$?
expect "refused file" 1 "$tmp/out" \
    "unbound-checkconf refused this file" \
    "bad.conf:2: error: port number expected" \
    "1 record, 1 local-zone: 1 problem found"

"$bin" check -D -f "$tmp/bad.conf" >"$tmp/out" 2>&1
status=$?
expect "refused file with -D" 0 "$tmp/out" \
    "!unbound-checkconf" \
    "1 record, 1 local-zone: no problems found"

"$bin" check -f "$tmp/good.conf" >"$tmp/out" 2>&1
status=$?
expect "good file" 0 "$tmp/out" \
    "!unbound-checkconf" "!no errors in" \
    "^2 records, 1 local-zone: no problems found$"

# add tests the new file with unbound-checkconf, under unveil(2): a file
# unbound refuses must stay as it was, with no backup and no temporary file.
cp "$tmp/bad.conf" "$tmp/bad.orig"
"$bin" add -y -n nas -i 192.168.10.52 -f "$tmp/bad.conf" </dev/null \
    >"$tmp/out" 2>&1
status=$?
expect "add to a refused file" 1 "$tmp/out" \
    "unbound-checkconf refused the new file" "!Added"
if ! cmp -s "$tmp/bad.conf" "$tmp/bad.orig"; then
	echo "FAIL add changed a file unbound-checkconf refuses" >&2
	fail=1
fi
set -- "$tmp"/bad.conf.*.bak "$tmp"/.unboundtool.*
for f; do
	[ -e "$f" ] && { echo "FAIL add left $f" >&2; fail=1; }
done

cp "$tmp/good.conf" "$tmp/good.orig"
"$bin" add -y -n nas -i 192.168.10.52 -f "$tmp/good.conf" </dev/null \
    >"$tmp/out" 2>&1
status=$?
expect "add to a good file" 0 "$tmp/out" \
    "Added nas.home.arpa \(192.168.10.52\) and its reverse record" \
    "!not tested"
if cmp -s "$tmp/good.conf" "$tmp/good.orig" ||
    ! /usr/sbin/unbound-checkconf "$tmp/good.conf" >/dev/null; then
	echo "FAIL add did not install a good file unbound accepts" >&2
	fail=1
fi
"$bin" check -f "$tmp/good.conf" >"$tmp/out" 2>&1
status=$?
expect "check after add" 0 "$tmp/out" \
    "^4 records, 1 local-zone: no problems found$"

# remove tests the new file the same way.
"$bin" remove -y -f "$tmp/bad.conf" pi </dev/null >"$tmp/out" 2>&1
status=$?
expect "remove from a refused file" 1 "$tmp/out" \
    "unbound-checkconf refused the new file" "!Removed"
if ! cmp -s "$tmp/bad.conf" "$tmp/bad.orig"; then
	echo "FAIL remove changed a file unbound-checkconf refuses" >&2
	fail=1
fi
set -- "$tmp"/bad.conf.*.bak "$tmp"/.unboundtool.*
for f; do
	[ -e "$f" ] && { echo "FAIL remove left $f" >&2; fail=1; }
done

"$bin" remove -y -f "$tmp/good.conf" nas </dev/null >"$tmp/out" 2>&1
status=$?
expect "remove from a good file" 0 "$tmp/out" \
    "Removed nas.home.arpa \(192.168.10.52\) and its reverse record" \
    "!not tested"
if ! cmp -s "$tmp/good.conf" "$tmp/good.orig"; then
	echo "FAIL add then remove did not give the file back" >&2
	diff "$tmp/good.orig" "$tmp/good.conf" >&2
	fail=1
fi

# tidy too: a file unbound refuses stays as it was.
printf '   \n' >>"$tmp/bad.conf"
cp "$tmp/bad.conf" "$tmp/bad.orig"
"$bin" tidy -y -f "$tmp/bad.conf" </dev/null >"$tmp/out" 2>&1
status=$?
expect "tidy a refused file" 1 "$tmp/out" \
    "unbound-checkconf refused the new file" "!Tidied"
if ! cmp -s "$tmp/bad.conf" "$tmp/bad.orig"; then
	echo "FAIL tidy changed a file unbound-checkconf refuses" >&2
	fail=1
fi
set -- "$tmp"/bad.conf.*.bak "$tmp"/.unboundtool.*
for f; do
	[ -e "$f" ] && { echo "FAIL tidy left $f" >&2; fail=1; }
done

# fix too: a file unbound refuses stays as it was.
"$bin" fix -y -f "$tmp/bad.conf" </dev/null >"$tmp/out" 2>&1
status=$?
expect "fix a refused file" 1 "$tmp/out" \
    "unbound-checkconf refused the new file" "!Saved"
if ! cmp -s "$tmp/bad.conf" "$tmp/bad.orig"; then
	echo "FAIL fix changed a file unbound-checkconf refuses" >&2
	fail=1
fi
set -- "$tmp"/bad.conf.*.bak "$tmp"/.unboundtool.*
for f; do
	[ -e "$f" ] && { echo "FAIL fix left $f" >&2; fail=1; }
done

# fix on a file unbound accepts gives one it accepts, which check finds
# clean and a second fix leaves as it is.
cat > "$tmp/fix.conf" <<'EOF'
server:
	interface: 192.168.10.1
	access-control: 192.168.10.0/24 allow
local-zone: "home.arpa" static
	local-data: "firewall.home.arpa 10800 A 192.168.10.1"
	local-data: "pi.home.arpa 10800 A 192.168.10.2"
	local-data: "nas.home.arpa A 192.168.10.5"
	local-data: "pi.home.arpa 10800 A 192.168.10.2"
	local-data-ptr: "192.168.10.9 10800 gone.home.arpa"
EOF
"$bin" fix -t -y -f "$tmp/fix.conf" </dev/null >"$tmp/out" 2>&1
status=$?
expect "fix a good file" 0 "$tmp/out" "Saved the changes" "!not tested"
if ! /usr/sbin/unbound-checkconf "$tmp/fix.conf" >/dev/null; then
	echo "FAIL unbound-checkconf refuses what fix saved" >&2
	fail=1
fi
"$bin" check -f "$tmp/fix.conf" >"$tmp/out" 2>&1
status=$?
expect "check after fix" 0 "$tmp/out" \
    "^6 records, 1 local-zone: no problems found$"
cp "$tmp/fix.conf" "$tmp/fix.orig"
"$bin" fix -t -y -f "$tmp/fix.conf" </dev/null >"$tmp/out" 2>&1
status=$?
expect "fix again" 0 "$tmp/out" "Nothing to change"
if ! cmp -s "$tmp/fix.conf" "$tmp/fix.orig"; then
	echo "FAIL a second fix changed the file" >&2
	fail=1
fi

# import tests the two files together, the include of the new one in a
# test copy, before either changes: what it saves unbound accepts.
cat > "$tmp/imp.conf" <<'EOF'
server:
	port: 53
local-zone: "home.arpa" static
	local-data: "pi.home.arpa 10800 A 192.168.10.2"
	local-data-ptr: "192.168.10.2 10800 pi.home.arpa"
EOF
printf '192.168.10.2 pi\n192.168.10.5 nas\n' > "$tmp/hosts"
"$bin" import -y -f "$tmp/imp.conf" "$tmp/hosts" >"$tmp/out" 2>&1
status=$?
expect "import" 0 "$tmp/out" "Wrote $tmp/imported-hosts.conf: 2 hosts" \
    "now includes" "!not tested"
if ! /usr/sbin/unbound-checkconf "$tmp/imp.conf" >/dev/null; then
	echo "FAIL unbound-checkconf refuses what import saved" >&2
	fail=1
fi
"$bin" check -f "$tmp/imp.conf" >"$tmp/out" 2>&1
status=$?
expect "check after import" 0 "$tmp/out" \
    "^4 records \(4 imported\), 1 local-zone: no problems found$"
"$bin" import -y -f "$tmp/imp.conf" "$tmp/hosts" >"$tmp/out" 2>&1
status=$?
expect "import again" 0 "$tmp/out" "Nothing to change"
printf '192.168.10.3 pi\n' > "$tmp/hosts2"
"$bin" import -y -f "$tmp/imp.conf" "$tmp/hosts2" >"$tmp/out" 2>&1
status=$?
expect "import a change" 0 "$tmp/out" "Replaced" \
    "previous version is $tmp/imported-hosts.conf\.[0-9-]+\.bak"
if ! /usr/sbin/unbound-checkconf "$tmp/imp.conf" >/dev/null; then
	echo "FAIL unbound-checkconf refuses the changed import" >&2
	fail=1
fi

# A file unbound refuses: neither file changes, and none is made.
mkdir "$tmp/bad" && cp "$tmp/bad.conf" "$tmp/bad/unbound.conf"
"$bin" import -y -f "$tmp/bad/unbound.conf" "$tmp/hosts" >"$tmp/out" 2>&1
status=$?
expect "import refused" 1 "$tmp/out" \
    "unbound-checkconf refused the new files"
if ! cmp -s "$tmp/bad/unbound.conf" "$tmp/bad.conf"; then
	echo "FAIL a refused import changed the file" >&2
	fail=1
fi
set -- "$tmp"/bad/*
[ $# -eq 1 ] || { echo "FAIL a refused import left: $*" >&2; fail=1; }
set -- "$tmp"/bad/.unboundtool.*
[ -e "$1" ] && { echo "FAIL a refused import left $1" >&2; fail=1; }

[ $fail -eq 0 ] && echo "test_checkconf: $pass passed"
exit $fail
