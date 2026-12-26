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
# The screenshots in the README: each runs the program on the made-up
# docs/screenshots/unbound.conf, in a directory of its own, and draws
# the command and its output with tools/term_svg.awk.  Nothing comes from
# the machine it runs on: the prompt is "$", and the file is named by a
# relative path.  The commands only read the file.
#
#   sh tools/screenshots.sh path/to/unboundtool OUTDIR
#
# make screenshots writes them to docs/screenshots; tests/test_screenshots.sh
# checks that they still match the program.

set -u

if [ $# -ne 2 ]; then
	echo "usage: sh tools/screenshots.sh path/to/unboundtool OUTDIR" >&2
	exit 2
fi
top=$(cd "$(dirname "$0")/.." && pwd) || exit 1
prog=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
out=$(cd "$2" && pwd) || exit 1
[ -x "$prog" ] || { echo "screenshots: $1 is not a program" >&2; exit 1; }

work=$(mktemp -d "${TMPDIR:-/tmp}/unboundtool-shots.XXXXXXXX") || exit 1
trap 'rm -rf "$work"' EXIT
cp "$top/docs/screenshots/unbound.conf" "$work/unbound.conf" || exit 1

# shot NAME TITLE ARGS...: the picture of "unboundtool ARGS".
shot() {
	name=$1 title=$2
	shift 2
	{
		echo "\$ unboundtool $*"
		(cd "$work" && "$prog" "$@" </dev/null 2>&1)
	} | awk -v title="$title" -f "$top/tools/term_svg.awk" \
	    >"$out/$name.svg.new" &&
	mv "$out/$name.svg.new" "$out/$name.svg"
}

shot hosts "unboundtool hosts" hosts -f unbound.conf
shot check "unboundtool check" check -f unbound.conf
shot fix "unboundtool fix -n" fix -n -f unbound.conf
