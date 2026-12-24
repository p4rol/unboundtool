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
# Make src/keywords.c from unbound's util/configlexer.lex:
#   awk -v version=1.26.1 -f tools/keywords.awk configlexer.lex > src/keywords.c
#
# Each "name{COLON} { YDVAR(n, VAR_X) }" rule gives a keyword and how many
# values follow it; the YDVAR may be on the next line.  include: and
# include-toplevel: have rules of their own and are handled in conf.c.

/^[a-z0-9-]+\{COLON\}/ {
	word = $0
	sub(/\{COLON\}.*/, "", word)
	rest = $0
	if (rest !~ /YDVAR\(/)
		getline rest
	if (rest !~ /YDVAR\( *[0-9]+ *,/) {
		print "keywords.awk: no YDVAR for " word > "/dev/stderr"
		exit 1
	}
	n = rest
	sub(/.*YDVAR\( */, "", n)
	sub(/ *,.*/, "", n)
	args[word] = n
	words[++count] = word
}

END {
	if (count == 0) {
		print "keywords.awk: no keywords found" > "/dev/stderr"
		exit 1
	}
	# Sort for bsearch(3): an insertion sort, as awk has no sort.
	for (i = 2; i <= count; i++) {
		w = words[i]
		for (j = i - 1; j >= 1 && words[j] > w; j--)
			words[j + 1] = words[j]
		words[j + 1] = w
	}
	# The notice in LICENSE, as every source file has it.
	print "/*"
	n = 0
	while ((getline line < "LICENSE") > 0) {
		print (line == "" ? " *" : " * " line)
		n++
	}
	if (n == 0) {
		print "keywords.awk: no LICENSE here" > "/dev/stderr"
		exit 1
	}
	print " */"
	print "/*"
	print " * keywords.c: the keywords of unbound.conf(5) and how many values each"
	print " * takes, from util/configlexer.lex of unbound " version "."
	print " * Made by tools/keywords.awk: do not edit."
	print " */"
	print "#include <stddef.h>"
	print ""
	print "#include \"keywords.h\""
	print ""
	print "const struct keyword keywords[] = {"
	for (i = 1; i <= count; i++)
		if (i == 1 || words[i] != words[i - 1])
			printf "\t{ \"%s\", %d },\n", words[i], args[words[i]]
	print "};"
	print ""
	print "const size_t nkeywords = sizeof(keywords) / sizeof(keywords[0]);"
}
