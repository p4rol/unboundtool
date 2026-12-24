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
# unboundtool.fish against the program. Each command of src/unboundtool.c
# and each option of its getopt(3) string in src/cmd_*.c is completed, and
# the file's copy of each getopt string is the program's. Where fish is
# installed, fish reads the file and gives the expected completions for
# command lines on a test unbound.conf and the file import writes.
set -u
prog=${1:-./unboundtool}
file=unboundtool.fish
fail=0
lines=0
problem() { printf 'test_fish: %s\n' "$*" >&2; fail=1; }
export LC_ALL=C

commands=$(sed -n 's/^[[:space:]]*{ "\([a-z]*\)",.*/\1/p' src/unboundtool.c)
[ "$(printf '%s\n' "$commands" | grep -c .)" -ge 5 ] ||
    problem "commands not read from src/unboundtool.c: $commands"

# The getopt(3) string of a command, as the program has it.
optstring_c() {
	sed -n 's/.*getopt(argc, argv, ":\([^"]*\)").*/\1/p' "src/cmd_$1.c"
}

# The getopt(3) string of a command, as __unboundtool_optstring has it.
optstring_fish() {
	awk -v c="$1" '/^function __unboundtool_optstring/ { on = 1 }
	    on && /^end/ { exit }
	    on && $1 == "case" { want = ($2 == c) }
	    on && want && $1 == "echo" { print $2; exit }' "$file"
}

# The option letters a command is completed with, one a line.
letters_fish() {
	awk -v c="$1" -v q="'" '
	index($0, "-n " q "__unboundtool_using ") == 0 { next }
	{
		cond = substr($0, index($0, "__unboundtool_using ") + 20)
		cond = substr(cond, 1, index(cond, q) - 1)
		n = split(cond, cs, " ")
		if (!match($0, / -s [^ ]/))
			next
		letter = substr($0, RSTART + 4, 1)
		for (i = 1; i <= n; i++)
			if (cs[i] == c)
				print letter
	}' "$file"
}

# The letters of a getopt(3) string, one a line, sorted.
letters_of() {
	printf '%s' "$1" | tr -d ':' | fold -w 1 | sort
}

options=0
for command in $commands; do
	grep -q "^complete -c unboundtool -n __unboundtool_needs_command -a $command -d " \
	    "$file" || problem "$file does not complete the command $command"
	c=$(optstring_c "$command")
	[ -n "$c" ] || problem "no getopt string in src/cmd_$command.c"
	f=$(optstring_fish "$command")
	[ "$c" = "$f" ] ||
	    problem "$command: the getopt string is \"$c\", but $file has \"$f\""
	want=$(letters_of "$c" | tr -d '\n')
	have=$(letters_fish "$command" | sort | tr -d '\n')
	[ "$want" = "$have" ] ||
	    problem "$command: the options are \"$want\", but $file completes \"$have\""
	options=$((options + ${#want}))
done
n=$(printf '%s\n' "$commands" | grep -c .)

if ! command -v fish >/dev/null 2>&1; then
	[ "$fail" = 0 ] || exit 1
	echo "test_fish: no fish, so only the tables were checked: $n commands, $options options"
	exit 0
fi

fish --no-execute "$file" || problem "fish cannot read $file"
if command -v fish_indent >/dev/null 2>&1; then
	fish_indent --check "$file" ||
	    problem "$file is not laid out as fish_indent lays it out"
fi

tmp=$(mktemp -d /tmp/unboundtool-fish.XXXXXXXXXX) || exit 1
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/bin" "$tmp/completions" "$tmp/none" "$tmp/work" "$tmp/work/sub"
ln -s "$(cd "$(dirname "$prog")" && pwd)/$(basename "$prog")" \
    "$tmp/bin/unboundtool"
cp "$file" "$tmp/completions/"
: >"$tmp/work/plain"
# pi, nas and pixel-01 are imported; the rest are written by hand.
cp tests/cli/cases/hosts-imported-csv/imported-hosts.conf "$tmp/work/" ||
    problem "no imported-hosts.conf to copy"
cat >"$tmp/work/unbound.conf" <<'EOF'
server:
	local-zone: "home.arpa" static
	local-data: "firewall.home.arpa 10800 A 192.168.10.1"
	local-data-ptr: "192.168.10.1 10800 firewall.home.arpa"
	local-data: "www.home.arpa 10800 CNAME firewall.home.arpa"

	local-zone: "lab.example" static
	local-data: "box.lab.example 300 A 10.0.0.5"

include-toplevel: "imported-hosts.conf"
EOF

# What fish completes for the command line $1, in $tmp/work, with only
# this file's completions: one a line, with its description after a tab.
# fish sources the file: fish 4.2 does not autoload completions for
# complete -C in fish -c, as 4.9 does. fish_complete_path is an empty
# directory, so no installed copy is loaded beside it.
completions() {
	(cd "$tmp/work" && env PATH="$tmp/bin:$PATH" \
	    XDG_CONFIG_HOME="$tmp/config" XDG_DATA_HOME="$tmp/data" \
	    fish --no-config -c \
	    'set fish_complete_path $argv[1]; source $argv[3]; complete -C $argv[2]' \
	    "$tmp/none" "$1" "$tmp/completions/$file") 2>"$tmp/err"
	[ ! -s "$tmp/err" ] ||
	    problem "\"$1\": fish wrote errors: $(cat "$tmp/err")"
}

# The completions for the command line $1 must be $2: the words only,
# sorted, separated by spaces.
expect() {
	lines=$((lines + 1))
	got=$(completions "$1" | cut -f 1 | sort | tr '\n' ' ')
	got=${got% }
	[ "$got" = "$2" ] || problem "\"$1\" gives \"$got\", not \"$2\""
}

expect "unboundtool " "$(printf '%s\n' $commands | sort | tr '\n' ' ' |
    sed 's/ $//')"
expect "unboundtool -" "-V -h"
for command in $commands; do
	expect "unboundtool $command -" "$(letters_of "$(optstring_c "$command")" |
	    sed 's/^/-/' | sort | tr '\n' ' ' | sed 's/ $//')"
done

# hosts: every name but those of reverse records, imported or not, and not
# the names already given.
names="box.lab.example firewall.home.arpa nas.home.arpa pi.home.arpa pixel-01.home.arpa www.home.arpa"
expect "unboundtool hosts -f unbound.conf " "$names"
expect "unboundtool hosts -if unbound.conf " "$names"
expect "unboundtool hosts -funbound.conf -t A " "$names"
expect "unboundtool hosts -f unbound.conf pi.home.arpa www.home.arpa " \
    "box.lab.example firewall.home.arpa nas.home.arpa pixel-01.home.arpa"
completions "unboundtool hosts -f unbound.conf " |
    grep -q "^www.home.arpa	CNAME firewall.home.arpa\$" ||
    problem "hosts: www does not have its type and data as the description"

# remove: only the A records written by hand, as remove refuses imported
# names; one host only, and getopt(3) stops at it.
expect "unboundtool remove -f unbound.conf " "box.lab.example firewall.home.arpa"
expect "unboundtool remove -yf unbound.conf " "box.lab.example firewall.home.arpa"
expect "unboundtool remove -f unbound.conf -- " "box.lab.example firewall.home.arpa"
completions "unboundtool remove -f unbound.conf " |
    grep -q "^firewall.home.arpa	192.168.10.1\$" ||
    problem "remove: firewall does not have its address as the description"
expect "unboundtool remove -f unbound.conf firewall.home.arpa " ""
expect "unboundtool remove -f unbound.conf firewall.home.arpa -" ""

# A file that cannot be read gives no names, and no errors.
expect "unboundtool remove -f missing.conf " ""
expect "unboundtool hosts -f missing.conf " ""

# The zones with an A record for -z, the record types for -t, also after
# a comma.
expect "unboundtool add -f unbound.conf -z " "home.arpa lab.example"
expect "unboundtool import -f unbound.conf -z " "home.arpa lab.example"
expect "unboundtool hosts -f unbound.conf -t " "A CNAME PTR"
expect "unboundtool hosts -f unbound.conf -t A," "A,CNAME A,PTR"
expect "unboundtool hosts -f unbound.conf -t A,PTR," "A,PTR,CNAME"

# Files for -f, -o and the hosts that import reads; nothing for a value
# such as an address, and no argument for check.
work="imported-hosts.conf plain sub/ unbound.conf"
expect "unboundtool check -f " "$work"
expect "unboundtool import -o " "$work"
expect "unboundtool import -f unbound.conf " "$work"
expect "unboundtool import -f unbound.conf plain " ""
expect "unboundtool add -i " ""
expect "unboundtool check " ""

[ "$fail" = 0 ] || exit 1
echo "test_fish: $n commands, $options options, $lines command lines completed as expected"
