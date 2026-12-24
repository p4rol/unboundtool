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
# fish completions for unboundtool(1). make install puts this file in
# /usr/local/share/fish/vendor_completions.d, where fish finds the
# completions of the programs it does not come with. It needs fish 3.7 or
# later, for commandline -x.
#
# tests/test_fish.sh checks that each command and each option of the
# program is here, and tries the completions with fish if it is installed.

# The options of each command: its getopt(3) string in src/cmd_*.c,
# without the leading ":". A letter before a ":" takes a value.
function __unboundtool_optstring
    switch $argv[1]
        case add
            echo Df:hi:n:t:yz:
        case check
            echo Df:h
        case fix
            echo Df:hnty
        case hosts
            echo cf:hist:
        case import
            echo DEf:hno:yz:
        case remove
            echo Df:hy
        case tidy
            echo Df:hny
    end
end

# Reads the words before the cursor as unboundtool and getopt(3) do.
# Prints, one a line: the command, the file given with -f, "yes" while
# options can still come, the number of arguments after the options, then
# each of them.
function __unboundtool_parse
    set -l words (commandline -xpc)
    set -l command $words[2]
    set -l file
    set -l options yes
    set -l args
    set -l optstring (string split '' -- (__unboundtool_optstring $command))
    set -l i 3
    while test $i -le (count $words)
        set -l word $words[$i]
        set i (math $i + 1)
        if test $options = no
            set -a args $word
        else if test "$word" = --
            set options no
        else if test "$word" = -; or not string match -q -- '-*' $word
            # getopt(3) stops at the first word that is not an option
            # (fish 4 has no "?" wildcard, so "-?*" would match nothing)
            set options no
            set -a args $word
        else
            # A word of options, such as -yf: a letter that takes a value
            # takes the rest of the word, or else the next word
            set -l letters (string split '' -- (string sub -s 2 -- $word))
            for j in (seq (count $letters))
                set -l k (contains -i -- $letters[$j] $optstring)
                test -n "$k" -a "$letters[$j]" != ":"; or continue
                set -l next $optstring[(math $k + 1)]
                test "$next" = ":"; or continue
                set -l value (string sub -s (math $j + 2) -- $word)
                if test -z "$value"
                    set value $words[$i]
                    set i (math $i + 1)
                end
                test $letters[$j] = f; and set file $value
                break
            end
        end
    end
    printf '%s\n' "$command" "$file" $options (count $args) $args
end

# True when no command is given yet.
function __unboundtool_needs_command
    test (count (commandline -xpc)) -eq 1
end

# True when the command is one of those given, and options can still come.
function __unboundtool_using
    set -l p (__unboundtool_parse)
    contains -- "$p[1]" $argv; and test "$p[3]" = yes
end

# True when the command is the first argument, and the number of arguments
# after its options is the second, or any number if that is "any".
function __unboundtool_args
    set -l p (__unboundtool_parse)
    test "$p[1]" = $argv[1]; or return
    test $argv[2] = any; or test "$p[4]" = $argv[2]
end

# From the records of the file, one a line as "WORD<tab>DESCRIPTION":
#   names    each name but those of reverse records, for hosts, leaving
#            out the names already given
#   removable  each name of an A record written by hand, for remove
#   zones    each zone with an A record, for -z
#   types    each record type, for -t
# A field in quotes is left out: no name, zone or type has one.
function __unboundtool_records
    set -l p (__unboundtool_parse)
    set -l given $p[5..-1]
    set -l file
    test -n "$p[2]"; and set file -f $p[2]
    set -l lines (command unboundtool hosts -c $file 2>/dev/null)
    set -e lines[1]
    set -l seen
    for line in $lines
        string match -q -- '*"*' $line; and continue
        # name, type, data, ttl, zone, address, imported
        set -l f (string split -- , $line)
        test (count $f) -eq 7; or continue
        set -l word
        set -l about
        switch $argv[1]
            case names
                test $f[2] != PTR; or continue
                contains -- $f[1] $given; and continue
                set word $f[1]
                set about "$f[2] $f[3]"
            case removable
                test $f[2] = A -a $f[7] = no; or continue
                set word $f[1]
                set about $f[3]
            case zones
                test $f[2] = A; or continue
                set word $f[5]
            case types
                set word $f[2]
        end
        test -n "$word"; or continue
        contains -- $word $seen; and continue
        set -a seen $word
        printf '%s\t%s\n' $word $about
    end
end

# The record types, for -t, which takes a list such as A,PTR: after a
# comma, each type not yet listed, after the list so far. fish's own
# __fish_complete_list is not used: its sed expression uses \+, which
# OpenBSD's sed does not take.
function __unboundtool_types
    set -l before (string match -r -- '^.*,' "$(commandline -ct)")
    set -l listed (string split -- , "$before")
    for line in (__unboundtool_records types)
        set -l type (string split -f 1 -- \t $line)
        contains -- $type $listed; and continue
        printf '%s%s\n' "$before" $line
    end
end

complete -c unboundtool -f

# Before the command
complete -c unboundtool -n __unboundtool_needs_command -s h -d 'show the help'
complete -c unboundtool -n __unboundtool_needs_command -s V -d 'show the version'

# The commands
complete -c unboundtool -n __unboundtool_needs_command -a add -d 'add a host and its reverse record'
complete -c unboundtool -n __unboundtool_needs_command -a check -d 'find mistakes in the configuration file'
complete -c unboundtool -n __unboundtool_needs_command -a fix -d 'put right the records check finds wrong'
complete -c unboundtool -n __unboundtool_needs_command -a hosts -d 'list the records'
complete -c unboundtool -n __unboundtool_needs_command -a import -d 'keep the hosts another tool lists, such as dhcptool'
complete -c unboundtool -n __unboundtool_needs_command -a remove -d 'remove a host and its reverse record'
complete -c unboundtool -n __unboundtool_needs_command -a tidy -d 'lay out the configuration file evenly'

# The arguments after the options
complete -c unboundtool -n '__unboundtool_args hosts any' -a '(__unboundtool_records names)'
complete -c unboundtool -n '__unboundtool_args remove 0' -a '(__unboundtool_records removable)'
complete -c unboundtool -n '__unboundtool_args import 0' -F

# The options of the commands
complete -c unboundtool -n '__unboundtool_using add check fix hosts import remove tidy' -s h -d 'show this help'
complete -c unboundtool -n '__unboundtool_using add fix remove tidy' -s D -d 'do not test the new file with unbound-checkconf'
complete -c unboundtool -n '__unboundtool_using add fix remove tidy' -s f -r -F -d 'change this file, not /var/unbound/etc/unbound.conf'
complete -c unboundtool -n '__unboundtool_using check hosts' -s f -r -F -d 'read this file, not /var/unbound/etc/unbound.conf'

complete -c unboundtool -n '__unboundtool_using add' -s y -d 'take the default answers, and add it without asking'
complete -c unboundtool -n '__unboundtool_using add' -s i -x -d 'its IPv4 address'
complete -c unboundtool -n '__unboundtool_using add' -s n -x -d 'its name, with or without the zone'
complete -c unboundtool -n '__unboundtool_using add' -s t -x -d 'its TTL in seconds, or - for none'
complete -c unboundtool -n '__unboundtool_using add' -s z -x -a '(__unboundtool_records zones)' -d 'the zone it goes in'

complete -c unboundtool -n '__unboundtool_using check' -s D -d 'do not run unbound-checkconf'

complete -c unboundtool -n '__unboundtool_using fix' -s n -d 'only show what would change, with the default answers'
complete -c unboundtool -n '__unboundtool_using fix' -s t -d 'also give records the TTL most records of their zone have'
complete -c unboundtool -n '__unboundtool_using fix' -s y -d 'take the default answers, and save without asking'

complete -c unboundtool -n '__unboundtool_using hosts' -s c -d 'write CSV, not a table'
complete -c unboundtool -n '__unboundtool_using hosts' -s i -d 'sort by IP address, not name'
complete -c unboundtool -n '__unboundtool_using hosts' -s s -d 'count the records of each type, and list none'
complete -c unboundtool -n '__unboundtool_using hosts' -s t -x -a '(__unboundtool_types)' -d 'list only these record types, such as A,PTR'

complete -c unboundtool -n '__unboundtool_using import' -s D -d 'do not test the new files with unbound-checkconf'
complete -c unboundtool -n '__unboundtool_using import' -s E -d 'take an empty list, which leaves no hosts in the imported file'
complete -c unboundtool -n '__unboundtool_using import' -s f -r -F -d 'include from this file, not /var/unbound/etc/unbound.conf'
complete -c unboundtool -n '__unboundtool_using import' -s n -d 'only show what would change'
complete -c unboundtool -n '__unboundtool_using import' -s o -r -F -d 'write the hosts to this file, not imported-hosts.conf'
complete -c unboundtool -n '__unboundtool_using import' -s y -d 'change the files without asking'
complete -c unboundtool -n '__unboundtool_using import' -s z -x -a '(__unboundtool_records zones)' -d 'put names without a dot in this zone'

complete -c unboundtool -n '__unboundtool_using remove' -s y -d 'remove it without asking'

complete -c unboundtool -n '__unboundtool_using tidy' -s n -d 'only show what would change'
complete -c unboundtool -n '__unboundtool_using tidy' -s y -d 'save without asking'
